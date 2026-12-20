# Fox design style

How Fox products look and feel, written so the style can be rebuilt in another
app or on a website without reading this app's code. It covers style only:
colour, type, space, components, motion, wording and the logo.

![Reference sheet](design/reference.png)

Files that go with this document:

| File | Use |
|---|---|
| `docs/design/tokens.css` | Every value below as CSS variables, plus the components as CSS classes. Drop it into a website. |
| `docs/design/reference.html` | A page built only from `tokens.css`. Open it in a browser to see the style live. |
| `assets/logo/` | The logo: `wolf.svg` (source) and `wolf_mark.png` (transparent, three sizes). |

## The idea in one paragraph

An instrument, not a toy. The screen is near-black and almost everything on it
is one off-white. Structure comes from thin rules and from type, not from
boxes, shadows or colour. Headlines are large and tight; the small print is
uppercase monospace, like the legend on a piece of equipment. Colour appears in
exactly two places: a green dot when something is working and orange when
something needs attention.

## Principles

1. **One colour of ink.** Text, rules, buttons and icons are the same off-white
   at different strengths. If a screen needs a second hue to be understood, the
   layout is wrong.
2. **Rules, not boxes.** Content is separated by one-pixel lines that run the
   full width. No cards, no shadows, no gradients, no rounded corners.
3. **Type does the work.** Hierarchy is size and weight. A screen has one
   headline, and it is the largest thing on it.
4. **Colour means status.** Green is "working". Orange is "look at this".
   Neither is ever decoration, and neither appears without a word next to it.
5. **Quiet motion.** Things appear with a short fade. Nothing bounces, slides
   in, ripples or spins.
6. **Say it plainly.** Short sentences, sentence case, no exclamation marks.

## Colour

Dark only. There is no light theme; do not invert the palette to make one.

| Token | Hex | Use | Contrast on `bg` |
|---|---|---|---|
| `bg` | `#0A0A09` | Page background | |
| `surface` | `#141413` | A pressed or hovered row. The only "raised" tone | |
| `line` | `#2A2A27` | Hairline rules, input underlines, progress track | 1.4:1 |
| `faint` | `#56554F` | Disabled text and borders, an idle status dot | 2.7:1 |
| `muted` | `#8E8D86` | Labels, secondary text, arrows | 6.0:1 |
| `text` | `#F2F1EC` | Everything else: text, button borders, the filled button | 17.5:1 |
| `ok` | `#9BD58B` | Status: connected, done | 11.6:1 |
| `alert` | `#FF6A3D` | Status: error, lost, needs attention | 7.0:1 |

The neutrals are slightly warm (a touch more red and green than blue). Keep
that warmth if you add a step: pure greys look cold next to them.

Rules for use:

- `text` and `muted` are the only colours for reading. `faint` fails contrast
  on purpose and is only for things that cannot be used.
- `ok` is only ever a 6 px dot or the tone of a "done" message. `alert` is a
  dot, a one-pixel rule, or the text of an error. Neither fills an area.
- The filled button is `text` with `bg` lettering. It is the only light area on
  a screen, so use one per screen at most.
- No transparency tricks, tints or overlays. Every colour on screen is one of
  the eight above.

## Type

Two families, both the platform's own, so nothing has to be downloaded.

| Family | Mobile | Web |
|---|---|---|
| Sans | The system font (San Francisco on iOS, Roboto on Android) | `-apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, "Helvetica Neue", Arial, sans-serif` |
| Mono | The system monospace (Menlo, Roboto Mono) | `ui-monospace, SFMono-Regular, Menlo, "Roboto Mono", Consolas, "Courier New", monospace` |

If a product needs a named typeface, pick a neutral grotesque for the sans and
keep the mono a true fixed-width face. Do not use a serif or a rounded face.

The scale has six steps. Sizes are in logical pixels (px on the web).

| Style | Family | Size | Line height | Weight | Tracking | Use |
|---|---|---|---|---|---|---|
| Display | Sans | 40 | 1.02 | 500 | -1.2 | The one headline of a screen |
| Title | Sans | 26 | 1.1 | 500 | -0.6 | A section or state title |
| Row | Sans | 20 | 1.2 | 400 | -0.3 | An item in a list |
| Body | Sans | 15 | 1.45 | 400 | 0 | Sentences |
| Label | Mono | 11 | 1.3 | 500 | +1.6 | Uppercase legends, buttons, status |
| Mono | Mono | 14 | 1.5 | 400 | 0 | Data: numbers, IDs, codes, file contents |

Rules for use:

- Large type is tracked tighter, small uppercase type is tracked wider. Do not
  set uppercase text without the wide tracking.
