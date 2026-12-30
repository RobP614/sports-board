# Trying the settings page without a board

From the `firmware` folder:

    python3 -m http.server 8000 --bind 127.0.0.1

Then open <http://127.0.0.1:8000/webdev/>. It loads the real page from `data/` with a mock board (`mock-api.js`)
answering `/api/`. Changes live in memory and are gone after a reload.

| Address ends with | What the mock does |
|---|---|
| (nothing) | A healthy board |
| `?mock=refuse` | Refuses every settings change |
| `?mock=savefail` | Fails to save every settings change and reset |
| `?mock=offline` | Stops answering after 6 seconds, comes back 20 seconds later |

In the browser console, `mockBoard.offline = true` unplugs the mock and `false` plugs it back in; `mockBoard.log`
lists what the page sent. `mockBoard.game = true` puts a game on, `mockBoard.manual = true` acts as if `+` / `-` were
used on the test page, `mockBoard.noClock = true` is a board that does not know the time yet. The picture is a mock clock card; a real board sends its own.
