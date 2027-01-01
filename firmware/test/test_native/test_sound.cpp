// Host tests: the speaker sounds (model/sound_stream.*, model/sound_policy.*, gen/sounds_gen.*), the event queue's start
// callback they hang on, and their settings. Registered from test_main.cpp.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include <string>
#include <vector>

#include "../../src/model/own_sound.h"
#include "../gen/sound_cases.h"
#include "config.h"
#include "model/localtime.h"
#include "model/settings.h"
#include "model/sound_policy.h"
#include "model/sound_stream.h"
#include "test_boards.h"

namespace {

// ------------------------------------------------------------------ samples
uint32_t crc32(uint32_t crc, uint8_t b) {
  crc ^= b;
  for (int i = 0; i < 8; i++) crc = crc & 1 ? (crc >> 1) ^ 0xEDB88320u : crc >> 1;
  return crc;
}

std::vector<int16_t> decodeAll(const SoundClip &c) {
  AdpcmDecoder d(c.adpcm, c.samples);
  std::vector<int16_t> out;
  int16_t v;
  while (d.next(v)) out.push_back(v);
  TEST_ASSERT_FALSE(d.next(v));
  TEST_ASSERT_EQUAL_UINT32(c.samples, d.position());
  return out;
}

std::vector<int16_t> readAll(SoundStream &s, size_t block) {
  std::vector<int16_t> out, buf(block);
  while (const size_t n = s.read(buf.data(), block)) out.insert(out.end(), buf.begin(), buf.begin() + n);
  return out;
}

void test_sound_decoder_matches_generator() {
  TEST_ASSERT_EQUAL(4, SOUND_CLIP_COUNT);
  TEST_ASSERT_EQUAL(SOUND_CLIP_COUNT, sizeof SOUND_CASES / sizeof SOUND_CASES[0]);
  for (int i = 0; i < SOUND_CLIP_COUNT; i++) {
    const SoundClip &c = SOUND_CLIPS[i];
    const SoundCase &want = SOUND_CASES[i];
    const std::vector<int16_t> pcm = decodeAll(c);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(want.samples, pcm.size(), c.name);
    uint32_t crc = 0xFFFFFFFFu;
    for (const int16_t v : pcm) crc = crc32(crc32(crc, (uint8_t)v), (uint8_t)((uint16_t)v >> 8));
    TEST_ASSERT_EQUAL_HEX32_MESSAGE(want.crc, ~crc, c.name);
    // Against the sound itself: the error stays 25 dB below it, and nothing ever runs away.
    double signal = 0, noise = 0;
    for (int k = 0; k < want.count; k++) {
      const double s = want.source[k], e = s - pcm[(size_t)k * SOUND_CASE_EVERY];
      signal += s * s;
      noise += e * e;
      TEST_ASSERT_TRUE_MESSAGE(fabs(e) < 6000, c.name);
    }
    TEST_ASSERT_TRUE_MESSAGE(10 * log10(signal / noise) > 25, c.name);
    TEST_ASSERT_INT_WITHIN_MESSAGE(40, 0, pcm.back(), c.name);
  }
}

// Sound's values index SOUND_CLIPS.
void test_sound_clip_order() {
  const struct {
    Sound s;
    const char *name;
  } want[] = {{Sound::Touchdown, "touchdown"}, {Sound::FieldGoal, "field-goal"}, {Sound::HockeyGoal, "hockey-goal"}, {Sound::Win, "win"}};
  for (const auto &w : want) TEST_ASSERT_EQUAL_STRING(w.name, SOUND_CLIPS[(int)w.s - 1].name);
}

void test_sound_stream_doubles_without_clipping() {
  for (const SoundClip &c : SOUND_CLIPS) {
    const std::vector<int16_t> src = decodeAll(c);
    SoundStream s;
    s.start(c);
    const std::vector<int16_t> out = readAll(s, 480);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(c.samples * 2, out.size(), c.name);
    int16_t none;
    TEST_ASSERT_EQUAL_UINT(0, s.read(&none, 1));
    int peak = 0;
    for (size_t i = 0; i < out.size(); i++) {
      if (abs(out[i]) > peak) peak = abs(out[i]);
      if (i >= SOUND_FADE_IN && !(i & 1)) TEST_ASSERT_EQUAL_INT16_MESSAGE(src[i / 2], out[i], c.name);
    }
    TEST_ASSERT_TRUE_MESSAGE(peak > 16000 && peak < 32767, c.name);   // loud, but never at the limit
    TEST_ASSERT_EQUAL_INT16(0, out[0]);
    TEST_ASSERT_INT_WITHIN_MESSAGE(40, 0, out.back(), c.name);
    // The block size makes no difference.
    s.start(c);
    TEST_ASSERT_TRUE(out == readAll(s, 333));
  }
}

void test_sound_stream_stop_fades_out() {
  static int16_t buf[4800];
  const SoundClip &c = SOUND_CLIPS[0];
  SoundStream full, s;
  full.start(c);
  s.start(c);
  TEST_ASSERT_EQUAL_UINT(4800, s.read(buf, 4800));
  s.stop();
  TEST_ASSERT_EQUAL_UINT(100, s.read(buf, 100));
  s.stop();   // again: no new start of the fade
  const std::vector<int16_t> rest = readAll(s, 480), all = readAll(full, 480);
  TEST_ASSERT_EQUAL_UINT(SOUND_FADE_OUT - 100, rest.size());
  TEST_ASSERT_EQUAL_INT16(0, rest.back());
  for (size_t i = 0; i < rest.size(); i++) TEST_ASSERT_TRUE(abs(rest[i]) <= abs(all[4900 + i]));
  // Near the end there is less than a fade left, and a stopped stream can start again.
  s.start(c);
  for (uint32_t left = c.samples * 2 - 50; left;) left -= (uint32_t)s.read(buf, left < 4800 ? left : 4800);
  s.stop();
  TEST_ASSERT_EQUAL_UINT(50, readAll(s, 480).size());
  s.stop();
  TEST_ASSERT_EQUAL_UINT(0, s.read(buf, 1));
  s.start(c);
  TEST_ASSERT_TRUE(all == readAll(s, 480));
}

void test_sound_volume_curve() {
  TEST_ASSERT_EQUAL_HEX8(0xBF, soundVolumeReg(100));   // 0 dB: no gain, so no clipping
  TEST_ASSERT_EQUAL(0xBF - 20, soundVolumeReg(50));    // half as loud: -10 dB
  TEST_ASSERT_EQUAL(0xBF - 66, soundVolumeReg(10));
  TEST_ASSERT_EQUAL(soundVolumeReg(10), soundVolumeReg(0));
  TEST_ASSERT_EQUAL(0xBF, soundVolumeReg(200));
  for (int p = 11; p <= 100; p++) TEST_ASSERT_TRUE(soundVolumeReg(p) >= soundVolumeReg(p - 1));
}

// ------------------------------------------------------------------ quiet hours
int64_t at(int hour, int minute) { return localToEpoch(2027, 1, 10, hour, minute, 0); }

void test_sound_quiet_hours() {
  setBoardZone(0);
  const uint16_t ten = 22 * 60, eight = 8 * 60;
  TEST_ASSERT_FALSE(soundQuiet(ten, eight, at(21, 59)));   // wraps midnight
  TEST_ASSERT_TRUE(soundQuiet(ten, eight, at(22, 0)));
  TEST_ASSERT_TRUE(soundQuiet(ten, eight, at(0, 0)));
  TEST_ASSERT_TRUE(soundQuiet(ten, eight, at(7, 59)));
  TEST_ASSERT_FALSE(soundQuiet(ten, eight, at(8, 0)));
  TEST_ASSERT_FALSE(soundQuiet(eight, ten, at(7, 59)));    // within one day
  TEST_ASSERT_TRUE(soundQuiet(eight, ten, at(8, 0)));
  TEST_ASSERT_TRUE(soundQuiet(eight, ten, at(21, 59)));
  TEST_ASSERT_FALSE(soundQuiet(eight, ten, at(22, 0)));
  for (int h = 0; h < 24; h++) {
    TEST_ASSERT_FALSE(soundQuiet(ten, ten, at(h, 0)));     // equal: never
    TEST_ASSERT_FALSE(soundQuiet(0, 0, at(h, 0)));
  }
  TEST_ASSERT_TRUE(soundQuiet(ten, eight, 0));             // unknown clock: always
  TEST_ASSERT_TRUE(soundQuiet(ten, ten, 0));
  setBoardZone(zoneIndex("America/Los_Angeles"));          // 22:30 Eastern is 19:30 there
  TEST_ASSERT_FALSE(soundQuiet(ten, eight, 1799638200));   // 2027-01-11 03:30 UTC
  setBoardZone(0);
  TEST_ASSERT_TRUE(soundQuiet(ten, eight, 1799638200));
}

// ------------------------------------------------------------------ policy
EventStart ev(AnimId a, const char *id = "401-g1") {
  EventStart e;
  e.team = Team::Bills;
  e.anim = a;
  e.id = id;
  return e;
}
SoundScene evening(uint32_t ms = 100000) {
  SoundScene s;
  s.on = true;
  s.quietStartMin = 22 * 60;
  s.quietEndMin = 8 * 60;
  s.now = at(20, 0);
  s.nowMs = ms;
  return s;
}
SoundSkip decide(SoundPolicy &p, const EventStart &e, const SoundScene &s, Sound want) {
  Sound got = Sound::None;
  const SoundSkip r = p.decide(e, s, got);
  TEST_ASSERT_EQUAL((int)(r == SoundSkip::Play ? want : Sound::None), (int)got);
  return r;
}

void test_sound_for_each_animation() {
  const struct {
    AnimId a;
    Sound s;
  } cases[] = {{AnimId::Touchdown, Sound::Touchdown}, {AnimId::FieldGoal, Sound::FieldGoal}, {AnimId::HockeyGoal, Sound::HockeyGoal},
               {AnimId::BillsWin, Sound::Win},        {AnimId::HockeyWin, Sound::Win},       {AnimId::ExtraPoint, Sound::None},
               {AnimId::TwoPoint, Sound::None},       {AnimId::Safety, Sound::None},         {AnimId::TakeawayInt, Sound::None},
               {AnimId::TakeawayFumble, Sound::None}, {AnimId::TakeawayGeneric, Sound::None}, {AnimId::None, Sound::None}};
  for (const auto &c : cases) {
    SoundPolicy p;
    TEST_ASSERT_EQUAL((int)c.s, (int)soundFor(c.a));
    TEST_ASSERT_EQUAL((int)(c.s == Sound::None ? SoundSkip::Silent : SoundSkip::Play), (int)decide(p, ev(c.a), evening(), c.s));
  }
  TEST_ASSERT_EQUAL((int)Sound::Touchdown, (int)soundForCommand("td"));
  TEST_ASSERT_EQUAL((int)Sound::FieldGoal, (int)soundForCommand("fg"));
  TEST_ASSERT_EQUAL((int)Sound::HockeyGoal, (int)soundForCommand("goal"));
  TEST_ASSERT_EQUAL((int)Sound::Win, (int)soundForCommand("win"));
  for (const char *bad : {"", "stop", "TD", "pat", "td "}) TEST_ASSERT_EQUAL((int)Sound::None, (int)soundForCommand(bad));
  TEST_ASSERT_EQUAL((int)Sound::None, (int)soundForCommand(nullptr));
}

void test_sound_policy_reasons() {
  SoundPolicy p;
  const EventStart td = ev(AnimId::Touchdown);
  EventStart e = td;
  e.mock = true;
  TEST_ASSERT_EQUAL((int)SoundSkip::Silent, (int)decide(p, e, evening(), Sound::None));
  e = td;
  e.direct = true;
  TEST_ASSERT_EQUAL((int)SoundSkip::Silent, (int)decide(p, e, evening(), Sound::None));
  e = td;
  e.oldNews = true;
  TEST_ASSERT_EQUAL((int)SoundSkip::OldNews, (int)decide(p, e, evening(), Sound::None));
  SoundScene s = evening();
  s.safeMode = true;
  TEST_ASSERT_EQUAL((int)SoundSkip::Silent, (int)decide(p, td, s, Sound::None));
  s = evening();
  s.on = false;
  TEST_ASSERT_EQUAL((int)SoundSkip::Off, (int)decide(p, td, s, Sound::None));
  s = evening();
  s.updating = true;
  TEST_ASSERT_EQUAL((int)SoundSkip::Update, (int)decide(p, td, s, Sound::None));
  s = evening();
  s.now = at(23, 0);
  TEST_ASSERT_EQUAL((int)SoundSkip::Quiet, (int)decide(p, td, s, Sound::None));
  s.now = 0;
  TEST_ASSERT_EQUAL((int)SoundSkip::Quiet, (int)decide(p, td, s, Sound::None));
  // The win itself is heard, its replays are not.
  TEST_ASSERT_EQUAL((int)SoundSkip::Play, (int)decide(p, ev(AnimId::BillsWin, "401-final"), evening(), Sound::Win));
  TEST_ASSERT_EQUAL((int)SoundSkip::Silent, (int)decide(p, ev(AnimId::BillsWin, "401-final-r1"), evening(), Sound::None));
  TEST_ASSERT_EQUAL((int)SoundSkip::Silent, (int)decide(p, ev(AnimId::HockeyWin, "401-final-r2"), evening(), Sound::None));
}

void test_sound_policy_gap_and_interruption() {
  SoundPolicy p;
  const uint32_t t0 = 0xFFFFF000u;   // across the millis() wrap
  const EventStart goal = ev(AnimId::HockeyGoal), win = ev(AnimId::HockeyWin);
  TEST_ASSERT_EQUAL((int)SoundSkip::Play, (int)decide(p, goal, evening(t0), Sound::HockeyGoal));
  TEST_ASSERT_EQUAL((int)SoundSkip::Play, (int)decide(p, goal, evening(t0), Sound::HockeyGoal));   // the player refused it
  p.started(t0);
  SoundScene busy = evening(t0 + 3000);
  busy.playing = Sound::HockeyGoal;
  TEST_ASSERT_EQUAL((int)SoundSkip::Busy, (int)decide(p, goal, busy, Sound::None));
  TEST_ASSERT_EQUAL((int)SoundSkip::Play, (int)decide(p, win, busy, Sound::Win));   // a win replaces it
  busy.playing = Sound::Win;
  TEST_ASSERT_EQUAL((int)SoundSkip::Busy, (int)decide(p, win, busy, Sound::None));
  TEST_ASSERT_EQUAL((int)SoundSkip::TooSoon, (int)decide(p, goal, evening(t0 + SOUND_MIN_GAP_MS - 1), Sound::None));
  TEST_ASSERT_EQUAL((int)SoundSkip::Play, (int)decide(p, win, evening(t0 + SOUND_MIN_GAP_MS - 1), Sound::Win));
  TEST_ASSERT_EQUAL((int)SoundSkip::Play, (int)decide(p, goal, evening(t0 + SOUND_MIN_GAP_MS), Sound::HockeyGoal));
}

void test_sound_news_gap() {
  NewsGap g;
  TEST_ASSERT_TRUE(g.goodReply(5000));   // the first since boot
  TEST_ASSERT_FALSE(g.goodReply(5000 + LIVE_STALE_MS - 1));
  const uint32_t t = 5000 + LIVE_STALE_MS - 1;
  TEST_ASSERT_TRUE(g.goodReply(t + LIVE_STALE_MS));
  TEST_ASSERT_FALSE(g.goodReply(t + LIVE_STALE_MS + 10000));
  NewsGap w;
  w.goodReply(0xFFFFFF00u);
  TEST_ASSERT_FALSE(w.goodReply(10000));
}

// ------------------------------------------------------------------ the queue's start callback
struct Started {
  Team team;
  AnimId anim;
  std::string id;
  bool mock, direct, oldNews;
};
std::vector<Started> starts;
void note(const EventStart &e) { starts.push_back({e.team, e.anim, e.id, e.mock, e.direct, e.oldNews}); }

KeptBoard football(const char *id, const char *type) {
  KeptBoard k;
  BillsState &b = BILLS(k.b);
  b.valid = true;
  b.state = GameState::In;
  snprintf(b.eventId, sizeof b.eventId, "%s", id);
  snprintf(b.eventType, sizeof b.eventType, "%s", type);
  return k;
}
void addHockey(KeptBoard &k, const char *id, const char *type) {
  HockeyState &h = SABRES(k.b);
  h.valid = h.detail = true;
  h.state = GameState::In;
  h.usScore = 1;
  snprintf(h.src, sizeof h.src, "nhl");
  snprintf(h.eventId, sizeof h.eventId, "%s", id);
  snprintf(h.eventType, sizeof h.eventType, "%s", type);
}
void assertStart(size_t i, Team t, AnimId a, const char *id, bool mock, bool direct, bool oldNews) {
  TEST_ASSERT_EQUAL_UINT(i + 1, starts.size());
  const Started &s = starts[i];
  TEST_ASSERT_TRUE(s.team == t);
  TEST_ASSERT_EQUAL((int)a, (int)s.anim);
  TEST_ASSERT_EQUAL_STRING(id, s.id.c_str());
  TEST_ASSERT_EQUAL(mock, s.mock);
  TEST_ASSERT_EQUAL(direct, s.direct);
  TEST_ASSERT_EQUAL(oldNews, s.oldNews);
}
struct Queue : EventQueue {
  Queue() {
    starts.clear();
    setOnStart(note);
    KeptBoard k = football("", "");
    addHockey(k, "", "");
    onBoard(k, 0, 0, false);   // primes both teams
  }
};

void test_queue_start_hook_plays_and_records() {
  starts.clear();
  EventQueue boot;
  boot.setOnStart(note);
  boot.onBoard(football("401-1", "TD"), 0, 0, false);   // priming records only
  TEST_ASSERT_EQUAL_UINT(0, starts.size());
  Queue q;
  q.onBoard(football("401-2", "FG"), 0, 1000, false);
  assertStart(0, Team::Bills, AnimId::FieldGoal, "401-2", false, false, false);
  q.onBoard(football("401-2", "FG"), 0, 1100, false);   // the same one again
  TEST_ASSERT_EQUAL_UINT(1, starts.size());
  q.skipAll(football("401-3", "TD"), false, 1200);      // safe mode
  TEST_ASSERT_EQUAL_UINT(1, starts.size());
  TEST_ASSERT_FALSE(q.active());
}

void test_queue_start_hook_td_first_once() {
  Queue q;
  q.onBoard(football("401-7-pat", "PAT"), 0, 1000, false);
  assertStart(0, Team::Bills, AnimId::Touchdown, "401-7-pat", false, false, false);
  TEST_ASSERT_EQUAL((int)AnimId::ExtraPoint, (int)q.chainedAnim());
  for (uint32_t t = 1000; t < 60000; t += 100) q.update(0, t);
  TEST_ASSERT_FALSE(q.active());
  TEST_ASSERT_EQUAL_UINT(1, starts.size());   // the PAT clip behind it is part of the same event
}

void test_queue_start_hook_replay_mock_direct() {
  Queue q;
  KeptBoard k = football("401-final-r1", "WIN");
  BILLS(k.b).state = GameState::Post;
  q.onBoard(k, 0, 1000, false);
  assertStart(0, Team::Bills, AnimId::BillsWin, "401-final-r1", false, false, false);
  SoundPolicy p;
  EventStart e = ev(starts[0].anim, starts[0].id.c_str());
  TEST_ASSERT_EQUAL((int)SoundSkip::Silent, (int)decide(p, e, evening(), Sound::None));
  Queue m;
  m.onBoard(football("m-1", "TD"), 0, 1000, true, true);
  assertStart(0, Team::Bills, AnimId::Touchdown, "m-1", true, false, true);
  m.playDirect(AnimId::HockeyGoal, 2000, 0, Team::Sabres);
  assertStart(1, Team::Sabres, AnimId::HockeyGoal, "", false, true, false);
}

// An event that waits in the queue keeps the mark of the board it came with.
void test_queue_start_hook_old_news() {
  Queue q;
  KeptBoard k = football("401-4", "TD");
  addHockey(k, "77", "GOAL");
  q.onBoard(k, 0, 1000, false, true);
  assertStart(0, Team::Bills, AnimId::Touchdown, "401-4", false, false, true);
  for (uint32_t t = 1100; starts.size() < 2 && t < 60000; t += 100) q.onBoard(k, 0, t, false, false);
  assertStart(1, Team::Sabres, AnimId::HockeyGoal, "77", false, false, true);
  // A new event is news again.
  for (uint32_t t = 60000; q.active() && t < 120000; t += 100) q.update(0, t);
  KeptBoard fg = football("401-5", "FG");
  addHockey(fg, "77", "GOAL");
  q.onBoard(fg, 0, 120000, false, false);
  assertStart(2, Team::Bills, AnimId::FieldGoal, "401-5", false, false, false);
  // An old touchdown still waiting when its extra point comes: the touchdown is no newer for it.
  Queue r;
  r.playDirect(AnimId::Safety, 1000);
  r.onBoard(football("401-6", "TD"), 0, 1100, false, true);
  r.onBoard(football("401-6-pat", "PAT"), 0, 1200, false, false);
  for (uint32_t t = 1300; starts.size() < 2 && t < 60000; t += 100) r.update(0, t);
  assertStart(1, Team::Bills, AnimId::Touchdown, "401-6-pat", false, false, true);
}

// ------------------------------------------------------------------ settings
std::string textOf(const SettingsDoc &d) {
  static char buf[SETTINGS_JSON_MAX + 1];
  return std::string(buf, d.toJson(buf, sizeof buf));
}
bool load(SettingsDoc &d, const char *j) { return d.load(j, strlen(j)); }
bool patch(SettingsDoc &d, const char *j, SettingsError &e) { return d.patch(j, strlen(j), e); }
void assertSoundDefaults(const Settings &s) {
  TEST_ASSERT_FALSE(s.soundOn);
  TEST_ASSERT_EQUAL_UINT8(40, s.soundVol);
  TEST_ASSERT_EQUAL_UINT16(1320, s.quietStartMin);
  TEST_ASSERT_EQUAL_UINT16(480, s.quietEndMin);
}

void test_sound_settings_defaults_and_upgrade() {
  assertSoundDefaults(Settings());
  SettingsDoc d;
  assertSoundDefaults(d.get());
  // A document saved before there were sounds, with a key of a newer version: off, and the rest as it was.
  TEST_ASSERT_TRUE(load(d, "{\"v\":1,\"brightness\":{\"day\":60},\"lamp\":{\"on\":true},\"teams\":{\"list\":[{\"id\":\"nhl.chi\",\"on\":true}]}}"));
  assertSoundDefaults(d.get());
  TEST_ASSERT_EQUAL_UINT8(60, d.get().dayPct);
  const std::string t = textOf(d);
  TEST_ASSERT_TRUE(t.find("\"sound\":{\"on\":false,\"vol\":40,\"quietStart\":\"22:00\",\"quietEnd\":\"08:00\",\"own\":true}") != std::string::npos);
  TEST_ASSERT_TRUE(t.find("\"lamp\":{\"on\":true}") != std::string::npos);
  // Damaged values get their own defaults; unknown keys in the group stay.
  TEST_ASSERT_TRUE(load(d, "{\"sound\":{\"on\":1,\"vol\":5,\"quietStart\":\"9 PM\",\"quietEnd\":\"06:30\",\"horn\":2}}"));
  TEST_ASSERT_FALSE(d.get().soundOn);
  TEST_ASSERT_EQUAL_UINT8(40, d.get().soundVol);
  TEST_ASSERT_EQUAL_UINT16(1320, d.get().quietStartMin);
  TEST_ASSERT_EQUAL_UINT16(390, d.get().quietEndMin);
  TEST_ASSERT_TRUE(textOf(d).find("\"horn\":2") != std::string::npos);
  // Safe mode has no sounds.
  SettingsError e;
  TEST_ASSERT_TRUE(patch(d, "{\"sound\":{\"on\":true}}", e));
  TEST_ASSERT_TRUE(d.get().soundOn);
  assertSoundDefaults(safeModeSettings(d.get()));
}

void test_sound_settings_patch() {
  SettingsDoc d;
  SettingsError e;
  TEST_ASSERT_TRUE(patch(d, "{\"sound\":{\"on\":true,\"vol\":100,\"quietStart\":\"00:00\",\"quietEnd\":\"00:00\"}}", e));
  TEST_ASSERT_TRUE(patch(d, "{\"sound\":{\"vol\":10}}", e));
  TEST_ASSERT_TRUE(d.get().soundOn);
  TEST_ASSERT_EQUAL_UINT8(10, d.get().soundVol);
  TEST_ASSERT_EQUAL_UINT16(0, d.get().quietStartMin);
  TEST_ASSERT_EQUAL_UINT16(0, d.get().quietEndMin);
  const std::string before = textOf(d);
  const struct {
    const char *json, *key;
  } bad[] = {{"{\"sound\":{\"on\":\"yes\"}}", "sound.on"},          {"{\"sound\":{\"vol\":9}}", "sound.vol"},
             {"{\"sound\":{\"vol\":101}}", "sound.vol"},             {"{\"sound\":{\"vol\":45.5}}", "sound.vol"},
             {"{\"sound\":{\"vol\":true}}", "sound.vol"},            {"{\"sound\":{\"quietStart\":\"24:00\"}}", "sound.quietStart"},
             {"{\"sound\":{\"quietEnd\":\"8:00\"}}", "sound.quietEnd"}, {"{\"sound\":7}", "sound"}};
  for (const auto &b : bad) {
    TEST_ASSERT_FALSE_MESSAGE(patch(d, b.json, e), b.json);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(b.key, e.key, b.json);
    TEST_ASSERT_EQUAL_STRING(before.c_str(), textOf(d).c_str());
  }
}

constexpr uint32_t CRC_12_34_05 = 0x2BA3A974;   // zlib.crc32(bytes([0x12, 0x34, 0x05]))

std::vector<uint8_t> ownSoundImage(const char *team, uint32_t samples, std::vector<uint8_t> data, uint32_t crc) {
  std::vector<uint8_t> v(OWN_SOUND_HEADER, 0);
  memcpy(v.data(), "SBSOUND1", 8);
  strncpy((char *)v.data() + 8, team, 16);
  const uint32_t n[] = {samples, (uint32_t)data.size(), crc};
  for (int i = 0; i < 12; i++) v[24 + i] = (uint8_t)(n[i / 4] >> 8 * (i % 4));
  v.insert(v.end(), data.begin(), data.end());
  return v;
}

void test_own_sound() {
  const std::vector<uint8_t> data = {0x12, 0x34, 0x05};
  OwnSoundHeader h;
  SoundClip c = {};
  auto v = ownSoundImage("nhl.chi", 5, data, CRC_12_34_05);
  TEST_ASSERT_TRUE(ownSoundHeader(v.data(), v.size(), h));
  TEST_ASSERT_TRUE(h.team == teamById("nhl.chi"));
  TEST_ASSERT_TRUE(ownSoundClip(v.data(), h, c));
  TEST_ASSERT_EQUAL_UINT32(5, c.samples);
  TEST_ASSERT_TRUE(c.adpcm == v.data() + OWN_SOUND_HEADER);
  TEST_ASSERT_FALSE(ownSoundHeader(v.data(), v.size() - 1, h));   // does not fit
  v.back() ^= 1;                                                  // damaged
  TEST_ASSERT_TRUE(ownSoundHeader(v.data(), v.size(), h));
  TEST_ASSERT_FALSE(ownSoundClip(v.data(), h, c));
  v = ownSoundImage("nfl.buf", 5, data, CRC_12_34_05);
  v[36] = 1;
  TEST_ASSERT_TRUE(ownSoundHeader(v.data(), v.size(), h));
  TEST_ASSERT_TRUE(h.kind == OwnKind::Touchdown);
  TEST_ASSERT_EQUAL_UINT32(4096, ownSoundStep(h));
  h.bytes = 4096 - 64;
  TEST_ASSERT_EQUAL_UINT32(4096, ownSoundStep(h));
  h.bytes++;
  TEST_ASSERT_EQUAL_UINT32(8192, ownSoundStep(h));
  v[36] = 2;   // a kind of a later version
  TEST_ASSERT_FALSE(ownSoundHeader(v.data(), v.size(), h));
  v = ownSoundImage("nhl.chi", 5, data, CRC_12_34_05);
  v[36] = 1;   // no touchdowns in hockey
  TEST_ASSERT_FALSE(ownSoundHeader(v.data(), v.size(), h));
  for (const char *team : {"nfl.buf", "nhl.xyz", ""}) {
    v = ownSoundImage(team, 5, data, CRC_12_34_05);
    TEST_ASSERT_FALSE_MESSAGE(ownSoundHeader(v.data(), v.size(), h), team);
  }
  v = ownSoundImage("nhl.chi", 7, data, CRC_12_34_05);            // more samples than data
  TEST_ASSERT_FALSE(ownSoundHeader(v.data(), v.size(), h));
  const std::vector<uint8_t> erased(OWN_SOUND_HEADER, 0xFF);
  TEST_ASSERT_FALSE(ownSoundHeader(erased.data(), 1 << 20, h));
}

}  // namespace

void runSoundTests() {
  RUN_TEST(test_own_sound);
  RUN_TEST(test_sound_decoder_matches_generator);
  RUN_TEST(test_sound_clip_order);
  RUN_TEST(test_sound_stream_doubles_without_clipping);
  RUN_TEST(test_sound_stream_stop_fades_out);
  RUN_TEST(test_sound_volume_curve);
  RUN_TEST(test_sound_quiet_hours);
  RUN_TEST(test_sound_for_each_animation);
  RUN_TEST(test_sound_policy_reasons);
  RUN_TEST(test_sound_policy_gap_and_interruption);
  RUN_TEST(test_sound_news_gap);
  RUN_TEST(test_queue_start_hook_plays_and_records);
  RUN_TEST(test_queue_start_hook_td_first_once);
  RUN_TEST(test_queue_start_hook_replay_mock_direct);
  RUN_TEST(test_queue_start_hook_old_news);
  RUN_TEST(test_sound_settings_defaults_and_upgrade);
  RUN_TEST(test_sound_settings_patch);
}
