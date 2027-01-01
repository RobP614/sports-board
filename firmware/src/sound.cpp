#include "sound.h"

#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/i2c_master.h>
#include <driver/i2s_std.h>
#include <esp_heap_caps.h>
#include <esp_partition.h>

#include <string.h>

#include <atomic>

#include "config.h"
#include "console.h"
#include "model/own_sound.h"
#include "model/sound_stream.h"
#include "ota.h"
#include "pins.h"

// 80 ms of buffers: an NVS write by another task stops both cores for a few ms, a sector erase for tens of ms.
constexpr int DMA_BUFFERS = 8;
constexpr int BLOCK = SOUND_RATE / 100;   // samples per buffer and per write: 10 ms
constexpr uint32_t WRITE_TIMEOUT_MS = 200;
constexpr int I2C_TIMEOUT_MS = 20;
constexpr uint32_t CODEC_SETTLE_MS = 60;  // its reference voltage comes up, still behind a silent amplifier
constexpr uint32_t AMP_SETTLE_MS = 20;
constexpr uint32_t TASK_STACK = 6144;

// What the loop task asks for and what the playback task does, both under `mux`.
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static Sound wanted = Sound::None;    // not taken yet
static Sound current = Sound::None;   // the playback task is busy with it
static bool stopAsked = false;

static std::atomic<int> volumePct{40};
static std::atomic<const char *> codecState{"not tried yet"};
static std::atomic<uint32_t> minHeap{0};   // lowest free internal heap seen while a sound played, 0 = none yet
static Sound lastSound = Sound::None;      // loop task
static TaskHandle_t task = nullptr;

// Playback task only, from open() to close().
static i2s_chan_handle_t tx = nullptr;
static bool txOn = false;
static i2c_master_bus_handle_t bus = nullptr;
static i2c_master_dev_handle_t codec = nullptr;
static int codecPct = 0;
static SoundStream stream;

// The board's own sounds by OwnKind, set once in setup(), before the task exists.
static struct {
  Team team = Team::None;
  SoundClip clip = {};
} own[OWN_KINDS];
static const char *ownProblem = nullptr;   // what is wrong with one of them, if anything is
static esp_err_t ownErr = ESP_OK;

static void amp(bool on) { gpio_set_level((gpio_num_t)PIN_AMP_ENABLE, on); }

static size_t freeInternal() { return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA); }

// ---------------------------------------------------------------- codec
static bool writeReg(uint8_t reg, uint8_t v) {
  const uint8_t b[2] = {reg, v};
  return i2c_master_transmit(codec, b, sizeof b, I2C_TIMEOUT_MS) == ESP_OK;
}

// reg = (reg & keep) | set
static bool changeReg(uint8_t reg, uint8_t keep, uint8_t set) {
  uint8_t v = 0;
  if (i2c_master_transmit_receive(codec, &reg, 1, &v, 1, I2C_TIMEOUT_MS) != ESP_OK) return false;
  return writeReg(reg, (uint8_t)((v & keep) | set));
}

static bool setCodecVolume() {
  codecPct = volumePct;
  return writeReg(0x32, soundVolumeReg(codecPct));
}

// The register values of Waveshare's ES8311 driver (source in pins.h) for 48 kHz, MCLK = 256 fs, 16 bits, playback only.
static bool startCodec() {
  if (!writeReg(0x00, 0x1F)) return false;   // reset
  delay(20);
  return writeReg(0x00, 0x00) && writeReg(0x00, 0x80) &&                  // run, as I2S slave
         writeReg(0x01, 0x3F) && changeReg(0x06, 0xC0, 0x03) &&           // clocks on, from MCLK; BCLK not inverted
         changeReg(0x02, 0xFF, 0x00) && writeReg(0x03, 0x10) && writeReg(0x04, 0x10) && writeReg(0x05, 0x00) &&
         changeReg(0x07, 0xC0, 0x00) && writeReg(0x08, 0xFF) &&           // LRCK = MCLK / 256
         changeReg(0x09, 0xFF, 0x0C) && changeReg(0x0A, 0xFF, 0x0C) &&    // 16 bits
         writeReg(0x0D, 0x01) && writeReg(0x0E, 0x02) &&                  // analog part on
         writeReg(0x12, 0x00) && writeReg(0x13, 0x10) &&                  // DAC on, output to the amplifier
         writeReg(0x1C, 0x6A) && writeReg(0x37, 0x08) && setCodecVolume();
}

