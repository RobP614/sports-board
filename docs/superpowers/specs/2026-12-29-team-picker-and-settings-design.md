# Team picker and settings page: design

Date: 2026-12-29. Status: draft, waiting for the owner's approval. Milestone: the first Sports Board that can ship to someone else.
Read with `docs/SPEC.md` (this document overrides it where they differ; update the SPEC as each part lands).

## 1. Intent

One Sports Board for any fan. Today the board follows three teams that are written into the firmware and the relay
(Bills, Sabres, Amerks), and nothing can be adjusted. Boards are now going to people who follow other teams, so the
owner must be able to pick teams and set the brightness from a phone, with no rebuild and no help.

**Success:** a new board is plugged in, joined to WiFi, and shows its owner's teams at a comfortable brightness. The
existing board updates over the air and looks exactly as it did the day before.

## 2. Scope

**In this milestone**
1. A settings page served by the board on the home network.
2. Brightness: day and night levels, and the time each starts.
3. A time zone setting.
4. A team picker, up to 6 teams in priority order. **First release: the Bills and any NHL team.** Second release, over the air: every other NFL team.
5. Everything needed to ship a second board on the `stable` channel.

The split is a proposal: the first board being given away needs the Bills and the Blackhawks, and the other 31 NFL teams are about a third
of the work.

**Later milestones, each with its own design** (delivered over the air): weather and separately switched weather alerts;
season countdown; MLB; NBA; moving the Bills Board to this firmware. Nothing here may block them, but build nothing
for them beyond what section 5 says about the settings format and league field.

**Not goals:** remote control from outside the home network; accounts; team logos; more than one game on screen at once;
any AHL team other than the Amerks.

**Would make this a failure even if it works**
- The existing three-team board looks or behaves differently after the update, apart from the changes listed in 4.7.
- Someone needs a computer, a cable or an app to set it up.
- A bad setting makes the board look dead or stops updates arriving.

## 3. Approaches considered

| Approach | Trade-off |
|---|---|
| **A. One firmware, teams chosen on the board (picked by the owner)** | Most work now: team identity, celebrations and the relay contract become data. One version to maintain; the owner of each board can change teams at any time. |
| B. A separate build per person with teams compiled in | Quick for one board. Every new person or change of mind needs a build and a release channel, and fixes must go out several times. |
| C. Keep the three fixed teams and only add on/off switches | Smallest change, but cannot show the Blackhawks at all. |

Also decided by the owner: a local page only. Live remote control was offered and declined.

## 4. What the owner sees

### 4.1 Settings page
`http://sports-board.local`, laid out for a phone, in the style of the Shack Board page: a live picture of the board at the
top, sections below, plain-English help under each setting.

```
+--------------------------------+
|  Sports Board                  |
|  [ live picture of the board ] |
|--------------------------------|
|  MY TEAMS                      |
|   1  Bills       NFL  [on]  ^v x
|   2  Blackhawks  NHL  [on]  ^v x
|   [ + Add a team ]             |
|--------------------------------|
|  BRIGHTNESS                    |
|   Day    [-------o-] 90%  from 7:00 AM
|   Night  [--o------] 33%  from 10:00 PM
|   Stay bright during games [on]|
|--------------------------------|
|  CLOCK    Time zone [Eastern v]|
|--------------------------------|
|  ABOUT    version, address,    |
|           check for update     |
+--------------------------------+
```

- **Add a team:** choose the league, then (until the second release the NFL list holds only the Bills) the team from a list of full names ("Chicago Blackhawks").
- **Switch:** hides a team without removing it. **Arrows:** change priority. **x:** removes it.
- A change is saved and shown on the board as soon as it is made; there is no Save button. A refused change puts the old
  value back on the page and says why.
- The existing command page moves to `/dev`, unlinked from the settings page, with the same command allow-list.
- **Board name:** the `.local` name can be changed under ABOUT (default `sports-board`), so two boards can share a network.
- **New board or Reset settings:** no teams chosen. The board shows the neutral clock card and the page opens on "Add a team".
- No password. Anyone on the home WiFi can open the page, as with the current page.

### 4.2 Finding the page
`.local` names do not work on every phone, so the board can show its address. A **short press of BOOT** (released before 1 s)
shows `SETUP AT` and the IP address on two lines (`192.168.` / `100.100`) for 20 s. It also shows once for 60 s after a
board joins a WiFi network for the first time. A 5 s hold still clears the WiFi. The address screen never interrupts a celebration.

