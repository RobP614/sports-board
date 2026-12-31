#include "alerts.h"

#include <ArduinoJson.h>
#include <stdio.h>
#include <string.h>

#include "parse_util.h"

namespace {

const char SAMPLE_ID[] = "sample.";   // no relay id starts like this: VTEC ids and event names are upper case

bool isAlertCard(CardKind k) { return k == CardKind::Alert || k == CardKind::AlertNew; }

// The one rule for what a game holds back: watches and advisories wait until nothing is live.
bool waits(const Alert &a, bool live) { return live && a.level != AlertLevel::Warning; }

bool readLevel(const char *s, AlertLevel &out) {
  if (!s) return false;
  if (!strcmp(s, "warning")) out = AlertLevel::Warning;
  else if (!strcmp(s, "watch")) out = AlertLevel::Watch;
  else if (!strcmp(s, "advisory")) out = AlertLevel::Advisory;
  else return false;
  return true;
}

bool readAlert(JsonVariantConst v, Alert &out) {
  const char *id = v["id"].as<const char *>(), *event = v["event"].as<const char *>();
  Alert a;
  if (!id || !id[0] || !event || !event[0] || !readLevel(v["level"].as<const char *>(), a.level)) return false;
  copyStr(a.id, sizeof a.id, id);
  copyStr(a.event, sizeof a.event, event);
  a.fast = v["fast"].is<bool>() && v["fast"].as<bool>();
  a.from = readEndTs(v["from"]);
  a.until = readEndTs(v["until"]);
  out = a;
  return true;
}

// The three samples of serial A, around the time they were started. Between games: a warning on now, a watch still to
// come and an advisory without an end. During a game: a fast warning, another warning and a watch.
struct Sample {
  const char *event;
  AlertLevel level;
  bool fast;
  int32_t from, until;   // seconds from the start; until 0 = none
};
const Sample IDLE_SAMPLES[ALERT_MAX] = {{"TEST STORM WARNING", AlertLevel::Warning, false, -600, 2 * 3600},
                                        {"TEST STORM WATCH", AlertLevel::Watch, false, 86400, 2 * 86400},
                                        {"TEST WIND ADVISORY", AlertLevel::Advisory, false, -600, 0}};
const Sample LIVE_SAMPLES[ALERT_MAX] = {{"TEST STORM WARNING", AlertLevel::Warning, true, -600, 2 * 3600},
                                        {"TEST SNOW WARNING", AlertLevel::Warning, false, -600, 3 * 3600},
                                        {"TEST STORM WATCH", AlertLevel::Watch, false, 86400, 2 * 86400}};

void samples(AlertList &out, int64_t at, bool live) {
  const Sample *set = live ? LIVE_SAMPLES : IDLE_SAMPLES;
  out = AlertList();
  for (int i = 0; i < ALERT_MAX; i++) {
    Alert &a = out.a[out.n++];
    snprintf(a.id, sizeof a.id, "%s%d", SAMPLE_ID, i);
    copyStr(a.event, sizeof a.event, set[i].event);
    a.level = set[i].level;
    a.fast = set[i].fast;
    a.from = at + set[i].from;
    a.until = set[i].until ? at + set[i].until : 0;
  }
}

}  // namespace

bool parseAlerts(const char *json, size_t len, AlertsReply &out) {
  JsonDocument doc;
  if (!json || len > ALERT_BODY_MAX || deserializeJson(doc, json, len)) return false;
  const JsonObjectConst root = doc.as<JsonObjectConst>();
  if (root.isNull() || root["v"] != 1) return false;
  AlertsReply r;
  const JsonVariantConst poll = root["poll"];
  if (!poll.is<bool>() && poll.is<double>() && poll.as<double>() >= 0) {
    const double s = poll.as<double>();
    r.pollS = s < ALERT_POLL_MIN_S ? ALERT_POLL_MIN_S : s > ALERT_POLL_MAX_S ? ALERT_POLL_MAX_S : (int)s;
  }
  const JsonVariantConst list = root["alerts"];
  if (list.isUnbound()) return false;
  if (!list.isNull()) {
    const JsonVariantConst at = root["at"];
    if (!list.is<JsonArrayConst>() || !at.is<int64_t>() || at.as<int64_t>() <= 0) return false;
    r.known = true;
    r.at = at.as<int64_t>();
    for (JsonVariantConst v : list.as<JsonArrayConst>()) {
      Alert a;
      if (r.list.n >= ALERT_MAX || !readAlert(v, a)) continue;
      bool repeat = false;
      for (int i = 0; i < r.list.n; i++) repeat = repeat || !strcmp(r.list.a[i].id, a.id);
      if (!repeat) r.list.a[r.list.n++] = a;
    }
  }
  out = r;
  return true;
}

