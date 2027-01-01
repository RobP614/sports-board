#include "model/web_cmd.h"

#include <string.h>
#include <strings.h>

static const char SINGLE_KEYS[] = "sSvrEdnptw+-cCxhikKA";   // handleChar commands the page may send
static const char LINE_CMDS[] = "mauDIN";                 // handleLine commands

bool webCmdAllowed(const char *line, size_t len) {
  if (!line || len == 0 || len > WEB_CMD_MAX) return false;
  for (size_t i = 0; i < len; i++)
    if (line[i] < 32 || line[i] > 126) return false;   // control chars, NUL, non-ASCII
  const char c = line[0];
  const bool isLine = strchr(LINE_CMDS, c) != nullptr;
  if (len == 1) return isLine || strchr(SINGLE_KEYS, c) != nullptr;
  return isLine && (line[1] == ' ' || (c == 'u' && line[1] == '!'));
}

bool webCmdOriginAllowed(const char *origin, const char *host) {
  if (!origin || !origin[0]) return true;
  static const char HTTP[] = "http://";
  if (!host || !host[0] || strncmp(origin, HTTP, sizeof HTTP - 1)) return false;
  return !strcasecmp(origin + sizeof HTTP - 1, host);
}
