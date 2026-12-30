# Weather, sun and moon, weather alerts: design

Date: 2026-12-30. Status: approved by the owner 2026-12-30. Firmware 0.5.x, branch `weather`. Built on the owner's board
first; boards on `stable` (0.4.x) get it later over WiFi.

## What the owner approved
- Settings page section **Weather and sky**: one ZIP code box that shows the town it found, and three switches: Weather,
  Sun and moon, Weather alerts (works with the other two off). No ZIP = nothing shows. US only.
- **Between games only:** weather about 16 s after the next-game cards; sun and moon share one short turn. Never during a
  live game, a held final, or the 30 min pre-game focus.
- **Alerts:** warning red, watch orange, advisory yellow, then when it ends.

| When | What shows |
|---|---|
| No game on | A new alert right away, then in turn with the other cards until it ends |
| Game on: tornado, severe thunderstorm, flash flood, snow squall warning | Within a few minutes of issue, then about every 10 min |
| Game on: any other warning | Once, then only at breaks in the game |
| Game on: watch, advisory | After the game |

  Never over a goal or touchdown. The page says it does not replace phone alerts or a weather radio.
- Scores come first. Old weather and alerts leave the screen instead of staying up.
- **Steps, each shown to the owner before the next:** 1 ZIP and weather; 2 sun and moon; 3 alerts between games; 4 alerts
  during games. Every relay deploy needs the owner's OK.

## Approaches considered
1. **Relay fetches, board draws (chosen):** small replies, one place to fix a source, as for the scores.
2. Board asks Open-Meteo and NWS directly: large replies on a small heap, and a source change needs new firmware.
3. Relay keeps each board's place: breaks the stateless relay.

The sister project ShackBoard already has the feeds, icons, screens and sun/moon math; port them, without its radio parts.

## Step 1: contract
### Relay
`GET /v2/place?zip=10001` -> 200 `{"v":1,"zip":"10001","name":"New York, NY","lat":40.71,"lon":-74.01}`
- `zip` must be 5 digits, else 400 `{"error":"..."}`. Unknown: 404 `{"error":"No town found for that ZIP code."}`. Source
  down: 502 `{"error":"..."}`.
