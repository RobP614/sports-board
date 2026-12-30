#pragma once
// National Weather Service alerts for the saved place, between games: the relay's GET /v2/alerts reply, what the board
// keeps of it and when it may ask again (AlertKeeper), which alerts the card on screen lists and when a new one counts as
// seen (AlertShow), and the status line. Portable: time is injected, fixed arrays. Ids and event names are never
// printed: an id names the local weather office.
#include <stddef.h>
#include <stdint.h>

#include "director.h"
#include "due.h"
#include "settings.h"

constexpr int ALERT_MAX = 3;                       // alerts in a reply
constexpr int ALERT_SEEN_MAX = 16;                 // ids remembered as shown, in RAM only
constexpr int64_t ALERT_MAX_AGE_S = 20 * 60;       // an older answer leaves the screen
constexpr int64_t ALERT_AHEAD_MAX_S = 600;         // how far a reply's `at` may be ahead of the board's clock
constexpr size_t ALERT_BODY_MAX = 2048;            // the longest reply read
constexpr uint32_t ALERT_TIMEOUT_MS = 4000;
constexpr int ALERT_POLL_MIN_S = 60, ALERT_POLL_MAX_S = 600, ALERT_POLL_DEFAULT_S = 120;
constexpr uint32_t ALERT_RETRY_MS = 2UL * 60 * 1000;    // after a failure
constexpr uint32_t ALERT_SAMPLE_MS = 3UL * 60 * 1000;   // serial A: how long the samples stay

enum class AlertLevel : uint8_t { Warning, Watch, Advisory };

struct Alert {
  char id[41] = "";      // the same through every update of one alert: VTEC office.phenomenon.significance.number, else the event
  char event[41] = "";   // "WINTER STORM WARNING"
  AlertLevel level = AlertLevel::Advisory;
  bool fast = false;                // a warning that will also interrupt a game (not used yet)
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

// The alerts that are on now, most serious first, and which of them this board has not finished showing.
struct AlertView : AlertList {
  bool isNew[ALERT_MAX] = {};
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
  // Ask the relay now? Call it on every pass, whatever pollGood says: it notes a live game, after which the next request
  // is due at once. `mock` = a mock board is shown.
  bool mayFetch(bool pollGood, bool mock, bool anyLive, uint32_t nowMs);
  // Taken together with lat() / lon() when asking; done() with another number than the current one is ignored.
  uint32_t generation() const { return gen_; }
  int lat() const { return place_.lat; }   // hundredths of a degree
  int lon() const { return place_.lon; }
  // The answer to the request made at `generation`; ok = false: it failed. A failure or a null answer keeps the alerts.
  void done(uint32_t generation, bool ok, const AlertsReply &r, uint32_t nowMs);
  // The alerts on at `now` (epoch, 0 = no clock: none), or the samples while they run. A real alert that has not been
  // shown ends the samples, as does their time running out.
  void view(AlertView &out, int64_t now, uint32_t nowMs);
  // This alert's card was shown to its end. By id, so a poll that changed the list meanwhile does no harm.
  void seen(const char *id);
  SampleToggle toggleSamples(int64_t now, uint32_t nowMs);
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
  bool wasSeen(const char *id) const;

  Place place_;
  bool show_ = true;
  uint32_t gen_ = 0;
  Due due_;
  bool live_ = false;   // a game was live at the last look
  bool have_ = false;
  int64_t at_ = 0;
  AlertList kept_;
  char seen_[ALERT_SEEN_MAX][41] = {};
  uint8_t seenNext_ = 0;
  bool sampling_ = false;
  uint8_t sampleSeen_ = 0;   // bit i = sample i was shown
  int64_t sampleAt_ = 0;
  Due sampleEnd_;
};

// Which alerts the alert card on screen lists (display loop). A card lists what there was when its slot began: it updates
// and drops those, and never takes more, so nothing jumps while it is up. One pass of the loop:
//   finished() -> the fresh view -> update() -> offer() -> Director::tick -> card().
class AlertShow {
 public:
  // True once, when the new-alert card has been up its whole time and could be seen all along: mark listed() as seen.
  // Call before reading the alerts for this pass.
  bool finished(uint32_t nowMs, bool screenFree);
  // The listed alerts as they are now; the ones that are no longer there are dropped.
  void update(const AlertView &v);
  // The Director's alert fields. allowed = no mock and no live game. screenFree = a new-alert card would be seen (no
  // animation, no hold after one, no address or system screen).
  void offer(IdleExtras &x, const AlertView &v, bool allowed, bool screenFree) const;
  // The card the director picked this pass and when its slot began.
  void card(const Card &c, uint32_t startMs, const AlertView &v);
  // What to draw `el` ms into the slot, 8 s for each listed alert in turn; nullptr = nothing left.
  const Alert *at(uint32_t el) const;
  AlertList listed() const;   // those still there

 private:
  CardKind kind_ = CardKind::None;
  uint32_t start_ = 0, dwell_ = 0;
  bool done_ = false;
  AlertList list_;
  bool gone_[ALERT_MAX] = {};
};

// "alerts: 1 warning 0 watch 1 advisory age=40s next=80s", or why there are none. For the console: no ids, no names.
void alertStatusLine(char *out, size_t n, const AlertKeeper &k, int64_t now, uint32_t nowMs);
