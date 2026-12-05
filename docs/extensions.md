# Browser extensions (WebExtensions, initial support)

Nordstjernen has initial, deliberately scoped support for the
cross-browser **WebExtensions** API used by Firefox and Chromium. The
goal is source-compatibility with simple, page-facing extensions —
*content scripts* that modify pages plus a small slice of the `browser.*`
(a.k.a. `chrome.*`) JavaScript API — not full parity. The implementation
lives in `src/ext.c` and is wired into the engine from `src/js.c`.

## Installing an extension

An extension is either a directory containing `manifest.json` or a
package file: `.zip`, `.xpi` (Firefox) or `.crx` (Chromium, CRX2 or
CRX3). Packages are read in place, so an `.xpi` downloaded from
addons.mozilla.org or a release page can be dropped in as it is; nothing
is unpacked to disk and package signatures are not checked. Two locations
are scanned at renderer start, in name order:

- Every immediate sub-directory and package file of
  `$XDG_DATA_HOME/nordstjernen-extensions/` (GLib's user data directory:
  on Linux, by default `~/.local/share/nordstjernen-extensions/`).
  It sits outside the profile directory so that a sandboxed renderer,
  which can write the profile, cannot plant an extension. Nothing is
  moved there automatically: an extension left in the older
  `nordstjernen/extensions/` directory is ignored until it is moved by
  hand.
- Any path in the `NS_EXTENSIONS_DIR` environment variable
  (`:`-separated, `;` on Windows). Each entry is treated as a directory
  of extensions, or as a single extension if it is a package file or
  directly contains a `manifest.json`. The renderer sandbox grants read
  access to these paths.

**Plug-ins** in the toolbar menu opens the *Plug-ins* section of
`about:settings`, which lists what is in the first directory and can
install a package from a file, install uBlock Origin Lite from
addons.mozilla.org, turn a plug-in off or on, and remove it. The page only
asks: the browser shell does the copying, renaming and deleting, and it
shows a confirmation dialog before an install that the page downloaded and
before a removal, because a renderer cannot write the directory. A plug-in
that is turned off keeps its file with `.disabled` appended to the name,
and such entries are skipped when extensions are loaded. A change applies
to renderers started after it, in practice to newly opened tabs.

The renderer starts loading extensions on a background thread as soon
as it has entered its sandbox, and the first request waits for that to
finish. Names written as `__MSG_name__` in the manifest are resolved
from `_locales/<default_locale>/messages.json`.

## What is supported

- **Manifest** parsing: `name`, `version`, the extension id from
  `browser_specific_settings.gecko.id` (or legacy `applications.gecko.id`,
  falling back to the directory name), `content_scripts`, and
  `declarative_net_request`.
- **Content blocking (`declarativeNetRequest`)**: the static rulesets
  in `declarative_net_request.rule_resources` that are `enabled`, with
  Chrome's semantics. See [Content blocking](#content-blocking).
