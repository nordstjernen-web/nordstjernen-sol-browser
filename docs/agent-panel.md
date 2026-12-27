# The agent panel

Nordstjernen has an agent panel beside the page. You ask about the page
you are looking at, or you give a task, and the agent reads, clicks and
types in real tabs while you watch. It is off unless you start the browser
with `--enable-agent`, and
`-Dagent=disabled` leaves it out of the build.

The browser contains no model and stores no key. It works with **your own
Claude Code or Codex** on this computer and gives it the browser tools of
[remote-control.md](remote-control.md). Your subscription, your login. The
Nordstjernen project runs no server for this and receives nothing.

![A task, with the result as a table](agent-panel/task.png)

## Setup

Start the browser with the option:

```sh
nordstjernen --enable-agent
```

There is no setting that turns the agent on: a browser started without the
option shows no agent button, starts no agent program and refuses every
command of one. That is all when Claude Code or Codex is on the computer and
signed in: the panel finds it by itself, also the Codex inside the ChatGPT app for
macOS. When both are there it uses Claude Code; the model button switches.

Otherwise the panel shows one button at a time. "Install" runs the official
installer (`https://claude.ai/install.sh` or
`https://chatgpt.com/codex/install.sh`, the `.ps1` on Windows), "Sign in" runs
the program's own sign-in, which opens its page in your browser, and "Update"
runs its own updater when the installed version does not start. A question you
already typed is sent when that is done.

![The panel on a computer without Claude Code](agent-panel/setup.png)

## Using it

- **Open the panel** with the star button in the toolbar, with
  Ctrl+Shift+A, or from the menu. Drag its left edge to resize it.
- **Ask or give a task** in the box. There are no modes: the agent reads
  the page for a question and acts only when the request needs it.
- **Select text first** and it goes with your message. A chip above the box
  shows it, and you can remove it.
- **Write the next message** while the agent works. It is sent when the
  agent is done.
- **From the address bar**: type a request with spaces and press
  Ctrl+Enter. Enter still searches.
- **The program and its model**, and **Ask first / Always accept**, are the two
  buttons in the box. The model list is the one your Claude Code or Codex
  offers, for example Opus 5.6, Fable 5.2 and Sonnet 5.6, with older models
  under "More models". The choice is kept for the next chats.
- **Stop** with the button in the box, the Stop button on the page, or
  Escape. A click or a key press in the page the agent is driving also
  stops it. The turn ends at once: the browser refuses every further command
  of it, and closes a program that does not confirm within 8 seconds.

While the agent works, the address box says "Agent working", the tab and
the page carry a gold edge, and a pointer marked "Agent" moves to where it
clicked. The panel lists every step, and folds the list when the answer is
there. When an answer comes from the page, the agent marks the sentences
it used in the page itself, until you ask the next thing. With "reduce
motion" on in the desktop settings the marks stand still.

The list button in the panel's header opens the **activity log**: every page
the agent read, every step it ran, every step that was refused and every
answer you gave, with the time and the site. It is a text file in the state
directory (`agent-log.txt`), kept on this device and capped at 512 KB.

| | |
| --- | --- |
| ![Empty chat](agent-panel/intro.png) | ![An answer with its source marked](agent-panel/ask.png) |
| ![The question before the agent works on a site](agent-panel/site-question.png) | ![The question before a script runs](agent-panel/script-question.png) |
| ![A password field is left to you](agent-panel/your-turn.png) | ![The activity log](agent-panel/activity.png) |

## What the agent may do

Every rule here is checked in the browser shell, on each command, before
the command reaches a tab. It does not depend on what the model decides
or on what a page tells it.

| Rule | Detail |
| --- | --- |
| Off by default | Only `--enable-agent` on the command line turns it on, for that run. A config file cannot. |
| Nothing is sent before you ask | The agent program starts when the panel opens. A page is read only inside a turn you started. |
| Tabs | The agent sees the tab you were on when you sent each message, and tabs it opened itself. It can close only its own tabs. Private tabs are never visible to it. |
| Browser pages | `about:`, `file:`, `data:` and `view-source:` pages cannot be read or used. The agent can only open `http` and `https` addresses, and none with a user name, a backslash or an encoded host, because those can hide which site opens. |
| Sites | Reading the site you asked from is free. Clicking, typing, and opening or reading any other site needs the per-site **Agent** permission. In "Ask first" the panel asks once per site per chat. While a page loads the agent can do nothing in it, and a result is left out when the tab has moved to another site before it arrives, so an answer for one site never counts for the next. The address and title of a tab on a site the agent may not read are hidden from it. "Always allow" is stored in the site permissions next to camera and pop-ups, where you can also block a site. |
| JavaScript | The `javascript` tool asks every time and shows the whole script, with invisible characters written out. A script longer than 16,000 characters is refused, because nobody can review it. `agent_javascript = false` removes the tool. |
| Password and payment fields | The agent does not fill them. `form_input` refuses, and typing is refused while such a field has the focus or while the focus is in a frame from another site. The agent types one line or one key at a time, and the focus is checked before each. Their values are masked in what the agent reads. The panel then shows "Your turn". |
| Clipboard | The agent cannot paste: what you copied last may be a password. |
| The program's own tools | Both programs start with their file, shell and web tools off, and the browser checks that before it accepts any command from the chat. Claude Code reports its tool list, and anything besides the browser tools closes it. Codex reports no list, so the browser switches off every feature it has and every tool server from your own settings, asks it which servers and features are left, and closes it when one remains that is not on a short list of harmless ones, or when it starts any step that is not a browser tool. |