- Labels are always uppercase, always mono, one line, cut with an ellipsis.
- Anything a person might copy or compare digit by digit is set in Mono.
- Body text for a longer explanation may step up to 17. A value that is the
  point of the screen may step up to 16 or 20 in Mono.
- The wordmark is its own style: sans, 15, weight 700, tracking +3.2, uppercase.
- On screens 900 px and wider the Display style may grow, up to 72, with
  tracking of -0.03 em. No other style changes with screen size.

## Space and shape

| Token | Value | Use |
|---|---|---|
| Page margin | 24 | Left and right of all content |
| Row padding | 18 | Above and below the text of a list row |
| Small gaps | 4, 8, 12 | Between a title and its detail, a dot and its label, two buttons |
| Section gap | 32 to 40 | Above a headline, between a headline block and the next section |
| Top bar height | 52 | |
| Control height | 48 | Buttons. Also the smallest touch target |
| Hairline | 1 | Every rule and border |
| Corner radius | 0 | Everything is square. The status dot is the only round thing |

Layout rules:

- Content is one column, left-aligned. Nothing is centred except the lettering
  inside a button.
- Rules run edge to edge, past the page margin. Text stays inside the margin.
- A section is a label, then a rule, then rows each closed by a rule.
- Actions sit at the foot of the screen, under a rule, as a row of equal-width
  buttons 12 apart.
- No shadows and no elevation. A pressed row changes to `surface`; that is the
  whole depth model.
- On a wide screen, keep reading content in a column of about 720 and let the
  rules span the full width.

## Components

Each of these is in `tokens.css` under the class shown.

**Top bar** (`fox-topbar`). 52 high, a rule under it. Wordmark on the left, a
status tag or one text action on the right. No centred title, no icons.

**Wordmark** (`fox-wordmark`). The logo mark at 28, a 10 gap, then the name in
the wordmark style.

**Headline block.** The Display style with 28 to 40 above it and 24 to 36 below.
A short phrase, often two lines, ending in a full stop: "Link a device."

**Section label** (`fox-section-label`). A Label in `muted`, 10 above a rule.

**Index row** (`fox-index-row`). The list item. A two-digit number in Label
style in a 44-wide column, the title in Row style, an optional detail line in
Label style 4 below it, and a right arrow in `muted`. Pressed or hovered, the
row is `surface`. A row that cannot be used keeps its text and gets a `faint`
arrow.

**Button** (`fox-button`). 48 high, square, a one-pixel `text` border, Label
lettering in `text`, 18 of padding at the sides. The filled variant
(`fox-button--filled`) is `text` with `bg` lettering and is for the single main
action. Disabled: border and lettering in `faint`, no fill.

**Text action** (`fox-action`). A Label that can be pressed, with 14 of padding
above and below so the target is tall enough. For secondary actions in bars.

**Status tag** (`fox-status`). A 6 px dot, an 8 gap, a Label in `text`. The dot
is `ok`, `alert`, `muted` (neutral) or `faint` (off). The word always says what
the dot means.

**Text field** (`fox-field`). No box. Mono at 20 over a `line` underline that
turns `text` when focused. The caret is `text`.

**Value row with stepper** (`fox-value-row`, `fox-stepper`). A name in Row
style on the left; on the right a `‹`, the value in Mono 16, and a `›`. The
arrows are `muted`, 26 high, each a 40 by 44 target.

**Progress** (`fox-progress`). A one-pixel line in `text` moving along a `line`
track. It replaces a rule that is already there (for example the one under a
section label) so nothing jumps. Never a spinner, never a percentage ring.

**Working state.** A Title that says what is happening, 24 of space, then the
progress line.

**Message.** For a result that closes by itself or on a tap. Left-aligned and
centred vertically: a status tag naming the outcome ("Done" with an `ok` dot,
"Failed" with `alert`, "Notice" with `muted`), the Display headline 20 below
it, one or two lines in Mono 16 a further 16 down, then 40 of space and a
`muted` Label saying how to continue. No icon.

**Alert strip** (`fox-alert-strip`). At the foot of the screen, above the
actions: a one-pixel `alert` rule over a line of Body text in `alert`. Pressing
it dismisses it.

**Data block.** Long or raw content in Mono inside the page margin, selectable,
with no frame.

## Icons and glyphs

There is no icon set. Meaning is carried by words. The only marks are
typographic:

| Glyph | Meaning |
|---|---|
| `→` | Opens something. At the right of a row |
| `‹` `›` | Previous and next value |
| `01`, `02` | The position of a row, always two digits |
| A 6 px dot | Status, always with a word |

If a product truly needs an icon, draw it as one-pixel strokes in `text` on a
24 grid with square ends, and never fill it.

## Logo

The mark is a low-poly wolf head in greys on black (`assets/logo/wolf.svg`).

