#pragma once
// OTA decision logic, portable and injectable (no Arduino headers, no clock reads): manifest validation,
// "should we update now?", the nightly schedule window and the rollback validation gate.
// ota.cpp wires these to WiFi, Update.h and the real clock.
#include <stddef.h>
#include <stdint.h>

#include "board_v2.h"

// ---- Manifest (SPEC section 4): {"version","url","sha256"[,"now"]} ----------------------------------
struct OtaManifest {
  char version[64] = "";
  char url[300] = "";
  char sha256[65] = "";   // 64 lowercase hex chars
  bool now = false;       // owner's "update now" switch: true only when the JSON has "now": true (a boolean)
};

enum class ManifestError : uint8_t { None, BadJson, BadVersion, BadUrl, BadSha };
// Valid = JSON object, "version" is SemVer 2.0, "url" is https:// with a host (no spaces, < 300 chars),
// "sha256" is exactly 64 hex chars (normalised to lowercase). Unknown fields are ignored; "now" counts only when it is
// the JSON boolean true. `out` is only written on success.
ManifestError parseOtaManifest(const char *json, size_t len, OtaManifest &out);
const char *manifestErrorName(ManifestError e);

// ---- Should we update now? --------------------------------------------------------------------------
enum class OtaVerdict : uint8_t {
  Update,            // newer and allowed
  UpToDate,          // manifest version is not newer than the running one
  SkipTooManyFailures,   // that exact version was installed OTA_MAX_ATTEMPTS times and never validated
  SkipNoState,       // no relay state yet (or no clock to judge the kickoff guard)
  SkipPollFailed,    // the latest /bills poll failed: do not start a download
  SkipInGame,        // relay state "in"
  SkipNearKickoff,   // kickoff within OTA_KICKOFF_GUARD_S
  SkipNotUrgent,     // update-now check: the manifest has no "now": true (wait for the nightly check)
  SkipPendingVerify, // update-now check: the running image has not validated yet
  SkipDownloadFailures,  // update-now check: this version's download failed OTA_NOW_MAX_DL_FAILS times this boot
};
const char *otaVerdictName(OtaVerdict v);

struct OtaContext {
  const char *currentVersion = "";
  int failedAttempts = 0;        // installs of the manifest version that never validated (otaAttemptCount)
  bool lastPollGood = false;     // the latest /bills poll (this cycle) was HTTP 200 + parsed
  bool haveState = false;        // it is known which games are on, as far as the relay knows (otaBoardContext)
  GameState state = GameState::None;
  int64_t nextKickoff = 0;       // epoch seconds, 0 = unknown
  int64_t now = 0;               // epoch seconds, 0 = unknown
  bool relayGone = false;        // RelaySilence::gone(): only matters when lastPollGood is false
  bool force = false;            // serial "u!": skip every guard below (never the version check)
};
OtaVerdict otaDecide(const OtaManifest &m, const OtaContext &c);

// How long the relay has not answered, counted once a second while WiFi is up. After OTA_RELAY_GONE_S it counts as gone
// and otaDecide no longer asks for a good poll, which could never come: the update may be what brings the board a new
// address. Long enough that an outage does not install an image that then cannot validate. Starts again at each boot.
class RelaySilence {
 public:
  void second(bool wifiUp, bool lastPollGood) {
    if (lastPollGood) s_ = 0;
    else if (wifiUp && s_ < UINT32_MAX) s_++;
  }
  bool gone() const;
  uint32_t seconds() const { return s_; }

 private:
  uint32_t s_ = 0;
};

// ---- Owner "update now" switch (checked every OTA_NOW_INTERVAL_MS, any time of day) ------------------------
// Installs at once, ignoring the night window and the game / start-time guards (like "u!"), but only when the
// manifest has now:true AND its version is newer AND that version has not used up its OTA_MAX_ATTEMPTS installs
// AND the running image is not pending verify AND this boot has not failed to download it OTA_NOW_MAX_DL_FAILS
// times AND the /board poll of this cycle was good. Unlike "u!" the attempt limit is never ignored, so a version
// that keeps rolling back cannot loop; a version that is already installed is never newer, so a flag left on
// does nothing.
struct OtaNowContext {
  const char *currentVersion = "";
  int failedAttempts = 0;        // installs of the manifest version that never validated (NVS, otaAttemptCount)
  int downloadFailures = 0;      // update-now downloads of the manifest version that failed this boot (RAM)
  bool pendingVerify = false;    // the running image is still proving itself (RollbackGate::pending)
  bool lastPollGood = false;     // the /board poll of this cycle was HTTP 200 + parsed
};
OtaVerdict otaDecideNow(const OtaManifest &m, const OtaNowContext &c);
// Delay until the next update-now check: OTA_NOW_INTERVAL_MS + 0..OTA_NOW_JITTER_MAX_MS.
uint32_t otaNowCheckDelayMs(uint32_t random);

