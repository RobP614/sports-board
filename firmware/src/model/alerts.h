#pragma once
// National Weather Service alerts for the saved place: the relay's GET /v2/alerts reply, what the board
// keeps of it and when it may ask again (AlertKeeper), which alerts the cards list and when one counts as shown
// (AlertShow), when the screen is free for the takeover card (AlertScreen), and the status line. While a picked team's
// game is live only warnings show. Portable: time is injected, fixed arrays. Ids and event names are never
// printed: an id names the local weather office.
#include <stddef.h>
#include <stdint.h>

#include "config.h"
#include "director.h"
#include "due.h"
#include "settings.h"

constexpr int ALERT_MAX = 3;                       // alerts in a reply
constexpr int ALERT_SEEN_MAX = 16;                 // ids remembered as shown, in RAM only
constexpr int64_t ALERT_MAX_AGE_S = 20 * 60;       // an older answer leaves the screen
constexpr int64_t ALERT_AHEAD_MAX_S = 600;         // how far a reply's `at` may be ahead of the board's clock
constexpr size_t ALERT_BODY_MAX = 2048;            // the longest reply read
constexpr uint32_t ALERT_TIMEOUT_MS = 4000;
constexpr uint32_t ALERT_LIVE_TIMEOUT_MS = 3000;   // while a game is live
constexpr int ALERT_POLL_MIN_S = 60, ALERT_POLL_MAX_S = 600, ALERT_POLL_DEFAULT_S = 120;
constexpr uint32_t ALERT_RETRY_MS = 2UL * 60 * 1000;    // after a failure
constexpr uint32_t ALERT_SAMPLE_MS = 3UL * 60 * 1000;   // serial A: how long the samples stay
// During a game a fast warning takes over again this long after it was last shown to the end; a sample one sooner.
constexpr uint32_t ALERT_AGAIN_MS = 10UL * 60 * 1000;
constexpr uint32_t ALERT_SAMPLE_AGAIN_MS = 60UL * 1000;
// During a game the takeover card also waits this long after any animation: the time the scorer line is up.
constexpr uint32_t ALERT_AFTER_ANIM_MS = HK_SCORER_WINDOW_MS;

enum class AlertLevel : uint8_t { Warning, Watch, Advisory };

struct Alert {
  char id[41] = "";      // the same through every update of one alert: VTEC office.phenomenon.significance.number, else the event
  char event[41] = "";   // "WINTER STORM WARNING"
  AlertLevel level = AlertLevel::Advisory;
  bool fast = false;                // a warning that interrupts a game again and again
  int64_t from = 0, until = 0;      // epoch; 0 = not given
};

struct AlertList {
  uint8_t n = 0;
  Alert a[ALERT_MAX];
};

struct AlertsReply {
  int pollS = ALERT_POLL_DEFAULT_S;   // within ALERT_POLL_MIN_S .. ALERT_POLL_MAX_S
  bool known = false;                 // false for "alerts": null
  int64_t at = 0;                     // when the relay had it from the source
  AlertList list;                     // most serious first
};

// false: not a usable reply (`out` is untouched). Entries without an id, an event or a known level, and repeats of an id,
// are left out. Unknown keys are ignored.
bool parseAlerts(const char *json, size_t len, AlertsReply &out);

// The alerts that are on now, most serious first, which of them this board has not finished showing, and which of the
// others it last showed long enough ago to show again (only fast warnings are).
struct AlertView : AlertList {
  bool isNew[ALERT_MAX] = {};
  bool isDue[ALERT_MAX] = {};
  uint8_t newCount() const {
    uint8_t c = 0;
    for (int i = 0; i < n; i++) c += isNew[i];
    return c;
  }
};

enum class SampleToggle : uint8_t { Started, Ended, NoClock, RealAlert };