// ------------------------------------------------------------------ what the board keeps
void AlertKeeper::set(const Place &p, bool show) {
  const bool moved = strcmp(p.zip, place_.zip) != 0 || p.lat != place_.lat || p.lon != place_.lon;
  if (!moved && show == show_) return;
  gen_++;
  if (moved || !show) {
    have_ = false;
    kept_ = AlertList();
  }
  due_.now();
  place_ = p;
  show_ = show;
}

bool AlertKeeper::mayFetch(bool pollGood, bool mock, bool anyLive, bool polled, uint32_t nowMs) {
  if (mock || (anyLive && !polled)) return false;
  return pollGood && hasPlace() && show_ && due_.due(nowMs);
}

void AlertKeeper::done(uint32_t generation, bool ok, const AlertsReply &r, uint32_t nowMs) {
  if (generation != gen_) return;   // asked for another place, or before it was switched off
  if (ok && r.known) {
    have_ = true;
    at_ = r.at;
    kept_ = r.list;
  }
  due_.after(nowMs, ok ? (uint32_t)r.pollS * 1000 : ALERT_RETRY_MS);
}

bool AlertKeeper::active(AlertList &out, int64_t now) const {
  out = AlertList();
  if (!have_ || now <= 0 || now - at_ > ALERT_MAX_AGE_S || at_ - now > ALERT_AHEAD_MAX_S) return false;
  for (int i = 0; i < kept_.n; i++)
    if (!kept_.a[i].until || kept_.a[i].until > now) out.a[out.n++] = kept_.a[i];
  return true;
}

AlertKeeper::Shown *AlertKeeper::find(const char *id) {
  for (Shown &s : seen_)
    if (!strcmp(s.id, id)) return &s;
  return nullptr;
}

void AlertKeeper::seen(const char *id, uint32_t nowMs) {
  if (!id || !id[0]) return;
  if (!strncmp(id, SAMPLE_ID, sizeof SAMPLE_ID - 1)) {
    const int i = id[sizeof SAMPLE_ID - 1] - '0';
    if (i < 0 || i >= ALERT_MAX) return;
    sampleSeen_ |= (uint8_t)(1u << i);
    sampleAgain_[i].after(nowMs, ALERT_SAMPLE_AGAIN_MS);
    return;
  }
  Shown *s = find(id);
  if (!s) {
    s = &seen_[seenNext_];
    seenNext_ = (uint8_t)((seenNext_ + 1) % ALERT_SEEN_MAX);
    copyStr(s->id, sizeof s->id, id);
  }
  s->again.after(nowMs, ALERT_AGAIN_MS);
}

bool AlertKeeper::newWaiting(const AlertList &l, bool live) {
  for (int i = 0; i < l.n; i++)
    if (!find(l.a[i].id) && !waits(l.a[i], live)) return true;
  return false;
}

void AlertKeeper::view(AlertView &out, int64_t now, uint32_t nowMs, bool live, bool mock) {
  out = AlertView();
  for (Shown &s : seen_) s.again.due(nowMs);   // looked at on every pass, so that no old time comes round again
  if (sampling_ && sampleEnd_.due(nowMs)) sampling_ = false;
  if (!mock) {
    active(out, now);
    for (int i = 0; i < out.n; i++) {
      Shown *s = find(out.a[i].id);
      out.isNew[i] = !s;
      out.isDue[i] = s && s->again.due(nowMs);
    }
    if (sampling_ && newWaiting(out, live)) sampling_ = false;
  }
  if (!sampling_) return;
  out = AlertView();
  samples(out, sampleAt_, sampleLive_);
  for (int i = 0; i < out.n; i++) {
    out.isNew[i] = !(sampleSeen_ >> i & 1);
    out.isDue[i] = !out.isNew[i] && sampleAgain_[i].due(nowMs);
  }
}

SampleToggle AlertKeeper::toggleSamples(int64_t now, uint32_t nowMs, bool live, bool mock) {
  if (sampling_ && !sampleEnd_.due(nowMs)) {
    sampling_ = false;
    return SampleToggle::Ended;
  }
  sampling_ = false;
  if (now <= 0) return SampleToggle::NoClock;
  AlertList real;
  active(real, now);
  if (!mock && newWaiting(real, live)) return SampleToggle::RealAlert;
  sampling_ = true;
  sampleLive_ = live;
  sampleSeen_ = 0;
  sampleAt_ = now;
  sampleEnd_.after(nowMs, ALERT_SAMPLE_MS);
  return SampleToggle::Started;
}

