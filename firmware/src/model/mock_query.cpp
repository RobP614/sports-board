#include "mock_query.h"

#include <stdio.h>
#include <string.h>

bool mockCaseNameValid(const char *n) {
  if (!n || !*n || strlen(n) > 32) return false;
  for (; *n; n++)
    if (!((*n >= 'a' && *n <= 'z') || (*n >= '0' && *n <= '9') || *n == '-' || *n == '_')) return false;
  return true;
}

bool mockQueryParse(const char *args, char *buf, size_t n) {
  if (buf && n) buf[0] = 0;
  if (!args || !buf || n == 0) return false;
  char val[3][40] = {"none", "none", "none"};   // bills, sabres, roc
  static const char *const teams[3] = {"bills", "sabres", "roc"};
  int tokens = 0;
  bool bare = false;
  const char *p = args;
  while (*p) {
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) break;
    const char *e = p;
    while (*e && *e != ' ' && *e != '\t') e++;
    char tok[80];
    size_t len = (size_t)(e - p);
    if (len >= sizeof tok) return false;
    memcpy(tok, p, len);
    tok[len] = 0;
    p = e;
    tokens++;
    char *eq = strchr(tok, '=');
    int team = 0;   // a bare name is a Bills case
    const char *name = tok;
    if (eq) {
      *eq = 0;
      name = eq + 1;
      team = -1;
      for (int i = 0; i < 3; i++)
        if (!strcmp(tok, teams[i])) team = i;
      if (team < 0) return false;
    } else {
      bare = true;
    }
    if (!mockCaseNameValid(name)) return false;
    strcpy(val[team], name);
  }
  if (tokens == 0 || (bare && tokens > 1)) return false;
  int w = snprintf(buf, n, "bills=%s&sabres=%s&roc=%s", val[0], val[1], val[2]);
  if (w < 0 || (size_t)w >= n) {
    buf[0] = 0;
    return false;
  }
  return true;
}
