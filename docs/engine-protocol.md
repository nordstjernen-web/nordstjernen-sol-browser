# The engine protocol

The engine protocol is the contract between the browser shell (the GTK
window process, the Android and JVM shells, the headless driver) and an
engine renderer. It is the seam along which the engine is pluggable: a shell
that speaks this protocol can drive any renderer that implements it, and a
renderer that implements it can be driven by any shell. Everything the shell
knows about a page passes through it; the shell never links the engine
(see [Software-Architecture.md](Software-Architecture.md), §2).

The protocol is deliberately plain: HTTP/1.1 POST requests with small JSON
bodies over an inherited socket (`AF_UNIX` socketpair on fd 3, stdio pipes on
Windows, stdio for JVM/Android embedders), and a shared-memory framebuffer
for pixels. It is readable in a trace and trivially extensible. The framing
lives in `src/ipc_http.c`, the shell-side client in `src/rproc_http.c`, the
renderer-side dispatcher in `src/renderer_serve.c`, and the shared constants
in `src/engine_protocol.h`.

## Versioning and the handshake

`src/engine_protocol.h` defines `NS_ENGINE_PROTOCOL_VERSION`. The first
request a shell sends after spawning a renderer is `POST /hello`; the
renderer answers

```json
{"protocol": 1, "engine": "nordstjernen", "version": "1.0.51-dev"}
```

A shell refuses a renderer that does not answer, or whose `protocol` differs
from its own (`spawn_checked` in `src/rproc_http.c`), so a mismatched install
fails at start-up with a clear message instead of misbehaving later.

Rules for evolving the protocol:

- Adding an endpoint, a JSON field, or a side-channel header does **not**
  change the version. A shell must ignore fields and headers it does not
  know; a renderer answers `404` for paths it does not know.
- Changing the meaning of an existing endpoint, field or header, or removing
  one, **bumps** `NS_ENGINE_PROTOCOL_VERSION`.
- The `engine` string names the implementation; a shell may use it for
  display and diagnostics only, never to change behaviour.

## Requests (shell to renderer)

Every request is `POST <path>` with an `application/json` body. The reply is
`200` with a JSON or empty body, or an HTTP error status.

Replies come in the order of the requests, one for each. When a reply does
not start within 30 seconds the request fails, and the shell owes the socket
one read: before it sends anything else it reads that late reply and discards
it, keeping only the one-shot side-channel events below. A reply that breaks
off in the middle leaves the connection unusable, and every later request
fails.

`/open` is the exception to the 30 seconds: its reply comes only when the
page has loaded, so the shell keeps waiting for it for up to 120 seconds, as
long as the page is still wanted. A page that takes longer fails to load and
is not tried again. A renderer that went away while opening a page, or that
still owed the reply to an earlier request, is replaced and asked once more.
Neither limit applies on Windows or to a renderer that runs inside the shell
process, because their sockets have no read timeout.

| Area | Paths |
|------|-------|
| Lifecycle | `/hello`, `/quit`, `/viewport`, `/visibility`, `/colorscheme`, `/clear-cache`, `/policy`, `/carry` |
| Navigation and rendering | `/open`, `/render`, `/tick`, `/favicon`, `/dump`, `/export`, `/print`, `/screenshot`, `/pdf` |
| Pointer and keyboard | `/click`, `/hover`, `/scroll`, `/scrollbar-press`, `/scrollbar-drag`, `/scrollbar-release`, `/release`, `/key`, `/select`, `/link`, `/dropfiles`, `/contextmenu`, `/touch` |
| Editing | `/focused-editable`, `/focused-editable-state`, `/focused-editable-selection`, `/clipboard`, `/find` |
| Scripting and diagnostics | `/eval`, `/console`, `/remote-call`, `/webdriver` |
| Popups and downloads | `/popup-poll`, `/popup-deliver`, `/download-start`, `/download-poll`, `/download-cancel` |
| Permissions and capabilities | `/permission`, `/capability` (`/camera` and `/webgl` are deprecated aliases) |
| Web Authentication | `/webauthn-poll`, `/webauthn-deliver` (see [webauthn.md](webauthn.md)) |
| Storage | `/session-storage`, `/cookies` |
| Media | `/media`, `/audio-event` |
| Extensions | `/ext-action` |

A `/key` request's `kind` is 0 for a key press, 1 for a release, 2 for
committed text, 3 for `keypress`, 4 for a paste, 5 for the text an input
method is composing (`key` is the whole text, `keycode` the caret's offset
in it, in characters) and 6 when the composition is cancelled. Kind 2 ends a
composition with the text it carries. Keys an input method takes while it
is composing are sent as kind 0 with `key` `Process` and `keycode` 229.

`/visibility` takes `{"hidden":0|1}` and tells the page whether its tab is
shown. `/ext-action` takes `{"id":"<extension id>"}` and activates that
extension's toolbar action on the current page.

