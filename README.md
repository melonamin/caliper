# Caliper for Omarchy

Measure anything on your screen, to the pixel. Caliper freezes the focused
monitor, paints that frame straight back over the screen so nothing appears to
change, and lets you measure what is under the cursor: the bounds of any
element, the gap between two of them, a colour, a guide.

A [PixelSnap](https://pixelsnap.com/)-style tool, native to Wayland.

## Status

v0.4.0. Covers both [PixelSnap](https://pixelsnap.com/) and
[xScope](https://xscopeapp.com/), and follows their interaction models rather
than only their feature lists — see
[the research notes](docs/plans/2026-08-23-interaction-model.md).

The one xScope tool deliberately left out is Mirror, which shows iOS and Apple
Watch devices; there is no Linux equivalent worth faking.

## Install

```bash
git clone https://github.com/melonamin/caliper.git
cd caliper
./install-omarchy
```

That installs the dependencies through `omarchy-pkg-add`, builds, and puts
`caliper` in `~/.local/bin`.

Run `caliper` from a terminal to try it, then bind it. In
`~/.config/hypr/bindings.lua`:

```lua
o.bind("SUPER + ALT + M", "Measure on screen", "caliper")
```

Then `hyprctl reload`.

`SUPER + SHIFT` is nearly full in a stock Omarchy — `SUPER + SHIFT + M` is
Music — which is why the default sits on `SUPER + ALT`, alongside other
overlay tools. Hyprland silently ignores a bind another one already owns, so
check what is free before picking your own:

```bash
omarchy menu keybindings --print
```

## Requirements

Omarchy on Hyprland, Wayland only. Runtime dependencies are `hyprctl`, `grim`,
and `layer-shell-qt` — the first two ship with Omarchy, and `install-omarchy`
adds the third. Caliper refuses to start rather than opening a plain window if
the layer-shell integration is missing.

It also finds the running compositor from a terminal that outlived a Hyprland
restart, where plain `hyprctl` fails: the dead instance leaves its socket file
behind, so Caliper connects rather than trusting the file to exist.

## Use

`SUPER + ALT + M` starts measuring. **The screen stays live** — what is under
the overlay carries on as normal, so you are measuring what is actually there.
Hover anything and Caliper outlines it and reports its size; drag a rough box
and it snaps onto the object inside. Press `?` at any point for the full key
list.

Shift-drag measures a distance instead, with both ends snapping onto the
nearest edge — so a sloppy drag across a gap reports the gap, not wherever the
mouse happened to start and stop. `G` answers the other half of the question,
showing the clear space on all four sides of whatever is measured.

`Space` keeps a measurement so several can sit on screen at once, and guides
dropped with `V` and `H` report the span between neighbours. When you have what
you need, `enter` copies it all as text and `shift-enter` saves the annotated
frame at full capture resolution.

| Key | Does |
|---|---|
| hover | Measure the element under the cursor |
| drag | Snap a roughly drawn box onto the object inside it |
| click | Keep the hovered measurement on screen |
| shift-drag | Measure the distance between two points, ends snapping to edges |
| `G` | Show the clear space on each side of the measured element |
| `space` | Keep the current measurement on screen alongside the others |
| `V` / `H` | Drop a vertical / horizontal guide, snapped to the nearest edge |
| `X` | Crosshair through the cursor, with its coordinates |
| `Z` / `ctrl-Z` / `shift-Z` | Magnifier; magnification; colour-vision simulation |
| `C` / `shift-C` | Copy the colour as hex / as `rgb(r, g, b)` |
| `enter` | Copy every measurement on screen as text |
| `shift-enter` | Save the annotated frame to `~/Pictures/Screenshots` |
| `[` `]` / scroll | Tolerance down / up |
| `S` | Switch between device pixels and logical points |
| `Esc` | Clear every mark; press again to leave |
| `q` | Leave |

### Colour vision

With the magnifier open, `shift-Z` cycles simulation of protanopia,
deuteranopia and tritanopia, so a palette can be checked for pairs that stop
being distinguishable. The mixing happens in linear light — doing it on
gamma-encoded sRGB shifts even neutral grey and overstates the effect.

### Tolerance

Tolerance is how much colour variation still counts as one surface. `T` cycles
four steps — off, low, medium, high. Raising it walks past shading, gradients
and drop shadows to stop only at hard edges; lowering it catches faint
boundaries at the cost of stopping early on textured content.

### Settings

Everything above has a default worth changing once. They live in
`~/.config/caliper/settings.json`; command-line flags still win, so one bind
can differ from the rest:

```json
{
  "accent": "#ff375f",
  "tolerance": "medium",
  "points": false,
  "loupeZoom": 11,
  "exportPadding": 48
}
```

Leave `accent` out to follow your Omarchy theme.

### Live, and freezing

Measuring happens over the live screen: the overlay is transparent, so
animations play and content updates while you work. Pixels are read a tile at a
time around the cursor rather than as one big grab, which is what makes that
affordable. `F` freezes the screen when you need to measure something that will
not hold still — a menu, a video, a hover state.

### Command line

| Flag | Does |
|---|---|
| `--measure-at X,Y` | Report the element under a logical screen coordinate as JSON, without showing the overlay |
| `--color-at X,Y` | Report the colour at a logical screen coordinate as JSON |
| `--copy` | With `--color-at`, put the value on the clipboard |
| `--rgb` | With `--copy`, copy `rgb(r, g, b)` rather than hex |
| `--tolerance N` | Edge tolerance, 0 to 100 |
| `--accent #rrggbb` | Colour for the marks; defaults to your Omarchy theme's accent |
| `--probe` | Capture the focused monitor and report what landed as JSON |
| `--version` | Print the version |

These exist so the capture and detection paths can be checked end to end
without a human watching a screen — and they make Caliper scriptable:

```console
$ caliper --probe
{"capturedHeight":2880,"capturedWidth":5120,"logicalHeight":1440,...}

$ caliper --measure-at 642,738
{"enclosed":true,"height":238,"pixels":"2522 × 238 px","points":"1261 × 119 pt",...}

$ caliper --color-at 642,738 --copy
{"b":103,"copied":true,"g":72,"hex":"#3a4867","r":58,"rgb":"rgb(58, 72, 103)"}
```

## Tools that stay on screen

Measuring freezes the screen. The tools below do the opposite: they float over
your live desktop on a click-through surface, so you keep using your apps
underneath while they stay put.

`caliper tools` puts up a small floating panel — that is the whole interface.
Click a button to drop that tool onto the screen; drag the panel's title bar to
move it out of the way.

```
┌──────────────────────┐
│       Caliper        │  ← drag here to move the panel
├──────────────────────┤
│  Vertical guide      │
│  Horizontal guide    │
│  Frame               │
│  Ruler               │
│  Column grid…        │  → 4, 6, 8, 12, 16
│  Screen size…        │  → opens the device list
│  Move things         │  → edit mode: drag, resize, delete
│  Clear all           │
│  Close               │
└──────────────────────┘
```

Things added from the panel land in the middle of the screen, cascading so a
second click is never hidden under the first. **Move things** switches to edit
mode, where a legend lists the keys and everything lands at the pointer
instead:

| Key | Does |
|---|---|
| `V` / `H` | Vertical / horizontal guide |
| `F` | Frame; `G` cycles its grid |
| `R` | Ruler |
| drag | Move a guide, move or resize a frame |
| `Del` | Remove whatever is under the pointer |
| `C` | Clear everything |
| `Esc` | Done — the tools stay on screen |

Everything the panel does is also a command, for binding to keys or scripting:

```bash
caliper tools              # start them; they persist until stopped
caliper guide vertical     # drop a guide at the pointer
caliper guide horizontal
caliper frame              # a marker box centred on the pointer
caliper frame thirds       # ...with a rule-of-thirds grid
caliper frame golden       # ...or the golden section
caliper ruler horizontal   # a ruler bar with ticks, from the pointer
caliper ruler vertical
caliper ruler horizontal 30  # ...at 30 degrees
caliper grid 12 24 40        # 12 columns, 24px gutters, 40px margins
caliper frame thirds 16:9    # ...with its shape locked while you resize
caliper overlay shot.png   # lay a mockup over the screen to compare against
caliper overlay opacity 0.3
caliper overlay nudge -1 0 # move it a pixel at a time
caliper overlay scale 0.5
caliper overlay hide
caliper screen list        # device and viewport templates
caliper screen iphone      # outline one, centred on the pointer
caliper edit               # toggle edit mode
caliper clear
caliper status             # what is on screen, as JSON
caliper stop
```

Guides live in Hyprland's layout coordinates, so one dropped on the left
display keeps its place and a horizontal guide runs across every monitor. They
are saved to `~/.config/caliper/session.json` and come back when you start the
tools again.

**There is only one kind of guide.** One dropped with `V` while measuring is
the same guide the tools show, and the other way round. A placement command
starts the tools if they are not already up, so a keybind just works:

```lua
o.bind("SUPER + ALT + G", "Caliper: guide", "caliper guide vertical")
```

One bind is enough to reach everything, since the panel is the menu:

```lua
o.bind("SUPER + ALT + T", "Caliper tools", "caliper tools")
```

## Appearance

Caliper reads the accent colour and light/dark mode from your current Omarchy
theme, so its marks match the desktop they are drawn over and the labels stay
readable on a light theme. `--accent '#ff375f'` overrides it when you want the
marks to stand out from whatever is on screen instead of blending in.

## How it measures

Everything is counted in the pixels of the captured frame, not in the logical
coordinates the compositor lays windows out in. On a 2x display those differ by
exactly the scale factor, which is the difference between "this button is 240px
wide" and a number half that size. The overlay paints at logical size so the
frozen frame lands exactly where the live screen was; measurement arithmetic
converts into device pixels first.

Freezing is deliberate rather than a limitation worked around. One captured
frame means a measurement can never race an animation, a scroll, or a video,
and the number under the cursor never changes while you read it.

Tolerance decides where an edge is. It is the amount of colour variation still
counted as one surface, so raising it walks past shading and drop shadows to
stop only at hard boundaries, and lowering it catches faint ones at the cost of
stopping early on textured content.

Caliper measures the focused monitor. Measuring across two displays is not
supported.

## Not doing

**Measuring across displays.** Caliper measures the focused monitor. The
persistent tools already span the layout — guides, frames and rulers all live
in layout coordinates — but a measurement stops at the edge of its screen.

**xScope's Mirror.** It mirrors iOS and Apple Watch; there is no Linux
equivalent worth faking.

## Credits

The capture path, signal handling, and layer-shell setup are adapted from
[omasnap](https://github.com/tobi/omasnap) by Tobi Lütke, MIT licensed.

## License

MIT.
