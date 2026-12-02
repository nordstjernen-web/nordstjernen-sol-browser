# The built-in agent

Nordstjernen has an agent panel beside the page. You ask about the page
you are looking at, or you give a task, and the agent reads, clicks and
types in real tabs while you watch. It is off until you turn it on.

The browser contains no model and stores no key. It starts **your own
Claude Code or Codex** on this computer and gives it the browser tools of
[remote-control.md](remote-control.md). Your subscription, your login,
your provider. The Nordstjernen project runs no server for this and
receives nothing.

## Setup

1. Install the agent program and sign in to it as you normally do
   (`claude`, or `codex login`).
2. Install its Agent Client Protocol adapter:

   ```sh
   npm install -g @agentclientprotocol/claude-agent-acp   # Claude Code
   npm install -g @agentclientprotocol/codex-acp          # Codex
   ```

3. **Settings → Agent → Turn on the agent**, confirm the dialog, and
   restart the browser.

The panel tells you which of these steps is missing and shows the
command to copy.

## Using it

- **Open the panel** with the star button in the toolbar, with
  Ctrl+Shift+A, or from the menu.
- **Ask or give a task** in the box. There are no modes: the agent reads
  the page for a question and acts only when the request needs it.
  "Stop before paying" in the request is enough. An empty chat offers
  three requests to start from, and the chip above the box names the site
  of the tab the agent will read.
- **From the address bar**: type a request with spaces and press
  Ctrl+Enter. Enter still searches, and Ctrl+Enter on a single word
  still completes `www.….com`.
- **Model**: the first button in the box lists the agent program and
  the models it offers. The list comes from the program at run time.
- **Ask first / Always accept**: the second button. See below.
- **Stop** with the button in the box, the Stop button on the page, or
  Escape. A click or a key press in the page the agent is driving also
  stops it.

While the agent works, the address box says "Agent working", the tab
and the page carry a gold edge, and a pointer marked "Agent" moves to
where it clicked. The panel lists every step with an icon for what it
did (read, type, click, scroll, run a script) and the time it took, and
the bar at the bottom of the page names the step in progress. When an
answer comes from the page, the agent marks the sentences it used in the
page itself (the `highlight` tool). With "reduce motion" on in the
desktop settings the marks stand still.

The list button in the panel's header opens the **activity log**: one
line for every page the agent read, every step it ran, every step that
was refused and every answer you gave, with the time and the site. It is
a text file in the state directory (`agent-log.txt`), kept on this
device and capped at 512 KB.

![An empty chat with three requests to start from](agent-panel/intro.png)

![A question about the page, with the source marked](agent-panel/ask.png)

![The question before the agent works on a site](agent-panel/site-question.png)

![The agent working in the tab](agent-panel/working.png)

![A password field: the agent hands the step back](agent-panel/your-turn.png)

![The agent working, in the dark theme](agent-panel/dark.png)

![The Settings section](agent-panel/settings.png)

## What the agent may do

Every rule here is checked in the browser shell, on each command, before
the command reaches a tab. It does not depend on what the model decides
or on what a page tells it.

