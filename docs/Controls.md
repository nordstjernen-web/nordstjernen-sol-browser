# Controls — keyboard, mouse, and touch

Every way to drive Nordstjernen's GTK shell from the keyboard and the
mouse. This is a living map of the actual bindings; the browser's runtime
behaviour is the source of truth. Window-level accelerators are registered
in `src/gtk/procwindow.c` (`install_shortcuts`); the in-page key and
pointer handling lives in `src/gtk/procview.c` (`on_key`, `on_pressed`,
`on_motion`, `on_scroll`).

Shortcuts are written with **Ctrl** and use a literal Ctrl modifier.

## Window shortcuts

These work from anywhere in the window.

### Navigation

| Shortcut | Action |
| --- | --- |
| `Ctrl+L` | Focus the address bar (selects the URL) |
| `Ctrl+Enter` in the address bar | One word: open `www.<word>.com`. Text with spaces: send it to the agent, when the browser was started with `--enable-agent` ([agent-panel.md](agent-panel.md)) |
| `Ctrl+Shift+A` | Open or close the agent panel (with `--enable-agent`) |
| `Alt+←` | Back |
| `Alt+→` | Forward |
| `Alt+Home` | Go to the home page |
| `Ctrl+R` · `F5` | Reload |
| `Ctrl+Shift+R` · `Ctrl+F5` | Hard reload |
| `Escape` | Return focus to the page |

Back and Forward restore the previous page from an in-memory back/forward
cache when it is eligible — a successful `http(s)` GET without a
`Cache-Control: no-store` directive — so the page reappears instantly with
its scripts' state intact and fires a `pageshow` event with `persisted`
true, instead of re-fetching and re-rendering. Reload always re-fetches.

### Tabs

| Shortcut | Action |
| --- | --- |
| `Ctrl+T` | New tab |
| `Ctrl+Alt+P` | New private tab (ephemeral — nothing saved to disk) |
| `Ctrl+W` | Close tab (closes the window if it is the last tab) |
| `Ctrl+Tab` · `Ctrl+Page Down` | Next tab |
| `Ctrl+Shift+Tab` · `Ctrl+Page Up` | Previous tab |
| `Ctrl+Q` | Quit |
| `F11` | Toggle full screen (`Escape` also leaves it) |

Tabs run along the top of the window. **Settings → General → Tabs** can put
them in a list on the left instead (`vertical_tabs` in the configuration
file); the toolbar then sits in the title bar. The shortcuts stay the same.

When many tabs are open along the top, each shows only the icon of its page
and the active one only its close button; the tooltip has the title. When not
even the icons fit, scroll over the tabs with the mouse wheel to reach the rest.

### Zoom

| Shortcut | Action |
| --- | --- |
| `Ctrl++` · `Ctrl+=` | Zoom in |
| `Ctrl+-` | Zoom out |
| `Ctrl+0` | Reset zoom to 100% |

Zoom is clamped to the 0.25×–5.0× range.

### Find, tools, and settings

| Shortcut | Action |
| --- | --- |
| `Ctrl+F` | Open the find bar |
| `Ctrl+G` | Find next |
| `Ctrl+Shift+G` | Find previous |
| `Enter` / `Shift+Enter` | Next / previous match (while the find field is focused) |
| `Escape` | Close the find bar |
| `Ctrl+P` | Print the page through the system print dialog (see [printing.md](printing.md)) |
| `Ctrl+D` | Bookmark the current page |
| `Ctrl+H` | History |
| `Ctrl+J` | Downloads |
| `Ctrl+U` | View the page source |
| `F12` · `Ctrl+Shift+J` | Toggle the developer console |
| `Shift+Escape` | Task manager |
| `Ctrl+,` | Open Settings |

Bookmarks are managed from the bookmarks toolbar button (bookmark the
current page, open or remove saved bookmarks). The **☰** toolbar menu
offers New Tab, New Private Tab, Zoom In/Out/Reset, Full Screen, Find in
Page, Bookmark This Page, History, Downloads, Print…, Save Page as PDF… /
Image…, Page Source, JavaScript Console, Task Manager, Settings, and
About Nordstjernen.

