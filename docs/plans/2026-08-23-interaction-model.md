# How PixelSnap and xScope actually work, and what Caliper got wrong

Research notes, 2026-08-23. Sources at the bottom.

## The short version

The two apps solve the same problem with **opposite interaction models**, and each
is internally consistent. Caliper took features from both and ended up with
neither model.

|  | PixelSnap | xScope |
|---|---|---|
| Shape | **One modal session** | **A toolbox of independent overlays** |
| Entry | Global hotkey | Menu-bar icon, floating palette, or per-tool hotkey |
| While active | Screen is **live**; you measure on top of it | Each tool floats above everything, forever, until toggled off |
| Modality | Everything is a modifier key inside the one mode | Nothing is modal — *except* Dimensions and Crosshair |
| Exit | `Esc` clears, `Esc` leaves | Toggle the tool off again |

## PixelSnap: one mode, live screen, everything on modifiers

Activated with a global hotkey (`Shift ⌘ X` by default). The screen **stays
live** — "everything happens live, right where you're already working". Freezing
exists, but as an *escape hatch* for moving content (`Cmd Shift F`), not as the
way the tool works.

The core gesture is **drag an area around a thing**; it snaps to the object's
real bounds. Hovering shows what is under the cursor.

Everything else is a modifier inside that one mode:

| Key | Does |
|---|---|
| drag | Snap to the object inside the dragged area |
| `Shift` (held) | Crosshair mode, for alignment; forces a full-screen crosshair |
| `H` / `V` | Keep a horizontal / vertical crosshair line while moving |
| `Shift H` / `Shift V` | Drop an alignment guide, then click to place it |
| arrows | Fine-tune a guide's position |
| `T` | Cycle tolerance: zero → low → medium → high |
| `Cmd` | Temporarily disable snapping |
| `Space` | Move the measurement rectangle |
| `Enter` | Copy dimensions |
| `S` / `C` | Screenshot the measured area / copy it |
| `Cmd Shift F` | Freeze the screen, to measure moving content |
| `Esc` | Cancel the selection, clear the indicators, leave |

Two persistence features matter:

- **Background Mode** — guides and measurements stay on screen when PixelSnap
  goes inactive.
- **Holding measurements** — the previous session is restored after closing.

So persistence is a *property of the one mode*, not a separate product.

## xScope: ten toggles, three ways to reach them, no mode

Reachable three ways at once: a single menu-bar icon, a floating tool palette,
and per-tool hotkeys. Tools "float above your desktop windows" and **coexist** —
guides, frames, rulers and the loupe can all be on together.

The one exception is telling: **Dimensions and Crosshair cannot be used with
each other**, because both own the pointer. Everything else is passive
decoration you keep working underneath.

- **Dimensions** — *hover*, and the size of whatever is under the cursor is
  shown. No click, no drag.
- **Guides** — placed by global hotkey at the mouse (`Shift Cmd H` / `Shift Cmd V`),
  cleared at the mouse with `Shift Cmd D`. **No mode is entered to do this.**
  They span monitors unless restrained.
- **Rulers** — draggable, rotatable to any angle; `Ctrl`-drag snaps to edges.
- **Frames** — resizable boxes floating above everything, with grid options.
- **Loupe** — hover to magnify; `Esc` dismisses it; `Cmd D` freezes it;
  200/400/800% zoom; collects a palette of swatches.
- **Overlay / Screens** — a mockup or a device outline over the live screen.

Notably, `Esc` dismisses the Loupe but **not** Dimensions — a known rough edge
people complain about. Tools are turned off from the palette or menu bar.

## What Caliper got wrong

1. **Freezing is the default, and it should not be.** This was my
   recommendation and the research says it is backwards. PixelSnap measures a
   live screen and offers freeze for moving content. A frozen screen means you
   cannot scroll to the thing you wanted to measure — you have to leave, scroll,
   and come back.

2. **The product is split in half, and the halves do not know each other.**
   `caliper` and `caliper tools` have separate state, separate UI, separate key
   maps. **Guides exist in both** and are two unrelated concepts. That is the
   incoherence, and it is the biggest problem.

3. **Placement requires the wrong ceremony.** xScope drops a guide at the mouse
   with one global hotkey, no mode. Caliper needs a running instance, and a
   panel click places at the screen centre because the pointer is over the
   panel — a cascade was added to paper over that.

4. **Tolerance is fiddlier than the original for no gain.** PixelSnap: four
   named levels on one key. Caliper: 0–100 on `[` and `]`.

5. **Nothing expresses that Dimensions and Crosshair conflict**, because
   Caliper has no notion of tools that own the pointer versus tools that do not.

6. **Twelve keys in the measure mode with no grouping**, and until this week no
   on-screen hint of what any of them were.

## The model, as built in v0.3.0

Keep two halves, but make them the two halves that actually exist, and let them
share one set of objects.

**Measure — one session, live screen** (PixelSnap's insight)

`SUPER + ALT + M`. The screen stays live. Hover reports the element under the
cursor; drag snaps to an object. `F` freezes when content moves. `T` cycles four
named tolerances. `Shift` is crosshair while held. `Enter` copies,
`Shift Enter` saves. `Esc` clears, `Esc` again leaves.

**Tools — independent overlays, no mode** (xScope's insight)

Each is a toggle reachable from the panel, a keybind, or the CLI. **A keybind
places at the mouse without entering any mode** — that is the fix for the
cascade hack. "Arrange" mode exists only to move and delete what is already
there.

**One set of objects.** A guide dropped while measuring is the same guide the
tools show and the same guide the session file holds. Today there are two.

## Sources

- PixelSnap, official site and changelog — <https://pixelsnap.com/>, <https://pixelsnap.com/changelog>
- Ulf Schneider, "PixelSnap" — <https://ulfschneider.io/2024-01-07-pixelsnap/>
- Setapp, PixelSnap — <https://setapp.com/apps/pixelsnap>
- xScope, official guide — <https://xscopeapp.com/guide>
- MacStories, "xScope 3: Measure. Inspect. Test." — <https://www.macstories.net/reviews/xscope-3-measure-inspect-test/>
- Paul Stamatiou, "Review: Iconfactory xScope" — <https://paulstamatiou.com/review-iconfactory-xscope>
- The Iconfactory support knowledge base — <https://support.iconfactory.com/kb/xScope>
- Macworld, "xScope 2.2 adds more keyboard shortcuts" — <https://www.macworld.com/article/198344/xscope_22_adds_more_keyboard_shortcuts_color_control.html>
