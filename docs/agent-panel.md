# The agent panel

Nordstjernen has an agent panel beside the page. You ask about the page
you are looking at, or you give a task, and the agent reads, clicks and
types in real tabs while you watch. It is off until you turn it on, and
`-Dagent=disabled` leaves it out of the build.

The browser contains no model and stores no key. It starts **your own
Claude Code** on this computer and gives it the browser tools of
[remote-control.md](remote-control.md). Your subscription, your login. The
Nordstjernen project runs no server for this and receives nothing.

![A task, with the result as a table](agent-panel/task.png)

## Setup

1. Install the Agent Client Protocol adapter for Claude Code:

   ```sh
   npm install -g @agentclientprotocol/claude-agent-acp
   ```

2. Sign in to Claude Code as you normally do (`claude`).
3. **Settings → Agent → Turn on the agent**, confirm the dialog, and
   restart the browser.

When a step is missing, the panel says which one and shows the command.

![The panel when the adapter is missing](agent-panel/setup.png)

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
- **Model** and **Ask first / Always accept** are the two buttons in the box.
- **Stop** with the button in the box, the Stop button on the page, or
  Escape. A click or a key press in the page the agent is driving also
  stops it. The turn ends at once: the browser refuses every further command
  of it, and closes a program that does not confirm within 8 seconds.

While the agent works, the address box says "Agent working", the tab and
the page carry a gold edge, and a pointer marked "Agent" moves to where it
clicked. The panel lists every step, and folds the list when the answer is
there. When an answer comes from the page, the agent marks the sentences it
used in the page itself. With "reduce motion" on in the desktop settings the
marks stand still.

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
| Off by default | `agent_enabled`. Turning it on needs the confirmation dialog the shell shows for security settings. |
| Nothing is sent before you ask | The agent program starts when the panel opens. A page is read only inside a turn you started. |
| Tabs | The agent sees the tab you were on when you sent each message, and tabs it opened itself. It can close only its own tabs. Private tabs are never visible to it. |
| Browser pages | `about:`, `file:`, `data:` and `view-source:` pages cannot be read or used. The agent can only open `http` and `https` addresses, and none with a user name, a backslash or an encoded host, because those can hide which site opens. |
| Sites | Reading the site you asked from is free. Clicking, typing, and opening or reading any other site needs the per-site **Agent** permission. In "Ask first" the panel asks once per site per chat. While a page loads the agent can do nothing in it, so an answer for one site never counts for the next. "Always allow" is stored in the site permissions next to camera and pop-ups, where you can also block a site. |
| JavaScript | The `javascript` tool asks every time and shows the whole script. A script longer than 16,000 characters is refused, because nobody can review it. `agent_javascript = false` removes the tool. |
| Password and payment fields | The agent does not fill them. `form_input` refuses, and typing is refused while such a field has the focus or while the focus is in a frame from another site. The agent types one line or one key at a time, and the focus is checked before each. Their values are masked in what the agent reads. The panel then shows "Your turn". |
| The program's own tools | Claude Code starts with its file, shell and web tools off. The broker checks the list of tools the program reports when it starts, and closes the program if the list has anything besides the browser tools, or if it calls a tool before the list arrived. The browser accepts no command from the chat until that check passed. |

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
  agentpanel.c  -- start, prompt, cancel, model -->  agentlink.c  <-- ACP --> claude-agent-acp
  remotectl.c   <-- loopback, per-chat token --  nordstjernen --mcp  <-- MCP --------^
```

- **`src/gtk/agentproc.c`**: the shell confines itself with Landlock or
  Seatbelt, and a child would inherit that and could not read its own
  login. So `main` starts a small broker (`nordstjernen --agent-broker`)
  before the sandbox is applied, and only when the agent is enabled.
- **`src/gtk/agentlink.c`**: runs in the broker and writes every message the
  program receives: the start options, the one tool server (this browser's
  own executable), the instructions, the answers to permission requests. The
  shell can send four things: a port and a token to start with, a prompt, a
  cancel, and a model from the list the program offered. A shell that was
  taken over cannot name a command, change the start options or allow
  another tool. On Windows the shell has no filesystem sandbox and runs the
  same code in its own process.
- **`src/gtk/acp.c`**: the panel's view of the conversation: text, steps,
  models, failures.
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

A setting takes effect at once, also in a running chat: turning the agent off
stops it, and turning "Always accept" off brings the questions back.

`NS_AGENT_CLAUDE_COMMAND`, read from the environment the browser was started
in, points at an adapter in another place, and `NS_AGENT_DEBUG=1` lets the
adapter's own log through to the browser's stderr.

## Limits

- Claude Code only. Codex was tried and left out: its adapter has no switch
  for its own shell and file tools.
- Mods you installed in `~/.claude/mods` still load in Claude Code. They
  cannot add tools here, because the broker checks the tool list.
- Enabling the agent takes effect after a restart, because the broker must
  exist before the sandbox.
- What the agent program sends to its provider is covered by that provider's
  terms.
- One chat per window. Chats are not saved.