- **Adblock filter lists (EasyList / ABP / uBO syntax)**: a manifest key
  `nordstjernen_filter_lists` lists paths to plain-text filter lists, so
  an existing list (EasyList, EasyPrivacy, uBO filters, a hosts file) can
  be dropped in without converting it to `declarativeNetRequest` JSON.
  See [Filter lists](#filter-lists).
- **Content scripts**: `matches`, `js`, `css`, and `run_at`
  (`document_start` runs before page scripts; `document_end` /
  `document_idle` run after `load`). `css` files are injected as a
  `<style>` element. Match patterns support `<all_urls>`, `*` schemes,
  `*`/`*.domain` hosts, and `*` path globs.
- **`browser` / `chrome` API** exposed per-extension to its content
  scripts:
  - `runtime`: `id`, `getManifest()`, `getURL()`, `getPlatformInfo()`,
    `sendMessage()` / `onMessage` (delivered within the page's own
    context), `lastError`.
  - `storage.local` / `storage.sync` / `storage.managed`: `get`, `set`,
    `remove`, `clear` — promise-based, persisted per-extension under
    `$XDG_DATA_HOME/nordstjernen/ext-storage/<hash>/`. Disabled in
    private mode.
  - `i18n`: `getMessage()`, `getUILanguage()`, `getAcceptLanguages()`.
  - `extension.getURL()`.

## Content blocking

Every request the renderer makes is checked before it leaves the
process: documents and frames, sub-resources, `fetch` and
`XMLHttpRequest`, beacons, media, workers, WebSocket and EventSource
connections, and preconnects. Each request carries its real resource
type (`main_frame`, `sub_frame`, `stylesheet`, `script`, `image`,
`font`, `object`, `xmlhttprequest`, `ping`, `media`, `websocket`,
`other`), taken from the request's destination; the type is inferred
from the URL's file extension only when the caller gives none.

Rules are written in Chrome's `declarativeNetRequest` format.

- **Actions**: `block`, `allow`, `allowAllRequests`, `upgradeScheme`,
  `redirect` and `modifyHeaders`. A `redirect` can name a `url`, an
  `extensionPath`, a `transform` (scheme, host, port, path, query,
  fragment, user name and password, plus `queryTransform` with
  `removeParams` and `addOrReplaceParams`) or a `regexSubstitution` for a
  `regexFilter` rule. A `modifyHeaders` rule can `set`, `append` or
  `remove` request and response headers, including `Cookie`,
  `Set-Cookie` and `Content-Security-Policy`.
- **Conditions**: `urlFilter` (`||`, `|`, `^` and `*`), `regexFilter`,
  `isUrlFilterCaseSensitive`, `requestDomains` /
  `excludedRequestDomains`, `initiatorDomains` /
  `excludedInitiatorDomains` (and the older `domains` /
  `excludedDomains`), `resourceTypes` / `excludedResourceTypes`,
  `requestMethods` / `excludedRequestMethods` and `domainType`. The
  default `resourceTypes` is every type except `main_frame`, as in
  Chrome. A rule with a condition Nordstjernen does not evaluate
  (`tabIds`, `responseHeaders`, `topDomains`, …) is skipped rather than
  applied too broadly.
- **Precedence**: the matching rule with the highest `priority` wins. At
  equal priority, `allow` beats `allowAllRequests`, which beats `block`,
  then `upgradeScheme`, then `redirect`. An `allowAllRequests` rule
  matches the document or frame that makes the request, so it exempts
  everything that document loads. `modifyHeaders` rules apply when their
  priority is above the best matching `allow` and the request is neither
  blocked nor redirected. Across extensions, any block wins; otherwise
  the last extension's redirect is used and every extension's header
  changes apply.
- **Redirects**: a redirect to a `url` or `transform` target is followed
  like a server redirect and checked against the rules again, up to four
  times. Only `http` and `https` targets are followed. A redirect to an
  `extensionPath` is answered from the extension's own files without
  touching the network, with `Access-Control-Allow-Origin: *`; that is
  how surrogate scripts (an empty `googletagmanager` stub, for example)
  replace the real ones. A top-level document is never replaced by an
  extension file.

Rules are indexed when the extension loads: by the longest literal token
of each `urlFilter`, by request domain for rules that have no usable
token, and in a short list for the rest. A request is compared only with
the rules its own URL tokens and host select, which keeps a ruleset of
tens of thousands of rules at a few microseconds per request.

## Filter lists

A list named in `nordstjernen_filter_lists` uses Adblock Plus / uBlock
Origin syntax:

- **Network rules**: `||host^`, `|`, `^` and `*` anchors, plain
  substrings, `/regex/` rules, `@@` exceptions, and hosts-file lines
  (`0.0.0.0 tracker.example`). Options after `$`: resource types
  (`script`, `image`, `stylesheet`/`css`, `font`, `media`, `object`,
  `subdocument`/`frame`, `xmlhttprequest`/`xhr`, `ping`, `websocket`,
  `other`, with `~` negation), `third-party`/`3p` and
  `first-party`/`1p`, `domain=`/`from=`, `to=`, `denyallow=`, `method=`,
  `match-case`, `important`, `badfilter`, `all`, `document` on an
  exception (it becomes `allowAllRequests`), `csp=` (appends a
  `Content-Security-Policy` header to matching documents) and a bare
  `$removeparam=name`. A rule whose options need behaviour that is not
  implemented (`redirect`, `popup`, `replace`, `header`, …) is skipped
  rather than applied too broadly.
- **Cosmetic rules**: `##selector` (generic), `domain.com##selector` and
  `~excluded.com##selector`, `#@#` exceptions, and the
  `$generichide`, `$elemhide` and `$specifichide` exceptions that turn
  element hiding off for a site. The selectors are injected as a
  `display:none !important` stylesheet at `document_start`. Procedural
  (`#?#`, `:has-text()`, …) and scriptlet (`##+js`, `#$#`) rules are
  skipped.

## uBlock Origin Lite

[uBlock Origin Lite](https://github.com/uBlockOrigin/uBOL-home) (uBOL)
is the Manifest V3 edition of uBlock Origin, built around static
`declarativeNetRequest` rulesets. To install it, download its `.xpi`
from addons.mozilla.org (the add-on is `ublock-origin-lite`), put the
file into `~/.local/share/nordstjernen-extensions/` and open a new tab;
`about:nordstjernen` lists it with its rule count.
[ublock-origin-lite.md](ublock-origin-lite.md) has the steps for each
system and a screenshot.

What works: the rulesets uBOL's manifest enables by default (uBlock
filters, EasyList, EasyPrivacy, Peter Lowe's list, uBlock badware and
URLhaus; about 19,000 rules), including its surrogate scripts for
Google Tag Manager, AdSense, IMA and the like, its `removeparam` URL
cleaning and its CSP rules.

What does not work yet: everything uBOL drives from its background
service worker, since Nordstjernen has no extension background host. That
covers its cosmetic filtering and scriptlets (injected through the
`scripting` API), its regex rulesets (added as dynamic rules), switching
rulesets on or off, the per-site filtering modes, strict blocking pages,
and its popup and dashboard.

Loading uBOL costs a renderer about 130 ms of background work at start
and about 25 MB of memory for the parsed and indexed rules.

## Current limitations

Content scripts run in the **page's** JavaScript world (not an isolated
world), and each is wrapped so that its `browser`/`chrome` object is
scoped to that extension. There is no background page / service-worker
host, no `tabs`/`windows`/blocking `webRequest`, no toolbar/popup UI, and
`getURL()` returns a `file://` URL (there is no `moz-extension://`
scheme). Extensions are unsigned and fully trusted — only install code
you trust.

