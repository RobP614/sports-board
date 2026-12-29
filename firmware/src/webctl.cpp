#include "webctl.h"

#include <Arduino.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <stdlib.h>

#include "config.h"
#include "console.h"
#include "model/web_cmd.h"
#include "net.h"

static constexpr size_t LOG_CHUNK = 4096;   // max console bytes per /log response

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
["Screens","m live:real data|m roc=live_away:Amerks live away|m roc=live_home:Amerks live home|m roc=final_so:Amerks final SO|m roc=pre_away:Amerks pre away"],
["Shows","E:evening|d:demo|n:next|p:prev|t:test pattern"],
["Animations","a td:TD|a fg:FG|a take:takeaway|a win:win"],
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

static void handleRoot() { server.send_P(200, "text/html; charset=utf-8", PAGE); }

static void handleLog() {
  static char buf[LOG_CHUNK];   // loop task only
  const uint64_t since = strtoull(server.arg("since").c_str(), nullptr, 10);
  uint64_t next = 0;
  bool gap = false;
  const size_t n = consoleRead(since, buf, sizeof buf, &next, &gap);
  server.sendHeader("X-Next", String((unsigned long long)next));
  server.sendHeader("X-Gap", gap ? "1" : "0");
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, "text/plain; charset=utf-8", buf, n);
}

static void handleCmd() {
  const String c = server.arg("c");
  if (!webCmdAllowed(c.c_str(), c.length())) {
    const char *why = c.length() == 0              ? "empty command (form field c)"
                      : c.length() > WEB_CMD_MAX   ? "too long (max 127 characters)"
                                                   : "not allowed from the web (unknown, or W/P/H/J, which are USB only)";
    server.send(400, "text/plain", why);
    return;
  }
  Con.printf("> %s\n", c.c_str());
  server.send(204);   // reply first: the command's output goes to the console, which the page polls
  runCommand(c.c_str());
}

static void startMdns() {
  if (MDNS.begin(HOSTNAME)) MDNS.addService("http", "tcp", 80);
  else Con.println("web: mDNS start failed (use the IP)");
}

void webctlLoop() {
  const bool up = netConnected() && !netPortalOpen();
  if (up && !wasUp) {
    if (!started) {
      server.on("/", HTTP_GET, handleRoot);
      server.on("/log", HTTP_GET, handleLog);
      server.on("/cmd", HTTP_POST, handleCmd);
      server.on("/favicon.ico", HTTP_GET, [] { server.send(204); });
      server.onNotFound([] { server.send(404, "text/plain", "not found"); });
      server.begin();
      started = true;
    } else {
      MDNS.end();   // WiFi came back: re-announce on the (possibly new) address
    }
    startMdns();
    Con.printf("web: http://%s.local (http://%s)\n", HOSTNAME, WiFi.localIP().toString().c_str());
  }
  wasUp = up;
  if (started) server.handleClient();
}
