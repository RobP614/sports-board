#!/usr/bin/env bash
# Record live NHL API responses for a game so the relay can be tested against real data.
# Usage: nhl_live.sh [--once] <gameId> <outdir>
set -u
ONCE=0
if [ "${1:-}" = "--once" ]; then ONCE=1; shift; fi
if [ $# -ne 2 ]; then echo "usage: $0 [--once] <gameId> <outdir>" >&2; exit 2; fi
GID="$1"; OUT="$2"
BASE="https://api-web.nhle.com/v1"
UA="sports-board-capture/0.1"
mkdir -p "$OUT"

fetch() { curl -sL --compressed --max-time 15 -A "$UA" "$1"; }
stamp() { date -u +%Y%m%dT%H%M%SZ; }
log() { echo "$(date -u +%H:%M:%SZ) $*"; }

# save <url> <outfile>; prints nothing, returns 1 if body not valid JSON
save() {
  local body; body="$(fetch "$1")"
  if printf '%s' "$body" | jq -e . >/dev/null 2>&1; then
    printf '%s\n' "$body" > "$2"
  else
    log "WARN: invalid JSON from $1, skipped $(basename "$2")"
    return 1
  fi
}

capture() { # capture <with_pbp 0|1>
  local ts; ts="$(stamp)"
  save "$BASE/gamecenter/$GID/landing" "$OUT/$ts-landing.json"
  save "$BASE/score/now" "$OUT/$ts-score-now.json"
  [ "$1" = 1 ] && save "$BASE/gamecenter/$GID/play-by-play" "$OUT/$ts-pbp.json"
  return 0
}

status_line() { # reads landing JSON on $1
  printf '%s' "$1" | jq -r '"\(.gameState) period=\(.periodDescriptor.number // "-") clock=\(.clock.timeRemaining // "-") score=\(.awayTeam.abbrev // "?") \(.awayTeam.score // 0)-\(.homeTeam.score // 0) \(.homeTeam.abbrev // "?") inIntermission=\(.clock.inIntermission // "-") situation=\((.situation // {}) | keys | join(","))"' 2>/dev/null
}

# Waiting phase
while :; do
  L="$(fetch "$BASE/gamecenter/$GID/landing")"
  STATE="$(printf '%s' "$L" | jq -r '.gameState // empty' 2>/dev/null)"
  if [ -z "$STATE" ]; then
    log "WARN: could not read gameState for $GID"
    [ $ONCE = 1 ] && exit 1
    sleep 60; continue
  fi
  [ "$STATE" != FUT ] && break
  START="$(printf '%s' "$L" | jq -r '.startTimeUTC // empty')"
  S_EPOCH="$(date -j -u -f '%Y-%m-%dT%H:%M:%SZ' "$START" +%s 2>/dev/null || date -u -d "$START" +%s 2>/dev/null || echo 0)"
  NOW="$(date -u +%s)"
  if [ "$S_EPOCH" -gt 0 ] && [ $((S_EPOCH - NOW)) -gt 172800 ]; then
    echo "ERROR: game $GID starts at $START, more than 48 h away" >&2; exit 1
  fi
  log "FUT waiting, start $START ($(( (S_EPOCH - NOW) / 60 )) min away)"
  [ $ONCE = 1 ] && exit 0
  sleep 600
done

# Capture phase
T0="$(date -u +%s)"; N=0
while :; do
  L="$(fetch "$BASE/gamecenter/$GID/landing")"
  STATE="$(printf '%s' "$L" | jq -r '.gameState // empty' 2>/dev/null)"
  if [ -n "$STATE" ]; then log "$(status_line "$L")"; else log "WARN: landing unreadable"; fi
  if [ "$STATE" = OFF ]; then
    capture 1; log "OFF reached, final capture saved"; exit 0
  fi
  PBP=0; [ $((N % 5)) -eq 4 ] && PBP=1
  capture $PBP
  N=$((N + 1))
  [ $ONCE = 1 ] && exit 0
  if [ $(( $(date -u +%s) - T0 )) -ge 21600 ]; then log "6 h capture limit reached"; exit 0; fi
  sleep 60
done
