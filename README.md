# Sports Board

A 64x32 HUB75 LED scoreboard that follows up to six teams picked on its settings page: the Buffalo Bills (NFL), any NHL
team and, on boards where they are unlocked, the Rochester Americans (AHL).

Status: **design only**. No firmware or relay code yet.

- `docs/SPEC.md` - the specification (relay contract, rotation rules, screens, phases)
- `docs/data-sources.md` - feed research and licensing notes
- `fixtures/` - saved real upstream responses
- `assets/mockups/` - pixel-exact mockups (`sheet.png` is the overview)
- `tools/mockups/` - Python that renders them; `python3 -B tools/mockups/hockey.py` then `check_bold.py`
- `tools/update_now.sh` - owner-only "update now" switch for OTA (same as the `update-now.yml` workflow; see `docs/SPEC.md` §9)
