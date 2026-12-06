# Board Web Control Page Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Everything Rob does today over the USB serial monitor, he can do from a phone on the home WiFi at `http://sports-board.local`. That covers:
- buttons for each command;
- a box to type any command;
- a live view of the board's console output.

USB is then needed only for disaster recovery.

## Design (short; approach A chosen by Rob 2026-12-06)
- **Why:** Rob wants the board to work fully without the USB cable. Normal operation and updates (OTA, live since 2026-12-06) already do. Testing and controls (`s S v m E d n p D a t w + - c x r u u!`) are serial-only today.
- **Approaches:**
  - **A: the board serves a page on the LAN.** Chosen. No cloud change, nothing public, instant.
  - **B: commands through the relay.** Rejected. It needs a new Cloudflare store and auth, breaks the stateless relay, and has up to 15 min latency.
- **How:**
  1. **Console tee.** Every line the board prints goes to Serial *and* to an 8 KB in-memory ring. The page shows that ring, so its output is exactly what the serial monitor shows.
  2. **One shared command entry.** The page sends a command line, and the board runs it through the same `handleChar`/`handleLine` code serial uses. There is no second implementation of any command.
  3. **Web server.** The Arduino `WebServer` (core library, no new dependency) runs on port 80 plus mDNS `sports-board.local`, and only starts once WiFi is connected. WiFiManager's setup portal owns port 80 before that.
- **My calls (Rob can overrule):**
  - **No password:** LAN-only, Rob's home network, and nothing on the page can harm the board.
  - **Not on the page:** `W` (erase WiFi; the BOOT button keeps it), and the dev fault injectors `P`/`H`. Brightness stays capped at 90 by firmware regardless.
  - **Ships by OTA:** as `v0.3.0-beta.1`, the night after `v0.2.0-beta.1` installs. No USB flash.
- **Not in scope:** HTTPS, access from outside the house, changing settings that persist.

**Architecture:**
- `model/ring_log` is portable and unit-tested natively.
- `console` is the Arduino `Print` that tees into it.
- `webctl` is the server.
- `main.cpp` exposes `runCommand(const char *line)`, and serial and web both call it.

**Tech Stack:** ESP32 Arduino core 2.x (`WebServer.h`, `ESPmDNS.h`), PlatformIO, Unity native tests.

**Spec:** docs/SPEC.md §7.6 (dev tools/serial), §9; this file's Design section.

## Global Constraints
- **Brightness:** cap 90/255, day 81, night 30. Never raise.
- **No secrets** in the firmware, the page or the logs. Never put WiFi network names or IPs in docs. The page may show the board's own IP only on the board.
- **The task watchdog is 30 s.** Every web handler must return quickly; long work stays where serial already puts it.
- **Threads:** the relay/OTA task prints from another FreeRTOS task, so the ring must be safe for concurrent writers and one reader. Commands run only on the loop task, as serial ones do today.
- **Git:**
  - Shared checkout: never stash, reset or switch branches.
  - Commits end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
  - Push `phase-1` and the tag named here only.
- **Hands off the Bills repo:** read only.

## Review Focus
1. **Two clients, or the page left open on a phone overnight:** `/log` polling every 1 s must not leak memory or starve the loop. Pinned by Task 2, step 5 (an hour of polling, then the `S` min heap is unchanged within 2 KB).
2. **A reader behind by more than 8 KB:** the reader gets the oldest kept bytes plus a gap marker, never garbage. Pinned by Task 1 tests.
3. **The WiFi drops and comes back:** the server and mDNS must be serving again after reconnect. The reconnect path is in Task 2, step 3. It is checked on the bench by turning the Mac's hotspot-free path off: unplug the board's power for 10 s and plug it back in, and the page comes back. A true router drop is watched for, not forced: the console logs `web: http://…` again after any reconnect.
4. **A command line from the web longer than 127 chars, or with control characters:** rejected with 400, nothing run. Pinned by Task 2 tests on the validator (portable).
5. **Safe mode (crash fallback):** the page still loads and `s`/`S`/`v` work, so Rob can diagnose without USB. Pinned by Task 2, step 5 using `BB_DEV_TOOLS` `P` over serial on the bench. That is the one USB-assisted check, done before shipping.

