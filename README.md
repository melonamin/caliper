# Caliper for Omarchy

Measure anything on your screen, to the pixel. Caliper freezes the focused
monitor, paints that frame straight back over the screen so nothing appears to
change, and lets you measure what is under the cursor: the bounds of any
element, the gap between two of them, a colour, a guide.

A [PixelSnap](https://pixelsnap.com/)-style tool, native to Wayland.

## Status

Early. Phase 1 of six is in: capture, the frozen overlay, and the coordinate
plumbing every measurement rests on. Measuring itself lands next.

- [x] Frozen-frame capture and overlay
- [ ] Snap to element bounds
- [ ] Distance and gap measuring
- [ ] Magnifier and colour picker
- [ ] Guides, crosshair, and pinned results

## Install

```bash
git clone https://github.com/melonamin/caliper.git
cd caliper
./install-omarchy
```

That installs the dependencies through `omarchy-pkg-add`, builds, and puts
`caliper` in `~/.local/bin`.

Then bind it. In `~/.config/hypr/bindings.conf`:

```
bindd = SUPER SHIFT, M, Measure on screen, exec, caliper
```

## Requirements

Omarchy on Hyprland, Wayland only. Runtime dependencies are `hyprctl`, `grim`,
and `layer-shell-qt` — the first two ship with Omarchy, and `install-omarchy`
adds the third. Caliper refuses to start rather than opening a plain window if
the layer-shell integration is missing.

## Use

| Key | Does |
|---|---|
| `Esc` / `q` | Leave |

More arrives with the measuring phases.

### Command line

| Flag | Does |
|---|---|
| `--probe` | Capture the focused monitor and report what landed as JSON, without showing the overlay |
| `--version` | Print the version |

`--probe` exists so the capture path can be checked end to end without a
human watching a screen:

```console
$ caliper --probe
{"capturedHeight":2160,"capturedWidth":3840,"logicalHeight":1080,...}
```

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

## Credits

The capture path, signal handling, and layer-shell setup are adapted from
[omasnap](https://github.com/tobi/omasnap) by Tobi Lütke, MIT licensed.

## License

MIT.
