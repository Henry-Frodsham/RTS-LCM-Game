<!-- Copyright (c) 2026 Henry Frodsham -->
# Drive scenarios

Scripts for `tools/drive.py bench FILE`: each starts the game hidden, runs the
commands in order (see `docs/Driving.md`) and prints the `measure` tables.

| File | Covers |
|------|--------|
| `prelude_game.json` | new game; included by the others |
| `s01_menus.json` | main menu and sub menus |
| `s02_globe_camera.json` | orbit, zoom, and both ends of the zoom |
| `s03_units.json` | spawning, selecting and marching units |
| `s04_cities.json` | cities and their growth |
| `s05_city_windows.json` | opening and closing the city windows |
| `s06_actions.json` | single actions: select, pause, lens, wheel |
| `s07_previews.json` | the cursor moving with a village or road being placed |
| `s08_four_players.json` | four players' armies, idle and ordered at once |
| `s09_split_screen.json` | four viewports: an empty globe, then an army and cities |

`populate` tries `count * 50` random tiles over the whole globe, so a tight
`cluster` places far fewer than `count`: read the number from its answer, or
from `world`.
