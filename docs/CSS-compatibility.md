# CSS compatibility

How Nordstjernen tracks the **CSS specifications**
(<https://www.w3.org/Style/CSS/specs.en.html>).

This is a module-by-module map of how Nordstjernen behaves against the
CSS specs. Like the [HTML compatibility](HTML-compatibility.md)
document, it is measured against the **spec text**, not against any
other browser — Nordstjernen is a C / GTK 4 / libcurl
implementation with no upstream engine. It is a living map, not a
guarantee; the browser's runtime behaviour is the source of truth.
Re-check any row by running the browser against a page that exercises
the feature (see [How to re-check](#how-to-re-check-this-document)).

Snapshot: **1.0.23**, 2026-08-08. The paged-media and scroll-snap rows
were revised against the engine for this release; the remaining rows
carry forward from the 1.0.21 pass. The `@property`, `color-mix()`,
transition/animation and design-constraint rows were re-checked against
the 1.0.31-dev source. The `env()`, flow-relative property, sticky,
`float`, `text-align-last`, `@counter-style`, `@supports` function and
`@keyframes` / `MediaList` object-model rows were revised for 1.0.50-dev
after a check against CSS Snapshot 2026 (see
[Checked against CSS Snapshot 2026](#checked-against-css-snapshot-2026)).
The `grid-template-areas`, constructable-stylesheet and View Transitions
rows were updated for 1.0.51-dev. For 1.0.57-dev (2026-12-13) the rows
marked partial or absent, the CSSOM table and the gap lists were checked
again, with a headless probe page and against the source: the animation,
`filter`, flex baseline, container-query, selector and CSSOM rows changed.

**Legend:** ✅ implemented · 🟡 partial / approximated · ❌ absent ·
🚫 absent by design (a project non-goal — see
[Design constraints](#design-constraints)).

**Engine map** (the files referenced throughout):

| Concern | Source |
|---------|--------|
| Tokenizer, parser, cascade, selector matching | `src/css.c`, `src/css.h`, `src/css_syntax.c` |
| Media queries | `src/css_media.c` |
| Registered custom-property `syntax` | `src/css_prop_syntax.c` |
| Value/unit resolution, `calc()` | `src/css.c` (`length_resolve` in `src/layout.c`) |
| Box layout (block/inline/flex/grid/table/multicol/float/position) | `src/layout.c`, `src/layout.h` |
| Paint (Cairo): backgrounds, borders, shadows, gradients, filters | `src/paint.c`, `src/render.c` |
| Text / fonts (Pango) | `src/font.c`, `src/paint.c` |
| Transitions / `@keyframes` animation | `src/anim.c` |
| UA stylesheet | the `kUa` sheet embedded in `src/css.c` |

---

## Syntax & cascade (CSS Syntax 3, Cascade 5)

| Topic | Status | Notes |
|-------|:--:|------|
| Tokenizer / declaration & rule parsing | ✅ | `src/css.c`; tolerant of malformed input per spec error-recovery |
| Selector lists, declaration blocks | ✅ | |
| `@import` | ✅ | external stylesheets are fetched and cascaded; nested `@import` chains are expanded before the importing sheet, `media` filters are honoured, and `<link>` / `<style>` author sheets cascade in document order |
| Origins & specificity ordering | ✅ | UA → presentational hints → author; `!important` honoured; specificity (id/class/type) computed and ordered |
| Inheritance | ✅ | per-property inheritance table (`prop_inherits` in `src/css.c`) |
| `inherit` / `initial` / `unset` / `revert` | ✅ | CSS-wide keywords honoured in the cascade; `revert` rolls author declarations back to lower-origin UA results, while `revert-layer` remains folded into the simplified layer model |
| CSS Nesting (`&`, nested rules) | ✅ | verified |
| Shorthand expansion | ✅ | `margin`/`padding`/`border`/`background`/`font`/`flex`/`grid`/`gap`/`place-*`/`columns`/`outline`/`column-rule`/`inset`/`text-decoration` and the logical-property shorthands |
| Custom properties (`--x`) + `var()` | ✅ | registered and substituted; `@property` and `CSS.registerProperty()` register `initial-value`/`inherits`/`syntax`; the initial value and declared values are validated against the `syntax` grammar (`src/css_prop_syntax.c`), and an invalid declaration falls back to the inherited or initial value. A `var()` inside a custom property resolves on the element that declares it and descendants inherit the result; properties in a cycle are invalid, so `var()` takes its fallback |

## Values & units (Values 4)

| Topic | Status | Notes |
|-------|:--:|------|
| `env()` | ✅ | substituted in any declaration value: `safe-area-inset-*` / `safe-area-max-inset-*` are `0px`, other names take their fallback, and an `env()` with neither drops the declaration |
| `px`, `%`, `em`, `rem` | ✅ | `em`/`rem` resolved against a 16px root in the layout fast path |
| Viewport units `vw`/`vh`/`vmin`/`vmax`, `sv*`/`lv*`/`dv*`, `vi`/`vb` | ✅ | |
| Container units `cqw`/`cqh`/`cqi`/`cqb`/`cqmin`/`cqmax` | ✅ | resolved against the nearest container (`container-type`/`container-name`) |
| Font-relative `cap`, `ic`, `ch`, `ex` | ✅ | font-measured at cascade time (`resolve_em_units` in `src/css.c` via a Pango metrics callback in `src/paint.c`): `ch` is the advance of `0`, `ex` the x-height of `x`, `cap` the cap-height of `H`, `ic` the advance of `水`, all measured for the element's computed family/size/weight/style; they respond to the actual font (e.g. `1ch` differs between monospace, serif, and bold). Falls back to the old `0.5/0.7/1.0em` factors if no metrics provider is registered, and `calc()`/`background-size`/box-shadow keep the factor-based approximation |
| Absolute `Q`, `pt`, `cm`, `mm`, `in`, `pc` | ✅ | exact CSS ratios from `1in = 96px = 2.54cm` (`pt = 96/72`, `cm = 96/2.54`, `mm = 96/25.4`, `Q = 96/101.6`) |
| `calc()` | ✅ | percentage + px mix; nested. Specified values serialize per the Values 4 "serialize a math function" rules (`css.c`'s typed math sum): terms of the same type are summed, absolute lengths/angles/times/frequencies/resolutions fold to their canonical unit (`px`/`deg`/`s`/`hz`/`dppx`), products and quotients by a number distribute, and a sum that cannot reduce to one term serializes sorted — number, then percentage, then dimensions in ASCII-alphabetical unit order — so `calc(1px + 1%)` is `calc(1% + 1px)`, `calc(1px + 2em + 3rem + 4%)` is `calc(4% + 2em + 1px + 3rem)`, and `calc(2 * (1px + 1em))` is `calc(2em + 2px)`. A single-argument `min()`/`max()` reduces to `calc()`; a comparison that needs layout (`min(20px, 10%)`) stays as authored |
| Math `round()` / `mod()` / `rem()` / `abs()` / `sign()` / `min()` / `max()` / `clamp()`, `sin()` and the other trigonometric functions, `pow()`, `sibling-index()` | ✅ | resolved in computed values (`calc(sin(90deg) * 10px)` is `10px`). Functions that contain a percentage can be nested and added, also in grid tracks, and resolve against the box that uses them. `hypot()` takes numbers only and `calc-size()` is not parsed |
| `if()` with `style()`, `media()`, `supports()` and `else` | ✅ | works in every property, shorthand and custom property and inside other functions; a custom property keeps the branch chosen on the element that declares it. With no matching branch the declaration is invalid at computed-value time. `media()` takes media features, not media types, as in Chrome |

## Box model & sizing (Box 3, Sizing 3, Overflow 3)

| Topic | Status | Notes |
|-------|:--:|------|
| `display` block/inline/inline-block/flex/grid/table*/list-item/flow-root/none | ✅ | |
| `box-sizing` | ✅ | `content-box`/`border-box` |
| margins / padding / borders / `border-radius` | ✅ | incl. per-corner radii; margin collapsing for adjacent block margins; a side whose `border-style` is `none`/`hidden` contributes zero used border width per Backgrounds 3. `getComputedStyle` returns the CSSOM **resolved (used) value** in px for `margin-*`/`padding-*`/`border-*-width` and for `top`/`right`/`bottom`/`left` on positioned boxes (percentages resolved against the containing block), and `line-height`/`font-weight` resolve to used px / the numeric weight (`ns_computed_lookup` in `src/js.c`) |
| `min/max-width`, `min/max-height` | ✅ | |
| Intrinsic `min-content` / `max-content` / `fit-content` | ✅ | shrink-to-fit via content measurement |
| `aspect-ratio` | ✅ | verified: width-driven height from ratio |
| `overflow` / `overflow-x` / `overflow-y` (`visible`/`hidden`/`clip`/`auto`/`scroll`) | ✅ | scrollable boxes get working scrollbars + hit-testing |
| `scrollbar-width` (`auto`/`thin`/`none`) · `scrollbar-color` | ✅ | `none` hides the overlay scrollbar, `thin` narrows it; `scrollbar-color` themes thumb/track (inherited) |
| `scroll-snap-type` · `scroll-snap-align` · `scroll-padding` · `scroll-margin` | ✅ | a scroll that lands from the wheel or from `scrollTop`/`scrollLeft` moves to the nearest snap position; `scroll-padding` insets the snapport, `scroll-margin` outsets the snap area. Both also apply to `scrollIntoView()` and to links to an anchor, and the `-block` and `-inline` shorthands set them |
| `scroll-behavior` | ✅ | `smooth` eases programmatic scrolls (`scrollTo`/`scrollBy`/`scrollIntoView`, `scrollTop`/`scrollLeft`, same-document fragment navigation) over 300 ms, as does `behavior: 'smooth'`; off under reduced motion |
| `overscroll-behavior` | ✅ | `contain`/`none` keep a wheel scroll in the scroller under the pointer once it reaches its end |
| `::-webkit-scrollbar`, `-track`, `-thumb` | 🟡 | size, background, border, radius and margins of the scrollbars of an element, `:vertical`/`:horizontal`, and `display: none` or a zero size to hide them; `scrollbar-width` and `scrollbar-color` win when set, as in Chrome. They stay overlay scrollbars and take no space, `:hover` on a part, buttons and corners are not styled, and the scrollbar of the window keeps its own look |
| `scrollbar-gutter` | ✅ | scrollbars are overlay scrollbars and take no layout space, so every value is correctly a no-op |
| `touch-action` | 🟡 | parsed; the GTK shell has no touch pan or pinch gesture to suppress, so it has no effect on desktop. Not wired to the Android shell's gestures |
| `resize` | ✅ | grip in the bottom-right corner of a textarea or a non-`visible`-overflow box; dragging sets inline `width`/`height` on the allowed axes |
| `field-sizing` | ✅ | `content` sizes text inputs to their value or placeholder and textareas to their lines |
| `interpolate-size` | 🟡 | `allow-keywords` animates `width` and `height` transitions to and from `auto` and the intrinsic keywords; other sizing properties, CSS animations and `calc-size()` are not covered |
| `forced-color-adjust` | ✅ | `forced-colors` always evaluates to `none`, so there is nothing to adjust |
| `break-before` · `break-after` · `break-inside` (and the legacy `page-break-*`) | ✅ | honoured while paginating for paper; `always` maps onto `page` (see [printing.md](printing.md)) |
| `text-overflow: ellipsis` | ✅ | verified on `white-space:nowrap` clipped boxes |
| `object-fit` / `object-position` | ✅ | replaced-element sizing |
| `visibility` (`visible`/`hidden`/`collapse`) | ✅ | |
| `content-visibility` | 🟡 | `hidden` applies size containment, preserves explicit/min/max height and paints the element's own background/border while omitting descendant and replaced content; invalid values are rejected. `auto` is parsed, but viewport-driven skipping is not implemented |

## Positioned layout (Position 3)

| Topic | Status | Notes |
|-------|:--:|------|
| `position: static / relative / absolute / fixed` | ✅ | |
| `position: sticky` | ✅ | verified: header pins within its scroll container; a sticky box that is a direct child of the scroller stays stuck over the whole scroll range |
| Anchor positioning (`anchor-name`, `position-anchor`, `anchor()`, `anchor-size()`, `position-area`, `anchor-center`) | 🟡 | absolutely and fixed positioned boxes resolve against the last matching anchor in tree order (`src/css_anchor.c`); `position-try-fallbacks` (flip tactics, `@position-try` rules, `position-area` options) and `position-try-order` pick the first option that fits; `position-visibility`, implicit anchors and vertical writing modes are not applied yet |
| `top`/`right`/`bottom`/`left`, `inset` shorthand | ✅ | |
| `z-index` & stacking contexts | ✅ | opacity/transform/filter establish contexts |
| Top layer (`dialog` modal, `::backdrop`) | 🟡 | modal `<dialog>` painted in the top layer; popover top-layer limited |

## Flexbox (Flexbox 1)

| Topic | Status | Notes |
|-------|:--:|------|
| `flex-direction` row/row-reverse/column/column-reverse | ✅ | the row main axis is reversed when exactly one of `row-reverse` and `direction: rtl` applies, and items are packed from the opposite edge; `justify-content` mirrors with it |
| `flex-wrap` | ✅ | each line honours the reversed main axis the same way a non-wrapping row does |
| `flex-grow` / `flex-shrink` / `flex-basis` / `flex` shorthand | ✅ | a row item with a definite flex base size takes the main size the container assigned rather than its own `width`, so shrinking works; verified against hand-computed values for shrink weights, `flex-basis` over `width`, `box-sizing: border-box`, min/max clamping and percentages |
| `justify-content` (start/end/center/space-between/around/evenly) | ✅ | |
| `align-items` / `align-self` (start/end/center/stretch/baseline) | ✅ | `baseline` aligns the items' first baselines (`flex_item_baseline` in `src/layout.c`); an item without one, or in a vertical writing mode, uses a synthesized baseline |
| `align-content` for wrapped lines | ✅ | verified: center/flex-end/space-*/stretch pack the cross-axis line group when the container has spare cross size (`layout_flex_row_wrap` in `src/layout.c`) |
| `gap` / `row-gap` / `column-gap` | ✅ | |
| `order` | ✅ | |

## Grid (Grid 1/2)

| Topic | Status | Notes |
|-------|:--:|------|
| `grid-template-columns` / `-rows` (px, %, `fr`, `auto`, `minmax()`, `repeat()`, `auto-fit`/`auto-fill`) | ✅ | |
| `grid-template-areas` | ✅ | named-area placement; rows are split into cells as the grid spec tokenizes them (`". .main. ."` is five cells), and areas that are not rectangles make the declaration invalid |
| `grid-column` / `grid-row` / `-start` / `-end` / `grid-area` (line numbers & spans) | ✅ | |
| `gap` / `row-gap` / `column-gap` | ✅ | |
| Auto-placement (`grid-auto-flow`, `grid-auto-rows`, `grid-auto-columns`) | ✅ | row-major flow with spanning; `grid-auto-flow: dense` back-fills earlier holes; `grid-auto-flow: column` flows column-major down the explicit rows, creating implicit columns sized by `grid-auto-columns` (cycled, `auto` fallback) after the template tracks (`layout_grid` in `src/layout.c`); the legacy `grid-gap`/`grid-row-gap`/`grid-column-gap` aliases map to `gap`/`row-gap`/`column-gap` |
| `justify-items` / `justify-self` (inline axis) | ✅ | start/center/end size the item to content and offset it within its column span (`layout_grid` in `src/layout.c`) |
| `align-items` / `align-self` (block axis) | ✅ | stretch/center/end within the row; rows stretch to a taller container height first |
| `align-content` (row group) | ✅ | stretch (distribute), center, end, and space-between / -around / -evenly all honoured |
| `justify-content` (column group) | ✅ | center / end / space-between / -around / -evenly position the column group when tracks don't fill the container; `1fr` tracks fill, so that case is a no-op |
| `place-items` / `place-self` / `place-content` shorthands | ✅ | expand to both axes; `display:grid; place-items:center` centres a box, verified |
| `subgrid` | 🟡 | column-axis subgrid adopts the parent grid's spanned columns; row-axis subgrid adopts concrete parent row tracks (`grid-template-rows` / fixed `grid-auto-rows`) and gap, while fully auto-sized parent rows still fall back to the regular auto-row path |

## Multi-column (Multicol 1)

| Topic | Status | Notes |
|-------|:--:|------|
| `column-count` / `column-width` / `columns` | ✅ | used count per spec, `column-count` limited by `column-width` |
| `column-gap` | ✅ | |
| `column-rule` (`-width`/`-style`/`-color`) | ✅ | drawn between filled columns of each column set (`src/paint.c`) |
| Breaking content across columns | 🟡 | lines, blocks and empty boxes break, with `break-before` / `-after` / `-inside`, `orphans` and `widows`; tables, floats, nested multi-column boxes and absolutely positioned boxes move as a whole |
| `column-fill` | ✅ | |
| `column-span: all` | ✅ | direct children and elements nested in ordinary blocks |

## Tables (Tables 3)

| Topic | Status | Notes |
|-------|:--:|------|
| `display: table` family | ✅ | driven off the `table`/`table-row`/`table-cell`/… display values |
| `table-layout: auto` / `fixed` | 🟡 | fixed uses col/first-row widths; auto is an approximation |
| `border-collapse` / `border-spacing` | ✅ | separate (with spacing) and collapse both render cleanly; in collapse mode shared interior edges are de-duplicated to a single grid line — a cell drops its right/bottom border when a neighbour (honouring colspan/rowspan) owns that edge (`table_collapse_borders` in `src/layout.c`) |
| `caption-side: top` / `bottom` | ✅ | |
| `vertical-align` in cells | ✅ | top/middle/bottom; baseline≈top |
| `<col>` / `<colgroup>` width hints | ✅ | seed column widths in auto and fixed layout |

## Lists (Lists 3)

| Topic | Status | Notes |
|-------|:--:|------|
| `list-style-type` (disc/circle/square, decimal & leading-zero, lower/upper alpha/latin/roman, lower-greek, `none`) | ✅ | `format_ordered_label` in `src/paint.c` |
| `@counter-style` | 🟡 | `src/css_counter_style.c`: `cyclic`/`fixed`/`symbolic`/`alphabetic`/`numeric`/`additive`/`extends` with `symbols`, `additive-symbols`, `prefix`, `suffix`, `negative`, `range`, `pad`, `fallback`, used by list markers and `counter()`/`counters()`; no image symbols, `extends` of a built-in style counts in decimal, and the registry is per process rather than per document |
| `list-style-position` (`outside`/`inside`) | ✅ | |
| `list-style-image` | ✅ | `url(...)` markers fetched through the page image pipeline and painted in place of the bullet (`paint_marker` in `src/paint.c`), scaled down to the line's font size when larger; falls back to the generated marker until the image loads |
| `list-style` shorthand | ✅ | type/position/`url()`/`none` |
| `::marker` | ✅ | see Selectors; `content` overrides win over `list-style-image` |
| Legacy `<ol start/reversed/type>` / `<li value/type>` / `<ul type>` | ✅ | presentational hints + ordinal numbering |

## Generated content (Content 3)

| Topic | Status | Notes |
|-------|:--:|------|
| `content` on `::before`/`::after` (strings, `attr()`, counters) | ✅ | see Selectors |
| `quotes` + `open-quote`/`close-quote`/`no-open-quote`/`no-close-quote` | ✅ | author quote pairs (with CSS string escapes like `"\00AB"`) drive both `<q>` rendering — nesting depth picks the pair, the last pair repeating — and `open-quote`/`close-quote` in pseudo-element `content`; `quotes: none` suppresses the marks; the default pairs are `“ ” ‘ ’` (`quotes_string_for` in `src/layout.c`) |

## User interface (UI 4)

| Topic | Status | Notes |
|-------|:--:|------|
| `cursor` | ✅ | parsed and inherited; the computed keyword at the hovered point is resolved by the engine (`ns_browser_cursor_at` in `src/libnordstjernen.c`: hit-test, inherited `cursor`, the last recognised keyword of a `url(...)`-fallback list, validated against the CSS Basic UI keyword set) and carried over the renderer IPC (the per-motion `/hover` reply, and the `/link` reply); the GTK shell passes the keyword straight to GDK's named-cursor lookup. `auto` resolves per the spec's UA behaviour: pointer over links, a text I-beam over selectable text (`user-select: none` text excluded), text inputs / textareas, and `contenteditable` hosts, default elsewhere; custom `url(...)` images fall back to their keyword |
| `pointer-events: none` | ✅ | |
| `user-select: none` | ✅ | text in the subtree is skipped by drag selection, select-all, highlight painting, and clipboard collection (`src/selection.c`); treated as inherited, approximating the spec's `auto` resolution. Other values (`all`, `contain`) behave as `auto` |
| `accent-color` / `caret-color` | ✅ | see Color |

## Typography & text (Text 3/4, Fonts 4, Writing Modes 4)

| Topic | Status | Notes |
|-------|:--:|------|
| `color`, `font-family`/`size`/`weight`/`style`/`stretch`/`kerning`/`variant`, `line-height` | ✅ | Pango-backed; inline font/style ranges participate in width and line-height measurement; `font-stretch` keywords and percentages map to Pango's stretch buckets; `font-kerning`, ligature controls, raw `font-feature-settings`, and `font-variation-settings` map to OpenType features |
| `text-align` (`left`/`right`/`center`/`justify`/`start`/`end`) | ✅ | |
| `text-decoration` (line/style/color/thickness), `text-underline-offset`, `text-underline-position`, `text-shadow` | ✅ | lines, dots, dashes and waves are painted on whole device pixels. `from-font` and `under` are supported. An inline inside another decorated inline adds no second line of the same kind |
| `text-decoration-skip-ink` | ✅ | `auto` breaks underlines and overlines of every style around glyphs, except in Chinese, Japanese and Korean text; `all` includes those; `none` draws straight through |
| `text-transform` (uppercase/lowercase/capitalize) | ✅ | with the rules of Turkish, Azerbaijani, Greek and Dutch, chosen by the `lang` of the element |
| `text-emphasis` (`-style`/`-color`/`-position`) | ✅ | dot, circle, double-circle, triangle and sesame marks, filled or open, and strings; spaces and punctuation are skipped; a line grows for its marks only when the leading, margin or padding next to it has no room. Marks in vertical text are turned with the text |
| `text-indent` (incl. negative sprite-hiding) | ✅ | |
| `letter-spacing` / `word-spacing` / `tab-size` | ✅ | |
| `white-space` (`normal`/`nowrap`/`pre`/`pre-wrap`/`pre-line`/`break-spaces`) | ✅ | |
| `word-break` / `overflow-wrap` / `text-wrap`(`-mode`) / `hyphens` | ✅ | wrapping keywords mapped; soft hyphens show a hyphen where a line breaks at them, or the text of `hyphenate-character`, and `hyphens: none` turns those breaks off. `hyphens:auto` has no dictionaries: it only adds hyphens where a long word has to be broken. `hyphenate-limit-chars` is parsed without effect |
| `line-break` | ✅ | `anywhere` breaks between any two characters without a hyphen; `strict`, `normal` and `loose` decide whether a line may start with small kana, iteration marks and, for Chinese and Japanese, other marks. `auto` allows small kana at the start of a line |
| `font-variant: small-caps`, `font-variant-ligatures`, `font-feature-settings`, `font-variation-settings` | ✅ | common/discretionary/historical/contextual ligature keywords, quoted four-character feature tags, and variable-font axes map to Pango OpenType settings |
| `font-size-adjust` | ✅ | number, `from-font` and the metric keywords, with `calc()`; text, `line-height: normal` and the `ex`/`ch`/`cap`/`ic` units use the adjusted size, `em` does not. The first available font sets the scale for the whole run, fallback glyphs included |
| `text-align-last`, `text-justify` | 🟡 | last-line alignment of justified text (including `justify` via Pango's justify-last-line), `text-justify: none`, and a block whose text fits on one line takes `text-align-last`; the last line of a multi-line, non-justified block keeps the `text-align` alignment |
| `contain: size`/`inline-size`/`strict`, `contain-intrinsic-size` | ✅ | size containment sizes the box as if empty or from `contain-intrinsic-*` (`auto` treated as its length; no last-remembered size) |
| `direction` / `unicode-bidi`, `:dir()` | 🟡 | base direction drives Pango + `text-align:start/end`; full bidi override partial |
| `writing-mode` (vertical-rl/lr, sideways) | 🟡 | vertical text runs in right-to-left or left-to-right columns that wrap at the height of the box. `text-orientation: mixed` sets Chinese, Japanese and Korean text upright and turns other scripts, `upright` sets all of it upright, `sideways` turns all of it. `text-combine-upright: all` puts a run into one square. Lines with inline boxes stay horizontal, and blocks are still stacked from top to bottom |
| Ruby (`display:ruby`) | 🟡 | parsed; no ruby positioning |

## Backgrounds & borders (Backgrounds 3)

| Topic | Status | Notes |
|-------|:--:|------|
| `background-color` / `-image` / `-repeat` / `-position` / `-size` | ✅ | incl. multiple background layers and stylesheet-relative `url(...)` |
| Gradients: `linear-gradient` / `radial-gradient` / `conic-gradient` | ✅ | incl. `repeating-*` variants (stop pattern tiles via `CAIRO_EXTEND_REPEAT` / angular modulo), `%` and `px` colour-stop positions, the double-position shorthand (`#222 0 20px`), and `at <position>` centring (radial sizes to the farthest corner from the centre). A gradient layer is sized, positioned and tiled by `background-size` / `background-position` / `background-repeat` like an image without intrinsic size (`paint_bg_gradient_layer`), so stripes, dot grids and underline bars render; inline boxes paint gradient layers too. The legacy `-webkit-gradient(linear\|radial, <point>, …, from()/to()/color-stop())` form is rewritten to the modern syntax when parsed (axis-aligned linear gradients and concentric radial gradients exactly, other forms approximately) |
| `-webkit-` property aliases | ✅ | `-webkit-`-prefixed spellings of the standard animation, transition, transform, flexbox, multi-column, `box-shadow`, `box-sizing`, `background-size`/`-origin`, `border-radius`, `filter`, `clip-path`, `opacity`, `perspective` and `backface-visibility` properties are parsed as the unprefixed property (`webkit_prefixed_alias` in `src/css.c`) |
| `background-clip` (`border-box`/`padding-box`/`content-box`) | ✅ | clips background colour/image/gradient to the chosen box; `text` falls back to border-box |
| `box-shadow` (incl. inset, multiple) | ✅ | |
| `border-image` | ✅ | the five longhands (`-source`/`-slice`/`-width`/`-outset`/`-repeat`), the `border-image` shorthand and the `-webkit-border-image` alias parse, cascade and serialize canonically (`getComputedStyle` reports each longhand, and the `border` shorthand resets them). `paint_border_image` in `src/paint.c` nine-slices the source — a `url()` raster image or a gradient rasterized to the border-image area — honouring `fill`, number and percentage slices, `auto`/length/percentage/number widths, outsets, and `stretch`/`repeat`/`round`/`space` on both axes; while it renders it replaces the element's border style. Block-level boxes only — an inline box's border image is not painted
| `outline` (`-width`/`-style`/`-color`/`-offset`) | ✅ | |
| `box-decoration-break` | 🟡 | `clone` gives every line of an inline box its own margin, padding, border, background, radius and shadow; a box split across columns, and vertical text, are still sliced |

## Color (Color 4/5)

| Topic | Status | Notes |
|-------|:--:|------|
| `color-scheme`, `<meta name=color-scheme>`, `light-dark()`, system colours | 🟡 | the used scheme is computed per element; `light-dark()` and system colours in colour properties resolve against it, the canvas and default text colour follow the root, and UA form controls use system colours. Not scheme-aware: colours inside gradients and shadows, scrollbars, and colours parsed outside the cascade (canvas `fillStyle`) |
| Named, `#hex`, `rgb()`/`rgba()`, `hsl()`/`hsla()` | ✅ | modern space/slash syntax |
| `hwb()`, `lab()`/`lch()`, `oklab()`/`oklch()`, `color()` | ✅ | every predefined space; values keep their color space and `none` components through specified and computed serialization (`src/css_color.c`); painted after conversion to sRGB |
| Relative colors (`rgb(from …)`, `oklch(from …)`, `color(from …)`), `alpha()` | ✅ | channel keywords and math functions |
| `color-mix()` | ✅ | any number of colors, every interpolation space and hue method, missing-component carry-forward and powerless hues |
| `contrast-color()`, `color-layers()`, `light-dark()` | 🟡 | `color-layers()` accepts every blend mode but composites them all as `normal` |
| `currentColor`, `transparent` | ✅ | |
| `accent-color` / `caret-color` | ✅ | |

## Transforms, transitions, animation (Transforms 1/2, Transitions 1, Animations 1)

| Topic | Status | Notes |
|-------|:--:|------|
| View Transitions (`view-transition-name`, `::view-transition-*`) | 🟡 | `document.startViewTransition()` cross-fades the whole page from a snapshot of the old state to the new one over 250 ms. Named elements are not captured or animated separately, the pseudo-elements are not rendered or styleable, and cross-document transitions are not supported |
| 2D/3D `transform` (translate/scale/rotate/skew/matrix), `transform-origin` | ✅ | `getComputedStyle().transform` returns the CSSOM **resolved value** — the function list is composed into a single `matrix(...)` (2D) or `matrix3d(...)` (3D, column-order) via `ns_css_transform_to_mat4`, with translate percentages resolved against the border box (`ns_computed_transform_matrix` in `src/js.c`); `none` when no transform |
| `transition` | ✅ | `src/anim.c`; any animatable property whose start and end values interpolate (`ns_css_value_interpolate`), with `visibility` animating discretely; respects `prefers-reduced-motion`. Transitions and animations also run on `::before`, `::after` and the `::backdrop` of a modal dialog, not on the other pseudo-elements |
| `@keyframes` + `animation` | 🟡 | any property the keyframes set, interpolated the same way (values that cannot interpolate flip at the midpoint), with per-keyframe timing functions; `animation-direction` (normal/reverse/alternate/alternate-reverse), `animation-fill-mode` (none/forwards/backwards/both) and `animation-composition` honoured. Scroll-driven animations: `animation-timeline: scroll(...)` and a named `scroll-timeline` drive the animation from the scroller's offset, and `view()` or a named `view-timeline` from the position of the element in its scrollport, with `view-timeline-axis` / `-inset` (`auto` takes `scroll-padding`), `animation-range` with every range name, range names in keyframe selectors and `timeline-scope`. Vertical writing modes, right-to-left scrollers are not covered, a pseudo-element uses the box of its element as the subject, and there is no `ScrollTimeline` / `ViewTimeline` interface |
| Easing (`linear`/`ease`/`ease-in`/`-out`/`-in-out`, `steps()`, `step-start`/`step-end`, `cubic-bezier()`) | ✅ | steps() jump terms and a Newton-Raphson cubic-bezier solver in `src/anim.c` |

## Visual effects (Filter Effects 1, Compositing 1, Masking 1)

| Topic | Status | Notes |
|-------|:--:|------|
| `opacity` | ✅ | |
| `filter` (grayscale/sepia/invert/brightness/contrast/saturate/blur/drop-shadow) · `backdrop-filter` | ✅ | on images and on whole elements, which are painted to a layer and filtered; `blur()` is a separable box blur; `drop-shadow()` uses the alpha mask, CSS lengths, and parsed colors/currentColor |
| `mix-blend-mode` | ✅ | |
| `background-blend-mode` | ✅ | per-layer, isolated to the element's own background |
| `clip-path` (basic shapes) | 🟡 | `circle()`, `ellipse()`, `inset()`, `rect()`, `xywh()`, `polygon()`, `path()`, `shape()` with geometry boxes; canonical specified and computed serialization; interpolation and `add` composition; clicks and `elementFromPoint()` follow the painted shape, except for an absolutely positioned child of a clipped element that is not its containing block |
| `shape-outside` / `shape-margin` / `shape-image-threshold` | 🟡 | lines wrap around `circle()`, `ellipse()`, `inset()`, `rect()`, `xywh()`, `polygon()`, `path()`, `shape()`, the shape boxes with their corner radii, and the alpha of a `url()` or gradient image (`src/float_shape.c`); cross-origin images need CORS. Interpolation and `add` composition. Vertical writing modes ignore the shape |
| `offset-path` / `offset-distance` / `offset-rotate` / `offset-anchor` / `offset-position` / `offset` | 🟡 | `path()`, `ray()`, basic shapes and coord boxes move and turn the box between `scale` and `transform` (`src/motion_path.c`); `url()` and SVG elements are not moved |
| `mask-image` (`url()` + linear/radial/conic gradient) | ✅ | gradient masks composite the whole element through the gradient's alpha (fade effects, progress rings); `mask`/`-webkit-mask` aliased |
| `mask-border` (+ longhands) | 🟡 | parsed, computed and animated like `border-image`; not painted yet |
| `image-rendering` (`pixelated`/`crisp-edges`) | ✅ | nearest-neighbour upscaling for raster `<img>` |
| `-webkit-line-clamp` | ✅ | |

## Selectors (Selectors 4)

| Group | Status | Notes |
|-------|:--:|------|
| `::highlight(name)` with `Highlight` / `CSS.highlights` | 🟡 | paints `color` and `background-color` over registered ranges, inherited from ancestors; matching rules apply in document order (specificity, layers and `!important` are not weighed), text-decoration and shadows are not painted, and a range changed after registration is picked up at the next registry or `Highlight` change |
| Type / `*` / `.class` / `#id` / `[attr]` (all matchers, `i` and `s` flags) | ✅ |
| Combinators (descendant, `>`, `+`, `~`) | ✅ |
| Structural (`:first/last/only-child`, `:first/last/only-of-type`, `:nth-child`/`:nth-of-type`/`-last-*`, `:nth-child(… of S)`, `:empty`, `:root`) | ✅ | `:empty` follows Selectors 4: comments and document whitespace do not block a match; element children and non-whitespace text do |
| Logical `:is()` / `:where()` / `:not()` / `:has()` | ✅ (bounded) |
| Links/state `:link`/`:visited`/`:any-link`/`:hover`/`:active`/`:focus`/`:focus-within`/`:focus-visible`/`:target`/`:target-within` | ✅ | `:hover` and `:active` are live in the GUI: hover tracks the pointer, and `:active` matches the pressed element and its ancestors between the primary-button press (`ns_browser_click`) and release (`ns_browser_release`); restyles only run when the page has `:hover`/`:active` rules |
| Forms `:checked`/`:default`/`:indeterminate`/`:disabled`/`:enabled`/`:required`/`:optional`/`:valid`/`:invalid`/`:in-range`/`:out-of-range`/`:read-only`/`:read-write`/`:placeholder-shown`/`:blank` | ✅ | `:checked` matches an `option` by its live selectedness — including the implicitly selected first option of a non-`multiple` select — not just the `selected` content attribute |
| `:lang()` / `:dir()` / `:defined` / `:open` / `:popover-open` / `:modal` / `:scope` | ✅ |
| Shadow DOM `:host` / `:host()` / `:host-context()` / `::slotted()` / `::part()` | ✅ |
| `:state()` | ✅ | matches the names in `ElementInternals.states`, also inside `:host()`, `:not()`, `:is()` and `:has()` and after `::part()` |
| Pseudo-elements `::before`/`::after`/`::first-letter`/`::first-line`/`::marker`/`::placeholder`/`::selection`/`::backdrop` | ✅ (`::backdrop` partial) |
| `::-webkit-slider-thumb`/`::-webkit-slider-runnable-track` | ✅ (real boxes inside `input[type=range]`: size, margin, border, radius, shadow, background; the thumb needs `appearance: none`) |

## At-rules & queries (Conditional 3/4, MQ 4/5, Containment 3, `@scope`)

| Topic | Status | Notes |
|-------|:--:|------|
| `@starting-style` | ✅ | top level and nested; supplies the before-change style for an element's first style and for leaving `display: none`. Its rules appear flattened in `cssRules`; there is no `CSSStartingStyleRule` |
| `@media` (width/height/orientation/aspect-ratio/resolution, range syntax, `prefers-*`, color-gamut, etc.) | ✅ | broad MQ4/5 feature coverage |
| `@supports` (incl. `selector()`, `font-tech()`, `font-format()`) | ✅ | evaluated; the font functions answer for what the FreeType/HarfBuzz stack loads |
| `@font-face` | ✅ | |
| `@keyframes` | 🟡 | see animation |
| `@property` | ✅ | `initial-value` + `inherits` honoured; `syntax` parsed and enforced (see Syntax & cascade) |
| `@scope` | ✅ | roots/limits, `:scope`, proximity |
| `@container` + `container-type`/`container-name` | 🟡 | size queries, `style()` queries on custom properties (value, existence and range syntax, `and`/`or`/`not`, registered properties compared by computed value; standard properties are unknown, as in Chrome) and container query units resolve. A custom property that an animation changes does not re-evaluate `style()`. `scroll-state()` conditions parse but never match, and `container-type: scroll-state` is rejected |
| `@layer` | ✅ | layers are ordered as a tree (`css_layer_ranks_finalize` in `src/css.c`): sublayers sort within their parent in first-declaration order, a layer's own un-sublayered declarations act as its implicit final sublayer, and nested anonymous layers stay nested |
| `@page` | ✅ | sheet size from a name (`A4`, `letter`, `legal`, `ledger`, the A/B series), from one or two lengths, or from `portrait`/`landscape`, plus its margins (`src/print.c`) |
| `@media print` | ✅ | the media type is the one being laid out for, so a print stylesheet applies while paginating |

## CSSOM (object model — CSSOM 1)

Scripted access to stylesheets and rules (`data/js/polyfills.js`, which
holds the whole rule model; the C side has no CSSOM of its own).
`getComputedStyle` resolved values are covered in the rows above.

A script read of a resolved value — `getComputedStyle`,
`getBoundingClientRect`, `offsetWidth`, `scrollIntoView`,
`checkVisibility`, `elementFromPoint`, `innerText` — forces a
synchronous style and layout flush whenever the document is dirty, so it
observes every mutation made before it, however many happened in the
same task.

| Topic | Status | Notes |
|-------|:--:|------|
| `document.styleSheets` | ✅ | live `StyleSheetList` of `CSSStyleSheet` for `<style>` / `<link rel=stylesheet>`; the same object is returned across reads, and `style.sheet` is that same object (`[SameObject]`) |
| `CSSKeyframesRule` / `CSSKeyframeRule` | ✅ | `name`, `cssRules`, `length`, `appendRule` / `deleteRule` / `findRule`; each keyframe has `keyText` (serialized as percentages) and a live `style`; edits reach animations started afterwards, not ones already running |
| `CSSLayerStatementRule` · `CSSImportRule.layerName` | ✅ | `nameList` for `@layer a, b;` |
| `StyleSheet.media` | ✅ | a live `MediaList` whose `appendMedium` / `deleteMedium` write back to the owner node's `media` attribute |
| `sheet.cssRules` / `.rules` | ✅ | a stable `CSSRuleList` of real rule objects parsed from the owner node, with `.item()` and indexed access |
| `CSSRule` / `CSSStyleRule` types | ✅ | proper prototype chain (`CSSStyleRule` → `CSSRule`) and `type` constants (`STYLE_RULE`=1, `MEDIA_RULE`=4, …); read-only `type` / `parentRule` / `parentStyleSheet` |
| `CSSStyleRule.style` | ✅ | a live `CSSStyleDeclaration` (`[SameObject]`, `[PutForwards=cssText]`); `cssText` serializes the declaration block canonically |
| `CSSStyleRule.selectorText` | 🟡 | getter + validating setter (invalid selectors rejected, re-cascades on change); the selector text is kept largely verbatim |
| `insertRule` / `deleteRule` (sheet + grouping) | ✅ | index validation (`IndexSizeError`), parse errors (`SyntaxError`), `@import`/`@namespace` constraints; mutates the live `CSSRuleList` in place |
| `CSSGroupingRule` / `CSSMediaRule` / `CSSSupportsRule` | ✅ | nested `cssRules`; `CSSMediaRule` serializes its media query list (lower-cased types/features, leading `all and` dropped), and `media.appendMedium` / `deleteMedium` / assignment change the rule's condition |
| `CSSStyleDeclaration` (`el.style`) | ✅ | `getPropertyValue` / `setProperty` / `removeProperty` / `getPropertyPriority`, indexed `item()` + `length`, `Symbol.iterator`, `cssText` round-trip |
| `new CSSStyleSheet()` + `adoptedStyleSheets` | ✅ | `replace` / `replaceSync` apply styles and `adoptedStyleSheets` works on documents and shadow roots; a CSS module script (`import sheet from "./x.css" with { type: "css" }`) yields such a sheet; `cssRules`, `insertRule` and `deleteRule` work on a constructed sheet |
| Selector serialization | 🟡 | `selectorText` canonicalises `*\|div` → `div`, `:after` → `::after`, combinator spacing and `an+b`; it keeps the authored case of pseudo-classes and pseudo-elements (`:HOVER`, `::BEFORE`) and the authored spacing inside attribute selectors and `:is()` argument lists |

---

## Checked against CSS Snapshot 2026

[CSS Snapshot 2026](https://www.w3.org/TR/css-2026/) was probed in
1.0.50-dev with a page of 666 parsing and API checks run headless. 625
pass. What that check found and is still open:

| Topic | Status | Notes |
|-------|:--:|------|
| Flow-relative properties and `direction` | ✅ | the inline sides (`margin-inline-start`, `padding-inline-end`, `inset-inline-*`, `border-inline-*`, the shorthands, flow-relative radii) follow the element's `direction` in the cascade; `float` / `clear` take `inline-start` / `inline-end`. The block axis still maps to top/bottom in a vertical writing mode |
| CSS Speech 1 | ❌ | no `speak`, `voice-*`, `pause`, `rest`, `cue` |
| `text-box-trim` / `text-box-edge` / `text-box` | 🟡 | block containers, flex and grid items, inline-blocks, buttons and table cells, also when the first or last line belongs to a nested block; inline boxes, `::first-line` and columns are not trimmed |
| Ruby layout | ❌ | `<rt>` renders inline after its base |
| `:state()` | ✅ | matches the names in `ElementInternals.states`; adding or deleting one restyles the element and what depends on it |
| Parsed without effect | ❌ | `mask-border`, `font-palette`, `font-synthesis`, `font-optical-sizing`, `image-orientation`, `display: run-in`, `view-transition-name` |
| View Transitions 1 | 🟡 | `document.startViewTransition()` cross-fades the whole page over 250 ms; elements with `view-transition-name` are not animated separately and the `::view-transition-*` pseudo-elements cannot be styled |

## Design constraints

Project non-goals (see `CLAUDE.md` / `README.md`), not defects:

- No AI-style surfaces.
- No reliance on **worklets** for style (e.g. Houdini paint worklets are
  not a goal; `CSS.registerProperty()` is supported).
- Orthogonal-flow writing-mode layout and full bidi override remain incomplete.

## Highest-leverage CSS gaps for real-world sites

Ordered by how often they block ordinary browsing:

1. `writing-mode` / full bidi — partial (no orthogonal-flow layout or
   full bidi override); affects CJK and some RTL layouts.

(`border-image`, `border-collapse` shared-edge de-duplication, exact
absolute units, single-text-run multi-column fragmentation, `attr()` in
the resolved `content` value and `scrollWidth` / `scrollHeight` on
inline-level boxes have since been implemented.)

## How to re-check this document

There is **no automated conformance suite** (by project policy).
Validate any row by running the browser against a page that exercises
the feature and observing the result, e.g.:

```sh
nordstjernen --headless --url=FILE --viewport=900 --dump=png:out.png
```

`--inspect=SELECTOR` / `--inspect-at=X,Y` print the
box model and key computed styles for any element, like a browser's
inspector. Treat this file as a living map and update it whenever
behaviour changes.