---

### Task 1: Ring log and console tee

**Files:**
- Create: `firmware/src/model/ring_log.h`, `firmware/src/model/ring_log.cpp` (portable, no Arduino)
- Create: `firmware/src/console.h`, `firmware/src/console.cpp`
- Modify: `src/main.cpp`, `src/relay.cpp`, `src/ota.cpp`, `src/health.cpp`, `src/net.cpp`, `src/watchdog.cpp`. Mechanical: `Serial.print`/`printf`/`println`/`write` becomes `Con.…`. Leave `Serial.begin`, `available`, `read` and `flush`.
- Test: `firmware/test/test_native/test_ring_log.cpp` (follow the existing test file pattern in `test/test_native/`)

**Interfaces:**
- Produces:
  - `class RingLog { public: explicit RingLog(size_t cap); void write(const char *p, size_t n); size_t read(uint64_t since, char *out, size_t max, uint64_t *next, bool *gap) const; uint64_t head() const; }`.
    - Offsets are absolute byte counts since boot.
    - `read` copies from `max(since, head-cap)`, sets `*gap = since < head-cap`, and returns bytes copied. `*next` is `since` plus what was copied, or the clamped start plus what was copied.
    - No locking inside; the caller locks.
  - `extern Print &Con;` from `console.h`: writes to `Serial` and to a static `RingLog(8192)` under a FreeRTOS mutex. `size_t consoleRead(uint64_t since, char *out, size_t max, uint64_t *next, bool *gap)` takes the same lock.

- [ ] **Step 1: Failing tests** in `test_ring_log.cpp`:
  - `write_then_read_all`: cap 16, write "hello", read(0) gives "hello", next 5, gap false.
  - `read_from_head_is_empty`: read(5) after "hello" returns 0, next 5.
  - `wraparound_keeps_newest`: cap 8, write "abcdefghij" (10), read(0) gives "cdefghij", gap true, next 10.
  - `partial_max`: cap 16, write "abcdef", read(0, max 4) gives "abcd", next 4. Then read(4) gives "ef".
  - `since_in_future_clamps`: read(99) after 5 bytes returns 0, next 5.
- [ ] **Step 2:** Run `cd firmware && pio test -e native -f test_native`. Expected: the new tests fail to compile or fail.
- [ ] **Step 3:** Implement `RingLog`, then `console.cpp` (mutex created on first write, so `Con` is usable from `setup()` onward). Then do the mechanical swap in the six files.
- [ ] **Step 4:** `pio test -e native` gives all pass (212 + 5), and `pio run -e dev` gives SUCCESS. Grep check: `grep -rn "Serial\.print" src | grep -v "src/render\|mockview\|console.cpp"` prints nothing.
- [ ] **Step 5: Commit** "Firmware: console tee (Serial + 8 KB ring) for the web page".

### Task 2: Web control page

**Files:**
- Create: `firmware/src/model/web_cmd.h`, `firmware/src/model/web_cmd.cpp`. Portable: `bool webCmdAllowed(const char *line, size_t len)`.
- Create: `firmware/src/webctl.h`, `firmware/src/webctl.cpp`. Contains `void webctlLoop()`, plus the page as a `static const char PAGE[] PROGMEM` raw string.
- Modify: `firmware/src/main.cpp`. Add `void runCommand(const char *line)`: a single char goes to `handleChar(line[0])`; a first char in `m a u D` goes to `handleLine(copy)`. Make `pollSerial` call the same dispatch. Call `webctlLoop()` in `loop()` right after `pollSerial()`.
- Test: `firmware/test/test_native/test_web_cmd.cpp`

**Interfaces:**
- Consumes: `consoleRead(...)` and `Con` from Task 1; `netConnected()` from `net.h`; `HOSTNAME` ("sports-board") from `config.h`.
- Produces: HTTP on port 80:
  - `GET /` returns the page (text/html).
  - `GET /log?since=<n>` returns text/plain console bytes, with headers `X-Next: <n>` and `X-Gap: 0|1`, at most 4096 bytes per response.
  - `POST /cmd` with form field `c=<line>`:
    - allowed: run it via `runCommand`, echo `> <line>` to `Con`, return 204;
    - not allowed: 400 with a one-line reason.
  - `GET /favicon.ico` returns 204.

