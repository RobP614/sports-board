#include "sound_stream.h"

#include <math.h>

static const int16_t STEPS[89] = {
    7,    8,    9,    10,   11,   12,   13,   14,   16,   17,   19,   21,    23,    25,    28,    31,    34,    37,
    41,   45,   50,   55,   60,   66,   73,   80,   88,   97,   107,  118,   130,   143,   157,   173,   190,   209,
    230,  253,  279,  307,  337,  371,  408,  449,  494,  544,  598,  658,   724,   796,   876,   963,   1060,  1166,
    1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660,  4026,  4428,  4871,  5358,  5894,  6484,
    7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
static const int8_t INDEX[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

static int32_t clamp16(int32_t v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }

bool AdpcmDecoder::next(int16_t &out) {
  if (pos_ >= samples_) return false;
  const uint8_t byte = data_[pos_ / 2];
  const uint8_t nibble = pos_ & 1 ? byte >> 4 : byte & 15;
  pos_++;
  const int32_t step = STEPS[index_];
  int32_t diff = step >> 3;
  if (nibble & 4) diff += step;
  if (nibble & 2) diff += step >> 1;
  if (nibble & 1) diff += step >> 2;
  pred_ = clamp16(nibble & 8 ? pred_ - diff : pred_ + diff);
  index_ += INDEX[nibble & 7];
  if (index_ < 0) index_ = 0;
  if (index_ > 88) index_ = 88;
  out = (int16_t)pred_;
  return true;
}

int16_t SoundStream::pull() {
  int16_t v = 0;
  dec_.next(v);
  return v;
}

void SoundStream::start(const SoundClip &clip) {
  dec_ = AdpcmDecoder(clip.adpcm, clip.samples);
  w_[0] = 0;
  for (int i = 1; i < 4; i++) w_[i] = pull();
  left_ = clip.samples * 2;
  done_ = 0;
  fadeFrom_ = 0;
}

void SoundStream::stop() {
  if (fadeFrom_ || !left_) return;
  if (left_ > SOUND_FADE_OUT) left_ = SOUND_FADE_OUT;
  fadeFrom_ = left_;
}

size_t SoundStream::read(int16_t *out, size_t n) {
  size_t i = 0;
  for (; i < n && left_; i++) {
    int32_t v;
    if (!(done_ & 1)) {
      v = w_[1];
    } else {   // halfway: a cubic through the four samples around it
      v = clamp16((9 * ((int32_t)w_[1] + w_[2]) - w_[0] - w_[3] + 8) >> 4);
      w_[0] = w_[1];
      w_[1] = w_[2];
      w_[2] = w_[3];
      w_[3] = pull();
    }
    if (done_ < SOUND_FADE_IN) v = v * (int32_t)done_ / (int32_t)SOUND_FADE_IN;
    left_--;
    done_++;
    if (fadeFrom_) v = v * (int32_t)left_ / (int32_t)fadeFrom_;
    out[i] = (int16_t)v;
  }
  return i;
}

uint8_t soundVolumeReg(int pct) {
  constexpr int ZERO_DB = 0xBF;   // ES8311 register 0x32: half a dB per step
  if (pct < 10) pct = 10;
  if (pct > 100) pct = 100;
  return (uint8_t)(ZERO_DB + lround(2 * 33.22 * log10(pct / 100.0)));
}