### 4.3 Brightness
- Sliders run from 10% to 100%, where 100% is `BRIGHTNESS_CAP` (90 of 255). The cap does not change: there has been no power measurement.
- Levels are stored as percentages and converted on the board. The defaults must give today's exact values (81 and 30 of 255).
- Day starts at 07:00 and night at 22:00 by default. Equal times mean the day level all the time.
- "Stay bright during games" is on by default and keeps today's rule, including the exception for games starting at 21:30
  or later. Off means the schedule always applies.
- Dragging a slider shows that level on the panel, so night can be set in daylight; the schedule resumes 5 s after the last change.

### 4.4 Time zone
Choices: Eastern, Central, Mountain, Arizona, Pacific, Alaska, Hawaii; default Eastern. **Every** time the board uses follows it: the
clock, game days and start times, GAME DAY from 08:00, finals clearing at 06:00, the brightness schedule, the 21:30 rule and the
03:00 update window. The board must build all day and time text itself from epoch seconds; the relay's Eastern strings are no
longer shown.

### 4.5 Teams on the screen
- NFL teams get today's Bills screens and celebrations; NHL teams get today's Sabres screens and celebrations, with the same
  live detail. Each uses its own abbreviation, short name and colors.
- **Priority** is the list order. It replaces the relay's fixed `order` in SPEC 8.3.
- **One game, two picked teams:** the game is shown and celebrated once, from the side of the team higher in the list.
- **More than 3 games live:** the featured game gets 16 s, every other game 8 s. One to three live games keep SPEC 8.3.
- **Clock card:** `GO <TEAM>` steps through the switched-on teams in list order.
- **No teams, or all off:** a neutral clock card, with `SPORTS BOARD` in place of `GO <TEAM>` (split over two lines if it does not fit).
- **Adding a team during its game:** the live score appears after the next poll; no celebration plays for anything that already happened.

### 4.6 Rochester (AHL)
The AHL feed was accepted on 2026-12-05 for the owner's household only, not for other users (SPEC 4). So the AHL choice is
**hidden by default** and only Rochester is offered. It is unlocked by a flag kept on the board, set in one of two ways: automatically when a board
that already followed the Amerks updates to this version, or by a command over USB only. The flag is not in the settings, so a
settings reset does not remove it. The boards shipped to other people never have it: a board that ever ran the old firmware would unlock itself, so a
board to be given away is **fully erased before its final flash**, and the shipping checklist confirms AHL is not offered.