// ---------------------------------------------------------------- one playback
// nullptr = running: I2S sends silence, the codec is on, the amplifier is on. Otherwise what failed.
static const char *open() {
  if (freeInternal() < SOUND_MIN_FREE) return "too little free memory";
  i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);   // the panel uses LCD_CAM, not I2S
  cc.dma_desc_num = DMA_BUFFERS;
  cc.dma_frame_num = BLOCK;
  cc.auto_clear_after_cb = true;   // silence whenever there is nothing to send
  if (i2s_new_channel(&cc, &tx, nullptr) != ESP_OK) return "no I2S channel";
  i2s_std_config_t sc = {};
  sc.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SOUND_RATE);   // MCLK = 256 fs
  sc.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO);
  sc.slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;             // the same sample left and right
  sc.gpio_cfg.mclk = (gpio_num_t)PIN_I2S_MCLK;
  sc.gpio_cfg.bclk = (gpio_num_t)PIN_I2S_BCLK;
  sc.gpio_cfg.ws = (gpio_num_t)PIN_I2S_LRCK;
  sc.gpio_cfg.dout = (gpio_num_t)PIN_I2S_DOUT;
  sc.gpio_cfg.din = I2S_GPIO_UNUSED;
  if (i2s_channel_init_std_mode(tx, &sc) != ESP_OK) return "I2S setup failed";
  if (i2s_channel_enable(tx) != ESP_OK) return "I2S did not start";
  txOn = true;

  i2c_master_bus_config_t bc = {};
  bc.i2c_port = -1;
  bc.sda_io_num = (gpio_num_t)PIN_I2C_SDA;
  bc.scl_io_num = (gpio_num_t)PIN_I2C_SCL;
  bc.clk_source = I2C_CLK_SRC_DEFAULT;
  bc.glitch_ignore_cnt = 7;
  bc.flags.enable_internal_pullup = true;
  if (i2c_new_master_bus(&bc, &bus) != ESP_OK) return "no I2C bus";
  i2c_device_config_t dc = {};
  dc.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  dc.device_address = ES8311_ADDRESS;
  dc.scl_speed_hz = 400000;
  if (i2c_master_bus_add_device(bus, &dc, &codec) != ESP_OK) return "no I2C device";
  if (!startCodec()) return "the codec does not answer";
  delay(CODEC_SETTLE_MS);
  if (otaInstalling()) return nullptr;   // play() sees it too and ends at once, with the amplifier still off
  amp(true);
  delay(AMP_SETTLE_MS);
  return nullptr;
}

// Undoes whatever open() did, also half of it.
static void close() {
  amp(false);
  if (codec) {
    // DAC and analog part off (the values of Espressif's driver); startCodec() sets all of them again.
    writeReg(0x32, 0x00) && writeReg(0x12, 0x02) && writeReg(0x0E, 0xFF) && writeReg(0x0D, 0xFA);
    i2c_master_bus_rm_device(codec);
    codec = nullptr;
  }
  if (bus) i2c_del_master_bus(bus);
  bus = nullptr;
  if (txOn) i2s_channel_disable(tx);
  txOn = false;
  if (tx) i2s_del_channel(tx);
  tx = nullptr;
}

static bool send(const int16_t *pcm, size_t samples) {
  size_t sent = 0;
  const size_t bytes = samples * sizeof *pcm;
  return i2s_channel_write(tx, pcm, bytes, &sent, WRITE_TIMEOUT_MS) == ESP_OK && sent == bytes;
}

static bool replaced() {
  portENTER_CRITICAL(&mux);
  const bool yes = wanted != Sound::None;
  portEXIT_CRITICAL(&mux);
  return yes;
}

static bool interrupted() {
  portENTER_CRITICAL(&mux);
  const bool yes = stopAsked || wanted != Sound::None;
  portEXIT_CRITICAL(&mux);
  return yes || otaInstalling();
}

// The next sound to play, None = nothing (the task is free again).
static Sound take() {
  portENTER_CRITICAL(&mux);
  current = wanted;
  wanted = Sound::None;
  stopAsked = false;
  const Sound s = current;
  portEXIT_CRITICAL(&mux);
  return s;
}

static bool play(Sound s) {
  int16_t pcm[BLOCK];
  stream.start(s >= Sound::OwnGoal ? own[(int)s - (int)Sound::OwnGoal].clip : SOUND_CLIPS[(int)s - 1]);
  while (const size_t n = stream.read(pcm, BLOCK)) {
    if (!send(pcm, n)) return false;
    if (interrupted()) stream.stop();
    if (codecPct != volumePct) setCodecVolume();   // one that fails is not worth ending the sound
    const uint32_t f = freeInternal(), low = minHeap;
    if (!low || f < low) minHeap = f;
  }
  return true;
}

// Silence until the last sample has left the buffers.
static void drain() {
  const int16_t zero[BLOCK] = {};
  for (int i = 0; i <= DMA_BUFFERS; i++)
    if (!send(zero, BLOCK)) return;
}

static void soundTask(void *) {
  bool told = false;   // a failure is logged once, until a sound has worked again
  for (;;) {
    Sound s = take();
    if (s == Sound::None) {
      ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
      continue;
    }
    const char *bad = open();
    while (!bad && s != Sound::None) {   // a replacement goes on without switching everything off and on
      if (!play(s)) bad = "I2S stopped taking data";
      else if (!replaced()) drain();   // also after a stop: its fade-out is still in the buffers
      if (!bad) s = take();
    }
    close();
    codecState = bad ? bad : "ok";
    if (bad && !told) Con.printf("sound: %s; the board stays silent\n", bad);
    told = bad != nullptr;
  }
}

