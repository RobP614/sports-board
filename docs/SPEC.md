# Sports Board — Specification

Source of truth. Status: design only (no firmware or relay code yet). Decisions by Rob on 2026-12-05 are
folded in; rejected options are not listed. Draft pixel mockups: `assets/mockups/` (see §5).
Source material: `docs/data-sources.md`, `fixtures/`. Reference for everything not restated here: the Bills repo
(`/Users/robphillips/Documents/Bills`, read-only) and its `docs/SPEC.md`.

## 1. Goal
A 64x32 LED board that follows up to six teams picked on its settings page: the **Buffalo Bills
(NFL)**, any NHL team and, where unlocked (§9), the **Rochester Americans (AHL)**. Shows live score, period/quarter, clock and key state; celebrates our scores;
shows the next game when idle. One game on screen at a time, full size. Plug in, join WiFi once, no maintenance.

## 2. Architecture
```
ESPN NFL ──┐
NHL api-web ┼─► Cloudflare Worker "relay" (Workers Paid) ─► GET /board (~1.1 KB JSON) ─► board
ESPN NHL (fallback)                              └──► GET /firmware/:channel.json (OTA manifest)
HockeyTech (AHL, key = Worker secret) / amerks.com HTML (fallback)
GitHub Releases ─► firmware .bin (GitHub Actions on tag) ─► board OTA (nightly)
```
- **Separate project.** New git repo, new Cloudflare Worker, new GitHub repo, all distinct from Bills. Names approved
  (public GitHub `sports-board`, Worker `sports-board-relay`), created at the start of phase 1. Never reuse
  `bills-board-relay`, Bills GitHub releases, or Bills `beta`/`stable` channels. The Bills board keeps running untouched.
- The relay normalizes, ranks and sets the poll rate. The board owns pixels, timing and rotation.
- One TLS handshake per poll (the expensive part on an ESP32), one atomic snapshot, one `poll` value.
- Reuse map: relay (routing, CORS, never-5xx, firmware manifest, `colors.ts` tuner, ESPN NFL fetch + `map.ts` as the
  `bills` block, vitest fixture pattern); firmware platform (HUB75, WiFiManager, NTP, brightness, OTA, rollback, watchdog,
  safe mode, soak stats, partitions, CI) and renderer (`Frame`, fonts, RLE animation player, Bills screens) are copied from
  Bills. New: composer, hockey sources, `HockeyState`, `TeamStyle`, and the **Director** (phases -> playlist -> card), pure
  C++ with injected time so §4 becomes host unit tests that replay scripted evenings.

## 3. Hardware
Same as the Bills board; Rob has the parts.
- Controller: Waveshare ESP32-S3-RGB-Matrix (ESP32-S3-WROOM-2, N32R16: 32 MB flash, 16 MB PSRAM), on the panel's HUB75 IN header.
- Panel: Waveshare RGB-Matrix-P4-64x32, 1/16 scan. Text upright with panel power cables at the bottom.
- Power: 5 V 3 A USB-C into POWER. **Brightness cap 90/255** (Waveshare demo value; no USB meter yet, so do not raise
  without measuring). Default day = 81 (90% of the cap), default night = 30 (33%); both are settings (8.7).
- Pin map: copy from Bills `firmware/include/pins.h` (source recorded there: Waveshare official demo, repo
  `waveshareteam/ESP32-S3-RGB-Matrix`, commit `6e92fbe4f982d078150fa901fcc48e3f19b59313`,
  `example/arduino_v3.3.7/01_SimpleTestShapes/platforms/esp32s3/esp32s3-default-pins.hpp`; FM6126A driver, E = GPIO 9,
  clkphase false). Keep that citation in the new `pins.h`.
- Speaker (optional, plugged into the controller): ES8311 codec (I2C SDA 47, SCL 48; I2S BCLK 43, LRCK 38, DOUT 21, MCLK 12)
  and NS4150B amplifier (enable GPIO 11, active high, pulled down), from the same repo's `09_Music_Player`. GPIO 43 is also
  UART0 TX after a reset: the firmware disconnects UART0 from it at boot (the console is USB).
- One unit: Rob's new controller + panel (not the Bills dev board). It runs the `beta` channel through build and soak,
  then is rebuilt for `stable` at the end of phase 6 (Rob, 2026-12-05).

## 4. Data sources
Details, endpoints and field notes: `docs/data-sources.md`. Fixtures: `fixtures/`.

**Bills:** ESPN NFL exactly as Bills SPEC §3/§4; the output is the `bills` block, the Bills `/bills` v1 object plus the
additive fields in §7.1.1 (optional `brk`).

**Sabres:** primary `api-web.nhle.com` (follow redirects, gzip): `club-schedule-season/BUF/now` (schedule, next game),
`gamecenter/{id}/landing` (score, clock, period, goals, scorer names, `clock.inIntermission`, shots on goal
`homeTeam.sog` / `awayTeam.sog`, and the power play: `situation` has `situationCode`, `timeRemaining`; confirmed live
2026-12-06), so play-by-play (~125 KB) is not needed. Fallback: ESPN NHL scoreboard
for score, period, clock, break and final only (no `pp`, no `who`). Team and opponent colors come from **static tables in
the relay** (32 NHL, 32 AHL), each run through the Bills `opponentColors()` tuner; the NHL API has none and ESPN is not relied on.

**Amerks (AHL):** ESPN does not cover the AHL. Primary: the **HockeyTech / LeagueStat** feed behind theahl.com, using a
key supplied by Rob. The key is stored **only as a Cloudflare Worker secret** (`wrangler secret put`), never in the repo,
fixtures, docs, logs, CI or firmware. Poll rate is low (§7.3).
- **Data licensing note.** theahl.com Terms of Use bar automated access ("page-scrape", "robot", "spider", automatic
  devices) without written consent; HockeyTech has no public developer program and the site key can be rotated without
  notice. Rob accepted this for personal, two-person use on 2026-12-05. Do not widen use (no third-party users, no public
  endpoint promotion, no commercial use). If asked to stop, switch to the fallback.
- Fallback: the amerks.com `/games` page (server-rendered last game + next 5; opponent, Home/Away, date, time ET). Gives
  next/last game and final only: `detail:false`, no record, no live score. Fragile HTML; strict parse, last-good on any surprise.
- If both fail, the block is served from last-good and the board still shows the last-good next game.

