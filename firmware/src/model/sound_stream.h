#pragma once
// A speaker sound from flash as 48 kHz samples: IMA ADPCM at 24 kHz (tools/gen_sounds.py), doubled by interpolation, with
// a short fade at each end. Portable, no heap: src/sound.cpp pulls blocks from it in the playback task.
#include <stddef.h>
#include <stdint.h>

#include "../gen/sounds_gen.h"

class AdpcmDecoder {
 public:
  AdpcmDecoder() {}
  AdpcmDecoder(const uint8_t *data, uint32_t samples) : data_(data), samples_(samples) {}
  bool next(int16_t &out);   // false: no more samples (`out` untouched)
  uint32_t position() const { return pos_; }

 private:
  const uint8_t *data_ = nullptr;
  uint32_t samples_ = 0, pos_ = 0;
  int32_t pred_ = 0;
  int index_ = 0;
};

constexpr uint32_t SOUND_RATE = 48000;
static_assert(SOUND_RATE == 2 * SOUND_CLIP_RATE, "SoundStream doubles the rate");
constexpr uint32_t SOUND_FADE_IN = SOUND_RATE / 200;    // 5 ms
constexpr uint32_t SOUND_FADE_OUT = SOUND_RATE / 40;    // 25 ms, after stop()

class SoundStream {
 public:
  void start(const SoundClip &clip);
  void stop();   // fades out from here, then ends
  // Up to `n` samples. Fewer = the sound has ended; 0 from then on.
  size_t read(int16_t *out, size_t n);

 private:
  int16_t pull();   // the next clip sample, 0 past the end

  AdpcmDecoder dec_;
  int16_t w_[4] = {};              // the clip samples around the output position, which lies between w_[1] and w_[2]
  uint32_t left_ = 0;              // 48 kHz samples still to come
  uint32_t done_ = 0;              // and already given out
  uint32_t fadeFrom_ = 0;          // length of the running fade-out, 0 = none (left_ counts it down)
};

// The ES8311's volume register for a volume of 10..100 percent. Loudness follows the percentage (a tenfold perceived
// loudness is 33 dB): 100 = 0 dB, the loudest without clipping, 50 = -10 dB, 10 = -33 dB.
uint8_t soundVolumeReg(int pct);