A **private tab** (☰ menu → New Private Tab, or `Ctrl+Alt+P`) runs its own
renderer in an ephemeral mode: cookies, the HTTP cache, history,
`localStorage`, and IndexedDB are kept in memory and discarded when the
tab closes, so the session leaves no trace on disk. Private tabs are
marked with a distinct icon in the tab bar, and the window's own bars turn
dark while one is in front. Launching with `--private`
opens the first tab this way. (Private tabs require the default
multi-process mode; the entry is disabled under `--single-process`.)

Clicking a date field opens a calendar under it: the arrows change the
month, a click on a day fills the field, and `Escape` or another click on
the field closes it. The date can still be typed as `YYYY-MM-DD`.

Launching with `--kiosk` opens a chromeless window: no title bar, tab bar,
toolbar, status text or window frame, only the page. It combines with
`--window-size=WxH` and `--private`. Keyboard shortcuts still work, so
`Ctrl+Q` (or the window manager's close shortcut) closes it.

Settings includes a **Search engine** drop-down with the common engines
(Google — the default — DuckDuckGo, Startpage, Bing, Brave, Yandex, Baidu,
Yahoo! JAPAN, Wikipedia, GronnFalk) plus a
**Custom…** entry for any `…?q=%s`-style query URL. The choice drives both
the address-bar search and the `about:start` search box.

## In-page keys

These act on the rendered document and only fire when the page surface
has focus (click the page, or `Tab` into it). When a text input is
focused, typing and editing keys go to that field instead.

| Key | Action |
| --- | --- |
| `Tab` · `Shift+Tab` | Move focus between links and form fields |
| `Space` | Scroll down by ~one viewport |
| `Page Down` · `Page Up` | Scroll down / up by ~one viewport |
| `Home` · `End` | Jump to the top / bottom of the page |
| `↑` · `↓` · `←` · `→` | Scroll by a few lines |
| `Ctrl+A` | Select all text on the page |
| `Ctrl+C` · `Ctrl+Insert` | Copy the selected text |
| `Ctrl+X` · `Ctrl+V` · `Shift+Insert` | Cut / paste in an editable field |

## Mouse

| Input | Action |
| --- | --- |
| Left click | Follow a link, activate a control, focus an input, or place the caret |
| Left drag | Select text |
| `Ctrl`+left click | Open the link in a new tab |
| Middle click | Open the link in a new tab |
| Right click | Open the context menu |
| Wheel | Scroll |
| `Ctrl`+wheel | Zoom the page in / out |

Moving the pointer updates the cursor (a hand over links) and shows a
link's target URL in the status bar while hovered, and `:hover` styling
and `mouseover`/`mousemove` JS events fire. Every button reaches the
page as `pointerdown`/`mousedown` and `pointerup`/`mouseup` followed by
`click` (left) or `auxclick` (middle, right), with the click count in
`detail` and a `dblclick` on the second click; a page that cancels the
`click` or `auxclick` keeps a `Ctrl`+click or middle click from opening
a new tab. `setPointerCapture()` and pointer lock send the pointer's
events to the capturing element. Clicking an `<audio>` or
`<video>` in a format the engine cannot play does not launch an external
player (see [media.md](media.md#other-media)).

The right-click context menu adapts to what was clicked: over a link it
offers Open Link / Open Link in New Tab / Copy Link Address; over a
selection it offers Copy; and every menu has Back, Forward, Reload,
Select All, Copy Page Address, and Save Page as PDF… / Image…. Over an
editable field it offers Cut, Copy, Paste, and Select All instead.

## Touch

Basic touch is supported through GTK's gesture translation: a tap acts as
a left click and a touch drag selects text or drags the scrollbars. Pinch
zoom, kinetic/flick scrolling, and long-press menus are not implemented in
the process-per-tab shell yet.

> **Mobile sites vs. touch input.** Whether a mobile or a desktop page is
> requested is decided once for the whole build, not per host: the desktop
> shells always send the desktop user-agent, and the Android app sends the
> mobile one until "page for computer" is chosen
> (`ns_net_is_mobile_mode` in `src/net.c`). That is about which page a
> site serves, not about touch input.
