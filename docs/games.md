# Browser games

Status of well-known browser games in Nordstjernen, and the open engine
bugs they point at. Last checked 2026-12-05 on Windows 11 with a
1.0.55-dev build, headless, with a fresh profile and no plug-ins.

"Plays" here means the game was started and took a few moves or clicks.
No game was played through, and sound was not checked.

## Status

| Game | Status | What was seen |
|---|---|---|
| [HexGL](https://hexgl.bkcore.com/play/) | Plays | WebGL race starts and the track renders in 3D |
| [lichess.org](https://lichess.org/) | Plays | Game against Stockfish starts and a move is made |
| [chess.com](https://www.chess.com/play/computer) | Plays | Game against a bot starts |
| [slither.io](http://slither.io/) | Plays | Joins a live game |
| [Pac-Man doodle](https://www.google.com/logos/2010/pacman10-i.html) | Plays | Runs and answers the arrow keys |
| [A Dark Room](https://adarkroom.doublespeakgames.com/) | Plays | Lighting the fire moves the story on |
| [Wordle](https://www.nytimes.com/games/wordle/index.html) | Plays | Letters go in from the on-screen keyboard |
| [Solitaire, solitr.com](https://www.solitr.com/) | Plays | Cards deal from the stock |
| [Solitaire, cardgames.io](https://cardgames.io/solitaire/) | Plays | Cards deal from the stock |
| [2048](https://play2048.co/) | Starts | Board and tiles render since the worker font fix; a `keydown` dispatched by script moves the tiles, a real key press is not yet confirmed |
| [Sudoku.com](https://sudoku.com/) | Partly | Puzzle loads, timer runs and a cell selects; typing a digit did not fill the cell |
| [Minesweeper Online](https://minesweeper.online/start/1) | Partly | Board renders; a click on a cell did not reveal it |
| [Chrome Dino](https://chromedino.com/) | Partly | Page and canvas render; Space did not start the run |
| [Cookie Clicker](https://orteil.dashnet.org/cookieclicker/) | Unconfirmed | The bug that broke it is fixed (see below); the last loads were stopped by the site's Cloudflare verification page before the game could be checked |
| [Tetris](https://tetris.com/play-tetris) | Broken | The game scene now loads, but the game canvas stays black |
| [Quake (Qwasm)](https://qwasm.m-h.org.uk/) | Not rechecked | The launcher page renders; LibreQuake and shareware Quake ran in earlier builds |
| [Hextris](https://hextris.io/) | Site problem | `hextris.io` serves a certificate for `*.github.io`, which every TLS client rejects |

The three "Partly" rows were driven by headless clicks and keys at fixed
coordinates, so each may be a fault in the test and not in the engine.
Check them in a window before working on them.

## Fixed so far

- **Workers had no `FontFace` and no `self.fonts`.** 2048 loads its font in
  a worker with `self.fonts ?? document.fonts`; the worker died on
  `document`, and the page then waited forever for it to answer. Workers
  now have both; the font itself is fetched on the main thread.
- **A script added to a frame that had no script of its own ran in the
  parent page.** Cloudflare's bot-check snippet creates a hidden
  `<iframe>` and appends a `<script>` to its document. The engine ran that
  script in the top page, where its `var l = location` replaced Cookie
  Clicker's global `l()` helper and stopped the game on its loading
  screen. Such a script now runs in the frame's own realm, whether the
  frame is still blank or has finished loading.
- **A float literal with an `f` suffix in an unused GLSL ES 1.00 macro
  failed the shader.** Cocos Creator's built-in shaders carry
  `#define EXP_VALUE 2.71828183f` and never use it. The shader validator
  and some OpenGL drivers reject the suffix where the macro is defined;
  browsers reject it only where it is expanded. The body of such a macro
  is now emptied before the shader is validated and compiled. This got
  Tetris past its shader error.

## Open

- **Tetris: black canvas.** The Cocos Creator scene loads and the game
  reports its menu as shown, but nothing is drawn in the capture. The
  canvas is WebGL inside an iframe. Not yet known whether the game does
  not draw or the frame is not presented.
- **`TypeError: Illegal invocation` in `Array.from`.** Logged on
  sudoku.com (from its own `Array.from(e.querySelectorAll("iframe"))`) and
  on tetris.com during page load. Local pages that iterate node lists from
  fragments, shadow roots, templates and other frames' realms all pass, so
  the object that fails has not been identified.
- **Input on Sudoku.com, Minesweeper Online and Chrome Dino**, as in the
  table.
- **2048 runs on its fallback path.** The page prefers to draw in a worker
  through `canvas.transferControlToOffscreen()`, which the engine does not
  have, and falls back to drawing on the main thread.
- **Cloudflare verification.** Sites behind a Cloudflare challenge
  (Cookie Clicker after several loads, lichess sign-up) stop at the
  verification page.

## Checking again

`scripts/games-check.sh` loads every game in `scripts/games.list`
headless, performs the clicks and keys listed there, and writes a
screenshot and a log for each into `builddir/games-check/`:

```sh
scripts/games-check.sh               # all games
scripts/games-check.sh hexgl 2048    # only these
```

It prints a script-error count per game, but it cannot tell whether a
game plays: look at the screenshots, then update the table above. The
click coordinates assume the 1100x760 viewport the script sets, and they
break when a site moves its buttons or shows a different consent dialog.
The sites are live and carry advertising, so two runs seldom look the
same.
