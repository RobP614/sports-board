#include "brightness.h"

#include "config.h"

static uint8_t capped(int v) {
  if (v < 0) v = 0;
  return v > BRIGHTNESS_CAP ? BRIGHTNESS_CAP : (uint8_t)v;
}

uint8_t pctToLevel(int pct) {
  if (pct < 10) pct = 10;
  if (pct > 100) pct = 100;
  return (uint8_t)((BRIGHTNESS_CAP * pct + 50) / 100);
}
static_assert((BRIGHTNESS_CAP * 90 + 50) / 100 == BRIGHTNESS_DAY && (BRIGHTNESS_CAP * 33 + 50) / 100 == BRIGHTNESS_NIGHT,
              "the default percentages (settings.h) must give the default levels (config.h)");

uint8_t brightnessFor(const Settings &s, const LocalTime &t, bool liveEarly) {
  if (liveEarly && s.stayBright) return pctToLevel(s.dayPct);
  const int m = t.hour * 60 + t.minute, from = s.dayStartMin, to = s.nightStartMin;
  const bool day = from == to || (from < to ? (m >= from && m < to) : (m >= from || m < to));
  return pctToLevel(day ? s.dayPct : s.nightPct);
}

uint8_t brightnessForEpoch(const Settings &s, int64_t epoch, bool liveEarly) {
  if (epoch <= 0) return pctToLevel(s.dayPct);
  return brightnessFor(s, toLocal(epoch), liveEarly);
}

void BrightnessFader::jumpTo(uint8_t value) {
  cur_ = from_ = to_ = capped(value);
}

uint8_t BrightnessFader::update(uint8_t target, uint32_t nowMs) {
  target = capped(target);
  if (target != to_) {   // new target (also mid-fade): fade from wherever we are now
    from_ = cur_;
    to_ = target;
    startMs_ = nowMs;
  }
  if (cur_ == to_) return cur_;
  const uint32_t el = nowMs - startMs_;
  if (el >= BRIGHTNESS_FADE_MS) {
    cur_ = to_;
  } else {
    const int64_t d = (int64_t)to_ - (int64_t)from_;
    cur_ = capped((int)(from_ + d * (int64_t)el / (int64_t)BRIGHTNESS_FADE_MS));
  }
  return cur_;
}

void BrightnessPreview::set(int pct, uint32_t nowMs) {
  on_ = true;
  level_ = pctToLevel(pct);
  setMs_ = nowMs;
}

bool BrightnessPreview::active(uint32_t nowMs, uint8_t &level) const {
  if (on_ && (uint32_t)(nowMs - setMs_) >= PREVIEW_MS) on_ = false;
  if (on_) level = level_;
  return on_;
}
