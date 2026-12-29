#include "model/web_cmd.h"

#include <string.h>

static const char SINGLE_KEYS[] = "sSvrEdnptw+-cCxhikK";   // handleChar commands the page may send
static const char LINE_CMDS[] = "mauDI";                 // handleLine commands

bool webCmdAllowed(const char *line, size_t len) {
  if (!line || len == 0 || len > WEB_CMD_MAX) return false;
  for (size_t i = 0; i < len; i++)
    if (line[i] < 32 || line[i] > 126) return false;   // control chars, NUL, non-ASCII
  const char c = line[0];
  const bool isLine = strchr(LINE_CMDS, c) != nullptr;
  if (len == 1) return isLine || strchr(SINGLE_KEYS, c) != nullptr;
  return isLine && (line[1] == ' ' || (c == 'u' && line[1] == '!'));
}