| Rule | Detail |
| --- | --- |
| Off by default | `agent_enabled`. Turning it on needs the confirmation dialog the shell shows for security settings. |
| Nothing is sent before you ask | The agent program is started when the panel opens. A page is read only inside a turn you started. |
| Tabs | The agent sees the tab you were on when you sent each message, and tabs it opened itself. It can close only its own tabs. Private tabs are never visible to it. |
| Browser pages | `about:`, `file:`, `data:` and `view-source:` pages cannot be read or used. The agent can only open `http` and `https` addresses. |
| Sites | Reading the site you asked from is free. Clicking, typing, and opening or reading any other site needs the per-site **Agent** permission. In "Ask first" the panel asks once per site per chat (Allow, Always, Don't allow), and the answer stays in the chat as one line. "Always" is stored in the site permissions next to camera and pop-ups, where you can also block a site. |
| JavaScript | The `javascript` tool asks every time and shows the code (Run, Allow in this chat, Don't run). `agent_javascript = false` removes the tool. |
| Password and payment fields | The agent cannot fill them. `form_input` refuses, and typing is refused while such a field has the focus. Their values are masked in what the agent reads. Typing into a frame from another site is refused too, because the shell cannot see which field has the focus there. The panel shows "Your turn" with a button that tells the agent to go on once you did the step. |
| The agent program's own tools | Claude Code is started with its file, shell and web tools off, without your settings, skills, plugins and connectors, and without saving the chat. Any tool call that is not a Nordstjernen tool is rejected. |

### Always accept

"Always accept" removes the questions: the agent opens, reads, clicks,
types and runs scripts on any site without asking. The rules for tabs,
browser pages, blocked sites and password and payment fields stay. A page
can try to trick an agent with text written for it, so use this mode for
tasks you watch. It is `agent_always_accept` in the config and needs a
confirmation when turned on.

### What JavaScript changes

A script runs with the page's own rights. It can read anything the page
can read, including the value of a password field, so the masking above
does not hold against a script you approved. Read the code before you
press Run, or turn the tool off.

## How it works

```
GTK shell                           broker (started before the sandbox)
  agentpanel.c  <-- ACP over stdio -->  claude-agent-acp / codex-acp
  remotectl.c   <-- loopback, per-chat token -- nordstjernen --mcp <-- MCP -- agent program
```

- **`src/gtk/agentproc.c`**: the shell confines itself with Landlock or
  Seatbelt, and a child would inherit that and could not read its own
  login. So `main` starts a small broker (`nordstjernen --agent-broker`)
  before the sandbox is applied, and only when the agent is enabled. The
  shell can ask the broker for one of two fixed programs by name, never
  for a command line. `NS_AGENT_CLAUDE_COMMAND` and
  `NS_AGENT_CODEX_COMMAND`, read from the environment the browser was
  started in, point at an adapter in another place, and `NS_AGENT_DEBUG=1`
  lets the adapter's own log through to the browser's stderr. On Windows
  the shell has no filesystem sandbox and starts the adapter itself.
- **`src/gtk/acp.c`**: the Agent Client Protocol client. JSON-RPC, one
  message per line: `initialize`, `session/new`, `session/prompt`,
  `session/update`, `session/request_permission`, `session/cancel`,
  `session/set_config_option`.
- **`src/gtk/agentsession.c`**: one chat. It owns a 256-bit token that
  exists only in memory, the set of tabs, the sites allowed for this
  chat, and the checks in the table above. `remotectl.c` binds a
  connection to the chat by its token and passes every command through
  `ns_agent_session_check` before running it. A command that needs an
  answer from the user is held, not failed, and continues when the user
  answers. The channel works with "Allow remote control" off, and the
  "Controlled by" badge is not shown for it.
- **`src/gtk/agentpanel.c`**: the panel, and the edge, pointer and Stop
  pill it lays over the driven page.
- **`src/gtk/agentfx.c`**: the two drawn widgets of the panel, a label
  with a moving highlight and the ring and star marks that show work in
  progress.
- **`data/js/remote-page.js`**: knows which fields are sensitive
  (`sensitive`, `focusKind`) when a call comes from the agent.

## Limits

- Codex keeps its own shell and file tools: its adapter has no switch
  for them. The browser rejects every permission request that is not a
  Nordstjernen tool, but Codex decides by itself which commands need a
  request. Treat Codex as experimental here until that switch exists.
  Claude Code has no such gap.
- Enabling the agent takes effect after a restart, because the broker
  must exist before the sandbox.
- The agent program keeps its usual local state (login, logs). What it
  sends to its provider is covered by that provider's terms.
- "Stop before anything that cannot be undone" is an instruction to the
  model, not a rule the shell can enforce.
- One chat per window. Chats are not saved.