// ------------------------------------------------------------------ the card on screen
bool AlertShow::finished(uint32_t nowMs, bool live, bool screenFree) {
  if (!isAlertCard(kind_) || done_ || !screenFree || live != cardLive_ || (uint32_t)(nowMs - start_) < dwell_)
    return false;
  done_ = true;
  return true;
}

void AlertShow::update(const AlertView &v) {
  for (int i = 0; i < list_.n; i++) {
    if (gone_[i]) continue;
    gone_[i] = true;
    for (int j = 0; j < v.n; j++) {
      if (strcmp(v.a[j].id, list_.a[i].id)) continue;
      list_.a[i] = v.a[j];
      gone_[i] = false;
      break;
    }
  }
}

bool AlertShow::lists(CardKind k, const AlertView &v, int i, bool live) {
  if (waits(v.a[i], live)) return false;
  return k == CardKind::Alert || v.isNew[i] || (live && v.a[i].fast && v.isDue[i]);
}

void AlertShow::offer(IdleExtras &x, const AlertView &v, bool live, bool screenFree) {
  live_ = live;
  int inTurn = 0, takeover = 0;
  bool atLeast = false;   // ALERT_NEW_MIN_MS: between games always, during one for a new fast warning
  for (int i = 0; i < v.n; i++) {
    inTurn += lists(CardKind::Alert, v, i, live);
    if (!lists(CardKind::AlertNew, v, i, live)) continue;
    takeover++;
    atLeast = atLeast || !live || (v.isNew[i] && v.a[i].fast);
  }
  x.alerts = (uint8_t)inTurn;
  x.alertsNew = (uint8_t)(screenFree ? takeover : 0);
  x.alertNewMs = takeover * IDLE_ALERT_MS;
  if (atLeast && x.alertNewMs < ALERT_NEW_MIN_MS) x.alertNewMs = ALERT_NEW_MIN_MS;
  // Nothing it lists is left, or it was made with a game live and there is none now, or the other way round.
  x.alertOver = isAlertCard(kind_) && (live != cardLive_ || listed().n == 0);
}

void AlertShow::card(const Card &c, uint32_t startMs, const AlertView &v) {
  if (!isAlertCard(c.kind)) {
    kind_ = c.kind;
    list_ = AlertList();
    return;
  }
  if (c.kind == kind_ && startMs == start_) return;   // the same slot
  kind_ = c.kind;
  start_ = startMs;
  dwell_ = c.dwellMs;
  cardLive_ = live_;
  done_ = false;
  list_ = AlertList();
  for (bool &g : gone_) g = false;
  for (int i = 0; i < v.n; i++)
    if (lists(c.kind, v, i, cardLive_)) list_.a[list_.n++] = v.a[i];
}

const Alert *AlertShow::at(uint32_t el) const {
  if (!list_.n) return nullptr;
  const int first = (int)(el / IDLE_ALERT_MS % list_.n);
  for (int k = 0; k < list_.n; k++) {
    const int i = (first + k) % list_.n;
    if (!gone_[i]) return &list_.a[i];
  }
  return nullptr;
}

AlertList AlertShow::listed() const {
  AlertList out;
  for (int i = 0; i < list_.n; i++)
    if (!gone_[i]) out.a[out.n++] = list_.a[i];
  return out;
}

bool AlertScreen::free(bool covered, bool animating, bool live, uint32_t nowMs) {
  if (animating_ && !animating) quiet_.after(nowMs, ALERT_AFTER_ANIM_MS);
  animating_ = animating;
  const bool quiet = quiet_.due(nowMs);   // looked at on every pass
  return !covered && !animating && (quiet || !live);
}

void alertStatusLine(char *out, size_t n, const AlertKeeper &k, int64_t now, uint32_t nowMs) {
  const unsigned next = (unsigned)(k.nextInMs(nowMs) / 1000);
  AlertList on;
  if (k.sampling()) snprintf(out, n, "alerts: showing samples (A ends them)");
  else if (!k.hasPlace()) snprintf(out, n, "alerts: none (no ZIP code saved)");
  else if (!k.shown()) snprintf(out, n, "alerts: none (switched off)");
  else if (!k.have()) snprintf(out, n, "alerts: none (nothing from the relay) next=%us", next);
  else if (now == 0) snprintf(out, n, "alerts: none (the clock is not set) next=%us", next);
  else {
    const long age = (long)(now - k.at()) > 0 ? (long)(now - k.at()) : 0;
    if (!k.active(on, now)) {
      snprintf(out, n, "alerts: none (too old to show) age=%lds next=%us", age, next);
      return;
    }
    int count[3] = {0, 0, 0};
    for (int i = 0; i < on.n; i++) count[(int)on.a[i].level]++;
    snprintf(out, n, "alerts: %d warning %d watch %d advisory age=%lds next=%us", count[0], count[1], count[2], age, next);
  }
}
