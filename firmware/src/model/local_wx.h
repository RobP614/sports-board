#pragma once
// The weather for the saved place: the relay's GET /v2/local reply, how old it may get, when the board may ask for it
// again, and the status line. Portable: time is injected, fixed arrays. The place itself is never printed.
#include <stddef.h>
#include <stdint.h>

#include "due.h"
#include "settings.h"

constexpr int WX_DAYS = 3;
constexpr int64_t WX_MAX_AGE_S = 2 * 3600;    // older weather leaves the screen
constexpr int64_t WX_AHEAD_MAX_S = 600;       // how far a reply's `at` may be ahead of the board's clock
constexpr size_t WX_BODY_MAX = 2048;          // the longest reply read
constexpr uint32_t WX_TIMEOUT_MS = 4000;
constexpr int WX_POLL_MIN_S = 300, WX_POLL_MAX_S = 3600, WX_POLL_DEFAULT_S = 900;
constexpr uint32_t WX_RETRY_MS = 5UL * 60 * 1000;   // after a failure

struct WxDay {
  char dow[4] = "";   // "WED"
  bool haveHi = false, haveLo = false;
  int16_t hi = 0, lo = 0;   // Fahrenheit
  uint8_t code = 0;         // WMO weather code
  int8_t pop = -1;          // chance of rain or snow in percent, -1 = unknown
};

struct LocalWx {
  bool have = false;
  int64_t at = 0;    // epoch: when the relay fetched it from the source
  int16_t temp = 0;  // Fahrenheit
  uint8_t code = 0;
  bool day = true;
  bool haveFeels = false, haveRh = false, haveWind = false;
  int16_t feels = 0, wind = 0;   // Fahrenheit, mph
  uint8_t rh = 0;
  uint8_t days = 0;   // entries of daily[]
  WxDay daily[WX_DAYS];
};

struct LocalReply {
  int pollS = WX_POLL_DEFAULT_S;   // within WX_POLL_MIN_S .. WX_POLL_MAX_S
  LocalWx wx;                      // have = false for "wx": null
};

// false: not a usable reply (`out` is untouched). Odd or missing optional values are "unknown"; days stop at the first
// one without a name and a code. Unknown keys are ignored.
bool parseLocal(const char *json, size_t len, LocalReply &out);

// May it be on the screen? Needs a clock (now != 0).
bool wxFresh(const LocalWx &w, int64_t now);

// What the board knows about its weather, and when it may ask again. The relay task owns one, under its mutex.
class WxKeeper {
 public:
  // The settings as they are now. Another place, or switching off, drops the kept weather at once; another place, or
  // switching on, is due at once.
  void set(const Place &p, bool show);
  // Ask the relay now? `mock` = a mock board is shown, `anyLive` = a picked team's game is being shown live.
  bool mayFetch(bool mock, bool anyLive, uint32_t nowMs);
  // Taken together with lat() / lon() when asking; done() with another number than the current one is ignored.
  uint32_t generation() const { return gen_; }
  int lat() const { return place_.lat; }   // hundredths of a degree
  int lon() const { return place_.lon; }
  // The answer to the request made at `generation`; ok = false: it failed (the kept weather stays, and ages).
  void done(uint32_t generation, bool ok, const LocalReply &r, uint32_t nowMs);
  const LocalWx &wx() const { return wx_; }
  bool hasPlace() const { return place_.zip[0] != 0; }
  bool shown() const { return show_; }
  uint32_t nextInMs(uint32_t nowMs) const { return due_.leftMs(nowMs); }

 private:
  Place place_;
  bool show_ = true;
  uint32_t gen_ = 0;
  Due due_;
  LocalWx wx_;
};

// "weather: 28F code=73 age=120s next=780s", or why there is none. For the console: no ZIP, town or coordinates.
void wxStatusLine(char *out, size_t n, const WxKeeper &k, int64_t now, uint32_t nowMs);
