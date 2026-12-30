#include "upgrade.h"

#include <string.h>

#include <memory>
#include <new>

bool upgradeDue(const char *saved, unsigned found) {
  if (!found) return false;
  JsonDocument d;
  if (!saved || deserializeJson(d, saved) || !d.is<JsonObject>()) return true;
  return d["teams"].isUnbound();
}

namespace {

// Writes the document and reads it back. On a mismatch the text from before is put back, so that the next start still
// finds a board to upgrade and its other settings.
bool writeDocument(const SettingsDoc &doc, const char *before, SettingsStore &store) {
  constexpr size_t SIZE = SETTINGS_JSON_MAX + 1;
  const std::unique_ptr<char[]> text(new (std::nothrow) char[SIZE]), back(new (std::nothrow) char[SIZE]);
  if (!text || !back || !doc.toJson(text.get(), SIZE)) return false;
  if (store.write(text.get()) && store.read(back.get(), SIZE) && !strcmp(text.get(), back.get())) return true;
  if (before && (!store.read(back.get(), SIZE) || strcmp(before, back.get()))) store.write(before);
  return false;
}

}  // namespace

bool Upgrade::finishKeys(UpgradeStore &store) {
  for (int i = 0; i < OLD_EVENT_IDS_N; i++)
    if ((copy_ & (1u << i)) && store.copyEventId(OLD_EVENT_IDS[i].key, catalog(OLD_EVENT_IDS[i].team).id))
      copy_ &= ~(1u << i);
  if (unlock_ && store.unlockAhl()) unlock_ = false;
  return !copy_ && !unlock_;
}

Upgrade::Result Upgrade::run(SettingsDoc &running, const char *saved, unsigned found, UpgradeStore &store) {
  if (!upgradeDue(saved, found)) return Result::NotDue;
  TeamList list;
  for (const OldEventId &o : OLD_EVENT_IDS) list.add(o.team);
  running.setTeams(list);
  copy_ = found;
  unlock_ = true;
  if (!finishKeys(store)) return Result::NotSaved;
  return writeDocument(running, saved, store) ? Result::Saved : Result::NotSaved;
}
