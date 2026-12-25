# Leviathan web page: design system

The page at `docs/index.html` is the plug-in's front door. Its one job is to get a guitarist on a Mac to
download the installer. The plug-in's own interface is the brand, so the page is built from the same object:
black tolex, silver piping, a brushed-steel faceplate with engraved legends, blood-red lamps, a blackletter
logo. Dark only. Static HTML and CSS, no build step, one small script.

The direction comes from the plug-in itself (`Source/Artwork.h` and the screenshots the test suite renders),
not from a survey of other sites.

## Colour

Every colour has one role. Values live in `styles.css` as custom properties; pages use the names.

| Token | Value | Role | Contrast on tolex |
|---|---|---|---|
| `--tolex` | `#0e0e0f` | Page background | |
| `--ink` | `#161618` | Raised surfaces, text on steel | |
| `--raised` | `#1d1d20` | Cards, open panels, table rows | |
| `--line` | `#2c2d31` | Hairlines on dark (decorative) | |
| `--line-strong` | `#43454b` | Edges of things that can be pressed or opened: tabs, questions | |
| `--bone` | `#ecebe6` | Headings, primary text | 16.2 : 1 |
| `--silver` | `#c9ccd2` | Body text, piping lines | 12.0 : 1 |
| `--ash` | `#9a9da4` | Secondary text, captions | 7.1 : 1 |
| `--blood` | `#e01212` | Primary button fill, lamps, large accents | 3.9 : 1 (large text and graphics only) |
| `--blood-deep` | `#b80d0d` | Primary button pressed | |
| `--ember` | `#ff6b5e` | Small red text: eyebrows, inline accent links | 6.9 : 1 |
| `--steel-hi` / `--steel` / `--steel-lo` | `#f2f3f5` / `#b9bcc2` / `#9a9da3` | Brushed plate gradient | ink on `--steel-lo` 6.6 : 1 |

White on `--blood` is 4.9 : 1, which is why the primary button label is white and never smaller than 16 px.
Red never carries meaning by itself.

## Typography

| Use | Face | Size / line height |
|---|---|---|
| Wordmark, section titles | UnifrakturMaguntia (the plug-in's logo face, OFL, served unmodified) | 40-136 px / 1.0-1.1 |
| Labels, navigation, buttons, eyebrows, card titles | Barlow Condensed 600, capitals, 0.08-0.14 em tracking (OFL) | 13-18 px / 1.2 |
| Body | System sans (`-apple-system`, `Segoe UI`, `Helvetica Neue`, Arial) | 17 px / 1.6, measure at most 68 characters |
| Small print | System sans | 14 px / 1.5 |

Blackletter is for short titles of 32 px and up only: never for sentences, never in capitals.

## Spacing and layout

4 px base: 4, 8, 12, 16, 24, 32, 48, 64, 96, 128. Sections are separated by `clamp(64px, 10vw, 128px)`.
Content is at most 1120 px wide (the plug-in window is 1000 px), with 20 px gutters on phones.

## Shape and depth

- Radius: 2 px on plates and buttons, 6 px on screens and cards. Nothing is pill-shaped.
- One deep shadow under things that sit on the tolex, one inset highlight on engraved edges.
- The red glow is reserved for the primary button and for lamps.

## Components

- **Primary button:** blood fill, white condensed capitals, red glow. Hover brightens the glow, active uses
  `--blood-deep`. One per view.
- **Secondary button:** brushed-steel plate, ink label.
- **Quiet link:** silver, underlined; bone on hover.
- **Focus:** 2 px bone outline, 3 px offset, on every interactive element.
- **Stage:** the hero's amp is shown at full size on pure black, as the plug-in shows it in full screen.
  The page fades to `#000` over `--dusk` above and below it, across the whole width of the window, with
  the red glow underneath. Used once.
- **Plate:** brushed steel with engraved groups and corner screws, as on the amp's faceplate. Used once,
  for the facts under the hero.
- **Tabs:** the plug-in's own page tabs (AMP, REAR, CAB, FX 1, FX 2) and its tuner. Arrow keys move between
  them; without JavaScript every panel is shown in turn.
- **Pedal:** a dry-brushed black enclosure with a blackletter name, as on the FX pages. Not a control.
- **Disclosure:** native `details` for the questions.

## Imagery

Only what is real: screenshots rendered by the test suite (`LeviathanSmokeTest --ui`), the app icon, and
materials drawn in CSS. No stock photography, no illustrations of things the plug-in does not have, no emoji.
Screenshots are served as WebP at 1x and 2x with their dimensions set, with a JPEG for browsers without
WebP (Safari on macOS 10.15, the oldest system the plug-in runs on), and each opens at full size.
`Tools/make_web_images.py` builds them, and the README's screenshots, from a folder of renders: run it again
after the interface changes.

## Motion

Colour and glow transitions of 150 ms. Nothing moves by itself, and `prefers-reduced-motion` switches the
transitions off.
