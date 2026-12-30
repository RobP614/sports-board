#pragma once
// Which command lines the web page (POST /cmd) may run. The same commands as serial, except W (erase WiFi), Y (unlock
// the Amerks) and the dev fault injectors P/H/J (K, the stolen-OE panel fault, is allowed: the health check fixes it in
// ~2 s). Portable (no Arduino), unit-tested natively.
#include <stddef.h>

constexpr size_t WEB_CMD_MAX = 127;   // pollSerial's line buffer is 128 bytes with the NUL

// True if `line` (len bytes, no terminator needed) is 1..WEB_CMD_MAX printable ASCII characters and is either one
// allowed single-key command or a line command (m / a / u / D / I followed by a space, or "u!").
bool webCmdAllowed(const char *line, size_t len);

// May this request run a command? `origin` and `host` are its headers. Browsers name the page that sends a POST in Origin:
// only the board's own page may, so another website open on the same WiFi cannot. No Origin = not a browser (curl): fine.
bool webCmdOriginAllowed(const char *origin, const char *host);