- Open-Meteo geocoding, US results only (`countryCode=US`, and the result's own `country_code` checked). `name` = town and
  two-letter state (DC and territories too), at most 40 characters. lat / lon 2 decimals. Cached 7 days; a 404 1 hour.

`GET /v2/local?lat=40.71&lon=-74.01` -> 200
```json
{"v":1,"ts":1798650000,"poll":900,
 "wx":{"at":1798649900,
  "cur":{"t":28,"feels":17,"rh":71,"wind":14,"code":73,"day":true},
  "daily":[{"dow":"WED","hi":31,"lo":22,"code":73,"pop":70},{"dow":"THU"},{"dow":"FRI"}]}}
```
- Fahrenheit, mph, whole numbers. `daily` = today and the next two days, local to the place. `at` = when the data was
  fetched from the source. `code` = WMO weather code. Optional numbers may be `null`; `t` and `code` never are.
- lat / lon rounded to 2 decimals before anything else (cache hits, privacy). Bad ones: 400.
- Cached 10 min. Source down: last good up to 2 h old, with its own `at`; older or none: `"wx":null` (still 200).
- Later steps add `alerts` next to `wx`; the board ignores what it does not know.
- Never log a ZIP or coordinates.

### Board settings
`"place":{"zip":"10001","name":"New York, NY","lat":40.71,"lon":-74.01}`, default zip and name `""`, lat and lon `0`;
`"weather":{"show":true}`.
- `place` changes only as a whole: a change that names `place` must carry all four keys, valid, else it is refused
  (`key` = `place.zip`, `Enter a 5-digit ZIP code.`). zip = `""` (no place; the other three are stored as their defaults)
  or 5 digits. name: 1-40 printable ASCII characters. lat -90..90, lon -180..180, stored with 2 decimals.
- A saved document with a damaged `place` loads as no place. Reset removes it. Safe mode has no place, so no weather.
- The **page** looks the ZIP up at the relay (it knows the address from `relay` in `GET /api/status`) and saves the whole
  place in one change. The board never looks a ZIP up.
- The board's log never prints the ZIP, the town or the coordinates.

### Board: fetching
In the poll task, right after a good score poll, never in place of one; also between score polls when it comes due (they
can be hours apart with no game near). Only while the last score poll was good, and when a place is set, `weather.show` is on,
no mock is shown, no team is live, and it is due: at once for a new place or when switched on, else after `poll` seconds
(kept within 300-3600); 5 min after a failure. Own timeout 4 s. A failure never touches the score polling, its status or
the update rollback gate. The place changing or weather being switched off drops the kept weather at once.

### Board: cards
Two idle cards after the NEXT cards and before the clock, 8 s each, two pages of 4 s:
- **Weather now:** icon at 2x, temperature in B16 (B12 when wider than 23 px), degree and F in grey when they fit. Bottom
  line page 1 `WIND 14 MPH` (`WIND 100` when too wide, `WIND --` unknown), page 2 `FEELS 17` when 3 or more from the
  temperature, else `HUMID 71%`; if that is unknown too, page 1 stays.
- **Next 3 days:** a row per day: day grey, icon, high white, low teal; page 2 the rain icon (snow on a snow day) and the
  chance in white, `--` unknown. No chance known for any day: one page.
- Shown only with weather whose `at` is at most 2 h old (needs a clock). Not in held finals, the pre-game focus, live
  play, mocks, the scripted evening or demo.
- Pixel source: ShackBoard `tools/mockups/v2.py` `weather_now()` / `forecast()`, with the wind line above.

### Page
Section **Weather and sky** between Brightness and Clock: `ZIP code` box (numeric keyboard) with a `Save` button, the town
found, a `Remove` button when one is saved, then the switch `Weather` with the help text `Shows the weather between games.`
Without a ZIP the switch is off-limits and the help text says `Enter your ZIP code first.` Credit, linked:
`Weather data by Open-Meteo.com`. Texts: `Looking up...`, `No town found for that ZIP code.`, `Could not look that up. Check
your internet and try again.` Reset text: `Puts brightness, time zone, page colors and board name back to how they were when
new, and removes all your teams and your ZIP code.`

## Step 2: sun and moon
Board and page only; the relay does not change.

### Settings
`"sky":{"show":true}`, a plain on/off row. Independent of `weather.show`: either can be on alone. Needs a saved place.

### Math
`src/model/astro.{h,cpp}` ported from ShackBoard with its U.S. Naval Observatory test cases; only what these screens use
(sun crossing, moon phase). The place is the saved one, the local day and the shown times follow the board's time zone.
Worked out when the local day, the place or the zone changes, not on every frame.

### Card
One idle card, 8 s, after the weather cards (or after NEXT without them) and before the clock, two pages of 4 s, sun first:
- **Sun:** navy bar `SUN` in yellow; `RISE` yellow and `SET` amber at the left, times in white at the right (`7:46 AM`; when
  that would touch the label or pass the edge, `10:46P`). Today's times; after today's sunset, tomorrow's. No such event
  that day: `--`.
- **Moon:** navy bar `MOON` in the moon color; the disc (18 px, lit side as seen from the north, unlit part dark grey);
  `62%` white and `WAXING` / `WANING` grey. When the percentage rounds to 100: `FULL`, to 0: `NEW`, one white word centered
  beside the disc, no percentage.
- Shown with a place, `sky.show` on and a known clock. Never in held finals, the pre-game focus, live play, mocks, the
  scripted evening or demo. A game going live, or the switch going off, ends it at once.
- Pixel source: ShackBoard `v2.py` `moon_disc()` / `sun_moon()` page 2, and the approved sun page (`SUN` bar, two rows).

### Log
The `s` status gets `sky: on moon=62%` or why there is none. Sunrise and sunset times give the location away, so they are
never logged, like the ZIP, the town and the coordinates.

### Page
Switch `Sun and moon` under `Weather`, help `Shows sunrise, sunset and the moon between games.`; without a ZIP it is
off-limits with `Enter your ZIP code first.`, like `Weather`.