- **On a page** use `wolf_mark.png`: the same drawing with the black removed,
  so it sits on `bg` and the gaps between facets show the page. Do not put it
  on a light or coloured background, and do not recolour or outline it.
- **Sizes.** 28 beside the wordmark, 96 as a hero. Below about 24 the facets
  blur into a grey shape; do not go smaller.
- **Clear space.** Keep a quarter of the mark's width free on every side.
- **App icon.** Black background, full bleed, the mark centred by visual
  weight rather than by its outline (the ears are light, so the outline centre
  sits high). On square icons the head is about 70% of the height.
- **Icons that get masked** (Android adaptive icons, round avatars). Centre the
  smallest circle that holds the whole head, ears and chin included, and keep
  that circle within 86% of the masked shape's width. That leaves the ears and
  chin equally far from a round edge and safe on every mask.
- The mark never animates, tilts or changes colour to show state.

## Motion and feedback

| What | How |
|---|---|
| Changing screens | A cross-fade of 160 ms. No slide, no scale |
| Pressing a row or button | The background becomes `surface` at once. No ripple, no bounce |
| Hover (web) | The same `surface` background, faded in over 160 ms |
| Focus (web, keyboard) | A one-pixel `text` outline, 2 away from the element |
| Waiting | The one-pixel progress line |
| Reduced-motion setting | Fades and the moving line are switched off |

On phones, touch feedback is haptic, not visual: a light tick for a selection,
a medium tap for success, a heavy tap for an error.

## Wording

- Headlines are short phrases in sentence case with a full stop: "Link a
  device." Never title case, never an exclamation mark.
- Labels and buttons are one or two plain words: "Scan", "Not linked",
  "Nearby". The style makes them uppercase; write them in sentence case.
- Errors say what happened and, if there is one, what to do: "The device
  stopped answering." No "Oops", no apology, no error codes on their own.
- Numbers keep their units and a fixed number of digits where they are
  compared: "433.92 MHz", "01". Hex is uppercase in pairs: "04 A2 5B".
- Empty states are one sentence in `muted` Body text, not an illustration.

## Accessibility

- `text` and `muted` both pass WCAG AA for normal text on `bg` and on
  `surface`. `faint` does not and is only for disabled things.
- Status is never colour alone: the dot always has a word.
- Buttons are 48 high. Give any new control a target of at least 44 by 44.
  Two existing ones are slightly under and should not be copied smaller: the
  stepper arrows (40 by 44) and the text action (about 42 high).
- Keyboard focus is always visible on the web (the one-pixel outline).
- Text is real text, never an image, and scales with the user's font size
  setting. Labels are cut with an ellipsis rather than shrunk.

## Using it elsewhere

**On a website.** Link `tokens.css`, put the class `fox` on `<body>`, and build
from the component classes. `reference.html` is a working example. The things
the web adds to the style are already in the stylesheet: hover, keyboard
focus, plain links (underlined in `faint`, `text` on hover) and the optional
larger headline on wide screens.

**In a Flutter app.** Copy `lib/theme/fox_theme.dart` and
`lib/widgets/fox_widgets.dart`. The names map one to one:

| This document | Flutter | CSS |
|---|---|---|
| Colours | `FoxColors.bg`, `.surface`, `.line`, `.text`, `.muted`, `.faint`, `.ok`, `.alert` | `--fox-bg` and so on |
| Type styles | `FoxText.display`, `.title`, `.row`, `.body`, `.label`, `.mono` | `.fox-display`, `.fox-title`, `.fox-row-text`, `.fox-body`, `.fox-label`, `.fox-mono` |
| Page margin, row padding | `FoxSpace.page`, `FoxSpace.rowV` | `--fox-space-5`, `--fox-space-4` |
| Top bar, wordmark, logo | `FoxTopBar`, `FoxWordmark`, `FoxLogo` | `.fox-topbar`, `.fox-wordmark` |
| Index row | `IndexRow` | `.fox-index-row` |
| Button, text action | `FoxButton`, `FoxTextAction` | `.fox-button`, `.fox-action` |
| Status tag | `StatusTag` | `.fox-status` |
| Rule, alert strip | `Hairline`, `AlertStrip` | `.fox-hairline`, `.fox-alert-strip` |

**Anywhere else.** The eight colours, the six type styles and the spacing
table are the whole system. If those and the principles at the top are
followed, the result will match.

## Checklist for a new screen

- One headline, and it is the largest thing.
- Only the eight colours. Green and orange only as status, each with a word.
- No box, card, shadow, gradient or rounded corner.
- Rules run edge to edge; text sits 24 in.
- Labels uppercase mono; data in mono; everything else in the sans.
- At most one filled button.
- Nothing moves except a 160 ms fade and the progress line.
