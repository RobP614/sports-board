#!/usr/bin/env bash
# Record HockeyTech (AHL) responses for the Amerks so the relay can be planned and tested against real data.
# The key is read from the terminal without echo, kept only in this process, and scrubbed from every saved file.
# Usage:
#   ahl_capture.sh <outdir>                 snapshot: scorebar, schedule, bootstrap, teams, recent Amerks games
#   ahl_capture.sh --live <gameId> <outdir> one capture a minute until the game is final (max 4 h)
set -u
LIVE=""
if [ "${1:-}" = "--live" ]; then LIVE="${2:-}"; [ -n "$LIVE" ] || { echo "usage: $0 [--live <gameId>] <outdir>" >&2; exit 2; }; shift 2; fi
if [ $# -ne 1 ]; then
  echo "usage: $0 [--live <gameId>] <outdir>" >&2; exit 2
fi
OUT="$1"
TEAM=323   # Rochester Americans
SEASON=94  # 2026-27 regular season (bootstrap season=latest confirms)
BASE="https://lscluster.hockeytech.com/feed/index.php"
UA="sports-board-capture/0.1"

printf 'HockeyTech key (input hidden): ' >&2
IFS= read -rs HT_KEY; echo >&2
[ -n "$HT_KEY" ] || { echo "no key entered" >&2; exit 2; }
export HT_KEY
mkdir -p "$OUT"

log() { echo "$(date -u +%H:%M:%SZ) $*"; }
stamp() { date -u +%Y%m%dT%H%M%SZ; }
common="client_code=ahl&site_id=3&league_id=4&lang=en&lang_code=en"

# save <query-without-key> <outfile-base>: strips a JSONP "( ... )" wrapper, writes .json if valid JSON, else .txt
save() {
  local body; body="$(curl -sL --compressed --max-time 20 -A "$UA" "$BASE?$1&$common&key=$HT_KEY")"
  body="$(printf '%s' "$body" | perl -0pe 's/^\s*\(//; s/\)\s*;?\s*$//')"
  body="$(printf '%s' "$body" | KEY="$HT_KEY" perl -0pe 's/\Q$ENV{KEY}\E/REDACTED/g')"
  if printf '%s' "$body" | jq -e . >/dev/null 2>&1; then
    printf '%s' "$body" | jq . > "$2.json"
  else
    printf '%s\n' "$body" > "$2.txt"; log "WARN: not JSON: $(basename "$2") (saved as .txt)"
  fi
}

amerks_ids() { # game ids involving TEAM from a scorebar file, any shape
  jq -r --arg t "$TEAM" '[.. | objects | select((.HomeID? // "" | tostring) == $t or (.VisitorID? // "" | tostring) == $t) | (.ID // .game_id // empty | tostring)] | unique | .[]' "$1" 2>/dev/null
}

game_tabs() { # game_tabs <gid> <prefix>
  for tab in gamesummary pxpverbose clock preview; do save "feed=gc&tab=$tab&game_id=$1&fmt=json" "$2-gc-$tab"; done
  save "feed=statviewfeed&view=gameSummary&game_id=$1" "$2-statview-gameSummary"
}

scrub_check() {
  if grep -rlF -- "$HT_KEY" "$OUT" >/dev/null 2>&1; then
    echo "ERROR: key found in output; deleting $OUT" >&2; rm -rf "$OUT"; exit 1
  fi
}

if [ -z "$LIVE" ]; then
  save "feed=modulekit&view=scorebar&numberofdaysahead=7&numberofdaysback=7&limit=1000&fmt=json" "$OUT/scorebar"
  save "feed=statviewfeed&view=schedule&team=$TEAM&season=$SEASON&month=-1&location=homeaway&conference_id=-1&division_id=-1" "$OUT/schedule-$TEAM"
  save "feed=statviewfeed&view=bootstrap&season=latest&pageName=scorebar" "$OUT/bootstrap"
  save "feed=modulekit&view=teamsbyseason&season_id=$SEASON&fmt=json" "$OUT/teams"
  save "feed=modulekit&view=statviewtype&type=standings&stat=conference&season_id=$SEASON&fmt=json" "$OUT/standings"
  n=0
  for gid in $(amerks_ids "$OUT/scorebar.json"); do game_tabs "$gid" "$OUT/game-$gid"; n=$((n+1)); done
  scrub_check
  log "done: $n Amerks games, files in $OUT"; ls -1 "$OUT"
  exit 0
fi

D="$OUT/live-$LIVE"; mkdir -p "$D"; END=$(( $(date +%s) + 4*3600 ))
while [ "$(date +%s)" -lt "$END" ]; do
  ts="$(stamp)"
  save "feed=modulekit&view=scorebar&numberofdaysahead=0&numberofdaysback=0&limit=100&fmt=json" "$D/$ts-scorebar"
  for tab in clock gamesummary pxpverbose; do save "feed=gc&tab=$tab&game_id=$LIVE&fmt=json" "$D/$ts-gc-$tab"; done
  scrub_check
  st="$(jq -r --arg g "$LIVE" '[.. | objects | select((.ID? // "" | tostring) == $g)][0] | "\(.GameStatusString // .GameStatus // "?") per=\(.Period // "?") clock=\(.GameClock // "?") \(.VisitorCode // "?") \(.VisitorGoals // "?")-\(.HomeGoals // "?") \(.HomeCode // "?")"' "$D/$ts-scorebar.json" 2>/dev/null)"
  log "$st"
  case "$st" in Final*|FINAL*) log "final; stopping"; break;; esac
  sleep 60
done
