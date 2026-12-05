// Panel mock viewer: shows the pixel-exact mockups (gen/mock_frames.h) on the real panel.
// Panel init mirrors the Bills firmware display.cpp (see include/pins.h for the pin source).
#include <Arduino.h>
#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>

#include "gen/mock_frames.h"
#include "pins.h"

constexpr int PANEL_W = 64;
constexpr int PANEL_H = 32;
constexpr uint8_t BRIGHTNESS = 90;            // Waveshare demo value; do not raise without measuring
constexpr uint32_t AUTO_ADVANCE_MS = 4000;
constexpr uint32_t DEBOUNCE_MS = 30;

static MatrixPanel_I2S_DMA *panel = nullptr;
static int cur = 0;
static bool hold = false;
static uint32_t lastChange = 0;

static void show(int i) {
  cur = ((i % MOCK_FRAME_COUNT) + MOCK_FRAME_COUNT) % MOCK_FRAME_COUNT;
  const uint8_t *p = MOCK_FRAMES[cur].rgb;
  for (int y = 0; y < PANEL_H; y++)
    for (int x = 0; x < PANEL_W; x++, p += 3) panel->drawPixelRGB888(x, y, p[0], p[1], p[2]);
  panel->flipDMABuffer();
  lastChange = millis();
  Serial.printf("[%d/%d] %s\n", cur + 1, MOCK_FRAME_COUNT, MOCK_FRAMES[cur].name);
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BOOT_BUTTON, INPUT_PULLUP);

  HUB75_I2S_CFG::i2s_pins pins = {
      PIN_HUB75_R1, PIN_HUB75_G1, PIN_HUB75_B1,
      PIN_HUB75_R2, PIN_HUB75_G2, PIN_HUB75_B2,
      PIN_HUB75_A,  PIN_HUB75_B,  PIN_HUB75_C, PIN_HUB75_D, PIN_HUB75_E,
      PIN_HUB75_LAT, PIN_HUB75_OE, PIN_HUB75_CLK};
  HUB75_I2S_CFG cfg(PANEL_W, PANEL_H, 1, pins);
  cfg.clkphase = false;
  cfg.driver = HUB75_I2S_CFG::FM6126A;
  cfg.double_buff = true;

  panel = new MatrixPanel_I2S_DMA(cfg);
  if (!panel->begin()) {
    Serial.println("panel begin failed");
    while (true) delay(1000);
  }
  panel->setBrightness8(BRIGHTNESS);
  panel->clearScreen();
  panel->flipDMABuffer();
  panel->clearScreen();

  Serial.println("mockview: BOOT=next, serial n/p=next/prev, <number>+Enter=jump, h=hold toggle");
  show(0);
}

void loop() {
  // BOOT button, active low, debounced.
  static bool stable = true;      // true = released
  static bool lastRaw = true;
  static uint32_t rawChanged = 0;
  const bool raw = digitalRead(PIN_BOOT_BUTTON);
  if (raw != lastRaw) { lastRaw = raw; rawChanged = millis(); }
  if (raw != stable && millis() - rawChanged >= DEBOUNCE_MS) {
    stable = raw;
    if (!stable) show(cur + 1);
  }

  // Serial commands.
  static int num = -1;
  while (Serial.available()) {
    const char c = Serial.read();
    if (c >= '0' && c <= '9') {
      num = (num < 0 ? 0 : num * 10) + (c - '0');
    } else if (c == '\n' || c == '\r') {
      if (num >= 0) { show(num - 1); num = -1; }   // 1-based, as printed
    } else {
      num = -1;
      if (c == 'n') show(cur + 1);
      else if (c == 'p') show(cur - 1);
      else if (c == 'h') { hold = !hold; Serial.println(hold ? "hold on" : "hold off"); lastChange = millis(); }
    }
  }

  if (!hold && millis() - lastChange >= AUTO_ADVANCE_MS) show(cur + 1);
  delay(2);
}
