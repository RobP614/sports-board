# ESPN live captures, BUF @ NE (game 401873105), 2026-12-06

Unmodified public ESPN bodies saved whenever the scoreboard's `situation.lastPlay` changed. `sb-HHMMSS.json` = NFL
scoreboard, `sum-HHMMSS.json` = `summary?event=401873105`; HHMMSS is the local (EST) capture time (+5 h = UTC).
Used by `test/live_20261206.test.ts`.

| Time | lastPlay | Why it is here |
|---|---|---|
| 183104 | Passing Touchdown (4018731052718), text ends at "TOUCHDOWN." | TD just logged; no PAT text yet |
| 183137 | Official Timeout | red-zone trap: `isRedZone` true, `possession` BUF, no `possessionText` |
| 183445 | Kickoff | the summary's TD play now carries "T.Bass extra point is GOOD" (PAT) |
| 184604 | End Period ("END QUARTER 3") | status already period 4, 15:00 |
| 185420 | Timeout ("Timeout #1 by NE at 11:33.", `team` = BUF, the team with the ball) | `brk` to_opp; BUF 1st & Goal at NE 5, red zone stays on |
| 192106 | Two-minute warning ("Two-Minute Warning") | real `brk` 2min; BUF 4th & Goal at NE 1, red zone stays on |