`declarativeNetRequest` is **static-rules only**: there is no dynamic or
session rules API, no `updateEnabledRulesets`, and no match feedback
(`getMatchedRules`, `onRuleMatchedDebug`). A ruleset that the manifest
does not enable stays off.

## Example: content script

```
~/.local/share/nordstjernen-extensions/hello/
├── manifest.json
└── content.js
```

```json
{
  "manifest_version": 2,
  "name": "Hello",
  "version": "1.0",
  "browser_specific_settings": { "gecko": { "id": "hello@example" } },
  "content_scripts": [
    { "matches": ["*://*/*"], "js": ["content.js"], "run_at": "document_end" }
  ]
}
```

```js
document.title = "[" + browser.runtime.getManifest().name + "] " + document.title;
browser.storage.local.set({ seen: Date.now() });
```

## Example: ad blocker

A minimal content blocker using `declarativeNetRequest`. It blocks
requests to a few ad/tracker hosts and any URL with an `/ads/` path
segment, and hides leftover ad containers with an injected stylesheet.

```
~/.local/share/nordstjernen-extensions/adblock/
├── manifest.json
├── rules.json
└── hide.css
```

`manifest.json`:

```json
{
  "manifest_version": 3,
  "name": "Tiny Adblock",
  "version": "1.0",
  "browser_specific_settings": { "gecko": { "id": "adblock@example" } },
  "permissions": ["declarativeNetRequest"],
  "declarative_net_request": {
    "rule_resources": [
      { "id": "ruleset", "enabled": true, "path": "rules.json" }
    ]
  },
  "content_scripts": [
    { "matches": ["*://*/*"], "css": ["hide.css"], "run_at": "document_start" }
  ]
}
```

`rules.json` — higher-priority rules win, so the `allow` rule keeps the
first-party CDN working even though it would match the generic `/ads/`
block:

```json
[
  { "id": 1, "priority": 1, "action": { "type": "block" },
    "condition": { "urlFilter": "||doubleclick.net^" } },
  { "id": 2, "priority": 1, "action": { "type": "block" },
    "condition": { "urlFilter": "||googlesyndication.com^" } },
  { "id": 3, "priority": 1, "action": { "type": "block" },
    "condition": { "urlFilter": "||google-analytics.com^" } },
  { "id": 4, "priority": 1, "action": { "type": "block" },
    "condition": { "urlFilter": "/ads/",
                   "resourceTypes": ["script", "image", "media"] } },
  { "id": 5, "priority": 2, "action": { "type": "allow" },
    "condition": { "urlFilter": "/ads/", "requestDomains": ["cdn.example.com"] } }
]
```

`hide.css`:

```css
.ad, .ads, .advert, [id^="google_ads_"], ins.adsbygoogle { display: none !important; }
```

The network rules are evaluated for every sub-resource the page loads, so
blocked hosts never leave the browser; the stylesheet removes ad slots
that have no network request of their own. For real coverage, generate
`rules.json` from a filter list (e.g. convert EasyList to the
`declarativeNetRequest` rule format) — the format above is exactly what
the converters emit.

## Example: ad blocker from an EasyList file

For real-world coverage the easiest path is to ship an actual filter list
and point at it with `nordstjernen_filter_lists` — no conversion to JSON
needed. Both network and cosmetic (element-hiding) rules are honored.

```
~/.local/share/nordstjernen-extensions/easylist/
├── manifest.json
└── easylist.txt
```

`manifest.json`:

```json
{
  "manifest_version": 3,
  "name": "EasyList Blocker",
  "version": "1.0",
  "browser_specific_settings": { "gecko": { "id": "easylist@example" } },
  "nordstjernen_filter_lists": ["easylist.txt"]
}
```

`easylist.txt` (excerpt — drop in the real EasyList here):

```
! Title: My filters
||doubleclick.net^
||googlesyndication.com^
||example.com/ads/*$script,image,third-party
@@||example.com/ads/allowed/*
/\.com\/ads\/\d+/$image
! Cosmetic element hiding
##.ad-banner
##div[id^="google_ads_"]
example.com##.sponsored
~news.example.com##.promo
```

Place the file and open a new tab; each renderer parses the list once
when it starts. Tens of thousands of rules are fine: they are indexed
when the list is loaded, as described under
[Content blocking](#content-blocking).
