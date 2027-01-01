#include "sound_policy.h"

#include <string.h>

#include "config.h"
#include "final_hold.h"
#include "localtime.h"

Sound soundFor(AnimId anim) {
  switch (anim) {
    case AnimId::Touchdown: return Sound::Touchdown;
    case AnimId::FieldGoal: return Sound::FieldGoal;
    case AnimId::HockeyGoal: return Sound::HockeyGoal;
    case AnimId::BillsWin:
    case AnimId::HockeyWin: return Sound::Win;
    default: return Sound::None;
  }
}

Sound soundForCommand(const char *arg) {
  static const struct {
    const char *name;
    Sound sound;
  } NAMES[] = {{"td", Sound::Touchdown}, {"fg", Sound::FieldGoal}, {"goal", Sound::HockeyGoal}, {"win", Sound::Win}};
  for (const auto &n : NAMES)
    if (arg && !strcmp(arg, n.name)) return n.sound;
  return Sound::None;
}

const char *soundName(Sound s) {
  switch (s) {
    case Sound::Touchdown: return "touchdown";
    case Sound::FieldGoal: return "field goal";
    case Sound::HockeyGoal: return "hockey goal";
    case Sound::Win: return "win";
    case Sound::OwnGoal: return "own hockey goal";
    case Sound::OwnTouchdown: return "own touchdown";
    default: return "none";
  }
}

bool soundQuiet(uint16_t startMin, uint16_t endMin, int64_t epoch) {
  if (epoch <= 0) return true;
  const LocalTime t = toLocal(epoch);
  const int m = t.hour * 60 + t.minute;
  if (startMin <= endMin) return m >= startMin && m < endMin;
  return m >= startMin || m < endMin;
}

const char *soundSkipText(SoundSkip s) {
  switch (s) {
    case SoundSkip::Off: return "switched off";
    case SoundSkip::OldNews: return "old news";
    case SoundSkip::Update: return "an update is running";
    case SoundSkip::Quiet: return "quiet hours, or the time is unknown";
    case SoundSkip::Busy: return "another sound is playing";
    case SoundSkip::TooSoon: return "too soon after the last one";
    default: return "";
  }
}

SoundSkip SoundPolicy::decide(const EventStart &e, const SoundScene &s, Sound &out) {
  const bool tooSoon = !gap_.due(s.nowMs);
  const Sound sound = soundFor(e.anim);
  if (sound == Sound::None || e.mock || e.direct || s.safeMode || isWinReplayId(e.id)) return SoundSkip::Silent;
  if (!s.on) return SoundSkip::Off;
  if (e.oldNews) return SoundSkip::OldNews;
  if (s.updating) return SoundSkip::Update;
  if (soundQuiet(s.quietStartMin, s.quietEndMin, s.now)) return SoundSkip::Quiet;
  const bool win = sound == Sound::Win;
  if (s.playing != Sound::None && (!win || s.playing == Sound::Win)) return SoundSkip::Busy;
  if (tooSoon && !win) return SoundSkip::TooSoon;
  out = sound;
  return SoundSkip::Play;
}

bool NewsGap::goodReply(uint32_t nowMs) {
  const bool gap = !any_ || elapsedMs(nowMs, lastMs_) >= LIVE_STALE_MS;
  any_ = true;
  lastMs_ = nowMs;
  return gap;
}