### Always accept

"Always accept" lets the agent work on its own: it opens, reads, clicks,
types and runs scripts on any site without asking, and is told to finish the
whole task before it reports. Turn it on in the message box, in Settings, or
with "Stop asking on every site" under a question. The rules for tabs,
browser pages, blocked sites and password and payment fields stay. **Text on
a page can give the agent instructions you did not write**, and in this mode
nothing stops to ask you. Use it only for tasks you watch. It is
`agent_always_accept` in the config and needs a confirmation when turned on.

### What these rules do not cover

- **Sensitive fields are recognised by a heuristic** (type, autocomplete,
  name) that runs next to the page. It prevents accidents. A hostile page can
  name a card field so that it is missed, or move the focus between the check
  and the typing.
- **A script runs with the page's own rights.** It can read the value of a
  password field, so the masking does not hold against a script you approved.
- **A site can notice the marks**: they are a CSS custom highlight named
  `ns-agent`, which a page script can look for. The colours come from the
  browser's own stylesheet, so nothing is added to the page's document.
- "Stop before anything that cannot be undone" is an instruction to the
  model, not a rule the shell can enforce.

## How it works

```
GTK shell (sandboxed)               broker (started before the sandbox)
  agentpanel.c  -- start, prompt, cancel, model -->  agentlink.c  <-- JSON --> claude or codex
  remotectl.c   <-- loopback, per-chat token --  nordstjernen --mcp  <-- MCP -----^
```

- **`src/gtk/agentproc.c`**: the shell confines itself with Landlock or
  Seatbelt, and a child would inherit that and could not read its own
  login. So `main` starts a small broker (`nordstjernen --agent-broker`)
  before the sandbox is applied, and only with `--enable-agent`. The
  broker finds the program and runs the three setup jobs.
- **`src/gtk/agentlink.c`** with **`agentclaude.c`** (Claude Code's
  `stream-json` mode) and **`agentcodex.c`** (`codex app-server`): runs in the
  broker and writes every message the program receives: the start options, the
  one tool server (this browser's own executable), the instructions, the
  switches. The shell can send a port and a token, one of two program names, a
  prompt, a cancel, a model from the list the program offered, and one of three
  job names. A shell that was taken over cannot name a command, change the
  start options or allow another tool. The token reaches the program through its
  environment, not its command line, and the account data the program reports
  stays in the broker. On Windows the shell has no filesystem sandbox and runs
  the same code in its own process.
- **`src/gtk/agentchat.c`**: the panel's view of the conversation: text, steps,
  models, failures, in one form for both programs.
- **`src/gtk/agentsession.c`**: one chat. It owns a 256-bit token that
  exists only in memory, the set of tabs, the sites allowed for this
  chat, and the checks in the table above. `remotectl.c` passes every
  command of the chat through `ns_agent_session_check` before running it. A
  command that needs an answer from you is held, not failed, and is checked
  again from the start when you answer. The channel works with "Allow remote
  control" off.
- **`src/gtk/agentpanel.c`** is the panel, with `agentsteps.c` (the list of
  steps), `agentanswer.c` (Markdown as widgets), `agentmarks.c` (the edge,
  pointer and Stop bar on the page), `agentactivity.c` (the log window) and
  `agentfx.c` (the two drawn widgets). The styles are in
  `data/agent-panel.css`.

A setting takes effect at once, also in a running chat: turning "Always
accept" off brings the questions back.

`NS_AGENT_CLAUDE_COMMAND` and `NS_AGENT_CODEX_COMMAND`, read from the
environment the browser was started in, point at a program in another place, and
`NS_AGENT_DEBUG=1` lets the program's own log through to the browser's stderr.

## Limits

- Codex keeps four small tools of its own that cannot be switched off: three
  that list and read resources of tool servers (only the browser's server is
  left) and one that asks the user a question (the browser declines it).
- Codex also follows your personal `~/.codex/AGENTS.md`, because it has no
  switch for that file. Claude Code runs here without your personal
  instructions.
- Mods you installed in `~/.claude/mods` still load in Claude Code. They
  cannot add tools here, because the broker checks the tool list.
- Both programs change often. When a new version drops an option the browser
  needs, it does not start, and the panel offers the update button instead of
  running it with fewer locks.
- The agent cannot be turned on in a running browser, because the broker must
  exist before the sandbox.
- What the agent program sends to its provider is covered by that provider's
  terms.
- One chat per window. Chats are not saved.
