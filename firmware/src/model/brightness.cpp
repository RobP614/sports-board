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

static bool scheduleSaysDay(const Settings &s, const LocalTime &t) {
  const int m = t.hour * 60 + t.minute, from = s.dayStartMin, to = s.nightStartMin;
  return from == to || (from < to ? (m >= from && m < to) : (m >= from || m < to));
}

uint8_t brightnessFor(const Settings &s, const LocalTime &t, bool liveEarly) {
  const bool day = (liveEarly && s.stayBright) || scheduleSaysDay(s, t);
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

// The first moment strictly after `after` at which the board's clock reads `minute` (minutes after midnight). A time
// skipped by the spring change counts as the moment of the jump, when the schedule turns over too. A time that comes
// twice in the fall counts both times.
static int64_t nextTimeOfDay(int64_t after, int minute) {
  const LocalTime from = toLocal(after);
  const int hour = minute / 60, min = minute % 60;
  for (int d = 0; d < 3; d++) {
    int64_t t = localToEpoch(from.year, from.month, from.day, hour, min, 0, d);
    if (toLocal(t).hour != hour) t -= min * 60;   // skipped: back to the jump
    if (t > after) return t;
    const LocalTime again = toLocal(t + 3600);
    if (again.hour == hour && again.minute == min && t + 3600 > after) return t + 3600;
  }
  return after;   // not reached: tomorrow's is always later
}

static int64_t holdEnd(const Settings &s, HoldMode mode, int64_t setAt) {
  return nextTimeOfDay(setAt, mode == HoldMode::Night ? s.dayStartMin : s.nightStartMin);
}

bool BrightnessHold::start(HoldMode mode, int64_t now) {
  if (mode != HoldMode::None && now <= 0) return false;
  mode_ = mode;
  setAt_ = now;
  return true;
}

HoldMode BrightnessHold::mode(const Settings &s, int64_t now) const {
  if (mode_ == HoldMode::None || now <= 0) return HoldMode::None;
  if (now >= holdEnd(s, mode_, setAt_)) mode_ = HoldMode::None;
  return mode_;
}

int64_t BrightnessHold::until(const Settings &s, int64_t now) const {
  const HoldMode m = mode(s, now);
  return m == HoldMode::None ? 0 : holdEnd(s, m, setAt_);
}

const char *brightnessWhyName(BrightnessWhy why) {
  switch (why) {
    case BrightnessWhy::Game: return "game";
    case BrightnessWhy::Hold: return "hold";
    case BrightnessWhy::Manual: return "manual";
    default: return "schedule";
  }
}

BrightnessNow brightnessNow(const Settings &s, int64_t epoch, bool liveEarly, const BrightnessHold *hold,
                            int64_t realNow) {
  BrightnessNow n;
  const HoldMode held = hold ? hold->mode(s, realNow) : HoldMode::None;
  if (held != HoldMode::None) {
    n.night = held == HoldMode::Night;
    n.why = BrightnessWhy::Hold;
    n.until = hold->until(s, realNow);
  } else if (epoch > 0 && !scheduleSaysDay(s, toLocal(epoch))) {   // clock not known yet: day
    n.night = !(liveEarly && s.stayBright);
    if (!n.night) n.why = BrightnessWhy::Game;
  }
  n.pct = n.night ? s.nightPct : s.dayPct;
  return n;
}
