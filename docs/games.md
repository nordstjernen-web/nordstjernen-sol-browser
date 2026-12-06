# Browser games

Status of well-known browser games in Nordstjernen, and the open engine
bugs they point at. Last checked 2026-12-06 on Windows 11 with a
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
| [2048](https://play2048.co/) | Plays | The arrow keys move and merge the tiles |
| [Sudoku.com](https://sudoku.com/) | Plays | A cell selects, and a digit goes in from the keyboard and from the on-screen pad |
| [Minesweeper Online](https://minesweeper.online/start/1) | Plays | A click reveals a cell and starts the clock |
| [Chrome Dino](https://chromedino.com/) | Plays | Space starts the run and the score counts |
| [Tetris](https://tetris.com/play-tetris) | Plays | Menu renders, PLAY starts a game, pieces move, rotate and hard-drop, and the score counts |
| [Freeciv-web](https://freecivweb.com/webclient/?action=new&type=singleplayer) | Plays | A single-player game starts, the map and units render, and Turn Done moves to turn 2 |
| [Cookie Clicker](https://orteil.dashnet.org/cookieclicker/) | Blocked | The site's Cloudflare verification page stops the load before the game appears |
| [Quake (Qwasm)](https://qwasm.m-h.org.uk/) | Not rechecked | The launcher page renders; LibreQuake and shareware Quake ran in earlier builds |
| [Hextris](https://hextris.io/) | Site problem | `hextris.io` serves a certificate for `*.github.io`, which every TLS client rejects |

Sudoku.com, Minesweeper Online, Chrome Dino and 2048 were once listed
here as partly working. The engine was not at fault in the way the table
suggested: the check drove them through the in-process headless path,
whose click is a bare `click` event with no `mousedown` and whose keys
reach only a focused text field. Driven through the renderer's real input
path they play. `scripts/games-check.sh` now uses that path.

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

- **`new Image()` in a frame resolved its `src` against the top page.**
  Tetris loads its Cocos Creator textures with `new Image()` inside an
  iframe and relative URLs. The element was not tied to the frame's
  document, so when a load finished the URL was resolved again against
  the top page, fetched a second time, got a 404, and fired `error`. The
  game drew nothing. `new Image()`, `new Audio()` and `new Option()` now
  belong to the document of the realm whose constructor was called.
- **`TypeError: Illegal invocation` in `Array.from` inside a frame.**
  core-js installs `Array.prototype.values` as the iterator of
  `HTMLFormElement` and `HTMLSelectElement`. In a frame realm that one
  function object is also the iterator of `NodeList`, and the pass that
  adds WebIDL brand checks to node interfaces branded it as a node
  method, so iterating a node list threw. A function that a non-node
  interface also carries is now left unbranded. This cleared the errors
  on sudoku.com and tetris.com.
- **`ImageBitmap` could not be sent to a worker.** 2048 posts its tile
  bitmaps to a worker and logged `DataCloneError`. `postMessage` now
  clones an `ImageBitmap`, and transfers one named in the transfer list.
- **Typed text went only to text fields.** A key press produced `keydown`
  and `keyup` everywhere, but `keypress` and text input only reached a
  focused editable element after a guard that also let buttons and
  checkboxes through. The guard now names the elements that take text.
- **`<iframe src="javascript:...">` had no document.** The engine tried to
  fetch the URL, so `contentDocument` was null. Such a frame now gets the
  blank same-origin document, its script runs in the frame, and a string
  result becomes the frame's content. Advertising scripts on most of
  these game pages make frames this way.
- **Canvas methods were wrapped again for every 2D context.** The engine
  wraps `getImageData`, `createImageData` and `measureText` to give their
  results the right prototype, and did so on the shared prototype each
  time a context was made. Freeciv-web makes about 4000 sprite canvases;
  the next `getImageData` recursed through 4000 wrappers and threw
  `InternalError: stack overflow`. Each method is now wrapped once.
- **A script inserted from a synchronous XHR's handler did not run.**
  jQuery evaluates `$.ajax({dataType: "script", async: false})` by
  inserting a `<script>` element from the request's completion handler.
  The engine skipped inserted scripts while it waited for a synchronous
  request, so Freeciv-web never got its tileset tables and drew units on
  a black map. The request's own handlers now run them.
- **Intermittent crash while a page was still loading.** About one
  headless load in fifteen of chess.com ended with a heap-corruption exit
  (`0xC0000374`, sometimes an access violation) on Windows. The reference
  count of a streamed network response was not atomic, although the
  network thread and the page's thread both change it, so the stream
  could be freed while a chunk for it was still queued. The count is
  atomic now: 80 of 80 chess.com loads exit cleanly.
- **No `canvas.transferControlToOffscreen()`.** 2048 prefers to draw in a
  worker through it and fell back to the main thread. The engine now has
  it, with 2D and WebGL contexts in workers; 2048 still renders and
  plays in the check. Which path it takes was not inspected.

## Open

- **Cloudflare verification.** Sites behind a Cloudflare challenge
  (Cookie Clicker, lichess sign-up) stop at the verification page, which
  logs `[Cloudflare Turnstile] Unhandled error`. Whatever the challenge
  script trips over is a generic engine gap, not yet identified.
- **Quake (Qwasm)** has not been rechecked beyond its launcher page.

## Checking again

`scripts/games-check.sh` loads every game in `scripts/games.list`
headless, performs the clicks and keys listed there through the
renderer's real input path, and writes a screenshot and a log for each into `builddir/games-check/`:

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
