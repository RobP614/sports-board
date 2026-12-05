# Sports Board

A 64x32 HUB75 LED scoreboard for the Buffalo Bills (NFL), Sabres (NHL) and Amerks (AHL).

Status: **design only**. No firmware or relay code yet.

- `docs/SPEC.md` - the specification (relay contract, rotation rules, screens, phases)
- `docs/data-sources.md` - feed research and licensing notes
- `fixtures/` - saved real upstream responses
- `assets/mockups/` - pixel-exact mockups (`sheet.png` is the overview)
- `tools/mockups/` - Python that renders them; `python3 -B tools/mockups/hockey.py` then `check_bold.py`
