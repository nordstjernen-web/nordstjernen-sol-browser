# Blocking ads with uBlock Origin Lite

Nordstjernen runs the network blocking of
[uBlock Origin Lite](https://github.com/uBlockOrigin/uBOL-home) (uBOL), the
Manifest V3 edition of uBlock Origin. This page is the short how-to;
[extensions.md](extensions.md) describes the extension support behind it.

![An ad-blocker test page scoring 88 of 100 in Nordstjernen with uBlock Origin Lite installed](ublock-origin-lite.png)

The screenshot is `https://adblock-tester.com/` in Nordstjernen on Windows
with uBOL 2026.1204.2038 installed: 88 points of 100. The same build without
the extension scores 32.

## Install

Open the menu in the toolbar, choose **Plug-ins**, and press **Install** next
to *uBlock Origin Lite*. The browser downloads the package from
addons.mozilla.org and asks before installing it. The same page turns a
plug-in off or on, removes it, and installs any other package with
**Install from file…**. Open a new tab afterwards: a plug-in change applies
to tabs opened after it.

To install by hand instead:

1. Download the add-on package (`.xpi`) from addons.mozilla.org. This link
   always gives the newest version:
   `https://addons.mozilla.org/firefox/downloads/latest/ublock-origin-lite/latest.xpi`
2. Put the file, as it is, into the extensions directory. Create the
   directory if it does not exist.

   | System | Directory |
   |---|---|
   | Linux, BSD, macOS | `~/.local/share/nordstjernen-extensions/` |
   | Windows | `%LOCALAPPDATA%\nordstjernen-extensions\` |

3. Restart the browser, or open a new tab: extensions are read when a
   renderer starts.

From a shell:

```sh
mkdir -p ~/.local/share/nordstjernen-extensions
curl -L -o ~/.local/share/nordstjernen-extensions/ublock-origin-lite.xpi \
  https://addons.mozilla.org/firefox/downloads/latest/ublock-origin-lite/latest.xpi
```

On Windows, in PowerShell:

```powershell
$dir = "$env:LOCALAPPDATA\nordstjernen-extensions"
New-Item -ItemType Directory -Force $dir | Out-Null
curl.exe -L -o "$dir\ublock-origin-lite.xpi" `
  https://addons.mozilla.org/firefox/downloads/latest/ublock-origin-lite/latest.xpi
```

The package is not unpacked and its signature is not checked, so download it
only from addons.mozilla.org or the uBOL release page.

## Check that it is active

Open `about:nordstjernen`. The **Extensions** section lists the add-on with
its rule count:

```
uBO Lite
uBOLiteRedux@raymondhill.net · 19106 blocking rules
2026.1204.2038
```

Then open a page with ads, or a test page such as
`https://adblock-tester.com/`.

## What works and what does not

Working:

- The rulesets uBOL enables by default (uBlock filters, EasyList,
  EasyPrivacy, Peter Lowe's list, uBlock badware and URLhaus), its stand-in
  scripts for Google Tag Manager, AdSense and similar, removal of tracking
  parameters from URLs, and its CSP rules.
- uBOL's background script. It runs in a worker beside each page, so the
  add-on enables the regional ruleset for your language, adds its regex
  rules, and registers its cosmetic filters and scriptlets itself.
- Cosmetic filtering and scriptlets, in the page and in its frames.
- The popup. The puzzle-piece button in the toolbar opens it over the
  page: it shows the site, the filtering mode slider (no filtering, basic,
  optimal, complete), the element zapper and picker, and the cog that
  opens the dashboard. Changing the mode is saved per site and reloads the
  page. Click outside the popup or press Escape to close it.
- The dashboard, from the popup's cog or from **Options** beside the
  plug-in on the Plug-ins page: default mode, the optional rulesets,
  custom filters.

Limits:

- Not yet tried: uBOL's strict-blocking warning page, switching the
  optional rulesets on and off in the dashboard, and the element picker
  beyond its start. The calls they rest on are implemented.

- A change made in one tab (a mode, a ruleset) reaches other open tabs
  when they next load a page, not at once.
- The popup opens inside the page, so it is not available on pages that
  are not web pages (`about:` pages, local files).
- The popup's own web fonts are not loaded; it uses the system font.
- The button opens the popup of the first plug-in that has one. There is
  no badge with a count of blocked requests.

## Update or remove

To update, remove the plug-in on the Plug-ins page and install it again, or
replace the `.xpi` with a newer download. To remove it, press **Remove**
there or delete the file. Either takes effect in tabs opened afterwards.

uBOL costs each renderer about 130 ms of background work at start and about
25 MB of memory for its rules. Its background script starts when a page
first needs it (a cosmetic filter lookup, the popup) and is another script
thread in that renderer.