### 4.7 The existing board after the update
It must come up as Amerks, Bills, Sabres in that order (today's live priority), brightness 81/30, 07:00/22:00, Eastern, AHL
unlocked, and must not replay a past celebration. The accepted visible differences are: the `GO <TEAM>` order follows the list, and the
address screen on a short BOOT press.

## 5. How it fits together

```
teams catalog (one file) --generates--> firmware table + settings-page list
                         --generates--> relay table (ids, ESPN / NHL codes, colors)

settings page <-> settings on the board --> team list, brightness, time zone
                                             |
board --GET /v2/board?teams=nhl.chi,nfl.buf--> relay --> ESPN / NHL / HockeyTech
```

### 5.1 Teams catalog
One checked-in data file is the only place a team is described: id (`nfl.buf`, `nhl.chi`, `ahl.roc`), full name, abbreviation, short name
for the panel (`BILLS`, `HAWKS`), bar color, lettering color, two celebration colors, and the upstream codes (ESPN and NHL
abbreviations differ, for example `LA` and `LAK`).
- Start from the public color lists, then apply the LED rules in SPEC 6 (dark colors look muddy). Bills, Sabres and Amerks keep their
  hand-tuned values.
- The generator **fails** if a short name is too wide for the clock card or a celebration, if any lettering is too close to its bar, or if two ids match.
- The owner approves one sheet showing every team's header and clock card before the catalog is final.

### 5.2 Relay
- New `GET /v2/board?teams=<ids>`: at most 6 ids; order kept; repeats and unknown ids are dropped, not errors; an empty list is valid and returns
  `ts` and `poll` 900. Reply: `{v:2, ts, poll, stale?, teams:[{id, ...block}]}` in the order asked.
- The NHL block is today's hockey block, and the NFL block is today's Bills block with `buf` renamed `us` and `poss` using `US`/`OPP`. Both carry the game's upstream id, so the board
  can spot two picked teams in one game, and an epoch start time.
- **Finals:** `/v2` keeps a final, with `next` alongside, until 06:00 in Hawaii, and the board clears it at 06:00 its own time. (Today the relay ends it at
  06:00 Eastern, which would be 03:00 on a Pacific board.)
- The NFL break values `to_buf` / `to_opp` become `to_us` / `to_opp`.
- Caching is per team, on top of per-league upstream caching. On workers.dev this is held per Cloudflare instance only (SPEC 7.4), which is
  enough for a handful of boards; a custom domain is not needed now.
- The relay stays stateless and learns nothing about a board beyond its team list.
- **`/board` does not change** and stays until no board uses it. The relay is deployed before any firmware that needs `/v2`.
- Reply budget: 4 KB with 6 live teams, asserted in tests.

### 5.3 Firmware
- The fixed three-team enum and arrays become up to 6 slots, each pointing at a catalog entry. Phase, event queue, merge and director logic keep
  their rules.
- Last-played celebration ids are stored per team id, not per slot, so reordering never replays one. The three existing ids are carried over.
- A changed team list triggers an immediate poll. Removing a team drops its data and any waiting celebration.
- Celebrations: generate each NHL team's goal and win animations at build time from `tools/mockups/hockey.py`, which already takes a team. The
  three existing teams' frames must stay pixel-identical. Check the image size stays comfortably inside the 8 MB slot.
- No change to the panel self-heal, watchdog, safe mode or rollback.

### 5.4 Settings storage
- One versioned JSON document in NVS (new storage code: the Shack Board keeps a LittleFS file, which this board does not mount), with the Shack Board's rules: schema-driven validation, unknown keys kept, a bad value
  replaced by its default without touching the others, a bad document replaced by defaults.
- **Safety:** every value is clamped when loaded, not only when saved. Safe mode ignores the settings and uses defaults. Updates never depend on a
  setting. Clearing the WiFi keeps the settings; a separate "Reset settings" button on the page restores defaults.
- Team entries hold only an id and a switch. An id missing from the catalog is kept but not shown, so a rollback loses nothing.

## 6. Reuse
From `~/Documents/ShackBoard`: settings store and schema generator, the page's look and controls, the embedded compressed page, the live picture, and the
time zone rules (these replace the fixed Eastern module everywhere it is called). Leave behind its screens, password and backup features. Copy, do not share code between the repos.

## 7. Testing
- Relay: fixtures for at least three non-Buffalo NFL and NHL teams, including one whose ESPN and NHL codes differ; `/board` output unchanged on every
  existing fixture.
- Firmware: every existing golden frame and scripted evening still passes with the three original teams. New cases: 0, 1 and 6 teams, two picked teams in one game,
  reorder during a game, a removed team with a celebration waiting, each time zone across a daylight-saving change, corrupt settings, upgrade from the current version.
- Bold-style check on every new or changed frame.
- Page: tried on an iPhone and an Android phone.
- On the owner's board (beta): the upgrade in 4.7, then real NHL games with at least one non-Buffalo NHL team, and a real Bills game if one is left, before anything goes to `stable`.

## 8. Order of work (stop and show the owner after each)
1. **Settings page:** storage, page, brightness, time zone, address screen, `/dev`. Still three fixed teams.
2. **Relay:** catalog and `/v2/board`.
3. **Team picker:** catalog sheet for approval, then slots, screens, celebrations and picker. Beta on the owner's board, real games.
4. **Ship:** first `stable` release, flash the new board with the stable build, set its teams and time zone, run it for at least 24 hours including a live
   game and one update over WiFi, then pack it. The stable build has never run on any board, so this soak is not optional. Give the board its own
  name while both are on one network. Write its one-page setup card.
5. **Other NFL teams:** 31 more catalog entries, the relay's NFL source for any team, team-neutral wins. Released over the air. If the NFL season has
   ended, recorded games stand in for the live-game test.

If time runs short, the ship date moves rather than skipping the live game or the update test: after shipping there is no cable to fall back on.

## 9. Left to the builder
File layout, page markup, exact B8 layout of the address and neutral clock screens (mockups to the owner first),
internal names, and test structure.
