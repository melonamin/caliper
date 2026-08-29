# Caliper — Agent Guide

Caliper is a native Wayland measuring overlay for [Omarchy](https://omarchy.org)
on Hyprland — a PixelSnap-style tool for Linux. It freezes the focused monitor,
paints that frame back over the screen, and measures whatever is under the
cursor: element bounds, gaps between elements, colours, guides.

## Project principles

- **Freeze, then measure.** Every measurement is taken against one captured
  frame. Nothing is sampled live, so a number never changes underneath the
  cursor and no measurement can race an animation.
- **Device pixels are the truth.** Measurements are counted in the captured
  frame's pixels. Logical coordinates exist only for painting and input.
  Mixing the two is the single easiest way to be silently wrong by the
  display's scale factor.
- **Speed first.** Capture, measure, copy. No startup bloat, no settings UI,
  no wizards.
- **Wayland only.** Requires Wayland + Hyprland (monitor discovery via
  `hyprctl`). No X11, no other compositors.
- **Single binary.** Everything runs from the one `caliper` executable.

## Repository layout

| Path | Purpose |
|---|---|
| `src/main.cpp` | CLI, single-instance lock, signal handling, layer-shell setup |
| `src/capture.cpp/.hpp` | Monitor discovery, frozen-frame grab, coordinate spaces |
| `src/edges.cpp/.hpp` | Edge detection: ray scans, element snapping, bounds snapping |
| `src/live.cpp/.hpp` | The screen tile live measuring reads, and when to refetch it |
| `src/loupe.cpp/.hpp` | Magnifier, colour sampling, and its placement |
| `src/measure.cpp/.hpp` | Units and how a measurement is worded |
| `src/overlay.cpp/.hpp` | The frozen measuring surface: input, modes, painting |
| `src/session.cpp/.hpp` | Persistent items and their on-disk form |
| `src/tools.cpp/.hpp` | Persistent-tool drawing and commands, window-free |
| `src/persistent.cpp/.hpp` | The click-through surface, the edit surface, and the control panel |
| `src/control.cpp/.hpp` | The control socket a running instance listens on |
| `src/theme.cpp/.hpp` | Palette read from the Omarchy theme, fonts, label chips |
| `tests/synthetic.cpp/.hpp` | Synthetic captures with known geometry, for compositor-free tests |
| `tests/capture-smoke.cpp` | Unit checks: coordinate spaces, runtime directory |
| `tests/edges-smoke.cpp` | Detection against frames with known geometry |
| `tests/loupe-smoke.cpp` | Colour sampling, magnified region, loupe placement |
| `tests/measure-smoke.cpp` | Unit conversion and formatting |
| `tests/overlay-smoke.cpp` | Offscreen integration: render, cursor, Escape |
| `tests/smoke-main.cpp` | Suite runner; one distinct exit code per check |
| `tests/e2e.sh` | End-to-end against the live compositor |
| `install-omarchy` | Omarchy installer (deps via `omarchy-pkg-add`, installs to `~/.local`) |
| `CMakeLists.txt` | Build definition; **the version lives here** (`project(caliper VERSION ...)`) |

Monitor probing, the streaming `grim` grab, the POSIX signal notifier, and the
layer-shell setup are adapted from [omasnap](https://github.com/tobi/omasnap),
MIT licensed. Keep them recognisable so fixes can flow between the two.

## Build and verify

```bash
make check   # build + offscreen smoke + clang-tidy + clazy
make e2e     # real binary, real grim capture; needs a live Hyprland session
```

Always run `make check` after behavioral changes, and `make e2e` after touching
anything in the capture path. CI (`.github/workflows/build-linux.yml`) runs the
build and smoke; it has no compositor, so it cannot run `make e2e`.

Dependencies (Arch): `base-devel cmake ninja pkgconf qt6-base layer-shell-qt tesseract tesseract-data-eng
grim wl-clipboard tesseract tesseract-data-eng`.

`layer-shell-qt` matters at runtime, not just at link time: it ships the Qt
plugin at `/usr/lib/qt6/plugins/wayland-shell-integration/liblayer-shell.so`.
Without it Qt cannot load the `layer-shell` shell integration, gives up on the
whole Wayland platform plugin, and falls back to `xcb` — an ordinary XWayland
window with no keyboard grab and no overlay. That failure is silent, so
`main.cpp` refuses to continue unless the platform name starts with `wayland`.

### Debugging the overlay

`caliper` holds the keyboard exclusively, so run it under `timeout` while
iterating:

```bash
timeout -k 1 8 ./build/caliper
QT_FORCE_STDERR_LOGGING=1 QT_LOGGING_RULES='qt.qpa.*=true' timeout -k 1 4 ./build/caliper
```

To confirm the surface actually mapped, look for the namespace rather than
trusting the process staying alive:

```bash
hyprctl layers | grep caliper
```

### Testing notes

- **Qt's logging does not reach stderr here.** `qInfo`/`qWarning` produce no
  output at all unless `QT_FORCE_STDERR_LOGGING=1` is set. The smoke suite uses
  plain `std::fprintf` so a failure is never silent; do not switch it back to
  `qDebug` and friends.
- Every check returns a distinct non-zero exit code, so a CI failure names
  itself without needing the log.
- New detection work belongs in `tests/synthetic.cpp` fixtures with known
  geometry, so an assertion can name the exact pixel it expected.
- After adding a check, verify it can *fail*: break the behaviour it covers,
  confirm the right exit code, then restore.
- **Any check on persistent-tool drawing must use a monitor whose origin is
  not 0,0.** Items are stored in layout coordinates and converted per surface;
  on a monitor starting at 0,0 the conversion is a no-op, so a check that only
  uses one passes whether or not the code does it. `tests/tools-smoke.cpp`
  keeps a three-monitor layout — side by side and stacked — so both axes are
  covered. This mistake has been made three times; use `kRightMonitor` or
  `kBelowMonitor`.
- **`QTest::mouseMove` does nothing when the target equals the last simulated
  position**, and that position is global state shared across checks. A check
  whose first move repeats the previous check's last one silently never moves
  the cursor, and the widget behaves as though the mouse never arrived. Use
  `moveCursorTo` in `tests/overlay-smoke.cpp`, which primes from a neighbouring
  point.
- **A Wayland surface accepts input everywhere unless given an input region,
  and Qt reads an empty mask as "no mask".** `clickThroughMask()` therefore
  returns a single pixel *outside* the surface: the region exists so it is
  sent, and none of it overlaps the window. Verified at the protocol level
  with `WAYLAND_DEBUG=1`, which shows `wl_region.add(-1, -1, 1, 1)` followed
  by `set_input_region`.
- **Keep persistent-tool logic in `tools.cpp`, not `persistent.cpp`.** Only
  the app links LayerShellQt; the smoke suite reaches the same drawing and
  command handling through `tools.cpp` without needing a compositor.
- **Measuring is live, not frozen.** The overlay is transparent and reads a
  tile of pixels around the cursor on demand; `F` freezes. Anything that
  measures must go through `pixelsAround` or `pixelsCovering` so both paths
  stay identical. A scan that runs off the tile is out of pixels, not
  finished — `snapAt` reads the whole screen and asks again.
- **`paintEverything` is the only paint path.** The widget and the headless
  render both call it. Keeping two lists in step by hand already failed once:
  the key card drew on screen but was missing from the render.
- **Guides are one concept.** Measuring and the tools share `Session.guides` in
  layout coordinates through the session file. Do not add a second store.
- **A stale `HYPRLAND_INSTANCE_SIGNATURE` is the usual reason nothing works.**
  A terminal that outlives a Hyprland restart keeps the signature it started
  with, and the dead instance leaves its socket *file* on disk, so existence
  checks pass while every `hyprctl` call fails. `ensureHyprlandInstance()`
  connects to tell the difference and adopts the newest live instance;
  `tests/e2e.sh` does the same for its own `hyprctl` calls.
- **The overlay must not wait for a motion event to know where the cursor is.**
  A pointer already sitting still when the surface maps produces none, so the
  cursor is seeded from `hyprctl cursorpos` once the capture lands. Without it
  Caliper shows nothing until the mouse is nudged, which looks like a dead
  overlay.
- `caliper --measure-at X,Y` runs detection over real screen content with no
  overlay, which is the only way to check the detector against something other
  than a synthetic frame. Cross-check a result by scanning the same grim
  capture independently before trusting a change to `edges.cpp`.

## Release process

1. Bump `project(caliper VERSION ...)` in `CMakeLists.txt`.
2. `make check` and `make e2e`.
3. Commit, tag `v<version>`, push main and the tag. The GitHub workflow
   attaches the build artifact to the release.

See `README.md` for user-facing features and keybindings — keep it in sync when
behavior changes.