`/colorscheme` takes `{"dark":0|1}` and, optionally, `"reduce_motion":0|1`.
These drive the `prefers-color-scheme` and `prefers-reduced-motion` media
features. A renderer leaves the motion preference unchanged when the field
is absent. At launch, the shell passes the same two preferences as
`NS_COLOR_SCHEME` (`light`/`dark`) and `NS_REDUCED_MOTION` (`0`/`1`).
It also passes the size of the monitor the window is on, in CSS pixels, as
`NS_SCREEN_SIZE` (`1366x768`), which `screen.width` / `screen.height` and
the `device-width` media features report. Without it a renderer reports
1920×1080.

`/touch` takes `{"phase":0-3,"id":0-9,"x":…,"y":…}` in page coordinates,
with phase 0 for a finger going down, 1 for it moving, 2 for it lifting
and 3 for a cancelled contact; `id` numbers the contacts that are down at
once. The renderer fires the pointer events (`pointerType` `"touch"`) and
the `touchstart` / `touchmove` / `touchend` / `touchcancel` event for it
and answers `{"prevented":0|1}`, 1 when the page cancelled the touch
event. A tap is then sent as `/click` and `/release` with `"touch":1`:
the renderer fires only the compatibility mouse events and `click` for
those, and none at all when the page cancelled the touch. The shell
passes `NS_TOUCH_POINTS` (`0` or `10`) at launch to say whether the
display has a touchscreen, which `navigator.maxTouchPoints`, the
`ontouch…` handler properties and `any-pointer: coarse` report.

`/carry` moves the state a tab keeps across a replacement of its renderer
(the referrer, the pending navigation, a stashed form POST and, in a
private window, the cookie jar): `{"op": "get"}` answers it as text, one
field per line, and `{"op": "set", "data": ...}` loads it into the new
renderer. A renderer accepts a carry without the trailing cookie-jar line.

`/render` and `/tick` are the heartbeat: the shell calls them from its frame
clock and the renderer reports page geometry, animation state and the
side-channel events below in the reply.

## Side channels (renderer to shell)

A renderer never initiates a request. Anything it needs from the shell rides
the next `/render` or `/tick` reply as an `X-*` header (or a field of the
`/tick` JSON), drained from the engine's pending queues:

| Header | Meaning |
|--------|---------|
| `X-Nav` | a script- or link-initiated navigation the shell must perform |
| `X-Download` | a download offer (the shell decides, prompts and writes the file) |
| `X-Popup` | a `window.open` request is waiting; the shell fetches it with `/popup-poll` |
| `X-WebAuthn` | a Web Authentication request is waiting; the shell fetches it with `/webauthn-poll` |
| `X-Capability` | one or more `<kind> <origin>` entries separated by `;`: the page is suspended until the shell decides (see "Capabilities") |
| `X-Camera` | deprecated: the origin of a pending camera request, kept for shells that predate `X-Capability` |
| `X-WebGL` | WebGL activity, for the status bar |
| `X-Audio` | commands for the audio helper the shell runs |
| `X-Config` | a settings change requested by a privileged page |
| `X-Window-Action` | fullscreen enter/exit |
| `X-Pointer-Lock` | pointer-lock state |
| `X-Caret` | `x y height secret` of the text caret in page pixels while a field has the focus, for placing the input method's candidate window; `secret` is 1 in a password field |
| `X-Clipboard` | the page has clipboard data waiting for the shell (`/clipboard`) |
| `X-History-Clear` | a privileged page asked for the browsing history to be erased |
| `X-Session-Gen` | the generation of the tab's `sessionStorage`, so the shell knows when to save it (`/session-storage`) |
| `X-Wake` | on a `/render` reply, milliseconds until the page next needs a frame while it is animating |

The shell validates every side-channel value before acting on it (allowed
schemes, allowed actions, allowed paths; see
[security-model.md](security-model.md), "Architecture"). The renderer is the
untrusted side of this boundary.

## Capabilities

Everything a page may do beyond rendering its own content is a
**capability** with a name, a user-facing label and prompt, a default state
and a revoke action. The vocabulary lives in `src/capability.h` and is linked
into both the shell and the engine, so the two sides never disagree about a
name or a default:

| Kind | Default | On change |
|------|---------|-----------|
| `camera` | ask | when the state is no longer allow, live tracks of that origin are stopped in the page and its frames, and the engine itself releases the camera and microphone the origin held, blanks its camera pictures and stops sending them in calls |
| `webgl` | allow | the page is reloaded when the blocked state flips |
| `downloads` | allow | gated in the shell: an offer (`X-Download`) is held while the prompt is open and dropped on deny |
| `popups` | allow | `window.open()` returns null on deny (the engine keeps the state); on ask the shell holds the open request while the prompt is open |
| `pointer-lock` | allow | `requestPointerLock()` fires `pointerlockerror` on deny; on ask the element waits in the engine and the lock engages (`pointerlockchange`) or fails when the shell answers |
| `fullscreen` | allow | `requestFullscreen()` rejects with `TypeError` and fires `fullscreenerror` on deny; on ask the promise stays pending until the shell answers |
| `agent` | ask | shell only: whether the built-in agent may work on the site (`docs/agent-panel.md`); the engine never requests it |

The flow is the same for every kind:

1. The engine reaches a gate (for the camera, `getUserMedia`). With a
   recorded decision it proceeds or refuses at once. Without one it
   **suspends** the operation at its asynchronous point (the pending promise)
   and queues a request.
