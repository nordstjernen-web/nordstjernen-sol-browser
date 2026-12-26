# Remote control over MCP

Nordstjernen can be driven by a local AI tool such as
[Claude Code](https://claude.com/claude-code). The browser ships its own
[Model Context Protocol](https://modelcontextprotocol.io) server:
`nordstjernen --mcp` speaks MCP over stdio. It works in two ways:

| Command | What it drives |
| --- | --- |
| `nordstjernen --mcp` | The browser window you have open, with your profile and sign-ins. You see every step. Off until you allow it. |
| `nordstjernen --mcp --headless` | A browser of its own without a window, with an empty private profile. Your windows and your sign-ins are not touched. |

## Setup for Claude Code

**Settings → Privacy → Connect an AI tool** shows both commands with the
path of your own browser, ready to copy. They look like this:

```sh
claude mcp add nordstjernen -- /usr/bin/nordstjernen --mcp
claude mcp add nordstjernen-headless -- /usr/bin/nordstjernen --mcp --headless
```

You can add one or both. `--scope user` before the name makes the server
available in every project. Then ask for it: "open example.com in
Nordstjernen and click the first link".

To use the window, also allow remote control, either way:

- **Settings → Privacy → Allow remote control** (the `remote_control`
  config key). It takes effect immediately in a running browser, and
  turning it off closes the channel at once.
- Start the browser with `--remote-control` to allow it for that session
  only.

## Setup for other MCP clients

Most clients read a JSON file with this form:

```json
{
  "mcpServers": {
    "nordstjernen": {
      "command": "/usr/bin/nordstjernen",
      "args": ["--mcp", "--headless"]
    }
  }
}
```

Leave out `--headless` to drive the window. On Windows the command is the
path of `nordstjernen.exe`. The npm and pip packages work too, with
`nordstjernen` as the command. Run `nordstjernen --version` once first, so
that the browser is installed before a client starts it.

`--viewport=1600x900` sets the page size of a headless browser (default
1280x800).

## Using the window

If no browser with remote control is running when the agent makes its
first tool call, `nordstjernen --mcp` starts one with `--remote-control`
and waits for its control channel. A browser that is already open with
remote control off is left alone; the agent gets a second window.

While a client is connected the toolbar shows an orange **Controlled by
…** badge naming the client (for example "Controlled by Claude Code").
Click it to stop remote control for the rest of the session: the
channel closes, and the MCP server reports that the user stopped it
instead of starting another browser. Turn the Settings switch off and on
again, or restart the browser, to allow it again.

## Tools

Tools take an optional `tab_id` (from `tabs_list`); without it they act
on the active tab of the most recently focused window.

| Tool | What it does |
| --- | --- |
| `tabs_list` | Open tabs with id, window, URL, title, active/private/loading flags. |
| `tabs_create` | Open a foreground tab at `url` (default `about:blank`) and wait for it to load. |
| `tabs_close` | Close a tab. The last tab of the last window is refused. |
| `tab_select` | Bring a tab to the front, present its window and wait for it to load. A tab opened in the background loads when it is first shown. |
| `navigate` | Load `url` and wait for the load to finish; `"back"` and `"forward"` walk the tab's history. Non-URL text is searched. |
| `reload` | Reload the page and wait for it. |
| `read_page` | Accessibility-tree-like outline: role, accessible name, state, viewport bounding box, and a ref such as `ref_12`. `filter: "interactive"` lists only controls. `max_chars` caps the output (default 40000). |
| `find` | Elements matching a CSS selector, or whose text, accessible name, placeholder or value contains the query. Text inside a `<label>` resolves to its control. |
| `click` | Real mouse click on a `ref` (scrolled into view first) or at `x`/`y` (or `coordinate: [x, y]`) in viewport pixels; optional `modifiers`. Waits for any navigation to settle. |
| `double_click` | Two clicks (with word selection, as a real double click) and a `dblclick` event. |
| `hover` | Moves the pointer over a `ref` or point: hover styles and mouse events fire. |
| `type` | Inserts `text` into the focused element, or clicks `ref` first. `\n` presses Enter. |
| `key` | Key presses and shortcuts, space separated: `Enter`, `Tab`, `shift+Tab`, `ctrl+a`, `ArrowDown`, `PageDown`, `Escape`, `F5`, single characters. `repeat` repeats the sequence. |
| `scroll` | Mouse-wheel scroll `up`/`down`/`left`/`right` by `amount` ticks of 100 px at a ref, a point, or the viewport centre. A `ref` without a direction scrolls it into view. |
| `form_input` | Sets an input, textarea, select (by value or label), checkbox/radio (`true`/`false`) or contenteditable, firing `input` and `change`. |
| `screenshot` | PNG of the tab's viewport as MCP image content. One image pixel is one CSS pixel, so screenshot coordinates are what `click`, `hover` and `scroll` take. A viewport with a side above 1568 pixels is scaled down, and the text of the result gives the factor to multiply with. |
| `javascript` | Evaluates `code` in the page's global scope and returns the last expression's value (objects as JSON, elements as HTML). A returned Promise is awaited for up to 30 s. |
| `get_page_text` | Title, URL and the body's rendered text, at most `max_chars` (default 50000). A cut result names the `offset` to read on from. |
| `highlight` | Marks `quotes` (passages copied from the page) in the page, replacing earlier marks. |
| `wait` | Sleeps for `ms` milliseconds (at most 30000). |
| `wait_for` | Waits until `text` or a CSS `selector` is visible in the page, or no longer there with `gone: true`. Gives up after `timeout_ms` (default 10000, at most 30000). |
| `console` | The page's console output since the last call: `console.*` messages, uncaught errors, unhandled rejections and failed resources. |
| `network` | The page's requests: status, method, URL, time, size and type. `filter` keeps the ones that contain a text. Headers and bodies are left out, so cookies and authorization headers are not shown. Addresses are shown in full. |

Each tool carries the MCP hints (`readOnlyHint`, `destructiveHint`,
`idempotentHint`, `openWorldHint`), so a client can allow the reading tools
and ask before the others. `navigate`, `reload` and `tabs_create` report an
address that cannot be reached as an error, and name the status of an HTTP
error page. A click that opens a new tab reports its `tab_id`.

Refs are assigned per document and stay stable while it lives; after a
navigation call `read_page` or `find` again.

## How it works

- **`src/gtk/remotectl.c`** runs inside the GUI. When allowed it binds a
  TCP listener to `127.0.0.1` on a random port and writes
  `remote-control.json` (port, a 256-bit random token from OpenSSL's
  `RAND_bytes`, pid, version) to the user state directory
  (`g_get_user_state_dir()`: `~/.local/state/nordstjernen/` on Linux and
  macOS, `%LOCALAPPDATA%\nordstjernen\` on Windows) with mode `0600`. That
  directory is outside every path the sandboxed renderers may read or
  write, so a compromised page cannot learn the token or plant a forged
  file; the `--mcp` client also refuses a file that is not a regular file
  owned by the user with no group/other permission bits. The protocol is
  newline-delimited JSON; every request carries the token. Besides the
  tab, navigation, input, `eval` and `screenshot` commands the MCP tools
  are built on, a `console` command drains the tab's console log (page
  and worker `console.*` output, uncaught errors and unhandled
  rejections, resource errors) as `{"text": ...}` — the quickest way to
  see why a site's script or WebAssembly module stopped. It drives tabs through `procwindow.c` and
  pages through the same `NsProcView` input path the mouse and keyboard
  use (`ns_proc_view_remote_*` in `procview.c`), so clicks hit-test in the
  renderer, focus moves, and links navigate exactly as for the user.
- **`src/gtk/mcp.c`** is the `--mcp` stdio server: JSON-RPC 2.0, one
  message per line. It speaks MCP `2026-07-28`, where every request names its
  version (`server/discover`, `tools/list`, `tools/call`), and the older
  versions with an `initialize` handshake, `2025-11-25` back to `2024-11-05`.
  A reader thread takes the lines from stdin, so `notifications/cancelled`
  ends a running `wait`, `wait_for` or `javascript` at once. For the window it
  keeps one connection to the browser open for the session.
- **`src/gtk/mcp_headless.c`** answers the same commands without a window. It
  starts one sandboxed `nordstjernen-renderer` per tab, on the first tool
  call, through the core it shares with the WebDriver server
  (`src/gtk/webdriver_core.h`).
- **`data/js/remote-page.js`** is the helper behind `read_page`, `find`,
  `form_input`, `get_page_text` and `javascript`. The server sends a JSON
  request (`{"fn": …, "args": […]}`) with the `remote_call` command; the
  renderer (`ns_js_remote_call` in `src/js.c`) runs the helper in a QuickJS
  context of its own, created on the page's first remote call and dropped
  when the page's realm is reset. Page script cannot name, replace or reach
  it, and its built-ins (`JSON`, `Map`, `WeakMap`, `Array`, …) are that
  context's own, so a page that patches its own built-ins does not change
  what the helper returns. The helper reads the page through the page's
  global object, so the DOM methods it calls are still the page's: treat
  what it reports as page content. The Java agent (`PageScript.java`) calls
  the same helper through the renderer's `/remote-call`.
- **`src/gtk/rjson.c`** is the small JSON parser/writer both sides use.

## Security model

- **Off by default.** No socket exists unless the Settings switch is on
  or the browser was started with `--remote-control`. Turning the switch
  off closes the listener and every connection and deletes the control
  file.
- **Loopback only.** The listener binds `127.0.0.1`, never a public
  interface.
- **Token per session.** A fresh random token is minted each time the
  channel opens. It is stored only in the control file, which only your
  user account can read. A connection that does not present the token in
  its first request within 10 seconds is dropped; a wrong token closes
  the connection. At most four connections are accepted at a time.
- **Visible.** The toolbar badge is shown while any authenticated client
  is connected, and clicking it ends remote control.
- **What a connected client can do** is what you can do at the keyboard:
  open, read and close tabs, type, click, run JavaScript in pages, and
  read page content, including pages you are logged in to. Only allow
  remote control for agents you trust, and stop it when you are done.
  Any program running as your user can read the control file, just as it
  could read your cookies.
- **Headless.** `--mcp --headless` opens no socket and writes no control
  file: the only channel is the stdio of the program that started it. So it
  needs no switch in Settings, and there is no badge, because there is no
  window. It cannot see your tabs, cookies, history or saved data: the
  profile is private, starts empty and is gone when the client closes. Pages
  run in the same sandboxed renderers as in the window. It can open any
  address you can, including sites on your local network and `file:`
  addresses.
- Web content cannot reach the channel or change the setting:
  `about:settings` only answers requests from the browser chrome.

## Limitations

- `screenshot` captures the viewport of a tab that is visible in its
  window; a minimised window cannot be captured.
- `type` inserts text the way an input method does: `input` events fire
  but no `keydown` per character. Use `key` for key events.
- Headless tabs do not share cookies with each other, a page opened with
  `window.open()` has no `opener`, downloads are not saved, there is no
  sound, and at most 16 tabs can be open.
- File uploads, downloads dialogs, native popups and permission prompts
  are not driven.