// What the board knows about its alerts, when it may ask again, and which it has shown. The relay task owns one, under
// its mutex.
class AlertKeeper {
 public:
  // The settings as they are now. Another place, or switching off, drops the kept alerts at once; another place, or
  // switching on, is due at once.
  void set(const Place &p, bool show);
  // Ask the relay now? `mock` = a mock board is shown. While a game is live only when `polled` (the score poll of this
  // same pass has just succeeded), so that a request never starts as the next score poll is about to.
  bool mayFetch(bool pollGood, bool mock, bool anyLive, bool polled, uint32_t nowMs);
  // Taken together with lat() / lon() when asking; done() with another number than the current one is ignored.
  uint32_t generation() const { return gen_; }
  int lat() const { return place_.lat; }   // hundredths of a degree
  int lon() const { return place_.lon; }
  // The answer to the request made at `generation`; ok = false: it failed. A failure or a null answer keeps the alerts.
  void done(uint32_t generation, bool ok, const AlertsReply &r, uint32_t nowMs);
  // The alerts on at `now` (epoch, 0 = no clock: none), or the samples while they run. A new real alert that would show
  // ends the samples, as does their time running out. With a mock only samples show, never real alerts.
  void view(AlertView &out, int64_t now, uint32_t nowMs, bool live = false, bool mock = false);
  // This alert was on a card shown to its end. By id, so a poll that changed the list meanwhile does no harm.
  void seen(const char *id, uint32_t nowMs);
  // `live` chooses the set of samples.
  SampleToggle toggleSamples(int64_t now, uint32_t nowMs, bool live = false, bool mock = false);
  void endSamples() { sampling_ = false; }
  bool sampling() const { return sampling_; }
  bool hasPlace() const { return place_.zip[0] != 0; }
  bool shown() const { return show_; }
  bool have() const { return have_; }   // an answer is kept
  int64_t at() const { return at_; }
  uint32_t nextInMs(uint32_t nowMs) const { return due_.leftMs(nowMs); }
  // The kept alerts that are on at `now`; false when the answer is too old (or there is no clock).
  bool active(AlertList &out, int64_t now) const;

 private:
  struct Shown {
    char id[41] = "";
    Due again;   // runs from when it was last shown
  };
  Shown *find(const char *id);
  bool newWaiting(const AlertList &l, bool live);   // one not shown yet that would show now

  Place place_;
  bool show_ = true;
  uint32_t gen_ = 0;
  Due due_;
  bool have_ = false;
  int64_t at_ = 0;
  AlertList kept_;
  Shown seen_[ALERT_SEEN_MAX];
  uint8_t seenNext_ = 0;
  bool sampling_ = false;
  bool sampleLive_ = false;   // the set for a game
  uint8_t sampleSeen_ = 0;    // bit i = sample i was shown
  Due sampleAgain_[ALERT_MAX];
  int64_t sampleAt_ = 0;
  Due sampleEnd_;
};

// Which alerts the alert card on screen lists (display loop), and, with a game live or not, everything about them that
// depends on it. A card lists what there was when its slot began: it updates and drops those, and never takes more, so
// nothing jumps while it is up. One pass of the loop:
//   finished() -> the fresh view -> update() -> offer() -> Director::tick -> card().
class AlertShow {
 public:
  // True once, when an alert card has been up its whole time, in the mode it was made in (`live` = a game is live), and
  // ends on a free screen: mark listed() as shown. Call before reading the alerts for this pass.
  bool finished(uint32_t nowMs, bool live, bool screenFree);
  // The listed alerts as they are now; the ones that are no longer there are dropped.
  void update(const AlertView &v);
  // The Director's alert fields. screenFree = a new-alert card would be seen (AlertScreen).
  void offer(IdleExtras &x, const AlertView &v, bool live, bool screenFree);
  // The card the director picked this pass and when its slot began.
  void card(const Card &c, uint32_t startMs, const AlertView &v);
  // What to draw `el` ms into the slot, 8 s for each listed alert in turn; nullptr = nothing left.
  const Alert *at(uint32_t el) const;
  AlertList listed() const;   // those still there

 private:
  // Does the card of kind `k` list alert `i`?
  static bool lists(CardKind k, const AlertView &v, int i, bool live);

  CardKind kind_ = CardKind::None;
  uint32_t start_ = 0, dwell_ = 0;
  bool live_ = false;       // at the last offer()
  bool cardLive_ = false;   // when the card's slot began
  bool done_ = false;
  AlertList list_;
  bool gone_[ALERT_MAX] = {};
};

// Whether a new-alert card would be seen. Call on every pass that draws the normal screen.
class AlertScreen {
 public:
  // covered = something else is on the panel (a system or address screen, the short hold after an animation);
  // animating = an animation is on. While a game is live the screen also stays taken for ALERT_AFTER_ANIM_MS after any
  // animation.
  bool free(bool covered, bool animating, bool live, uint32_t nowMs);

 private:
  bool animating_ = false;
  Due quiet_;
};

// "alerts: 1 warning 0 watch 1 advisory age=40s next=80s", or why there are none. For the console: no ids, no names.
void alertStatusLine(char *out, size_t n, const AlertKeeper &k, int64_t now, uint32_t nowMs);