2. The next `/render` or `/tick` reply carries `X-Capability: camera
   https://example.org`. The engine does not poll and has no timeout; the
   page simply waits.
3. The shell looks the origin up in its ledger (`src/gtk/permissions.c`,
   `permissions.ini`). A stored or default decision is pushed back at once;
   otherwise the shell shows its prompt bar.
4. The decision reaches the engine as `POST /permission` with `entries` of
   `<kind> <state> <origin>` lines (the ledger format, also used to push a
   site's whole state on navigation and whenever the user changes a setting),
   or as `POST /capability` with `{"kind", "origin", "allow"}` for a single
   answer. The engine records it, resumes or rejects the suspended operation
   and, on a later deny, runs the kind's revoke action.

A grant or a revocation therefore works the same whether it happens before
the page loads (site settings) or while it runs (the prompt bar or a settings
change), and adding a capability means adding one row to the vocabulary, a
gate in the engine and nothing in the shell.

## What a shell may depend on

A shell depends on `src/engine_protocol.h`, `src/rproc_http.h` and
`src/ipc_http.h`, plus the platform library (settings, i18n, history,
bookmarks, the sandbox). Built with GTK 4.22 or newer the GTK shell links
only that platform library. With an older GTK it also compiles
`src/gtk/icons.c`, which rasterises the shell's SVG icons through the
engine's SVG renderer, and then links the engine library
(`src/gtk/meson.build`).

## WebDriver and cookies

`POST /webdriver` with `{"request": "<json>"}` runs one command of the
WebDriver helper (`data/js/webdriver-page.js`) in the current page and
answers `{"text": "<json>"}`: `{"value": ...}`, `{"pending": token}` for a
script still waiting on a promise, or `{"error", "message"}`. The helper runs
in a QuickJS context of its own beside the page; see
[webdriver.md](webdriver.md).

`POST /cookies` with `{"op": "list"}` answers the JSON array of the cookies
the current page's URL would send, HttpOnly ones included, each as
`{"name", "value", "domain", "hostOnly", "path", "expires", "secure",
"httpOnly", "sameSite", "source"}` (`expires` in milliseconds or `null`).
`{"op": "set", "cookie": "<Set-Cookie value>"}` stores a cookie for the
current page as an HTTP response would, so `HttpOnly` is allowed, and
answers `{"ok": 0|1}`; a `Max-Age=0` value deletes one. Both act only on
the partition of the page the renderer shows.

## Screenshots

`POST /screenshot` with `{"x", "y", "width", "height", "scale"}` (CSS pixels
and a device scale; a zero `width` or `height` means up to the page's edge,
so an empty object is the whole page) answers with an `image/png` body and
`X-W` / `X-H`, the image's size in device pixels. The renderer paints the
document in one pass into a surface of its own, so the result is not bound
by the framebuffer the shell asked for at spawn and a `position: fixed`
element appears once. Each side is capped at 30,000 device pixels. An empty
body means there was nothing to capture.

## Paged PDF

`POST /pdf` answers with an `application/pdf` body and `X-Pages`, the number
of sheets. Every field is optional: `width`, `height` and the four
`margin_*` values in CSS pixels (A4 and half an inch by default), `scale`,
`landscape`, `ignore_css_page_size`, `screen_media`, `title`, `author`,
`creation_date`, `page_ranges`, and `header_left` / `header_center` /
`header_right` / `footer_left` / `footer_center` / `footer_right`. See
[printing.md](printing.md), "PDF from a program". An empty body means the
document could not be printed.

## A document from a string

`POST /open` with an `html` field shows that markup as the document instead
of fetching `url`, which then only names the document: relative URLs resolve
against it and it decides the origin. Leave `url` out and the document is
`about:blank`. Nothing is fetched for the document itself and it is never
taken from or parked in the back/forward cache; its subresources load as
they would for any page at that URL, so a `file:` URL lets it read files in
that directory and below.

## Resource policy

`POST /policy` says what the renderer may load from then on. It replaces the
previous policy; a renderer starts with none.

| Field | Meaning |
|-------|---------|
| `offline` | non-zero: no `http`, `https`, `ws`, `wss` or `ftp` request at all |
| `block_file` | non-zero: no `file:` URL loads, navigations included |
| `block_private` | non-zero: no private, link-local or loopback address |
| `allow_hosts` | host patterns, separated by newlines, commas or spaces; when present only these hosts load, so an empty string allows none |
| `deny_hosts` | host patterns that never load; checked before `allow_hosts` |

A pattern is a host name, `*.example.com` for the subdomains of
`example.com` (not `example.com` itself) or `*`. The policy is checked for
every hop of every request the page causes: navigations, redirects,
subresources, `fetch`, `XMLHttpRequest`, preconnects, WebSocket and
EventSource. `data:`, `blob:` and `about:` URLs are not requests and always
load. `block_private` looks at the host in the URL and again at the address
the connection is made to, so a public name that resolves to `127.0.0.1` is
refused as well; through a proxy only the name can be judged. A refused
request fails with `blocked by the embedder's resource policy`.
