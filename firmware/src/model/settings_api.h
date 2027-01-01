#pragma once
// The board's HTTP API for the settings page (firmware/data/app.js), portable: webctl.cpp forwards every /api/* request
// here and sends the reply.
//
//   GET  /api/settings            200 the document
//   POST /api/settings            partial document: 200 the whole document | 400 {"error","key"} | 500 {"error"}
//   POST /api/settings/reset      200 the document | 500 {"error"}
//   POST /api/brightness-preview  {"pct":40}: 204
//   POST /api/brightness-hold     {"use":"day"|"night"|"schedule"}: 200 the brightness object | 400 | 409 clock unknown
//   POST /api/update-check        202
//   GET  /api/status              version, channel, name, ip, rssi, uptimeS, safeMode, updating, time, zones,
//                                 brightness, ahl (the Amerks may be added to the team list), relay (its address: the
//                                 page looks ZIP codes up there)
//   GET  /api/frame               4096 bytes: 64x32 RGB565, little-endian, the last frame shown
//
// The brightness object: {"use":"day"|"night","pct":90,"why":"schedule"|"game"|"hold"|"manual","until":0}
// (model/brightness.h; `until` = epoch seconds the hold ends, 0 = not held).
//
// Every POST needs Content-Type: application/json, else 415: a browser never sends that to another site without asking
// first (and the board never agrees), so other web sites cannot change the settings.
#include <stddef.h>
#include <stdint.h>

#include "../render/frame.h"
#include "brightness.h"
#include "settings.h"

struct ApiStatus {
  const char *version = "", *channel = "", *name = "", *ip = "", *relay = "";
  int rssi = 0;
  uint32_t uptimeS = 0;
  bool safeMode = false, updating = false;
  bool ownSounds = false;   // the board has sounds of its own (own_sound.h): the page offers the switch
  bool ahl = false;   // the Amerks are offered (unlocked on this board)
  int64_t time = 0;   // epoch, 0 = clock not set yet
};

// What the API needs from the board.
class ApiPlatform {
 public:
  virtual ~ApiPlatform() {}
  virtual size_t settingsJson(char *out, size_t n) = 0;   // as SettingsDoc::toJson
  virtual ApplyResult patchSettings(const char *json, size_t len, SettingsError &err) = 0;
  virtual ApplyResult resetSettings() = 0;
  virtual void previewBrightness(int pct) = 0;
  virtual bool holdBrightness(HoldMode mode) = 0;   // None = back to the schedule. false: the clock is not set yet
  virtual BrightnessNow brightness() = 0;
  virtual void requestUpdateCheck() = 0;
  virtual ApiStatus status() = 0;
  virtual const Frame &frame() = 0;
};

struct ApiRequest {
  const char *method, *path, *contentType;   // path without the query; contentType "" if the header is missing
  const char *body;
  size_t len;   // the full size sent. Over API_BODY_MAX the body is not read, so the caller may have dropped it.
};

struct ApiReply {
  int status;
  const char *type;
  size_t len;   // bytes in `out`; 0 = no body
};

constexpr size_t API_BODY_MAX = SETTINGS_JSON_MAX;
constexpr size_t API_REPLY_MAX = FRAME_W * FRAME_H * 2;   // the frame is the largest reply

ApiReply apiHandle(ApiPlatform &p, const ApiRequest &r, char *out, size_t size);
