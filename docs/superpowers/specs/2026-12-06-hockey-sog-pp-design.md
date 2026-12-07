# Hockey shots on goal + live power play (design, short)

**Approved by Rob, 2026-12-06** ("A, in the status line rotation"; "Yes, build it").

## Why
Rob wants more of the game on the hockey screens: shots on goal, and the power play / penalty kill with its time.

## What exists
- The `pp` field `{side, clock}`, the firmware PP/PK alternate line (`PP 1:32` YELLOW, `PK 0:48` RED, `POWER PLAY` / `PEN KILL` with no time) and the 2-px rails are specced (SPEC 5.2) and built.
- The relay always sends `pp: null`. SPEC 2 claimed the NHL landing has no power play. That is wrong: on 2026-12-06 the live landing carried `situation: {homeTeam: {abbrev, situationDescriptions:["PP"], strength:5}, awayTeam: {strength:4}, situationCode:"1451", timeRemaining:"02:00", secondsRemaining:120}`.
- Shots: the NHL landing has `homeTeam.sog` / `awayTeam.sog`. HockeyTech gc-clock (already fetched) has `GC.Clock.shots_on_goal {home:{"1":2,"2":11,...}, visiting:{...}}`.

## Design
- **Status line (featured hockey live screen):** period + clock 4 s, then a 2 s alternate. The alternate ROTATES through the lines that currently apply, in this order:
  1. PP/PK;
  2. our last scorer (60 s after the animation, as today);
  3. `SOG us-opp`.
  Today PP *replaces* the scorer; now they take turns.
  - `SOG 9-4`: B8 WHITE, centred, ours first.
  - Skip the SOG line when shots are unknown. Never show `SOG 0-0` from missing data; a real 0-0 at puck drop is fine only when the feed actually says 0.
- **Relay contract:** a new optional `sog: {us, opp} | null` on the hockey block. It is null or absent when unknown, and older boards ignore it.
- **Sabres PP (from the NHL landing `situation`):**
  - Both goalies in, from `situationCode` digits [awayGoalie, awaySkaters, homeSkaters, homeGoalie].
  - Skater counts differ (5v4, 5v3, 4v3): the side with more skaters is on the PP.
  - Clock: `timeRemaining` with a leading zero dropped ("02:00" becomes "2:00"); "" if absent.
  - Equal skaters (4-on-4) or a pulled goalie: `pp: null`, as SPEC 5.2 already says.
  - Only while live and not in intermission.
- **Sabres SOG:** `sog` of our side and the opponent's from the landing (current game only).
  - ESPN fallback path: `sog` null, unless the ESPN scoreboard carries shots. The builder checks; null is fine.
- **Amerks SOG:** the sum of the per-period values in `GC.Clock.shots_on_goal`, ours and theirs by home/visiting.
- **Amerks PP:** not built (my call). It would need extra HockeyTech calls (penalty list) against the agreed low call rate, and home-game data refreshes only every 5 min, so a PP clock would be badly stale.
- **amerks.com web fallback:** `sog` null.
- **Mockup:** a new pixel-exact `hk_sog` frame in tools/mockups/render.py, with an expected frame for the native tests.

## Non-goals
- No Amerks power play.
- No infraction names.
- No local clock ticking.
- No layout change to the scores.

## Constraints
- HockeyTech: no new calls.
- Key handling unchanged.
- Bold display style (B8, no 1-px strokes).
- No push, deploy or flash without Rob's OK.
