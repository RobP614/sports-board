# Sports Board — Claude Code project brief

A 64x32 LED scoreboard that follows the **Buffalo Bills (NFL), Sabres (NHL) and Amerks (AHL)**. It is for Rob and
his wife: it must "just work" — plug in, join WiFi once from a phone, done. No home server, no fiddling.

**Read `docs/SPEC.md` before writing code.** It is the source of truth for the relay JSON contract, rotation rules,
screens, colors and behavior. The mockups in `assets/mockups/raw/` are pixel-exact (1 px = 1 LED); match them.

## Repo layout
```
docs/SPEC.md           full spec (source of truth)
docs/data-sources.md   feed research (NHL, ESPN, AHL/HockeyTech), terms notes
fixtures/              saved real upstream responses (nhl-api, nhl-espn, ahl)
assets/mockups/        raw/ true 64x32 PNG/GIF, led/ 10x previews, sheet.png; raw/bills/ = reused Bills screens
tools/mockups/         fonts.py, font_big.py, render.py, hockey.py, check_bold.py, export_frames.py
relay/, firmware/      NOT created yet (phases 1+); will follow the Bills layout
```

## Reference repo
`/Users/robphillips/Documents/Bills` is the Bills board and is **READ-ONLY** here: copy from it, never edit it,
commit in it, or run git commands that change it. This is a separate project with its own repo, Cloudflare Worker
and GitHub repo (names TBD; Rob must approve creating them). Never reuse `bills-board-relay` or Bills releases/channels.

## Hardware (same as Bills; Rob has the parts)
Waveshare ESP32-S3-RGB-Matrix (N32R16) + Waveshare RGB-Matrix-P4-64x32, 5 V 3 A USB-C into POWER. Brightness cap
**90/255** (no USB meter; do not raise without measuring). Pin map: Bills `firmware/include/pins.h` (cite its source).

## Ground rules
- Work in phases (SPEC §12). **Finish a phase, show Rob it working, then stop and wait.** Plan first for anything
  non-trivial; small reviewable changes; commit per working step.
- ESPN, NHL and HockeyTech are unofficial: save real responses as fixtures and test against them. Never hard-depend
  on a field without a fallback; the board keeps showing last-good data if anything fails.
- The relay is stateless. Event ids come from upstream goal/play ids, not stored state.
- **No secrets in the repo.** The AHL (HockeyTech) key lives only as a Cloudflare Worker secret. `.dev.vars`, `*.secret` are git-ignored.
- No team logos (trademarked): team colors and lettering only.
- Bold display style: nothing single-pixel (strokes >= 2 px), B8/B12 fonts, write AND not &, header bars 35%.
  Run `python3 -B tools/mockups/hockey.py && python3 -B tools/mockups/check_bold.py` (needs Pillow: `/usr/bin/python3` on this Mac); 0 violations required.
- OTA goes to the dev unit first (`beta` channel), then `stable`.
- Rob is technical but not a full-time embedded dev: explain hardware-specific steps (flashing, boot mode, partitions) briefly.
