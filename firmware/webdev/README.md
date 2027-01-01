# Trying the settings page without a board

From the `firmware` folder:

    python3 -m http.server 8000 --bind 127.0.0.1

Then open <http://127.0.0.1:8000/webdev/>. It loads the real page from `data/` with a mock board (`mock-api.js`)
answering `/api/` and the sound test buttons (`/cmd`, silent here; `mockBoard.log` shows them). Changes live in memory and are gone after a reload.

| Address ends with | What the mock does |
|---|---|
| (nothing) | A healthy board |
| `?mock=refuse` | Refuses every settings change |
| `?mock=savefail` | Fails to save every settings change and reset |
| `?mock=offline` | Stops answering after 6 seconds, comes back 20 seconds later |
| `?mock=empty` | A new board: no teams, the Amerks not offered |
| `?mock=full` | Six teams, the most a board follows |
| `?mock=own` | A board with sounds of its own (the Special sounds switch) |
| `?mock=locked` | The Amerks are not offered (the list is Bills and Sabres) |
| `?mock=unknown` | A saved team this version does not know |

Without one of the last four, the board follows the Amerks, Bills and Sabres, and the Amerks are offered. Team changes are
refused as the board refuses them, in the same words: more than six, a team twice, a list of the wrong shape, a team that
is neither in `data/teams.json` nor already saved, and the Amerks where they are not offered and not already on the list.
An entry without `on` is on. Reset empties the list. `teams.json` comes from `data/`.

In the browser console, `mockBoard.offline = true` unplugs the mock and `false` plugs it back in; `mockBoard.log`
lists what the page sent. `mockBoard.game = true` puts a game on, `mockBoard.manual = true` acts as if `+` / `-` were
used on the test page, `mockBoard.noClock = true` is a board that does not know the time yet, `mockBoard.ahl` says
whether the Amerks are offered. The picture is a mock clock card; a real board sends its own.

The mock also answers the relay's ZIP code lookup (`/v2/place`): `10001` is found (New York, NY), `00000` does not
answer (as without internet), and any other code, such as `99999`, is unknown. `mockBoard.lookupMs` makes the lookup
slower and `mockBoard.lookups` lists the codes asked for.