## 5. Screens
Pixel-exact drafts: `assets/mockups/raw/*.png|gif` (1 px = 1 LED); `led/` has 10x previews and `sheet.png` the overview.
Bills screens are reused and live in `assets/mockups/raw/bills/` (reference copies; Bills additions below). Regenerate with
`python3 -B tools/mockups/hockey.py` (uses Pillow, `/usr/bin/python3` on Rob's Mac); verify with `check_bold.py`.
Drafts for deciding, not final art; colors have not been seen on the real panel.

**Bold style (carried over):** nothing is a single pixel; lit strokes >= 2 px; B8 (5x8) and B12 (7x12); no `&` (write AND).
Coordinates: inclusive pixel ranges, origin top-left. B8 widths: I 4, M/W 7, N/Q/T/Y 6, `:` 2, `-` 4, space 3, 1 px
spacing. Usable line width 62 px (x1-x62). Header bars are drawn at 35%.

| Screen | File(s) in `assets/mockups/raw/` |
|---|---|
| Hockey live, Sabres / Amerks | `hk_live_sabres.png`, `hk_live_amerks.png`, `hk_live_amerks_worst.png`, `hk_live_amerks_2digit.png` (Bills ref: `bills_live_ref.png`) |
| Power play (us) clock / alternate / no time | `hk_pp_us_clock.png`, `hk_pp_us_alt.png`, `hk_pp_noclock.png` |
| Penalty kill (Amerks) / Amerks power play | `hk_pk_alt.png`, `hk_pp_amerks_alt.png` |
| Shots on goal line | `hk_sog.png` |
| Intermission | `hk_int_end.png`, `hk_int_clock.png` |
| Overtime / shootout | `hk_ot.png`, `hk_shootout.png` |
| Scorer tail (normal / long) | `hk_scorer.png`, `hk_scorer_long.png` |
| Opponent goal line | `hk_opp_goal.png` |
| Final: status A / W / L / OTL | `hk_final_a.png`, `hk_final_w.png`, `hk_final_l.png`, `hk_final_otl.png` |
| Next game: Sabres, worst-case width, Amerks away / home | `hk_next_sabres.png`, `hk_next_sabres_worst.png`, `hk_next_amerks_away.png`, `hk_next_amerks_home.png` |
| Game day (hockey) | `hk_gameday_sabres.png` |
| Amerks at-game card; away with no live feed | `roc_at_game.png`, `roc_away_nofeed.png` |
| Clock cards | `clock_sabres.png`, `clock_amerks.png`, `clock_bills_ref.png`; no teams picked: `clock_none.png` |
| Every catalog team | `assets/mockups/teams/` (from `team_sheet.py`) |
| Goal animations | `goal_sabres.gif`, `goal_amerks.gif` |
| Win animations | `win_sabres.gif`, `win_amerks.gif` |
| System | `sys_wifi.png` (`JOIN WIFI`, SSID `SPORTS-BOARD`), `sys_safe.png`; NO INTERNET and UPDATING as Bills |
| Address (9) | `sys_address.png`, `sys_address_long.png`, `sys_address_nowifi.png` |
| Deferred, not in v1 | `card_lineup.png`, `card_scores.png` |

**Bills stoppage labels** (`raw/bills/live_brk_{tv,to_buf,to_opp,2min,end1}.png`, from `render.py live_brk`, ported from
the Bills repo's `breaks.py`): on the featured live screen, while the relay sends `brk`, the status line alternates the
clock line 4 s (`LIVE_CLOCK_MS`) with a label frame 3 s (`LIVE_BRK_MS`) instead of the down line. The label frame is the live
screen with y23-31 replaced: `TV BREAK` WHITE on a DGRAY bar; `TIMEOUT` WHITE on the calling team's header bar colour at 35%
(BUF blue, or the opponent bar as the header draws it); `2 MIN WARN` YELLOW, no bar; `END 1ST` / `END 3RD` / `END 4TH`
YELLOW, no bar (from `end1` / `end3` / `end4`). Live status line priority: halftime > stale (clock hidden) > red zone >
stoppage label > clock / down line. Peeks stay stills (no label).

### 5.1 Team identity
Labels, colors, piping and names come from the team catalog (7.7); the board draws every team with the same code. The three
hand-tuned originals:

| Team | Label | Bar base (at 35%) | Lettering | Live-header piping | Animation colors |
|---|---|---|---|---|---|
| Bills | `BUF` | BLUE 0,72,235 -> 0,25,82 | WHITE | timeout dots (existing) | RED / BLUE |
| Sabres | `BUF` | **SNAVY 0,45,200** -> 0,16,70 | **SGOLD 255,180,0** | one gold 2-px stripe x28-29, y0-9 | SGOLD / BLUE |
| Amerks | `ROC` | RED 235,20,45 -> 82,7,16 | WHITE | white stripe x25-26, blue stripe x28-29, y0-9 | RED / WHITE / BLUE |

- Sabres = **gold `BUF` on navy**. Two blues at 35% will not reliably differ on LEDs, so identity rests on the gold
  lettering and stripe. SGOLD must be told apart from YELLOW (255,205,0) and AMBER (255,130,0) on the panel; fallback SGOLD = YELLOW.
- Blue lettering on black uses BLUE 0,72,235; SNAVY is for bars only. We are always on the left. Opponent lettering white. No logos.

### 5.2 Hockey live (`hk_live_*`)
```
y0-9    header   left bar x0-31 (team 35%), right bar x32-63 (opp.bg 35%)
                 our label B8 at (2,1) in team lettering; opponent abbr B8 at (34,1) WHITE; piping per 5.1
y11-22  scores   B12 WHITE centered on x16 (us) and x48 (opp)
y24-31  status   period B8 YELLOW at (1,24); clock B8 WHITE right-aligned to x62 (Sabres only; the Amerks row is different, below)
```
Period text `1ST 2ND 3RD OT 2OT SO`. Status alternation on the featured screen: period + clock 4 s, then an alternate line
2 s. While a power play or penalty kill applies, its line takes the alternate every cycle and the scorer and SOG lines are
suspended (Rob 2026-12-06). Otherwise the alternate ROTATES through the lines that currently apply: the scorer of our last
goal (for 30 s after its animation, `HK_SCORER_WINDOW_MS`; Rob 2026-12-06), then shots on goal by team (`raw/hk_sog.png`, Rob 2026-12-06): each team's count
B8 WHITE centered under its score column (x16 us, x48 opponent, the screen's left/right order) and `SOG` B8 GRAY centered
on x32, so `25 SOG 19` keeps a 2 px gap each side. Each cycle (6 s) shows the next applicable line, so neither starves;
with none applicable the clock stays. (The Amerks have no SOG entry in the rotation: their shots are always on the row, see below.) The opponent-goal line (below) outranks all of these. The SOG line is skipped when
the relay sends no `sog` (unknown): `0 SOG 0` is never drawn for missing data. The clock is the relay's string, refreshed each poll
(no local ticking in v1).

**Power play / penalty kill:**
| | Rail (2 px, y11-22) | Alternate line (centered, y24) |
|---|---|---|
| We are on the PP | x0-1 YELLOW | `PP 1:32` YELLOW |
| Opponent on the PP | x62-63 RED | `PK 0:48` RED |
| Time unknown | same rails | `POWER PLAY` YELLOW / `PEN KILL` RED |
4-on-4 and pulled-goalie situations show nothing. No infraction names in v1.

**Amerks live status row (Rob 2026-12-11; `raw/hk_live_amerks.png`, `hk_live_amerks_worst.png`, `hk_live_amerks_2digit.png`, `hk_ot.png`):**
never the clock. HockeyTech's gc-clock `game_clock` changes only at whistles and goals, so a running clock would often be
minutes stale. The relay still sends `clock` (the inferred power play below uses it); the board does not draw it for the
Amerks. Instead:
```
y11-22  middle   the period B8 YELLOW centered on x32, y13-20 (vertically centered on the B12 scores; scores unchanged)
y24-31  bottom   our shots B8 WHITE centered x16, `SOG` B8 GRAY centered x32, their shots B8 WHITE centered x48
                 (the SOG line above, the screen's left/right order): `24 SOG 17`; `38 SOG 41` is the widest case
```
- Shots unknown (relay sends no `sog`): the bottom row is blank; the period stays between the scores.
- Collision guard: the period must keep at least 2 blank columns to both B12 score boxes. A two-digit score against a
  3-character period (`3RD`, `10-2`) fails that, so the period moves back to the bottom row at x1 (YELLOW) and the
  shots are not drawn (`raw/hk_live_amerks_2digit.png`). `OT` (12 px) still fits beside a two-digit score.
- Alternate rotation: SOG is not in the Amerks rotation. A PP/PK takes the bottom row for its 2 s every cycle; with no PP the
  scorer of our last goal (30 s) takes it; the opponent-goal line outranks both. With nothing to show
  the row stays on the period + shots screen. Only the bottom row alternates: the period stays between the scores
  during every alternate line (PP/PK, scorer, opponent goal, the goal-animation tail; `raw/hk_pp_amerks_alt.png`,
  `hk_pk_alt.png`). With a two-digit score the period is on the bottom row (the fallback), so an alternate replaces it there.
- The shootout (`SO`) is unchanged. The intermission screens are unchanged: the relay sends no Amerks intermission
  time (`clock` is `""` in a break), so the Amerks break shows `END 1ST`, never `INT` + a time.
- The Sabres are unchanged: period + clock, and SOG stays in their rotation.

**Amerks inferred power play (Rob 2026-12-11; away games only, from `ppc`, 7.2):** the feed has no live power play, only
running counts, so the board infers one (`model/ahl_pp.h`, stepped every loop on the kept Amerks block) and shows it with
the PP/PK rails and the alternate line above **with no time** (`POWER PLAY` YELLOW / `PEN KILL` RED), taking the alternate
every cycle as for the Sabres. Rules:
- **Baseline silently** (never a power play) on the first sample (also after a reboot), a new game (opponent or home/away
  change; a new game also passes pre/post), a period change, and `ppc` coming back after null or a break.
- **Start:** our opportunity count rises -> `POWER PLAY`; theirs -> `PEN KILL`. Both in one sample (coincidental minors,
  or even strength) -> nothing. An opportunity seen together with that side's PP goal in one sample -> nothing (already over).
- **End at the first of:** (a) the PP team's PP-goal count rises (a shorthanded goal does not end it); (b) the other side's
  opportunity count rises (-> nothing, not a new PP); (c) 2:00 of game clock since the trigger sample's `clock`
  (`AHL_PP_GAME_S`; the clock is stale, so this is a safe lower bound; no clock, no check); (d) a period change;
  (e) 3.5 min of wall time since the trigger (`AHL_PP_WALL_MS`); (f) the game leaving live play (break, final, shootout,
  `ppc` null).
- The same side's count rising again during its power play (a second minor) restarts (c) and (e) from that sample.
- **Decreases** (scorer corrections) are ignored: re-baseline. A power play whose own opportunity count falls ends.
- **Limits:** no time is shown; majors and double minors clear at 2:00 like any minor; a penalty that carries over a
  period end is not shown in the next period; away games only (home games refresh every 5 min and carry no `ppc`).

**Intermission, OT, shootout:** `END 1ST` YELLOW centered 2 s, then `INT` YELLOW (x1) + `12:45` WHITE right-aligned 2 s
if the feed gives intermission time, then the **period summary** (Rob 2026-12-06, table layout and timings revised the same day), two
frames of 4 s each, repeating the cycle (2 + 2 + 4 + 4 = 12 s, the whole break slot of 8.3; `HK_INT_END_MS`,
`HK_INT_CLOCK_MS`, `HK_INT_SUM_MS`). The cycle is timed from the start of the card's slot (Rob 2026-12-06), so it opens at
`END` every time the hockey card comes on screen, never mid-table: a held card (one live game in a break with no other
card) keeps its slot; another card, an animation, or the game going into its break starts a new one. Each frame is a two-team table on black, ours on the first row:
```
y0-9    header   scope B8 YELLOW at (2,1): 1ST / 2ND / 3RD / OT (frame P) or GAME (frame G)
                 column heads B8 GRAY: G right-aligned to x40, SOG right-aligned to x62
y11-20  us       team bar x0-20 at 35% (as the live header), our label centered on the bar (x2) in team lettering
                 (Sabres: navy bar, gold BUF; Amerks: red bar, white ROC); numbers B8 WHITE right-aligned to x40 / x62
y22-31  opponent opp.bg bar x0-20 at 35% (the live header's opponent bar), abbreviation WHITE; numbers as above
```
Frame P (`raw/hk_sum_period.png`): `2ND`, G 1-0, SOG 12-8, that period only (`perSum`, 3RD shows in the break before OT).
Frame G (`raw/hk_sum_game.png`, Amerks `raw/hk_sum_game_roc.png`): `GAME`, the game score so far and the game `sog`.
**Collapse rule:** a column with no data is never drawn and never shows 0. With one known column it moves to x62 under its
full name: no `perSum.sog` makes frame P `2ND` + `GOALS` with the goals at x62 (`raw/hk_sum_period_goals.png`; always the
Sabres: the NHL landing has no per-period shots); no `sog` makes frame G `GAME` + `GOALS` the same way; `perSum` shots without
goals make frame P `2ND` + `SOG`. No `perSum` goals or shots drops frame P; with neither `perSum` nor `sog` there are no summary
frames and the cycle is END + INT only, 4 s (the relay keeps `sog` between periods, `pp` stays null). A frame that drops out
shortens the cycle by its 4 s. OT = `OT` + clock (Amerks: `OT` only). Shootout: `SO` YELLOW + `1-0` WHITE as one centered group (us-opp);
big scores stay tied until the final; no goal animations in a shootout.

**Opponent goal:** no animation; status line `SEA GOAL` GRAY for 5 s, derived by the board from the opponent score rising.

### 5.3 Animations
Goal, ~6 s: (1) 8 x 70 ms diagonal 4-px team-color stripes; (2) 8 x 110 ms goal lamp: full-screen RED with `GOAL!` WHITE,
alternating with black and `GOAL!` in the team accent (B8 at 2x, 52 px, y8-23); (3) 12 x 130 ms team word B8 1x at y2
(`SABRES` / `AMERKS`) over `GOAL!` B8 2x at y13-28, colors swapping every 2 frames, 2x2 confetti; (4) tail 3 s (5 s if not
featured): live screen with the new score, status line = scorer's last name centered in team lettering color.
- **Scorer fit rule (board):** last name if <= 62 px; else the part after the last hyphen; else the normal period + clock line.
- **Relay strips characters B8 lacks** (apostrophes, periods) from `who` (`OCONNOR`).
Win, ~4.5 s: fireworks in team colors (12 x 80 ms), team word over `WIN!` B8 2x (12 x 130 ms), tail = final screen 2 s, record line (`W 15-9-3`), as the approved GIF.

### 5.4 Hockey final (`hk_final_*`)
Header as live; opponent bar dimmed to 30% after our win (Bills `WIN_OPP_DIM`); loser's score GRAY. Status A (4 s):
`FINAL` / `FINAL OT` / `FINAL SO` WHITE. Status B (3 s): `W 15-9-3` GREEN / `L 14-10-3` GRAY / `OTL 14-10-4` AMBER. Records
are W-L-OTL for both teams (AHL OT and SO losses combined). If line B is wider than 62 px, drop the prefix and show the record
alone in the same color. No record (amerks.com fallback): `WIN` / `LOSS` / `OT LOSS`.

### 5.5 Idle and shared cards
**Next game, hockey** (`hk_next_*`, `hk_gameday_sabres`): header split **x0-20 team / x21-63 opponent** (every NHL/AHL
abbreviation is 3 letters; `AT MTL` is 37 px), label at (2,1), `AT SEA` / `VS SEA` WHITE centered on x42; if a label is wider than
41 px drop `AT `/`VS `. A team whose abbreviation is wider than 17 px gets a wider bar, to `2 + width + 1`; the opponent's label
then centers in what is left (`(bar end + 1 + 63) / 2`) and drops `AT `/`VS ` when wider than `63 - bar end - 2`. y11-22 countdown exactly as Bills (`2 DAYS` B12 + B8 YELLOW; under 24 h B12 `5:14:09`). y24 bottom line,
3 s per step: Sabres `SUN 12/6` WHITE -> `8:00 PM` YELLOW; Amerks `FRI 12/11` -> `7:00 PM` -> `HOME`/`AWAY` WHITE; from 08:00 on
game day the day step becomes `GAME DAY` YELLOW. Bills next screen: the header (`BUF` | `VS CHI`) comes from `next.abbr` / `next.bg` (the last game's opponent stays in `opp` after a final; older relay without them: `opp.abbr` / `opp.bg`), and the split header is `BUF` at x2, `AT`/`VS` centered on the bar split (x = 32 - (w+1)/2, so x26) and the team abbreviation centered in x39-63 (`CHI` at x43; every NFL abbreviation fits, the widest `WSH` is 19 px, so nothing is dropped; the Bills Board's design, its commit 7e2bebb; mockups `next_game_vs_chi.png` / `next_game_at_wsh.png` in `raw/bills/`). The same layout does not fit hockey: `BUF`/`ROC` run to x18 and `AT`/`VS` centered on x21 would start at x15; the Bills GAME DAY screen uses a split header `BILLS` | `AT NE` (opponent bar; the label is centered on x48 and drops AT/VS when wider than 30 px; `BILLS` runs to x29, so the centered-VS layout above does not fit here), the countdown, and a y24 line alternating every 3 s between `GAME DAY` YELLOW and `HOME`/`AWAY` WHITE (24 of 31 `AT XXX` labels are too wide for the header), so the card names its team (2026-12-06, Rob).
**Playoff rounds** (2027-01-01; `next.round`, 7.1.1; mockups `next_game_round.png` / `gameday_round.png` in `raw/bills/`): the Bills next card takes the round, YELLOW, as a first y24 step (round -> day -> time -> TV, 4 x 3 s = its 12 s), and on game day the round reads instead of `GAME DAY`. For `SUPER BOWL` the game-day card has no `HOME`/`AWAY` step (neutral site): the round stays up. A name wider than 62 px is not drawn (the card is as without one). Not on live, final or the no-clock card. Both Bills cards step from the start of the card's slot, so each opens on its first step.

**Amerks at the game** (`roc_at_game`, `roc_away_nofeed`): header as next card (`ROC` | `VS BEL`), `HOME GAME` (or `AWAY GAME`)
WHITE y12-19, `UNDERWAY` YELLOW y22-29.

**Clock card:** the Bills off-season screen with a per-team top half: `GO BILLS` (existing); `GO SABRES` (GO SGOLD at x7, SABRES BLUE at
x23; divider x0-31 blue, x32-63 SGOLD); `GO AMERKS` (GO WHITE at x6, AMERKS RED at x22; divider x0-20 red, x21-42 white, x43-63 blue).
Time B12 white + B8 yellow AM/PM, bottom y29. Every other team: `GO <NAME>` centered, `GO` in catalog color `a` and the name in
`b` (swapped with `goSwap`), the divider split evenly into the team's 2 or 3 stripe colors. **No teams picked** (`clock_none`):
`SPORTS` YELLOW at y0 and `BOARD` WHITE at y9, centered, the time group bottom-aligned at y31.

**System:** WiFi setup `JOIN WIFI` / `SPORTS-` / `BOARD`; safe mode `SPORTS` / tri-color divider / `BOARD`; splash, NO INTERNET, UPDATING as Bills.

**Weather now** (`weather_*`; idle only, 8.2): icon at 2x at the left, temperature in B16 (B12 when wider than 23 px),
degree mark and a GRAY `F` when they fit. Bottom line, two pages of 4 s: page 1 `WIND 14 MPH` (word gaps 3 px so it fits
64 px; `WIND 100` when still too wide, `WIND --` unknown), page 2 `FEELS 17` when 3 or more from the temperature, else
`HUMID 71%`; with that unknown too, page 1 stays.

**Next 3 days** (`forecast*`): one row per day: day GRAY, icon, high WHITE, low TEAL (a wide low moves the high left; the
icon is left out if it would touch). Page 2 (4 s): rain icon (snow on a snow day) and the chance in WHITE, `--` unknown.
No chance known for any day: one page. Pages are timed from the card's slot start, so page 1 comes first. Icons:
`firmware/tools/gen_icons.py`; mockups `tools/mockups/weather.py`.

**Sun and moon** (`sun*`, `moon*`; idle only, 8.2): one card, two pages of 4 s, the sun first, both under a NAVY header
bar. Page 1: `SUN` in YELLOW; `RISE` (YELLOW) and `SET` (AMBER) at the left, the times in WHITE at the right (`7:46 AM`;
one that would touch its label is shortened to `10:46P`), `--` when there is no such event that day. Today's times; after
today's sunset, tomorrow's. Page 2: `MOON` in the moon color; an 18 px disc (lit side as seen from the north, unlit part
DGRAY), the lit percentage in WHITE and `WAXING` / `WANING` in GRAY. At 100 % one word, `FULL`, and at 0 % `NEW`.
Mockups `tools/mockups/weather.py`.

**Weather alert** (`alert_*`; 8.2, 8.3): 2 px rails down both edges in the level's color (warning
RED, watch AMBER, advisory YELLOW). Each alert has two pages of 4 s. Page 1: the event in up to three rows, centered
between the rails (58 px), the last row (`WARNING`, `WATCH`, `ADVISORY`) in the level's color; long words are shortened
(`T-STORM`, `TEMP`), and of more than three rows the first two and the last are kept. Page 2: `UNTIL` (GRAY), the time and
the day in WHITE: `TODAY`, else the weekday, else the date (`1/15`) when more than 6 days away; `FROM` and the start while
it is still ahead; without an end `UNTIL` / `FURTHER` / `NOTICE`. On the new-alert card the rails pulse once a second (full
for 0.6 s, then 35 %). Mockups `tools/mockups/weather.py`.

**Address** (`sys_address*`): title bar `SETUP AT`, then the board's IP in YELLOW split after its second dot (`192.168.` at y12,
the rest at y22); `NO WIFI` (y17) without an address. When it shows: 9.

## 6. Colors
Bills palette unchanged: BLUE 0,72,235 · RED 235,20,45 · WHITE 235,235,235 · YELLOW 255,205,0 · AMBER 255,130,0 · GRAY 150,150,150 ·
DGRAY 45,45,45 · GREEN 0,200,60 · BROWN 190,85,15 · TEAL 0,170,200 (forecast lows) · NAVY 10,30,90 and MOON
230,230,200 (sun and moon). New: **SGOLD 255,180,0**, **SNAVY 0,45,200**. Opponent bars from the relay's
static tables (LED-tuned hex); header bars drawn at 35%; abbreviations full-brightness white. No logos.

## 7. Relay contract — `GET /board`
### 7.1 Body
Size ~1.0-1.1 KB; budget 2 KB, asserted in relay tests.
```jsonc
{
  "v": 1,
  "ts": 1796590000,                       // relay time (clock fallback)
  "poll": 10,                             // seconds; min over the three blocks
  "order": ["roc", "bills", "sabres"],    // live-detail priority, highest first; fixed in v1
  "stale": true,                          // optional: whole body is last-good

  "bills": { /* the Bills /bills v1 object built by the copied map.ts, plus the §7.1.1 additions */ },

  "sabres": {
    "state": "in",                        // none | pre | in | post
    "detail": true,                       // false = no live detail: the board never shows a live screen
    "home": true,
    "us":  { "score": 3, "rec": "15-9-3" },          // rec "" if unknown
    "opp": { "abbr": "SEA", "score": 2, "bg": "99D9D9" },   // current game (in / post)
    "per": "2ND",                         // 1ST 2ND 3RD OT 2OT SO, "" otherwise
    "clock": "8:42",                      // time left in period; in a break: intermission time left or ""
    "brk": false,                         // intermission
    "pp": { "side": "us", "clock": "1:32" },         // null at even strength; side us|opp; clock "" if unknown
    "so": null,                           // shootout only: { "us": 1, "opp": 0 }
    "sog": { "us": 9, "opp": 4 },         // shots on goal, ours first (live, break, final); null (or absent) when unknown, never a made-up 0-0
    "perSum": null,                       // only while brk: { "per": "2ND", "goals": {us,opp}|null, "sog": {us,opp}|null }, null if unknown
    "ppc": null,                          // Amerks live away only: { "us": 6, "opp": 5, "usGoals": 0, "oppGoals": 1 } PP counts, else null
    "event": { "id": "2026020481-512", "type": "GOAL", "who": "THOMPSON" },   // GOAL | WIN | null (our team only)
    "fin": "",                            // post only: "" | "OT" | "SO"
    "endTs": 1796614800,                  // post only, optional: epoch s the game ended (never in the future); 8.5 hold
    "next": { "start": 1796605200, "day": "SUN 12/6", "time": "8:00 PM",
              "home": false, "abbr": "SEA", "bg": "99D9D9" },   // next not-started game, or null
    "poll": 10,
    "src": "nhl",                         // nhl | espn | ht | web
    "stale": true                         // optional: this block is last-good
  },

  "roc": { /* same shape as sabres; detail:false for home games */ }
}
```
- Missing or wrongly typed fields get defaults; unknown fields are ignored (Bills parser rule).
- The hockey next card renders from `next`, so it is correct in `post` too (then `next` is the following game).
- The relay reports `post` for a finished game until 06:00 ET the next day, then `pre` for the next one.
- The relay works in Eastern time whatever the board's zone: `next.day` / `next.time` are Eastern text, which the board
  rewrites from `next.start` (Bills: `next.kickoff`) in its own zone (9, Time).
- **`endTs`** (2026-12-06, Rob; additive, every block incl. Bills): when the game ended, epoch seconds, only in `post`, clamped
  to the relay's now (a fallback still ahead reads as now until it passes). The board times the post-game hold from it (8.5).
  Sources (stateless; FIELD_NOTES): **Bills** the summary's "End of Game" play `wallclock`, else the latest play's wallclock
  (by sequence), else the summary's `meta.lastPlayWallClock`, else kickoff + 3 h 15 min; the summary is fetched in `post` only until 6 h after kickoff (cf TTL 300 s).
  **Sabres** (NHL API and the ESPN fallback): start + 2 h 40 min; no NHL endpoint carries an end time (landing, schedule,
  score, play-by-play) and ESPN's NHL summary, which does, is not fetched. **Amerks** away: the statview summary's
  `details.endTime` ("9:40 pm EST" on the local date of `GameDateISO8601`; next day when earlier than the start), else
  `startTime` + `duration`, only from a summary that says final; else (and for home games, which fetch no statview) the
  gc-clock start + 2 h 40 min. No clock (a 19:00 placeholder start) or the amerks.com fallback: no `endTs`.

#### 7.1.1 Bills block additions (additive; boards ignore unknown values)
- **`brk`** (optional, 2026-12-06, Rob): `"tv" | "to_buf" | "to_opp" | "2min" | "end1" | "end3" | "end4"`, present only
  while ESPN's latest play is a stoppage, else left out. Stateless, only when `state` is `in` and not halftime; it clears by
  itself when the next real play is logged. **Latest play** = the higher sequence (`sequenceNumber`, else the play id's
  suffix after the game id) of the summary's last play and the scoreboard's `situation.lastPlay`: the summary runs about one
  play (~30 s) behind. `type.text` "Official Timeout" -> `tv` (ESPN logs one right after nearly every score, so post-score
  breaks show TV BREAK too); "Timeout" -> the caller from the text (`by ([A-Z]{2,4})`, "Timeout #1 by NE at 09:05."):
  `BUF` -> `to_buf`, any other abbreviation -> `to_opp` (ESPN uses its own, e.g. "HST", "LA"; no exact match against
  `opp.abbr`); the play's team is the team with the ball, not the caller; no caller in the text = no `brk`.
  "Two-minute warning" -> `2min`. "End Period" -> `end1` / `end3` / `end4` from the text "END QUARTER n" (else the play's
  period): ESPN's status already shows the next quarter at 15:00 by then. End of Half is halftime (HALFTIME), no label.
- **`next.abbr`, `next.bg`** (optional, 2026-12-14): the NEXT opponent's abbreviation and bar color, so the next-game card is
  right in `post` (after a final, `opp` is still the LAST game's opponent). Example of the Bills `next` object:
  `"next": { "day": "SAT 12/19", "time": "8:20 PM", "opp": "VS BEARS", "abbr": "CHI", "bg": "C83803", "tv": "CBS", "kickoff": 1797124800 }`
  (`abbr` upper-case; `bg` tuned by `opponentColors()` from the ESPN team color, gray `969696` when ESPN sends none). Boards
  that do not read them fall back to `opp.abbr` / `opp.bg`.
- **Time not set** (2027-01-01; flex week, playoffs): ESPN sends midnight Eastern with `timeValid: false`. `next.time` is then
  `"TBD"`; `day` and `kickoff` stay the placeholder's date, so the days countdown runs. `/v2/board` sends `day` and `time` for
  the NFL only in this case, and boards (since v0.4.0) show them as sent.
- **`next.round`** (optional, 2027-01-01; playoff games only, else left out): `"WILD CARD" | "DIVISIONAL" | "AFC TITLE" |
  "NFC TITLE" | "SUPER BOWL"`, the next game's round. From any entry of `competitions[0].notes[].headline` ("Super Bowl"
  never with its numeral; "Wild Card"; "Divisional"; "AFC/NFC Championship"), else, in the postseason, from `week.number`:
  1 wild card, 2 divisional, 3 AFC title, 5 Super Bowl. The season type is `season.type` on the scoreboard and
  `seasonType.type` on `team.nextEvent` and `/schedule`; a known type other than 3 gives no round (regular-season games
  carry notes too, "Flex Game: 1/9 or 1/10"). `/v2/board` passes it through.
- **Events `PAT` and `2PT`** (2026-12-06, Rob; replaces the Bills SPEC rule "no animation for the PAT/2-pt" for this
  board): `event.type` is now `TD | PAT | 2PT | FG | SAFETY | TAKEAWAY | WIN`. ESPN logs no separate try: it appends it to
  the TD play's text in the summary ("... TOUCHDOWN. T.Bass extra point is GOOD, Center-..., Holder-..."; two-point
  "TWO-POINT CONVERSION ATTEMPT. ... ATTEMPT SUCCEEDS.") about 3-4 min after the TD (live 2026-12-06: 263 s), with an
  Official Timeout logged in between that becomes `lastPlay`. So the try is read from the summary's TD play
  (`drives.previous/current`), text first (only after the last "TOUCHDOWN"; scoringPlays wording "(Tyler Bass Kick)" when
  the play is missing), then `pointAfterAttempt` ({61 "Extra Point Good", value 1} / {15 "Two Point Pass", value 2};
  value 0 = failed). Failed, no good, blocked or aborted tries give no event. Bills touchdowns only; the `lastPlay`
  fallback (no summary) never produces them. `id` = `{tdPlayId}-pat` / `{tdPlayId}-2pt` (stateless, unique). Ordering:
  the try counts as newer than its own TD (it replaces the TD once it appears) and older than any later play. Window:
  `PAT_WINDOW_S` = 600 s from the TD's wallclock (the TD itself keeps the 240 s `EVENT_WINDOW_S`).