- [ ] **Step 1: Failing tests** in `test_web_cmd.cpp`:
  - `allows_single_keys`: each of `s S v r E d n p t w + - c x h` is allowed.
  - `allows_line_cmds`: "m roc=live_away sabres=live", "m live", "m list", "a td", "u", "u!", "D list" are allowed.
  - `rejects_dangerous`: "W", "P", "H" are rejected.
  - `rejects_bad_input`: "" is rejected; a 128-char "m …" is rejected; a line containing '\n' or '\x01' is rejected; "q" (unknown) is rejected.
- [ ] **Step 2:** `pio test -e native -f test_native` shows the new tests failing.
- [ ] **Step 3:** Implement `webCmdAllowed`, then `webctl.cpp`:
  - Start lazily in `webctlLoop()` the first time `netConnected()` is true and `!netPortalOpen()`: `MDNS.begin(HOSTNAME)`, `MDNS.addService("http","tcp",80)`, `server.begin()`, then log `web: http://sports-board.local (http://<ip>)` to `Con`.
  - After that, `server.handleClient()` each loop.
  - If the WiFi drops, keep the server object. On reconnect, call `MDNS.end(); MDNS.begin(...)` once.
  - **Page layout** (one screen on a phone, no external assets, system font, dark background), button groups in this order:
    1. Status: `s` `S` `v` `r`.
    2. Screens: `m live`, plus the Amerks set `m roc=live_away`, `m roc=live_home`, `m roc=final_so`, `m roc=pre_away`.
    3. Shows: `E` `d` `n` `p` `t`.
    4. Animations: `a td` `a fg` `a take` `a win`.
    5. Brightness: `w` `-` `+` `c` `x`.
    6. Update: `u` `u!`, where `u!` asks for a JS `confirm()`.

    Below the groups: a text field with a Send button, then a `<pre>` console that polls `/log` every 1 s, appends the text, autoscrolls, and shows "…(older output dropped)" on `X-Gap: 1`.
- [ ] **Step 4:** `pio test -e native` all pass; `pio run -e dev` SUCCESS; flash usage reported (expect +60-90 KB).
- [ ] **Step 5: Bench check before shipping.** This is the last planned USB use; the board is still plugged in. Flash `dev` over USB with a local version (`BB_VERSION=0.2.99-local`), so tonight's OTA test is untouched: 0.2.99 > 0.2.0-beta.1, so the board won't take beta.1.
  - **Decision:** do the bench check *after* the night-1 OTA result is in (later on 12/6), then flash.
  - From the Mac:
    - `curl -s http://sports-board.local/` returns HTML;
    - `curl -s -X POST -d c=v http://sports-board.local/cmd`, then `curl -s "http://sports-board.local/log?since=0" | tail -5` shows the version lines;
    - `-d c=W` returns 400;
    - `-d "c=m roc=live_away"` shows the Amerks live screen on the panel, and `m live` returns to real data.
  - Rob opens the page on his phone once.
  - Leave a `/log` poll loop running for 1 h; then `S` shows min heap within 2 KB of before.
  - Safe mode: serial `P` twice to trigger the crash fallback, check the page loads and `s` works, then `x`/reboot to clear.
- [ ] **Step 6: Commit** "Firmware: web control page at http://sports-board.local (all serial commands except W/P/H)". Push `phase-1`, then tag `v0.3.0-beta.1` and push the tag. Check `/firmware/beta.json` shows `0.3.0-beta.1`.
  - The bench board runs `0.2.99-local`, so it takes `0.3.0-beta.1` on the next 03:00 window. That is the second OTA, proving the update path again.
  - After that, USB is unplugged for good.
- [ ] **Step 7:** Add to SPEC §7.6: "Web control: `http://sports-board.local` (LAN only), same commands as serial except `W`/`P`/`H`; console output mirrored (8 KB)". Commit.

### Then (from the OTA plan, renumbered)
- The rollback test moves to `v0.3.1-bad.1`, followed by a good `v0.3.1-beta.1`. Both are watched from the web console and the relay User-Agent, with no USB.
