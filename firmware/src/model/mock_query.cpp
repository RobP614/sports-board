#include "mock_query.h"

#include <stdio.h>
#include <string.h>

#include "team_map.h"

bool mockCaseNameValid(const char *n) {
  if (!n || !*n || strlen(n) > 32) return false;
  for (; *n; n++)
    if (!((*n >= 'a' && *n <= 'z') || (*n >= '0' && *n <= '9') || *n == '-' || *n == '_')) return false;
  return true;
}

bool mockQueryParse(const char *args, char *buf, size_t n) {
  if (buf && n) buf[0] = 0;
  if (!args || !buf || n == 0) return false;
  TeamList teams;
  char val[MAX_TEAMS][33];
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
    Team team = Team::Bills;   // a bare name is a Bills case
    const char *name = tok;
    if (eq) {
      *eq = 0;
      name = eq + 1;
      team = teamById(tok);
    } else {
      bare = true;
    }
    if (!mockCaseNameValid(name)) return false;
    teams.add(team);
    const int i = teams.indexOf(team);
    if (i < 0) return false;   // unknown, or no room
    strcpy(val[i], name);
  }
  if (tokens == 0 || (bare && tokens > 1)) return false;
  size_t w = 0;
  const auto put = [&](const char *sep, const char *s) {
    if (w < n) w += (size_t)snprintf(buf + w, n - w, "%s%s", sep, s);
  };
  for (int i = 0; i < teams.n; i++) put(i ? "," : "teams=", catalog(teams.t[i]).id);
  for (int i = 0; i < teams.n; i++) put(i ? "," : "&cases=", val[i]);
  if (w >= n) {
    buf[0] = 0;
    return false;
  }
  return true;
}
