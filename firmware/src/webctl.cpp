#include "webctl.h"

#include <Arduino.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_timer.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "console.h"
#include "display.h"
#include "gen/webassets_gen.h"
#include "health.h"
#include "model/settings_api.h"
#include "model/web_cmd.h"
#include "net.h"
#include "ota.h"
#include "settings_store.h"
#include "sound.h"

static char replyBuf[API_REPLY_MAX];   // one API reply or one /log chunk (loop task only: one request at a time)

static const char PAGE[] PROGMEM = R"HTML(<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Sports Board</title><style>
body{margin:0;padding:8px;background:#111;color:#ddd;font:15px system-ui,sans-serif}
h1{font-size:17px;margin:0 0 6px}
.g{display:flex;flex-wrap:wrap;gap:4px;align-items:center;margin:5px 0}
.g b{width:100%;font-size:12px;color:#888;font-weight:normal}
button{background:#2a2f3a;color:#eee;border:1px solid #444;border-radius:6px;padding:7px 9px;font:inherit;font-size:14px}
button:active{background:#00338d}
button i{color:#8ab;font-style:normal;font-family:ui-monospace,monospace;font-size:12px}
form{display:flex;gap:4px;margin:8px 0 4px}
input{flex:1;min-width:0;background:#000;color:#eee;border:1px solid #444;border-radius:6px;padding:7px;font:14px ui-monospace,monospace}
pre{background:#000;color:#9c9;margin:0;padding:6px;height:45vh;overflow:auto;white-space:pre-wrap;word-break:break-all;font:12px ui-monospace,monospace;border-radius:6px}
#e{color:#f77;font-size:13px;min-height:1.2em}
</style></head><body><h1>Sports Board</h1><div id="b"></div>
<form id="f"><input id="i" placeholder="command (h = help)" autocapitalize="off" autocomplete="off" spellcheck="false" maxlength="127"><button>Send</button></form>
<div id="e"></div><pre id="o"></pre><script>
var G=[["Status","s:status|S:health|v:version|C:settings|r:poll now"],
["Screens","m live:real data|m ahl.roc=live_away:Amerks live away|m ahl.roc=live_home:Amerks live home|m ahl.roc=final_so:Amerks final SO|m ahl.roc=pre_away:Amerks pre away"],
["Shows","E:evening|d:demo|n:next|p:prev|A:sample alerts|t:test pattern"],
["Animations","a td:TD|a fg:FG|a take:takeaway|a win:win"],
["Sounds","N td:touchdown|N fg:field goal|N goal:hockey goal|N win:win|N stop:stop|N:state"],
["Brightness","w:calibrate|-:dimmer|+:brighter|c:levels|x:exit"],
["Update","u:check|u!:force update"]];
var $=function(id){return document.getElementById(id)},B=$('b'),O=$('o'),E=$('e'),I=$('i'),n=0,busy=0;
G.forEach(function(g){var d=document.createElement('div');d.className='g';d.innerHTML='<b>'+g[0]+'</b>';
g[1].split('|').forEach(function(s){var k=s.indexOf(':'),c=s.slice(0,k),b=document.createElement('button');
b.innerHTML=s.slice(k+1)+' <i></i>';b.lastChild.textContent=c;b.onclick=function(){send(c)};d.appendChild(b)});B.appendChild(d)});
function send(c){if(c=='u!'&&!confirm('Force an update now, ignoring the game guards?'))return;
fetch('/cmd',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'c='+encodeURIComponent(c)})
.then(function(r){if(r.status==204){E.textContent='';return}return r.text().then(function(t){E.textContent=t})})
.catch(function(){E.textContent='board not reachable'})}
$('f').onsubmit=function(ev){ev.preventDefault();var c=I.value.trim();if(c){send(c);I.value=''}};
function add(t){var end=O.scrollTop+O.clientHeight>=O.scrollHeight-24,s=O.textContent+t;
if(s.length>200000)s=s.slice(-100000);O.textContent=s;if(end)O.scrollTop=O.scrollHeight}
function poll(){if(busy)return;busy=1;fetch('/log?since='+n).then(function(r){
var x=+r.headers.get('X-Next'),g=r.headers.get('X-Gap')=='1';return r.text().then(function(t){
if(x<n){n=0;add('\n--- board restarted ---\n');return}if(g)add('…(older output dropped)\n');add(t);n=x})})
.catch(function(){}).then(function(){busy=0})}
setInterval(poll,1000);poll();
</script></body></html>)HTML";

static WebServer server(80);
static bool started = false;
static bool wasUp = false;
static char mdnsName[sizeof Settings::name] = "";   // the name mDNS last started with

static void handleDev() { server.send_P(200, "text/html; charset=utf-8", PAGE); }

// ---------------------------------------------------------------- settings page
static const char FALLBACK_PAGE[] PROGMEM =
    "<!doctype html><html><head><meta name=viewport content='width=device-width'><title>Sports Board</title></head>"
    "<body style='font-family:sans-serif;margin:2em'><h1>Sports Board</h1><p>The board is running, but this version was "
    "built without its settings page.</p></body></html>";

// Everything that is not a fixed route: the settings page's files.
static void handleFile() {
  const bool root = server.uri() == "/";
  const WebAsset *a = server.method() == HTTP_GET ? webAssetFind(root ? "/index.html" : server.uri().c_str()) : nullptr;
  if (a) {
    server.sendHeader("Content-Encoding", "gzip");
    server.sendHeader("Cache-Control", "no-cache");   // a new firmware's page must show up at once
    server.send_P(200, a->mime, (const char *)a->gz, a->gzLen);
  } else if (root && server.method() == HTTP_GET) {
    server.send_P(200, "text/html; charset=utf-8", FALLBACK_PAGE);
  } else {
    server.send(404, "text/plain", "not found");
  }
}

// ---------------------------------------------------------------- /api
namespace {
class BoardApi : public ApiPlatform {
 public:
  size_t settingsJson(char *out, size_t n) override { return ::settingsJson(out, n); }
  ApplyResult patchSettings(const char *json, size_t len, SettingsError &err) override {
    return settingsPatch(json, len, err);
  }
  ApplyResult resetSettings() override { return settingsReset(); }
  void previewBrightness(int pct) override { brightnessPreview(pct); }
  bool holdBrightness(HoldMode mode) override { return brightnessHoldSet(mode); }
  BrightnessNow brightness() override { return boardBrightness(); }
  void requestUpdateCheck() override { otaRequestCheck(false); }
  ApiStatus status() override {
    strlcpy(ip_, WiFi.localIP().toString().c_str(), sizeof ip_);
    ApiStatus s;
    s.version = FW_VERSION;
    s.channel = BB_CHANNEL;
    s.relay = RELAY_BASE;
    s.name = settings().name;
    s.ip = ip_;
    s.rssi = WiFi.RSSI();
    s.uptimeS = (uint32_t)(esp_timer_get_time() / 1000000);
    s.safeMode = healthSafeMode();
    s.ahl = settingsAhlUnlocked();
    s.ownSounds = soundHasOwn();
    s.updating = otaUpdating(nullptr);
    s.time = netClockPlausible() ? (int64_t)time(nullptr) : 0;
    return s;
  }
  const Frame &frame() override { return displayLastFrame(); }

 private:
  char ip_[16] = "";
};

const char *methodName(HTTPMethod m) {
  return m == HTTP_GET ? "GET" : m == HTTP_POST ? "POST" : "other";
}

// Takes the body piece by piece into a fixed buffer. The server's own way would allocate whatever Content-Length says.
class ApiHandler : public RequestHandler {
 public:
  bool canHandle(WebServer &, HTTPMethod, const String &uri) override { return uri.startsWith("/api/"); }
  bool canRaw(WebServer &, const String &) override { return true; }
  void raw(WebServer &srv, const String &, HTTPRaw &r) override {
    if (r.status == RAW_START) {
      total_ = 0;
      startMs_ = millis();
    } else if (r.status == RAW_WRITE) {
      if (total_ < sizeof body_) {
        const size_t room = sizeof body_ - total_;
        memcpy(body_ + total_, r.buf, r.currentSize < room ? r.currentSize : room);
      }
      total_ += r.currentSize;
      // A little too long is read to the end, so the 413 arrives. Far too long or endless would hold up the display.
      if (total_ > DRAIN_MAX || millis() - startMs_ > BODY_MAX_MS) srv.client().stop();
    } else if (r.status == RAW_ABORTED) {
      total_ = 0;   // half a body must never be taken for the next request's
    }
  }
  bool handle(WebServer &srv, HTTPMethod method, const String &uri) override {
    const String type = srv.header("Content-Type");
    const ApiRequest q = {methodName(method), uri.c_str(), type.c_str(), body_, total_};
    const ApiReply a = apiHandle(api_, q, replyBuf, sizeof replyBuf);
    total_ = 0;   // a request without a body does not pass through raw()
    srv.sendHeader("Cache-Control", "no-store");
    srv.send_P(a.status, a.type, replyBuf, a.len);
    return true;
  }

 private:
  static constexpr size_t DRAIN_MAX = 32 * 1024;
  static constexpr uint32_t BODY_MAX_MS = 5000;
  BoardApi api_;
  char body_[API_BODY_MAX];
  size_t total_ = 0;
  uint32_t startMs_ = 0;
};
ApiHandler apiHandler;
}  // namespace

// ---------------------------------------------------------------- /dev

static void handleLog() {
  const uint64_t since = strtoull(server.arg("since").c_str(), nullptr, 10);
  uint64_t next = 0;
  bool gap = false;
  const size_t n = consoleRead(since, replyBuf, sizeof replyBuf, &next, &gap);
  server.sendHeader("X-Next", String((unsigned long long)next));
  server.sendHeader("X-Gap", gap ? "1" : "0");
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, "text/plain; charset=utf-8", replyBuf, n);
}

static void handleCmd() {
  if (!webCmdOriginAllowed(server.header("Origin").c_str(), server.hostHeader().c_str())) {
    server.send(403, "text/plain", "commands are only taken from the board's own page");
    return;
  }
  const String c = server.arg("c");
  if (!webCmdAllowed(c.c_str(), c.length())) {
    const char *why = c.length() == 0              ? "empty command (form field c)"
                      : c.length() > WEB_CMD_MAX   ? "too long (max 127 characters)"
                                                   : "not allowed from the web (unknown, or W/Y/P/H/J, which are USB only)";
    server.send(400, "text/plain", why);
    return;
  }
  Con.printf("> %s\n", c.c_str());
  server.send(204);   // reply first: the command's output goes to the console, which the page polls
  runCommand(c.c_str());
}

static void startMdns() {
  strlcpy(mdnsName, settings().name, sizeof mdnsName);
  if (MDNS.begin(mdnsName)) MDNS.addService("http", "tcp", 80);
  else Con.println("web: mDNS start failed (use the IP)");
  Con.printf("web: http://%s.local (http://%s)\n", mdnsName, WiFi.localIP().toString().c_str());
}

void webctlLoop() {
  const bool up = netConnected() && !netPortalOpen();
  if (up && !wasUp) {
    if (!started) {
      static const char *headers[] = {"Content-Type", "Origin"};
      server.collectHeaders(headers, 2);
      server.addHandler(&apiHandler);
      server.on("/dev", HTTP_GET, handleDev);
      server.on("/log", HTTP_GET, handleLog);
      server.on("/cmd", HTTP_POST, handleCmd);
      server.on("/favicon.ico", HTTP_GET, [] { server.send(204); });
      server.onNotFound(handleFile);
      server.begin();
      started = true;
    } else {
      MDNS.end();   // WiFi came back: re-announce on the (possibly new) address
    }
    startMdns();
  } else if (up && strcmp(mdnsName, settings().name) != 0) {   // renamed, or safe mode ended: announce the new name
    MDNS.end();
    startMdns();
  }
  wasUp = up;
  if (started) server.handleClient();
}