// The OTA gate's view of the whole board (SPEC 9: no update while any game is "in" or within 3 h of a start).
// `state` = In when any valid team block is "in", else None. `nextStart` = the earliest next start still ahead among the
// valid blocks (known starts only), 0 if none. "Still ahead" keeps
// otaDecide's delayed-start window: a start counts until 1 h after it (start > now - 3600). With `now` 0 (no
// clock) every known start counts.
void otaBoardSummary(const BoardState &b, GameState &state, int64_t &nextStart, int64_t now = 0);

// Fills in what otaDecide needs to know about the games: haveState, lastPollGood, now, state, nextKickoff. `b` is the kept
// board of `listed` picked teams (`mock` = it is a ?mock= fixture, which is no game state), `pollGood` = this cycle's poll
// was good, `clock` = epoch seconds, 0 = unknown (the board's ts is used).
// A good poll is enough: a board whose teams all have no block (the relay does not know them) must still get the update
// that may cure it. The games of the kept blocks still hold it back.
void otaBoardContext(OtaContext &c, const BoardState &b, int listed, bool mock, bool pollGood, int64_t clock);

// Whether a good reply proves a new image (RollbackGate::goodPoll): it could read a block of at least one team it asked
// for (`asked`), or it asked for none.
bool otaPollProves(const BoardState &reply, const TeamList &asked);

// ---- Nightly schedule ---------------------------------------------------------------------------------
// The check for a calendar date (board time) is due from 03:00 + jitter until 04:30, once per date.
int otaNightKey(int64_t now);                  // YYYYMMDD in the board's zone
int otaPickJitter(uint32_t random);            // 0..OTA_JITTER_MAX_S seconds
// Due from 03:00 + jitter until OTA_WINDOW_END_MIN (04:30), once per date; after a failed attempt (network, or the
// last /bills poll failed) it is due again OTA_RETRY_MS later. `lastFailedAttempt` is its epoch (0 = none).
bool otaCheckDue(int64_t now, int jitterSec, int lastDoneNightKey, int64_t lastFailedAttempt = 0);

// ---- Install attempts (survives reboots in NVS; the OLD image counts before it reboots into the new one) --
// One version string + count. A version that was installed OTA_MAX_ATTEMPTS times without ever validating
// (rollbacks and crash-loop reverts included) is skipped; a new version starts again at 0; validating clears it.
struct OtaAttempts {
  char version[64] = "";
  int count = 0;
};
int otaAttemptCount(const OtaAttempts &a, const char *version);   // 0 for any other version
void otaAttemptRecord(OtaAttempts &a, const char *version);       // count+1, or 1 when the version changed
void otaAttemptClear(OtaAttempts &a);

// ---- /bills retry interval ------------------------------------------------------------------------------
// Exponential backoff (BACKOFF_MIN_S, doubling, capped at BACKOFF_MAX_S) after `fails` consecutive failures
// (fails >= 1). While the running image is pending verify it is capped at PENDING_VERIFY_BACKOFF_MAX_S so the
// validation poll is not delayed by a long backoff.
uint32_t pollBackoffSeconds(int fails, bool pendingVerify);

// ---- Rollback validation gate -------------------------------------------------------------------------
// A freshly flashed image (pending verify) is marked valid only after it has presented a screen AND got
// one good poll (otaPollProves); if that has not happened OTA_VALIDATE_TIMEOUT_MS after boot it is rolled back.
// `neverValidate` (BB_FAIL_VALIDATION build) makes the image skip validation so the timeout reverts it.
class RollbackGate {
 public:
  enum class Action : uint8_t { Wait, Validate, Revert };
  void begin(uint32_t nowMs, bool pendingVerify, bool neverValidate);
  void screenPresented() { screen_ = true; }
  void goodPoll() { poll_ = true; }
  Action update(uint32_t nowMs);   // Validate / Revert are returned once; afterwards Wait
  bool pending() const { return pending_; }
  bool screenSeen() const { return screen_; }
  bool pollSeen() const { return poll_; }

 private:
  bool pending_ = false;
  bool never_ = false;
  bool screen_ = false;
  bool poll_ = false;
  uint32_t startMs_ = 0;
};