- **`endTs`** and the **WIN replays** as for hockey (7.1, 7.2): `{gameId}-final`, `-final-r1`, `-final-r2`, none after 45 min.

### 7.2 Event rules (stateless)
| Event | Rule | `id` |
|---|---|---|
| `GOAL` | latest goal by our team in the current game; never a shootout attempt. `who` = scorer last name, upper case, accents folded to ASCII, only B8 chars (A-Z, 0-9, hyphen, space), max 16, "" if unknown | NHL: `{gameId}-{eventId}` (order by `sortOrder`; eventIds are not monotonic). AHL: `{gameId}-{goal event id}` |
| `WIN` | `state: post` and our score higher, until `endTs` + 45 min (none after; none for `detail:false`) | `{gameId}-final` from the end, `{gameId}-final-r1` from `endTs` + 15 min, `{gameId}-final-r2` from + 30 min (`WIN_REPLAY_EVERY_S`): each replay is a new id, so the board plays it once (8.4). No `endTs`: `{gameId}-final` |
| none | opponent goals, penalties, period changes, anything in a `detail:false` game | — |

- `event` keeps the latest goal for the rest of the game, hence the board's boot-priming rule (§8).
- Power play is **state** (`pp`), not an event. Sabres: from `landing.situation.situationCode`, digits
  [awayGoalie, awaySkaters, homeSkaters, homeGoalie]: a power play only when both goalies are in and the skater counts differ
  (the side with more skaters has it); 4-on-4 and a pulled goalie give `pp: null`; `clock` is `timeRemaining` with a leading
  zero dropped (`situation` has no `timeRemaining` in some samples; then `clock` is `""`). The landing's `situation` is the source (confirmed
  on the 2026-12-06 capture for both a BUF and a SEA power play; the play-by-play `situationCode` is not used). Set only for the current
  game, live and not in intermission (the landing keeps a power play's `situation` through the break). **The Amerks have no `pp`** (always null): it would
  need extra HockeyTech calls, and home games refresh only every 5 min. Away games carry `ppc` instead (below).
- `sog` (shots on goal, additive; older boards ignore it): Sabres from the landing team blocks (current game, live, also between
  periods, and once it is `OVER` / `FINAL` / `OFF` for the post-game hold, 8.5); Amerks from the gc-clock `shots_on_goal` summed over
  periods (away games, which carry live detail; also at the final). Pre-game and home Amerks games give `sog: null`. The ESPN
  fallback and the amerks.com web fallback give `sog: null`. Missing or non-numeric shots give null.
- `perSum` (intermission period summary, additive, present only while `brk` is true, else null): the period that just ended,
  `per` is `1ST | 2ND | 3RD | OT`, `goals` and `sog` that period's own counts, ours first, each null when unknown (the whole
  field null when neither is known). Sabres: goals counted by team from the landing's `summary.scoring` entry for
  `periodDescriptor.number` (the NHL keeps the ended period's number through the break); `sog` is always null because the
  landing has only game totals. Amerks (away games with live detail): `GC.Clock.scoring` and `GC.Clock.shots_on_goal` at the key
  `GC.Clock.period`. The ESPN fallback and the amerks.com web fallback give `perSum: null`.
- `ppc` (Amerks power-play counts, additive, 2026-12-11, Rob; older boards ignore it): HockeyTech's gc-clock has no live
  power play, only running counts in `GC.Clock.power_play` (`total` = PP opportunities, `goals` = PP goals, each
  `{home, visiting}` as strings). `ppc` carries them ours first: `us` / `opp` opportunities, `usGoals` / `oppGoals` PP goals,
  mapped by home / visiting. Set only for a live Amerks **away** game (`state: in`, the 20 s clock already fetched; no extra
  call), including its breaks; null when any of the four is missing, `""` or not a non-negative integer. Null for home
  games, pre, post, the amerks.com web fallback and the Sabres. The relay stays stateless: the board infers a power play
  from changes in the counts (5.2); `pp` stays null for the Amerks.
- ESPN fallback for the Sabres: goal id synthesized as `{espnEventId}-g{ourScore}`. **When a block's `src` changes between polls the
  board records the event id without animating**, so a source flip never replays a goal.
- Overturned goals may be celebrated, then waved off; accepted. The return to the goal before is not celebrated (8.4).

### 7.3 Poll schedule
Each block computes its own `poll`; the top-level `poll` is the minimum (relay and board clamp 3..21600).
| Block state | `poll` |
|---|---|
| `in`, Bills | 3 s |
| `in`, Sabres | 10 s |
| `in`, Amerks away (`detail:true`) | 20 s |
| `in`, Amerks home (`detail:false`) | 300 s; 120 s once 2 h 15 min past the start |
| `pre`, start within 3 h | 60 s |
| `post` with a `WIN` event (inside the 45 min window) | 60 s, so each replay id is seen within a minute |
| `pre` otherwise, and `post` | 900 s |
| `none`, Bills | 3600 s (2027-01-01: a playoff opponent or a game time set late shows within the hour) |
| `none`, hockey | 21600 s |

Upstream cache TTL per source: ESPN NFL 1 s (the Bills block is also kept fresh 1 s; ESPN's own max-age is 3 s scoreboard, 7 s summary, so lower gains nothing); NHL `landing` 8 s live, NHL schedule 1 h (10 min on a game day); HockeyTech live away
20 s, live away summary 5 min (60 s while it disagrees with the clock's goal count; dropped when that count falls), home window 5 min, schedule 6 h (about 1,000 calls for an away game, about 70 for a home game, under 10 on an idle day);
amerks.com HTML 60 min (10 min from 2 h to 4 h after a scheduled start).

Bills `redzone` is true only while ESPN says `isRedZone`, the Bills have the ball, and the last play was not a score, kick or turnover, no
possession change, and the spot is inside the opponent's 20 (ESPN leaves `isRedZone` on until the next snap is logged). "The last play" is the
latest non-stoppage play (skipping Official Timeout, Timeout, Two-minute warning, End Period, End of Half) over the summary's plays and
`situation.lastPlay` together, by sequence (the summary runs about a play behind; never the summary alone; fallback: `lastPlay`). No spot (`possessionText` empty) = off: a real red-zone snap always has one ("NE 8"); seen 2026-12-06
during the TV timeout after a Bills TD (`isRedZone` true, `possession` BUF, no spot).

### 7.4 Failure behavior
- Each block is fetched in parallel with its own 3 s deadline (board HTTP timeout 5 s) and has its own last-good copy (7 days).
- One upstream failing affects one block: served from last-good with `"stale": true`; the other two stay fresh. Never a 5xx if any
  body can be built. Top-level `stale` only when all three are last-good.
- Caveat: on workers.dev the Cache API is a no-op, so per-block last-good lives in isolate memory only (lost on a cold isolate).
  The board therefore keeps its own last good data per team, and a stale or empty block never replaces good data on the board
  (§9 "keep last good data per team"). A block served as the empty failure fallback carries `poll: 60`, not 21600. KV or a
  custom-domain route is a later option and needs Rob's OK.
- Amerks ladder: HockeyTech (Worker secret) -> amerks.com HTML (`detail:false`, no record) -> last-good.
- Board: keeps last good data per team; a live block stale for 3 minutes keeps its screen with the clock hidden; after 2 minutes fully
  offline, NO INTERNET.

### 7.5 Who decides what
| Relay | Board |
|---|---|
| Current game per team; state mapping; `detail`; `endTs` | Phases (TODAY, held FINAL, ATGAME), the post-game hold, countdowns, 06:00 cutoff |
| The picked teams' blocks, in the order asked | The team list and its order; two picked teams in one game (8.1); featured game from the order + play/break, dwell times, rotation |
| Period/clock/break/PP/shootout normalization | All pixels and fit rules (scorer, record, header label) |
| Events and ids | Whether to animate (id change, boot priming, source flip), queueing |
| Opponent abbr and bar color | Our teams' labels, colors, piping |
| `poll` | Clamp, backoff, staleness |

The relay ranks, the board rotates; the relay never names a single featured game.
The priority is the order of the picked teams (the `teams.list` setting, §9; Amerks home games are `detail:false` and never
compete for a live slot). `/board` still sends its fixed `order` for older boards.

**Merge on the board.** The kept data holds exactly the picked teams in the picked order. A changed list drops the teams that left,
with their data, keeps the others' and polls at once; a reply asked for with the old list is merged by id under the new one. Per team
a fresh block replaces the kept one, except that a `stale` block never replaces kept data, and an empty one (`none`, no next game)
only does when the kept game is over or after 6 h of empties.

### 7.6 Dev endpoints and OTA
`GET /board?mock=1&bills=<case>&sabres=<case>&roc=<case>` composes per-team fixture cases so every overlap is testable.
`GET /firmware/:channel.json` as Bills (manifest written by CI, `beta`/`stable`), pointed at the new firmware repo:
`{ "version", "url", "sha256" }` plus an optional `"now": true` (the owner's update-now switch, §9; absent by default).
The relay reads `<channel>.json` from the `channels` release of `FW_REPO` (`cf.cacheTtlByStatus` 200-299: 60 s), validates
it (semver `version`, https `url` on github.com, 64-hex `sha256`) and returns it with `cache-control: max-age=60`; `now`
is passed through only when it is exactly `true`, otherwise dropped (older boards ignore unknown fields). On any failure
it falls back to the `FW_*` vars (empty sha, which boards reject); never 5xx. The release workflow writes the manifests
without `now`, so every tagged release clears the switch.

### 7.7 `GET /v2/board?teams=<ids>` and the team catalog (2026-12-29)
The relay side of the team picker (design: `superpowers/specs/2026-12-29-team-picker-and-settings-design.md`). `/board`
is unchanged and stays until no board uses it.

**Team catalog.** `catalog/teams.json` is the only place a team is described: all 32 NHL teams (`nhl.<NHL code>`),
`nfl.buf` and `ahl.roc`. `tools/catalog/gen_catalog.py` validates it and writes `relay/src/gen/catalog.ts` (ids, league,
abbreviation, upstream codes), the board's table `firmware/src/gen/catalog_gen.{h,cpp}` (names, lettering, colors) and
the settings page's list `firmware/data/teams.json` (all checked in, never edited). `goSwap: true` (the Amerks only) draws
the clock card's "GO" in color `b` and the name in `a`.

**Query.** `teams` is a comma-separated id list: lower-cased, unknown and repeated ids dropped, the first 6 kept, order
kept. Missing, empty or all unknown: 200 with `teams: []` and `poll: 900`, no upstream call. Always 200.

**Reply** (same headers as `/board`; at most 4 KB with six live teams):
```jsonc
{
  "v": 2,
  "ts": 1798592400,
  "poll": 10,            // min of the blocks, clamped 3..21600
  "stale": true,         // optional: at least one team, and every block is last-good
  "teams": [             // in the order asked
    { "id": "nhl.chi", "league": "nhl",        // nhl | ahl | nfl
      "gid": "nhl:2026020631",                  // the current game's upstream id; "" = none or unknown
      "start": 1798592400,                      // its start, epoch s; 0 = none or unknown
      /* ... the block ... */
      "next": { "gid": "nhl:2026020651", "start": 1798833600, "home": true, "abbr": "BOS", "bg": "FFB81C" } }
  ]
}
```
- **NHL and AHL block:** the hockey block of 7.1 (`src` says where it came from), except `next`: no `day` / `time` text
  (the board makes its own in its own zone), plus `gid`.
- **NFL block:** the Bills block of 7.1 / 7.1.1 without `v` and `ts`, with `buf` renamed `us`, `poss` `"US" | "OPP" | null`,
  `brk` `"to_us"` in place of `"to_buf"`, and `next` = `{ gid, start, home, abbr, bg, opp, tv }` (`start` is the old
  `kickoff`; `opp` / `tv` are NFL only; `day` and `time` `"TBD"` are added while the time is not set, and `round` in the
  playoffs, 7.1.1).
- **`gid`** is `<source>:<id>`: `nhl:` (NHL API), `espn:` (NFL, and the NHL fallback), `ht:` (HockeyTech). Two picked
  teams in one game carry the same `gid`. A team on the ESPN fallback while the other is on the NHL API carries a
  different one, so compare `gid` only between blocks with the same `src`. amerks.com has no ids (`gid` `""`), and no
  start time for a finished game (`start` 0).
- **Finals.** NHL: `post`, with `next` alongside, until 06:00 in Hawaii (16:00 UTC) the day after the game's Eastern date;
  the board clears it at 06:00 its own time. Amerks: 06:00 Eastern as `/board` (that feed is only for boards in Eastern
  time). NFL: as `/board`.
- **Poll:** per block as 7.3; also, a `post` block whose `next.start` is within 3 h asks for 60 (the board may already
  have cleared the final).
- **Caching and failures:** one cached block per team (`v2-<id>`, apart from `/board`'s), fresh for NFL 1 s, NHL 8 s,
  AHL 20 s, each with a 3 s deadline, built in parallel. NHL API, else ESPN scoreboard; on failure the team's last good
  block with `stale: true` and `poll` <= 300, and if there is none a `state: "none"` block with `stale: true` and `poll`
  60. One team failing leaves the others fresh. Within one request the standings, the ESPN scoreboard and a shared game's
  landing are fetched once.
- **Stateless:** the relay learns nothing about a board beyond its team list.
- **Board side:** a reply is good with `"v": 2` and a `teams` array, an empty one included (it also validates a new image, 9). A
  block with an unknown id or a bad `state` is skipped alone. The board polls without teams too.

**Mocks** (dev, `ALLOW_MOCK`): `GET /v2/board?mock=1&teams=<ids>&cases=<cases>` pairs the cases with the teams by position; a missing
case is `none`. Unlike the real endpoint it answers 400 with `{ error, valid: { nfl, nhl, ahl } }` (the case names) for an unknown
team or case, a repeated team, or more than 6. The NHL cases are recorded Buffalo games: `nhl.buf` and that game's opponent get the
same game from their own side, any other NHL team stands in for Buffalo in a game of its own.

## 8. Rotation and priority rules (Director)
### 8.1 Per-team phase (computed on the board)
| Phase | Condition |
|---|---|
| `NONE` | no next game, or next game > 21 days away (`NEXT_GAME_HORIZON_DAYS`) |
| `NEXT` | next game not today (or before 08:00 on game day) |
| `TODAY` | game today and 08:00 or later (`GAMEDAY_START_HOUR`) |
| `LIVE` | `state:in` and `detail:true`; sub-phase `PLAY` or `BREAK` (intermission / halftime) |
| `ATGAME` | `state:in` and `detail:false` (Amerks home; Amerks away with no live feed) |
| `FINAL` | `state:post` until 06:00 next morning (`FINAL_UNTIL_HOUR`), counted from `endTs` when sent (a reboot or OTA never restarts it), else from when the board first saw `post`; **held** until `endTs` + 20 min (loss / tie) or + 45 min (win), 8.5 |

A `LIVE` block stale > 3 minutes keeps its screen, hides the clock, and counts as `BREAK` for featuring (`LIVE_STALE_MS`).
All hours and dates in this section are in the board's time zone (9). The relay still ends `post` at 06:00 ET, so west of
Eastern a final card goes when the relay sends `pre`, before 06:00 local.

**Two picked teams in one game** (`model/same_game.*`): the same non-empty `gid`, or the same league with mirrored opponents and starts
less than 6 h apart (one of them on the ESPN fallback). The higher team in the list keeps the game. The lower one gets no card for it,
not even its final; its phase is that of its next game, if that is another one, and its events are recorded without playing.
A next game both share is announced once too. Decided anew at every update, so reordering the list swaps the two at once.

Mode: any team `LIVE` -> live playlist (8.3), else idle playlist (8.2). Events (8.4) interrupt either.

### 8.2 Idle playlist (rebuilt each cycle)
| # | Card | Dwell | Notes |
|---|---|---|---|
| 1 | `FINAL` cards, newest first | 10 s each | a held final first holds the screen alone for the rest of its hold (20 min loss / tie, 45 min win; 8.5) |
| 2 | `TODAY` cards, soonest first | 15 s each | Bills = GAME DAY screen (split `BILLS` header, 5.5); hockey = next card in game-day form |
| 3 | `ATGAME` card | 8 s | Amerks game in progress, no live detail |
| 4 | `NEXT` cards, soonest first | 12 s each | bottom line steps every 3 s |
| + | Weather alerts | 8 s each alert | 5.5; one card with every alert that is on (during a game: 8.3); also after the game-day cards of the pre-game focus. A **new** alert takes the screen first (below) |
| 5 | Weather now | 8 s | 5.5; only with a place set, `weather.show` on and weather at most 2 h old |
| 6 | Next 3 days | 8 s | as 5, when the reply has days |
| 7 | Sun and moon | 8 s | 5.5; only with a place set, `sky.show` on and a known clock |
| 8 | Clock card | 10 s | slogan goes through the picked teams in order, one per cycle; if it is the only card, every 60 s. No teams: the `clock_none` card, always |
- Equal times keep the list's order.
- A team with a `FINAL` card shows no next card until 06:00.
- Weather and sun and moon cards show between games only: never while a team is `LIVE`, in a held final, in the pre-game
  focus, during mocks, the scripted evening or demo. A game going live, the card's switch going off, or the weather turning
  too old ends the card at once.
- **Pre-game focus:** inside 30 min before any start, the playlist is only the game-day card(s) of those games (15 s each),
  followed by the alert card when there are alerts.
- **New alert:** one this board has not yet shown to the end, on either alert card, since it started (the last 16 ids, in
  RAM). While no team is `LIVE` (for a game see 8.3), its card takes the screen at once, over any card, a held final and the pre-game focus included, but never over an
  animation, the hold after one, the address or a system screen: then it waits. It lists all new alerts, most serious first,
  8 s each and at least 16 s in all, rails pulsing. Run to the end, they are seen; cut off, they are still new and the card
  comes back from its start. Then the rotation starts from its top (a held final goes on for what is left of it), and the
  alerts take their turn there. Merged or updated alerts keep their id and are not new. A game going live, or the last
  listed alert ending, takes either alert card off at once. An alert arriving while the card is up gets its own card after it.
- Typical quiet in-season day (without weather, which adds 16 s, or sun and moon, 8 s): 12 + 12 + 12 + 10 = 46 s cycle, about 5 changes a minute. Deep off-season (nothing within 21 days): clock card only.
- Deliberate departures from the Bills board, forced by sharing the screen: Bills next card 12 s (not 20 s); Bills GAME DAY shares the rotation until 30 min before kickoff.

### 8.3 Live playlist — featured + peeks
Featured `F` = first of the picked teams, in their order, among `LIVE` teams in `PLAY`; if all live games are in a break, the first in `order`
among them. `F` is re-evaluated at card boundaries only (events excepted).
| Live games | Playlist |
|---|---|
| 1, in play | `F` holds the screen; no rotation |
| 1, in a break | `F` break screen 12 s (hockey: one intermission cycle from `END`, 5.2), then one other card 6 s (finals, TODAY, NEXT of other teams in turn; no clock card), repeat |
| 2 | `F` 20 s, other 8 s |
| 3 | `F` 16 s, second 10 s, third 8 s |
| 4 to 6 | `F` 16 s, each of the others 8 s |
- Break handover: an intermission/halftime in the top-priority game hands the 20 s slot to a game in play, and takes it back at the next card boundary after play resumes.
- **Peeks are stills:** period + clock only (Bills peek: quarter + clock, red-zone rails on, no blinking bar, no down line); the featured screen keeps its alternation.
- A final arriving while others are live: WIN animation if we won, then the final card takes that game's peek slot (8 s per cycle) for 3 min after its end (`FINAL_PEEK_S`), then leaves until `F` is in a break or the board goes idle; its post-game hold (8.5) applies only once nothing is live.
- Hard cuts, no transition effects.

**Weather alerts during a game** (any picked team `LIVE`). Scores and score animations are as without alerts, and with no
alert to show the live playlist is unchanged.

| Alert | During a game |
|---|---|
| `fast` warning (tornado, severe thunderstorm, flash flood, snow squall) | takes over when new, then again 10 min after it was last shown to the end |
| other warning | takes over once when new, then in turn in a break only |
| watch, advisory | nothing; one that is new stays new and takes over once nothing is live |

- **Takeover card:** lists the new warnings and the fast ones that are due again, most serious first, 8 s each, at least
  16 s when a new fast warning is on it, rails pulsing. Then the live playlist from its top; the other-card turn does not
  move on. The featured game stays the same while an alert card is up.
- **Never over a score:** an animation always wins. While a team is `LIVE` the screen is also not free for 30 s after any
  animation ends (the scorer line's time), nor during its short hold. A card that is cut off comes back in full.
- **In turn, in a break** (no live team in play): one card with every active warning, 8 s each, steady rails. One live
  game: it is one of the other cards that take turns after the break screen, one per cycle. Several: after the last one.
  When a team is in play again it leaves at once.
- "Last shown" counts from the end of either card, on a free screen, also between games: an alert first shown before the
  game is not new when it starts.
- A game going live, or the last one ending, takes an alert card off at once; what it had not finished showing stays new,
  and the list is made again by the rules that then hold.

### 8.4 Events
| Event | Game featured | Game not featured |
|---|---|---|
| Our score / takeaway (`GOAL`, `TD`, `PAT`, `2PT`, `FG`, `SAFETY`, `TAKEAWAY`) | full animation, tail = that game's live screen 3 s | same animation, tail 5 s, then the playlist restarts at `F` |
| Our win (`WIN`) | full animation, tail = final screen | same |
| Opponent goal (hockey) | no animation; `SEA GOAL` gray line 5 s | nothing; seen at the next peek |
| PP starts/ends | status alternation and rail start/stop | nothing |
- Bills `PAT` / `2PT` clips (`raw/bills/extra_point.gif`, `two_point.gif`, ported from the Bills repo's `pat.py`): extra point
  = goalposts, the ball through, uprights flash, `+1` (1.36 s); two-point = `2 PT` / `GOOD` flashing red/blue, `+2` (1.48 s);
  both then the live screen like the TD (1.5 s featured, 5 s not featured). **TD first:** when the board never played or
  recorded the TD (the id without `-pat` / `-2pt` is not among the team's remembered ids, e.g. ESPN logged the TD late so TD and try
  arrive together, or the board was offline, or the TD was still waiting in the queue), it plays the touchdown animation
  (its 1.5 s tail) and then the clip as one event; the PAT id is what is persisted.
- Bills scoring animations (TD, FG, PAT, 2PT) play twice, then the tail once; every other animation plays once. A TD-first chain is TD x2 + tail, then PAT x2 + tail.
- Queue FIFO, at most one waiting per team (a newer event for the same team replaces it). De-dupe: the last 8 played or recorded ids per team in RAM, the newest also in NVS (namespace `evt`, key = team id, §9).
- **New rule: the first good poll after boot never animates; it only records event ids** (a hockey goal id stays in the feed all game). Also no animation on a `src` change (7.2).
- **Stale blocks** (`stale` on the block or the body) neither play nor record: the first block that is not stale is the team's
  first good one. A goal scored while the relay had nothing new plays when real data returns.
- **WIN replays** (`-final-r1`, `-final-r2`, 7.2 / 8.5) play only when no game is `LIVE`; while one is, the replay id is recorded
  (persisted like a played id) without playing, so it never interrupts a live game. The first `-final` plays as before.
- No events for `detail:false` games.
- **Changed list:** a team that leaves loses its waiting event, and its running animation stops; reordering touches neither. Picked
  again, it is primed like after a boot.
- **Goals taken back** (hockey, `TakenBack` in `model/event_queue.*`): the feed then returns to the goal before, which must not be
  celebrated. (1) A remembered id is ignored. (2) An unknown id is recorded without playing when our score has not risen since the
  last block and is lower than it was with the previous id: this covers a restart during the game, and a score that changes one poll
  before the id. (3) ESPN's ids are `<game>-g<score>`, so the next real goal repeats the lost goal's id: when our score falls, the
  remembered `-g<n>` ids above it are forgotten a minute later (`SCORE_ID_LOST_MS`), and that goal plays. An id that is back within
  the minute was missing from one out-of-date reply and does not play again. (4) When the source changes and our score falls with it, the
  new source is probably behind: for 2 min (`SOURCE_LAG_MS`) a goal that only restores the score is recorded. (5) A goal whose
  celebration still waits when our score falls below it leaves the queue, but it stays owed: it plays when our score is back,
  also under the other source's id, or when its id is still the newest a minute later (an earlier goal was taken back, not
  this one). Another goal that plays settles it. The score may come a poll before the goal or after it, and ids have no order
  (2026-12-29: `-1005`, then `-259`). Where the rules cannot tell, a real goal is not lost rather than an old one not repeated:
  after a restart between the fall of the score and the change of the id, the goal before the lost one plays; so does a goal
  older than the 8 remembered ids. Real goals are not celebrated in three cases: taken back and scored inside one poll, so that
  the score does not rise; on ESPN within a minute after one was taken back; and in the very poll in which the source changes.

### 8.5 Finals
Hockey final alternates status A / B (4 s / 3 s). Bills final = existing still (`W 10-3`). Several finals each get a card, newest
first.

**Hockey final shots during the hold** (Rob 2026-12-06): while a hockey final is in its hold window (below) and the relay
sends the game's `sog`, its final card alternates the final card 4 s with the `GAME` table of 5.2 (final score + game SOG,
`raw/hk_sum_game.png` layout) 4 s (`HK_HOLD_FINAL_MS`, `HK_HOLD_SUM_MS`), timed from the card's slot start so it opens on
the final card; the final card's line takes turns per cycle (`FINAL` status, then the record). Without `sog` the final card
shows alone as above: a GOALS-only table would repeat the score. After the hold the final is the plain card again.

**Post-game hold** (2026-12-06, Rob, all three teams; replaces the 3-min FRESH hold):
- **Loss or tie:** the final holds the screen alone until `endTs` + 20 min (`FINAL_HOLD_LOSS_S`).
- **Win:** until `endTs` + 45 min (`FINAL_HOLD_WIN_S`). The WIN celebration plays at the end of the game, then again at about
  +15 and +30 min: the relay sends new ids `-final-r1` / `-final-r2` (7.2) and the board plays each once (dedup by id).
- Then the final is the normal 10 s rotation card (8.2 #1) until 06:00 next day.
- The hold applies only when nothing is `LIVE` (ATGAME is not live). A game going live during a hold wins at once; when nothing
  is live again and the window has not run out, the hold resumes for what is left. Two held finals: the newest first, then the
  other for what it has left.
- Replays play only when nothing is live; while a game is live a replay is recorded (marked seen) without playing (8.4).
- The window is timed from `endTs` on the device clock (relay `ts` / NTP), so a board that boots during it holds for what is
  left; one that boots at +20 min may play `-final-r1` if nothing is live (a celebration: accepted). No `endTs` (older relay,
  missing field) or no clock: the window runs from when this boot saw the change to `post`, as the old FRESH rule did (a final
  already up at boot is then not held).
- Amerks home games (`detail:false`): hold only, no WIN animation or replays (8.6).

### 8.6 Amerks home games (`detail:false`)
At-game card, final only: game day shows the Amerks next card in game-day form (`GAME DAY` / `7:05 PM` / `HOME`); from the scheduled
start until the final is known the phase is `ATGAME` (`roc_at_game`, 8 s in the idle rotation, never a live slot, so a Sabres or Bills
game that night behaves as a single live game); then the final, held as in 8.5 (20 / 45 min), then the normal final card until
06:00. **No live screen, no animations, no WIN animation or replays.**

### 8.7 Night
Settings (9), in the board's time zone:
| Setting | Default | Range |
|---|---|---|
| `brightness.day` / `brightness.night` | 90 / 33 (panel 81 / 30) | 10-100, percent of the cap 90, rounded |
| `brightness.dayStart` / `brightness.nightStart` | `07:00` / `22:00` | `HH:MM`; may wrap midnight; equal = day all the time |
| `brightness.stayBright` | on | on / off |

The day level runs from `dayStart` up to `nightStart`; rotation continues at night. With `stayBright` on, a live game keeps
day brightness at night, with one exception: a game that starts at **21:30 or later** (fixed, board time) stays at night
brightness (animations still play, dim). A stale live game and an Amerks home game (`ATGAME`) never count.

**Use this now** (settings page): holds the day or the night level, ignoring the schedule and `stayBright`. It holds a
mode, not a number, so a saved percentage changes it at once. A night hold ends at the next `dayStart`, a day hold at the
next `nightStart` (board time, strictly after it was set, worked out from the current settings); then the schedule
returns. Priority: calibration, test screens and `+`/`-`, then a slider preview, then the hold, then the schedule. Kept
in RAM only (a restart goes back to the schedule), cancelled by Reset settings, ignored in safe mode, refused while the
clock is unknown. It runs on the real clock, also during the scripted evening and mocks.

### 8.8 Worked example (Saturday: Sabres 7:00 PM home, Amerks 7:05 PM at Hartford, Bills Sunday)
Default settings, Eastern time.
| Time | Screen |
|---|---|
| 2:00 PM | Sabres game-day 15 s -> Amerks game-day 15 s -> Bills next 12 s -> clock 10 s |
| 6:35 PM | only the two game-day cards, 15 s each |
| 7:00 PM | Sabres live, alone |
| 7:05 PM | Amerks featured 20 s, Sabres peek 8 s |
| 7:20 PM | Sabres score: SABRES GOAL! animation, Sabres screen with scorer 5 s, back to Amerks |
| 7:45 PM | Amerks intermission, Sabres in play: Sabres 20 s, Amerks `END 1ST` 8 s |
| 9:40 PM | Sabres win: WIN animation, final card in the peek slot 3 min, then Amerks alone |
| 9:50 PM | Amerks final (a loss): alone until 10:10 (20 min); the Sabres win (held to 10:25) then holds for what is left, its WIN replays at about 9:55 and 10:10 playing over the screen; then idle: Amerks final 10 s -> Sabres final 10 s -> Bills game-day/next -> clock |
| 10:00 PM | dims to 30 |
| 6:00 AM | finals drop; Bills GAME DAY from 8:00 AM |

### 8.9 Sounds
Four short crowd and horn recordings (`assets/sounds/`) on a speaker plugged into the board. **Off by default**, also on a
board that is updated. Logic in `model/sound_policy.*`, playback in `src/sound.*`.

| Setting | Default | Range |
|---|---|---|
| `sound.on` | off | on / off |
| `sound.vol` | 40 | 10-100; follows perceived loudness (half = -10 dB), 100 does not clip |
| `sound.quietStart` / `sound.quietEnd` | `22:00` / `08:00` | `HH:MM`, board time; may wrap midnight; equal = never quiet |
| `sound.own` | `true` | the board's own sounds, where it has any |

- **What plays**, when the animation starts: touchdown, field goal, hockey goal, and one win sound for every team. Nothing for
  an extra point, 2-point try, safety, takeaway, game start or weather alert. A touchdown that plays only because its PAT
  was seen (8.4) gets the touchdown sound once.
- **Silent:** mocks, demo, evening, serial `a`, safe mode, recorded events, WIN replays (`-final-r1` / `-r2`), and events that came
  with the first good reply after 3 min (`LIVE_STALE_MS`) or longer without one: old news, also when they wait in the queue.
- **Quiet hours** are not the brightness schedule: a board that dims at 7 PM can still be heard at 9. Unknown clock = quiet.
- One at a time: only a win replaces a sound that plays. At least 20 s from one event's sound to the next, except a win.
- Never during an update (from the start of the download); one that plays then fades out.
- **Test:** the page's buttons and serial / web `N <td|fg|goal|win>` play at the saved volume, whatever the switch and the
  quiet hours say, but not during an update or in safe mode. `N stop` stops, `N` prints the state,
  `N on`, `N off` and `N vol <10..100>` save those settings.
- **Format:** 24 kHz mono IMA ADPCM in the app image (291 KB, `firmware/tools/gen_sounds.py`: 150 Hz high-pass), played at 48 kHz.
- **Sounds of its own:** a board can carry one for a hockey team's goals and one for a football team's touchdowns in the
  `storage` partition (`model/own_sound.h`), written over USB with `firmware/tools/make_own_sound.py`. They replace the
  standard sound for that team, also in the tests while the team is picked, unless `sound.own` is off. Updates leave them
  alone; a damaged or missing one means the standard sound. The page shows the switch only on a board that has some
  (`ownSounds` in `/api/status`).
- **Playback** has its own task, so nothing waits for it. I2S, I2C and about 10 KB of internal RAM are taken when a sound
  starts and given back when it ends; with less than 32 KB free (`SOUND_MIN_FREE`) the sound is left out. The amplifier is on
  only between, and I2S already sends silence when it goes on. A failure is logged once and changes nothing else.

## 9. Firmware behavior (carried over from Bills SPEC §7)
- **Library:** ESP32-HUB75-MatrixPanel-DMA, double-buffered.
- **WiFi:** WiFiManager captive portal, SSID **`SPORTS-BOARD`**, shows `sys_wifi`. Hold BOOT 5 s = clear WiFi + reboot to portal.
- **Address screen** (5.5): a BOOT press (released after 30 ms and before 1 s) shows it for 20 s; a second press closes it
  (1-5 s does nothing). The first join of a WiFi network shows it once for 60 s (the mark is kept in NVS, so it survives
  the portal's restart). It never covers a celebration, UPDATING or a test screen: it waits, then gets its full time.
- **Time:** NTP; fallback to relay `ts`. The **time zone** is a setting: `America/New_York` (default), `America/Chicago`,
  `America/Denver`, `America/Phoenix`, `America/Los_Angeles`, `America/Anchorage`, `Pacific/Honolulu` (US daylight rule;
  Arizona and Hawaii have none). Every board-side day and hour uses it: clock, next-game day and time, game day, final
  cutoff, night dimming, nightly OTA. A relay time that is not a clock time (`TBD`) is shown as sent. The relay stays Eastern (7.1).
- **Brightness:** cap 90 (provisional, see §3); levels, times and the live-game rule per 8.7; ~2 s fades; never above the
  cap; unknown clock = day value. Serial `+`/`-` pauses auto dimming until `x`.
- **Settings storage:** one JSON document in NVS (namespace `cfg`, key `doc`), at most 3000 characters:
  `{"v":1,"brightness":{"day":90,"night":33,"dayStart":"07:00","nightStart":"22:00","stayBright":true},"clock":{"tz":"America/New_York"},"system":{"name":"sports-board"},"page":{"theme":"black-orange"},"weather":{"show":true},"sky":{"show":true},"alerts":{"show":true},"sound":{"on":false,"vol":40,"quietStart":"22:00","quietEnd":"08:00","own":true},"place":{"zip":"","name":"","lat":0,"lon":0},"teams":{"list":[{"id":"nhl.chi","on":true}]}}`.
  A missing or bad value gets its own default; unknown keys are kept (rollback and update lose nothing); unreadable = all
  defaults. A change is all or nothing: validated, written, read back, then applied; on failure the old settings stay. A
  change that leaves the document as it is writes nothing. Safe mode runs on the defaults (name included), **except the
  teams, which stay the saved ones**, and leaves the saved document alone. Serial / web `C` prints it, with the place
  shown only as `set` or `none`.
- **Teams** (`teams.list`): up to 6 `{"id","on"}` in priority order, ids from `catalog/teams.json`. The board follows the
  entries that are on. A change sends the whole list, which replaces the saved one. A new board has an empty list. When
  loading, an entry without a usable id (text, 1-15 characters), a repeat and everything past the sixth are dropped, and a
  missing or bad `on` reads as on. An id this version does not know (saved by a newer one, before a rollback) stays in its
  place, is listed on the page, and is never polled or shown. A change is refused (400, `key` = `teams.list`, nothing
  changed) with: `The board can follow up to 6 teams.`, `That team is on the list twice.`, `The board does not know that
  team.` (an unknown id that is not saved already), `The Rochester Americans are not offered on this board.` (locked, and
  not saved already), or `The board could not read that change.` (not a list of `{"id","on"}`; `on` may be left out = on).
- **Place** (`place`, default none: `zip` and `name` `""`, `lat` and `lon` 0) changes only as a whole: a change that names it
  carries all four keys, else it is refused (400, `key` = `place.zip`, `Enter a 5-digit ZIP code.`). `zip` is `""` (no
  place; the other three are then stored as their defaults) or 5 digits; `name` 1-40 printable ASCII characters; `lat`
  -90..90 and `lon` -180..180, kept to 2 decimals. A damaged saved `place` loads as none. Reset removes it; safe mode
  has none. `weather.show` (default on) switches the weather cards, `sky.show` (default on, also for a document saved
  without it) the sun and moon card, `alerts.show` (the same) the weather alerts; each works without the others.
- **Weather** (`model/local_wx.*`): the poll task asks the relay `GET /v2/local?lat=..&lon=..` right after a good score
  poll, and between polls when it comes due (score polls can be hours apart); never in place of a score poll. Only with a
  place, `weather.show` on, no mock and no live team. Due at once for a new place or when switched on, else after the
  reply's `poll` seconds (kept within 300-3600, default 900); 5 min after a failure. 4 s timeout, reply at most 2 KB. A
  failure never touches the score polling, its status or the update rollback gate. A changed place or the switch going off
  drops the kept weather at once. `wx: null`, a reply without `t` or `code`, or weather older than 2 h shows nothing
  (it needs a clock). The board never looks a ZIP up, and its log never holds the ZIP, the town or the coordinates.
  Serial / web `s` adds one line, such as `weather: 28F code=73 age=120s next=780s`, or why there is none.
- **Sun and moon** (`model/astro.*`, `model/sky.*`): worked out on the board for the saved place, on the display loop; the
  relay is not asked. The chip has no double-precision hardware, so sunrise and sunset (today's and tomorrow's together)
  are worked out only when the local day, the place or the time zone changes, and the moon at most once a minute; neither
  without a place, with `sky.show` off, with no clock, during a mock or with a team live. The local day runs from midnight
  to midnight in the board's zone (23 or 25 h on the daylight-saving days); times are shown to the nearest minute. Tested
  against U.S. Naval Observatory tables (sunrise and sunset within 90 s, moon phases within 15 min). Serial / web `s` adds
  `sky: on moon=62%`, or why there is none. Sunrise and sunset times give the place away: they are never logged.
- **Weather alerts** (`model/alerts.*`): the poll task asks the relay `GET /v2/alerts?lat=..&lon=..` after the score
  polls (scores first, then alerts, then weather): only with a place, `alerts.show` on and no mock. While a team is `LIVE`
  only in the same pass as a score poll that just succeeded, so that a request never starts as the next one is about to.
  Due at once for a new place and when switched on, else after the reply's `poll` seconds (kept within 60-600, default
  120); 2 min after a failure. 4 s timeout (3 s during a game), reply at most 2 KB. Reply
  `{"v":1,"at":..,"poll":120,"alerts":[{"id","event","level","fast","from","until"}]}`: `level` `warning` / `watch` /
  `advisory`, `id` the same through an alert's updates, `until` 0 = not given, at most 3, most serious first; `[]` = none,
  `null` (with `at` 0) = the relay could not tell. A failure or `null` keeps what the board has. An alert leaves the screen
  at its `until`, all of them once `at` is 20 min old, and nothing shows without a clock. Another place or the switch going
  off drops them at once. `fast` marks a warning that interrupts a game again and again (8.3). The
  log never holds an id, an event name or the place. Serial / web `s` adds `alerts: 1 warning 0 watch 1 advisory age=40s
  next=80s`, or why there is none.
- **Alert samples:** serial / web `A` shows three made-up alerts for 3 min, first as new, then in turn; `A` again ends it.
  Between games `TEST STORM WARNING`, `TEST STORM WATCH`, `TEST WIND ADVISORY`; started during a game (a mock's counts),
  `TEST STORM WARNING` (fast), `TEST SNOW WARNING`, `TEST STORM WATCH`, and a sample is due again after 1 min instead of
  10. Also during a live game and a mock (`m ahl.roc=live_home`), not in the scripted evening, demo or safe mode; no place
  needed. With a mock on only samples show, never real alerts. Alerts always go by the real clock, not the mock's. Real
  alerts are kept aside and none is marked seen; a real new one that would show ends the samples.
- **Amerks unlock:** NVS `bb`/`ahl`, outside the settings, so Reset keeps it. Set by the upgrade below or by the USB-only
  serial command `Y` (which also locks again; a saved Amerks entry stays and is still followed). The AHL feed is for the
  owner's household only (§4): a board to be given away is fully erased before its last flash.
- **Upgrade from the fixed list** (Amerks, Bills, Sabres), once, at boot, before the event ids are loaded
  (`model/upgrade.*`): due when the saved document has no `teams` key (an unreadable document counts as none) and any of
  the old event id keys `bb`/`evid`, `evid_s`, `evid_r` exists. It saves the list `ahl.roc`, `nfl.buf`, `nhl.buf` (all
  on), unlocks the Amerks and copies the old ids to `evt` (never over an id already there). Brightness, zone and name are
  untouched. The old keys stay, so a rollback works. Order of writes: ids, unlock, document last (the `teams` key marks it
  done), so a power cut at any point leads to a retry. If a write fails, the board uses the list for this run and tries
  again at the next boot; a settings change saved meanwhile carries the list (and writes what was still owed first).
  Reset saves an empty list, so the upgrade does not run again.
- **Board name** (`system.name`, default `sports-board`): 1-24 letters, digits and dashes (no dash first or last), stored
  lower case; the address is `http://<name>.local`. A new name is announced at once; the router's list and the setup
  portal pick it up at the next restart.
- **Page colors** (`page.theme`, default `black-orange`): the color theme of the settings page only; the board's screens
  keep each team's own colors. The page has 12 themes (the list is in `firmware/data/app.js`, the colors in `style.css`).
  The board stores any id of 1-24 letters, digits and dashes (no dash first or last), lower case, and knows no list; an
  id the page does not know shows the default colors and is left as it is. Reset puts the default back. A bad value is
  refused (400, `key` = `page.theme`): `Pick page colors from the list.` The green "saved" and red error colors are the
  same in every theme. The phone remembers the last colors shown, so a reload does not flash the default.
- **Settings page:** `http://<name>.local` (LAN only, no login): live picture, day / night brightness and start times,
  **My teams** (add, order, switch off, remove), stay bright during games, a line saying what is in use and why, **Use this now** for each level (8.7), time zone,
  board name, version / address / signal / uptime, page colors, check for update, reset to defaults (which also removes the teams
  and the ZIP code). **Weather and sky** (between Brightness and Clock): `ZIP code` box with `Save`, the town found,
  `Remove`, the switches `Weather`, `Sun and moon` and `Weather alerts` (off limits without a ZIP: `Enter your ZIP code first.`;
  the last says only warnings show during a game, and that it does not replace phone alerts or a weather radio) and the linked credits `Weather data by Open-Meteo.com`
  and `Alerts: NOAA National Weather Service`. The page looks the ZIP up at the relay (`GET <relay>/v2/place?zip=`) and saves the whole
  place in one change; an answer that arrives after the box was edited is dropped. **Sound** (after Weather and sky): the switch `Sounds`, `Volume`, buttons
  to hear each sound now (they send `N ...` to `/cmd`), `Quiet from` / `Quiet until`. Source `firmware/data/`, gzipped into the app image at build (OTA updates it too). Dragging a brightness
  slider holds the panel at that level for 5 s after the last step (not in demo or calibration, or after `+`/`-`).
- **Settings API** (`model/settings_api.h`):

  | Request | Reply |
  |---|---|
  | `GET /api/settings` | 200 the document |
  | `POST /api/settings` (partial document) | 200 the whole document; 400 `{"error","key"}`; 500 `{"error"}` not saved |
  | `POST /api/settings/reset` | 200 the document; 500 |
  | `POST /api/brightness-preview` `{"pct":40}` | 204; 400 |
  | `POST /api/brightness-hold` `{"use":"day"\|"night"\|"schedule"}` | 200 the brightness object; 400; 409 clock unknown |
  | `POST /api/update-check` | 202; same guards as `u` |
  | `GET /api/status` | `version`, `channel`, `name`, `ip`, `rssi`, `uptimeS`, `safeMode`, `updating`, `time`, `zones`, `brightness`, `ahl` (bool: the Amerks are offered), `relay` (the relay's base address) |
  | `GET /api/frame` | 4096 bytes, the last frame shown: 64x32 RGB565 little-endian |

  The brightness object is `{"use":"day","pct":90,"why":"game","until":0}`: `use` = `day` | `night`, `why` =
  `schedule` | `game` (day level only because of `stayBright`) | `hold` | `manual` (calibration, test screen, `+`/`-`),
  `until` = epoch seconds the hold ends, 0 when not held.

  Every POST needs `Content-Type: application/json` (else 415), so another web site cannot change the settings; a body
  over 3000 bytes gets 413.
- **Polling:** obey `poll`; 5 s HTTP timeout; exponential backoff 10 s doubling to a 60 s cap; keep last good data per team. A returning WiFi link polls at once.
- **WiFi outage:** while down (saved network, no portal) `WiFi.begin()` is retried every 30 s; after 15 min down the board restarts (software reset, not a crash).
- **OTA:** nightly 03:00 board time + random 0-45 min; manifest from the **new** relay; newer SemVer only, 64-hex sha256, https URL; poll `/v2/board` first and
  update only if it succeeded that cycle (also when the reply has no block for any picked team: the update may be the cure); stream into the other slot while hashing; verify before bootable; progress screen. No update while any game is
  `in` or within 3 h of a start. Per-version install counter in NVS (3 unvalidated installs = skip). Serial `u`, `u!`, `v`.
- **Backup (relay gone):** when the relay gives no valid manifest (no answer, an error, a rejected one), the nightly check and
  serial `u` / `u!` ask GitHub for the same file, `releases/download/channels/<channel>.json`, where CI writes it. The
  image always came from GitHub. An install still needs a good poll first, with one exception: after **24 h on WiFi without
  one good poll** (`OTA_RELAY_GONE_S`, counted from boot, WiFi outages left out) the relay counts as gone and the nightly
  check installs a newer version without it, whatever the board last heard about games. The three-strikes limit and the
  rollback stay, so **the release that moves boards to a new relay must already have the new address built in**: it validates on its
  first good poll there, else the old image is back after 20 min. The update-now switch never uses the backup.
- **Update now (owner switch):** besides the nightly window the OTA task fetches the manifest every **5 min + 0-60 s**, only
  after a good `/v2/board` poll (not while a `?mock=` fixture is shown), never while the running image is pending verify and
  never during a download (same task, off the render loop). Without `"now": true` this only logs one line, including the
  free heap and the heap low-water mark (`ESP.getMinFreeHeap`, each check is a TLS handshake). With it, the board installs
  at once, ignoring the night window and the game / start-time guards (the `u!` path: same forced poll, which
  must succeed, HTTPS download, SHA-256 check, attempt counter, reboot, 20 min rollback gate), but only if `version` is
  newer (SemVer) and that version has not used up its 3 install attempts (unlike `u!`, the limit is never ignored, so a
  version that keeps rolling back stops after 3; a flag left on for the installed version does nothing). A download that
  fails (network, SHA mismatch) counts in RAM; after 3 failures of one version the switch is ignored until the next
  reboot (the nightly check still tries). Decision: `otaDecideNow` in `model/ota_policy`. Rob sets / clears the flag with
  the `update-now.yml` workflow (`gh workflow run update-now.yml -f channel=beta -f now=true`; needs the file on `main`,
  the default branch) or `tools/update_now.sh beta true`; both rewrite `<channel>.json` in the `channels` release, and the
  next tagged release rewrites it without `now`. A flip reaches boards within about 2 min (relay cache 60 s) plus up to
  6 min until their next check. `v` shows when the next update-now check is due.
- **Channels:** dev unit = `beta`, Rob's unit = `stable`; releases go dev -> `beta` first, then `stable`.
- **Rollback:** app rollback enabled; the new image validates after a drawn screen **and** one good `/v2/board` reply in which it could read a block of at least one picked team (any good reply when no team is picked); else reverts after 20 min. `-DBB_FAIL_VALIDATION=1` (tag containing `-bad`) tests it.
- **OTA log:** release CI live 2026-12-06 (`v0.2.0-beta.1`, beta only; dev board was on `0.1.1`). Board version is visible without USB: `/board` requests carry `User-Agent: SportsBoard/<version>` (read it in `wrangler tail`, never IPs).
  - 2026-12-06 night 1: dev board installed `0.3.0-beta.1` over WiFi at ~03:14 ET (from `0.1.2`), rebooted into app1, OTA state VALID, no failed attempts. No USB attached.
- **Web control:** `http://<name>.local/dev` (LAN only, not linked from the settings page), same commands as serial except
  `W`/`Y`/`P`/`H`/`J`; console output mirrored (8 KB). The settings page's sound buttons use the same `POST /cmd`. A command sent by a browser is taken only from the board's own page (`Origin` = `Host`, else 403), so another
  website cannot send one. On a Mac, `curl` to `.local` can stall 5 s on IPv6 lookup: use `curl -4` or a browser.
- **Partitions:** as Bills `partitions_32mb.csv` (nvs/otadata offsets kept, two 8 MB OTA slots, coredump).
- **Watchdog:** 30 s task WDT over loop, poll and OTA tasks; long blocking calls leave the WDT and are supervised (abort after 75 s).
- **Safe mode:** 3 abnormal resets in 10 min -> static `SPORTS` / `BOARD` screen, WiFi/poll/OTA still run; ends after 30 min of clean uptime.
- **Offline:** last screen stays; after 2 min NO INTERNET; a live game with no good poll for 3 min hides its clock.
- **Panel self-heal:** the panel has gone dark while the controller kept running (cause unproven: FM6126A driver
  registers, or the LCD_CAM/GDMA output path). Every 5 minutes (`PANEL_REINIT_MS`) the display is fully restarted: the
  panel object is torn down (frame buffers, DMA descriptors and GDMA channel freed, LCD_CAM clock-gated) and rebuilt
  (FM6126A init, LCD_CAM + GDMA setup), then the current frame is redrawn; dark for well under 100 ms. It is deferred while a
  celebration animation or a sound plays and never runs during an OTA download/flash write. A register health check every second
  (LCD_CAM clocked and transmitting, every HUB75 pin still routed to its LCD signal) restarts at once after 2 failures in
  a row (at most once a minute). If internal DMA memory is low the restart is done in place, without allocating.
  Serial `i` restarts now, `I <n>` runs n back to back and prints the free heap before/after, `k` runs the health check. The same rules as the Bills Board (2026-12-24); every
  team's animations defer it. All drawing, serial and web commands run in the loop task, so nothing draws during a restart.
- **Soak stats:** serial `S` plus a compact log line every 10 min.
- **Demo mode:** compile flag/serial command cycles every screen and animation with fixture data, including scripted overlap evenings.
- **Boot priming:** first good poll after boot records event ids only (8.4).

## 10. Testing
- Relay: vitest, every fixture -> expected `/board` JSON (per block, then composed); body-size assertion (<= 2 KB); `wrangler dev`; mock composer.
- Director: host unit tests with injected time replaying scripted evenings (8.8, three-game overlap, break handover, boot priming, source flip).
- Firmware: golden-frame tests against `assets/mockups/raw`; demo mode vs mockups on the panel; serial logs.
- Mockups: `python3 -B tools/mockups/hockey.py && python3 -B tools/mockups/check_bold.py` must report 0 violations.
- Real games: dev unit through one Sabres night, one Amerks away night and one overlap night before the `stable` unit is flashed.

## 11. Open items to verify
1. ~~Live NHL capture, Sun 12/6 Sabres at SEA~~ **Done 2026-12-06:** `LIVE`/`CRIT`, the intermission clock, `landing.situation` (BUF and SEA power plays) and the goal fields were checked against a real capture; findings in `docs/data-sources.md` ("Verified live"), fixtures in `relay/test/fixtures/nhl/live/`.
2. **Amerks away, Fri 12/11 7:00 PM at HFD:** first real test of the HockeyTech live path; Rob supplies the key before 12/11 (2026-12-05); save AHL fixtures at that game (no AHL JSON fixture exists; field names are unverified).
3. ~~Panel look~~ **Done 2026-12-05:** Rob viewed `cmp_headers`, `cmp_golds` and all hockey mockups on the real panel; all approved as drawn (SGOLD, SNAVY unchanged).
4. Worker CPU: Rob is on Workers Paid ($5/month: 10M requests and 30M CPU-ms a month included), so the free plan's
   10 ms/request CPU limit and 100k requests/day do not apply. The measured 9-29 ms per request is fine at no extra cost;
   10 ms stays a nice-to-have, not a blocker. Still cache each upstream separately, NHL `landing` not play-by-play except
   while live, and never the 1.4 MB ESPN team schedule on the hot path.
5. Amerks power-play derivation from the penalty list (best-effort in v1).
6. Bills `drawNextHeader()` has no width check (`AT MIA`, `VS NYJ` overflow ~4 px); the Bills Board has since fixed it (7e2bebb: AT/VS centered on the bar split, team centered in x39-63) and this board's Bills next header uses the same layout (2026-12-14).
7. Names approved 2026-12-05: **public** GitHub repo `sports-board`, Cloudflare Worker `sports-board-relay`. Created at the
   start of phase 1, not before.

## 12. Phases (stop after each; Rob sees something at the end)
| Phase | Work | Rob sees |
|---|---|---|
| 0. Pixels | Mockups clean (done in this repo); demo build of stills on the panel; header side-by-side; confirm colors | Sheet + Sabres/Amerks/Bills headers on real LEDs |
| 1. Relay: Bills + Sabres | New repo/Worker (after approval); `bills` block; NHL source with live fixtures; ESPN fallback; `/board`, composable mock, tests | `/board` live during a Sabres game |
| 2. Relay: Amerks | HockeyTech source (secret), amerks.com fallback, AHL table, fixtures from an away game | `/board` with all three; a home game showing `detail:false` |
| 3. Firmware base | Copy firmware; new names/pins/SSID; parse `/board`; Bills slot only | Board acting as a Bills board on the new relay (mock) |
| 4. Hockey screens | `HockeyState`, `TeamStyle`, renderer, animations, golden-frame tests, demo mode | Demo loop of every hockey screen and animation |
| 5. Director | Idle/live playlists, breaks, finals, event queue, night rule; scripted-evening tests | A mocked overlap evening on the panel |
| 6. OTA + soak | Release CI and channels for the new repo; soak (Sabres night, Amerks away night, overlap night); beta -> stable | Beta board through real games, then `stable` |

Deferred options, not in v1: **lineup card** (`card_lineup.png`, three B8 rows: who plays when), **scores card** (`card_scores.png`, live scores as rows),
Amerks home score-only or dimming, shots-on-goal / empty-net lines, local clock ticking, "close and late" priority boost.