// ---------------------------------------------------------------- loop task
// The board's own sounds, if some were put into the `storage` partition. Copied to PSRAM: the partition lies above 16 MB,
// which this chip can read but not map.
static void loadOwnSounds() {
  const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "storage");
  OwnSoundHeader h;
  for (size_t at = 0, i = 0; part && i < OWN_KINDS * 2 && at + OWN_SOUND_HEADER <= part->size; i++, at += ownSoundStep(h)) {
    uint8_t head[OWN_SOUND_HEADER];
    ownErr = esp_partition_read(part, at, head, sizeof head);
    if (ownErr != ESP_OK) {
      ownProblem = "cannot be read";
      return;
    }
    if (!ownSoundHeader(head, part->size - at, h)) {
      if (!memcmp(head, "SBSOUND", 7)) ownProblem = "not one this version knows";
      return;
    }
    auto &o = own[(int)h.kind];
    if (o.team != Team::None) continue;
    const size_t n = OWN_SOUND_HEADER + h.bytes;
    uint8_t *p = (uint8_t *)heap_caps_malloc(n, MALLOC_CAP_SPIRAM);
    ownErr = p ? esp_partition_read(part, at, p, n) : ESP_ERR_NO_MEM;
    if (ownErr == ESP_OK && ownSoundClip(p, h, o.clip)) {
      o.team = h.team;
    } else {
      ownProblem = ownErr == ESP_OK ? "damaged" : "cannot be read";
      free(p);
    }
  }
}

Sound soundOwn(Sound s, Team t) {
  const Sound o = s == Sound::HockeyGoal ? Sound::OwnGoal : s == Sound::Touchdown ? Sound::OwnTouchdown : Sound::None;
  return o != Sound::None && isTeam(t) && own[(int)o - (int)Sound::OwnGoal].team == t ? o : s;
}

bool soundHasOwn() {
  for (const auto &o : own)
    if (o.team != Team::None) return true;
  return false;
}

void soundBegin() {
  amp(false);   // the level first, so the pin goes from pulled down to driven low
  gpio_config_t c = {};
  c.pin_bit_mask = 1ULL << PIN_AMP_ENABLE;
  c.mode = GPIO_MODE_OUTPUT;
  gpio_config(&c);
  // BCLK is UART0's TX after a reset. The board's console is USB, so nothing is lost; what the IDF still writes to UART0
  // no longer reaches the pin, now or while I2S drives it.
  gpio_reset_pin((gpio_num_t)PIN_I2S_BCLK);
  loadOwnSounds();
}

// Made with the first sound and kept. Its stack is in PSRAM: it never writes flash itself, and while another task does,
// it does not run. Above the loop task (1), which draws, because a late block is heard and a late frame is not seen; it
// needs well under a millisecond per block. On the loop's core, away from WiFi and TLS.
static bool haveTask() {
  static StaticTask_t tcb;
  static StackType_t *stack = nullptr;
  if (task) return true;
  if (!stack) stack = (StackType_t *)heap_caps_malloc(TASK_STACK, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (stack) task = xTaskCreateStaticPinnedToCore(soundTask, "sound", TASK_STACK, nullptr, 3, stack, &tcb, 1);
  return task != nullptr;
}

bool soundPlay(Sound s, const char *why) {
  if (s == Sound::None) return false;
  if (otaInstalling()) {
    Con.println("sound: an update is installing, no sounds now");
    return false;
  }
  if (!haveTask()) {
    Con.println("sound: no memory for the playback task");
    return false;
  }
  Con.printf("sound: %s (%s)\n", soundName(s), why);
  lastSound = s;
  portENTER_CRITICAL(&mux);
  wanted = s;
  portEXIT_CRITICAL(&mux);
  xTaskNotifyGive(task);
  return true;
}

void soundStop() {
  portENTER_CRITICAL(&mux);
  wanted = Sound::None;
  stopAsked = true;
  portEXIT_CRITICAL(&mux);
}

void soundSetVolume(int pct) { volumePct = pct; }

Sound soundPlaying() {
  portENTER_CRITICAL(&mux);
  const Sound s = wanted != Sound::None ? wanted : current;
  portEXIT_CRITICAL(&mux);
  return s;
}

void soundPrintHardware() {
  for (int i = 0; i < OWN_KINDS; i++)
    if (own[i].team != Team::None)
      Con.printf("sound: %s for %s, %.1f s\n", soundName((Sound)(i + (int)Sound::OwnGoal)), catalog(own[i].team).id,
                 (double)own[i].clip.samples / SOUND_CLIP_RATE);
  if (ownProblem) Con.printf("sound: own sound: %s (%s)\n", ownProblem, esp_err_to_name(ownErr));
  Con.printf("sound: codec %s, playing %s, last %s", codecState.load(), soundName(soundPlaying()), soundName(lastSound));
  if (minHeap) Con.printf(", min free internal heap while playing %u\n", (unsigned)minHeap.load());
  else Con.println();
}
