#pragma once
// Which sound an event gets, and whether it may be heard now (SPEC 8.9). Portable, time is passed in. The event queue says
// when an event's animation starts (EventQueue::setOnStart); src/sound.* plays.
#include <stdint.h>

#include "due.h"
#include "event_queue.h"

// After None: the order of SOUND_CLIPS. The Own ones are no clips of the image: the board's own sounds (own_sound.h), in the
// order of OwnKind, which src/main.cpp puts in the place of HockeyGoal and Touchdown for their team.
enum class Sound : uint8_t { None, Touchdown, FieldGoal, HockeyGoal, Win, OwnGoal, OwnTouchdown };

Sound soundFor(AnimId anim);                  // None for everything that stays silent (PAT, safety, takeaways ...)
Sound soundForCommand(const char *arg);       // serial / web `N <arg>`: td | fg | goal | win, else None
const char *soundName(Sound s);               // for the log

// Quiet from `startMin` up to `endMin` (minutes after local midnight, may wrap it; equal = never) in the board's zone.
// An unknown clock (`epoch` 0) is quiet.
bool soundQuiet(uint16_t startMin, uint16_t endMin, int64_t epoch);

// Why an event makes no sound. Silent = it never does (no log line).
enum class SoundSkip : uint8_t { Play, Silent, Off, OldNews, Update, Quiet, Busy, TooSoon };
const char *soundSkipText(SoundSkip s);

struct SoundScene {
  bool on = false;                 // the settings
  uint16_t quietStartMin = 0, quietEndMin = 0;
  int64_t now = 0;                 // real epoch seconds, 0 = unknown
  bool safeMode = false;
  bool updating = false;           // a firmware download or flash write runs
  Sound playing = Sound::None;     // what the speaker plays now
  uint32_t nowMs = 0;
};

constexpr uint32_t SOUND_MIN_GAP_MS = 20000;   // from one event's sound to the next; a win does not wait

class SoundPolicy {
 public:
  SoundSkip decide(const EventStart &e, const SoundScene &s, Sound &out);   // `out` is set when it may play
  void started(uint32_t nowMs) { gap_.after(nowMs, SOUND_MIN_GAP_MS); }     // the player took an event's sound

 private:
  Due gap_;
};

// Good replies after a long silence: what the first one brings may have happened long ago.
class NewsGap {
 public:
  bool goodReply(uint32_t nowMs);   // true: the first one ever, or LIVE_STALE_MS or longer after the one before

 private:
  bool any_ = false;
  uint32_t lastMs_ = 0;
};
