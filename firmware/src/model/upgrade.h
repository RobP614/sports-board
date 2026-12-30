#pragma once
// The one step from the versions that followed a fixed list (Amerks, Bills, Sabres) to picked teams. A board is one of
// those when its saved settings have no "teams" key and at least one of their event id keys exists. It then gets that
// list, the Amerks unlock and its event ids under the new keys. The old keys stay as they are, so a rollback works.
// Portable: the NVS side is src/settings_store.*.
//
// Order of writes: the event ids, the unlock, and the settings document last, because a document with "teams" is what
// marks the step as done. A power cut at any point therefore leads to a full retry at the next start.
#include <stdint.h>

#include "settings.h"

constexpr char EVENT_ID_NS[] = "evt";   // NVS namespace of the last played event id per team, key = team id

struct OldEventId {
  const char *key;   // NVS namespace "bb"
  Team team;
};
// In the order of the list the upgrade saves.
constexpr OldEventId OLD_EVENT_IDS[] = {{"evid_r", TEAM_AMERKS}, {"evid", TEAM_BILLS}, {"evid_s", TEAM_SABRES}};
constexpr int OLD_EVENT_IDS_N = 3;

// The board's storage as the upgrade writes it: the settings document and two things outside it.
class UpgradeStore : public SettingsStore {
 public:
  // Copies the old key's id to the team's new key, unless that one exists already. false: not stored.
  virtual bool copyEventId(const char *oldKey, const char *teamId) = 0;
  virtual bool unlockAhl() = 0;   // false: not stored
};

// `found`: bit i = OLD_EVENT_IDS[i] exists. `saved`: the stored document's text, nullptr if there is none; one that is
// not a JSON object counts as having no "teams".
bool upgradeDue(const char *saved, unsigned found);

class Upgrade {
 public:
  enum class Result : uint8_t { NotDue, Saved, NotSaved };

  // Once at boot, with `running` loaded from `saved`. When the upgrade is due, `running` has the list whatever the store
  // does; NotSaved = the next start tries again.
  Result run(SettingsDoc &running, const char *saved, unsigned found, UpgradeStore &store);
  // Writes what of the ids and the unlock could not be stored. Call before any later save of the document, which marks
  // the upgrade as done. true = nothing is owed.
  bool finishKeys(UpgradeStore &store);
  void forgetUnlock() { unlock_ = false; }   // the owner has set the unlock by hand

 private:
  unsigned copy_ = 0;   // OLD_EVENT_IDS still to copy
  bool unlock_ = false;
};
