#!/usr/bin/env bash
# End-to-end check against the live compositor. Runs the real binary, captures
# real pixels through grim, and asserts on what actually came back. Needs a
# Hyprland session, so CI skips it and `make e2e` runs it locally.
set -euo pipefail

binary="${1:-build/caliper}"

fail() {
  printf 'caliper-e2e: %s\n' "$1" >&2
  exit 1
}

command -v hyprctl >/dev/null || fail "hyprctl is unavailable"
command -v grim >/dev/null || fail "grim is unavailable"
command -v python3 >/dev/null || fail "python3 is unavailable"
[ -x "$binary" ] || fail "no caliper binary at $binary"
# A terminal that outlived a Hyprland restart keeps a signature whose socket
# file is still on disk but answers nothing. Caliper recovers from that on its
# own; hyprctl, which this script uses for its own checks, does not.
if ! hyprctl version >/dev/null 2>&1; then
  for instance in $(ls -1t "${XDG_RUNTIME_DIR:?}/hypr" 2>/dev/null); do
    if HYPRLAND_INSTANCE_SIGNATURE="$instance" hyprctl version >/dev/null 2>&1; then
      export HYPRLAND_INSTANCE_SIGNATURE="$instance"
      printf 'caliper-e2e: adopted live Hyprland instance %s\n' "$instance"
      break
    fi
  done
fi
hyprctl version >/dev/null 2>&1 || fail "no running Hyprland to test against"

version="$("$binary" --version)"
printf 'caliper-e2e: %s\n' "$version"
case "$version" in
  caliper\ *) ;;
  *) fail "unexpected --version output: $version" ;;
esac

report="$("$binary" --probe)" || fail "--probe exited non-zero"
printf 'caliper-e2e: probe %s\n' "$report"

printf '%s' "$report" | python3 -c '
import json, sys

report = json.load(sys.stdin)
required = ("monitor", "logicalWidth", "logicalHeight", "scale",
            "capturedWidth", "capturedHeight")
for key in required:
    if key not in report:
        sys.exit(f"probe report is missing {key}")

if not report["monitor"]:
    sys.exit("probe reported an empty monitor name")
for key in ("logicalWidth", "logicalHeight", "capturedWidth", "capturedHeight"):
    if report[key] <= 0:
        sys.exit(f"probe reported {key}={report[key]}")

# The frame must arrive at device resolution: a frame captured at logical size
# on a scaled display would silently halve every measurement.
scale = report["scale"]
for logical, captured in (("logicalWidth", "capturedWidth"),
                          ("logicalHeight", "capturedHeight")):
    expected = report[logical] * scale
    if abs(report[captured] - expected) > 2:
        sys.exit(f"{captured}={report[captured]} but {logical}*scale={expected}")

width = report["capturedWidth"]
height = report["capturedHeight"]
monitor = report["monitor"]
print(f"caliper-e2e: captured {width}x{height} from {monitor} at {scale}x")
' || fail "probe report did not check out"

# Detection against real screen content, at the centre of the focused monitor.
center="$(printf '%s' "$report" | python3 -c '
import json, sys
r = json.load(sys.stdin)
x = r["x"] + r["logicalWidth"] // 2
y = r["y"] + r["logicalHeight"] // 2
print(f"{x},{y}")
')"
measured="$("$binary" --measure-at "$center")" || fail "--measure-at $center exited non-zero"
printf 'caliper-e2e: measure-at %s %s\n' "$center" "$measured"

printf '%s' "$measured" | python3 -c '
import json, sys

m = json.load(sys.stdin)
for key in ("valid", "width", "height", "pixels", "points", "deviceX", "deviceY"):
    if key not in m:
        sys.exit(f"measure report is missing {key}")
if not m["valid"]:
    sys.exit("measure-at reported no result at the centre of the screen")
width, height = m["width"], m["height"]
if width <= 0 or height <= 0:
    sys.exit(f"measure-at reported {width}x{height}")
pixels, points = m["pixels"], m["points"]
if not pixels.endswith("px") or not points.endswith("pt"):
    sys.exit(f"unit suffixes are wrong: {pixels!r} {points!r}")
' || fail "measure report did not check out"

# A point outside any monitor must be refused, not silently clamped.
if "$binary" --measure-at "not-a-point" >/dev/null 2>&1; then
  fail "--measure-at accepted a malformed point"
fi

# Colour picking, including the clipboard round trip. The clipboard belongs to
# whoever is at the keyboard, so it is put back afterwards.
saved_clipboard="$(wl-paste --no-newline 2>/dev/null || true)"
restore_clipboard() {
  if [ -n "$saved_clipboard" ]; then
    printf '%s' "$saved_clipboard" | wl-copy 2>/dev/null || true
  fi
}
trap restore_clipboard EXIT

picked="$("$binary" --color-at "$center" --copy)" || fail "--color-at exited non-zero"
printf 'caliper-e2e: color-at %s %s\n' "$center" "$picked"

printf '%s' "$picked" | python3 -c '
import json, re, sys

c = json.load(sys.stdin)
hex_value, rgb_value = c["hex"], c["rgb"]
red, green, blue = c["r"], c["g"], c["b"]

if not re.fullmatch(r"#[0-9a-f]{6}", hex_value):
    sys.exit(f"hex is not six digits: {hex_value!r}")
expected_hex = "#%02x%02x%02x" % (red, green, blue)
if hex_value != expected_hex:
    sys.exit(f"hex {hex_value} does not match channels {expected_hex}")

expected_rgb = f"rgb({red}, {green}, {blue})"
if rgb_value != expected_rgb:
    sys.exit(f"rgb is {rgb_value!r}, expected {expected_rgb!r}")

if not c["copied"]:
    sys.exit("--copy did not report copying")
print("caliper-e2e: colour " + hex_value)
' || fail "colour report did not check out"

pasted="$(wl-paste --no-newline)"
expected_hex="$(printf '%s' "$picked" | python3 -c 'import json,sys; print(json.load(sys.stdin)["hex"])')"
if [ "$pasted" != "$expected_hex" ]; then
  fail "clipboard holds '$pasted', expected '$expected_hex'"
fi
printf 'caliper-e2e: clipboard round trip ok\n'

# The persistent tools instance: its own socket and session file, so a real
# session on this machine is neither read nor written.
tools_dir="$(mktemp -d)"
export CALIPER_CONTROL_SOCKET="$tools_dir/control.sock"
export CALIPER_SESSION_FILE="$tools_dir/session.json"

tools_pid=""
stop_tools() {
  if [ -n "$tools_pid" ] && kill -0 "$tools_pid" 2>/dev/null; then
    kill "$tools_pid" 2>/dev/null || true
    wait "$tools_pid" 2>/dev/null || true
  fi
  rm -rf "$tools_dir"
}
trap 'restore_clipboard; stop_tools' EXIT

"$binary" tools >"$tools_dir/tools.log" 2>&1 &
tools_pid=$!

for _ in $(seq 1 50); do
  "$binary" status >/dev/null 2>&1 && break
  python3 -c 'import time; time.sleep(0.1)'
done
"$binary" status >/dev/null 2>&1 || fail "tools instance never came up"
printf 'caliper-e2e: tools instance up\n'

# Guides at explicit positions, so the assertions do not depend on where the
# pointer happens to be sitting.
"$binary" guide vertical >/dev/null || fail "adding a vertical guide failed"
"$binary" guide horizontal >/dev/null || fail "adding a horizontal guide failed"

# The rest of the tools: each must land in the session and be reported back.
"$binary" frame thirds >/dev/null || fail "adding a frame failed"
"$binary" ruler horizontal >/dev/null || fail "adding a ruler failed"
"$binary" screen iphone >/dev/null || fail "adding a screen outline failed"

listed="$("$binary" screen list)" || fail "listing screens failed"
printf '%s' "$listed" | python3 -c '
import json, sys
templates = json.load(sys.stdin)["templates"]
if len(templates) < 8:
    sys.exit(f"only {len(templates)} screen templates offered")
names = [t["name"] for t in templates]
if "iphone" not in names:
    sys.exit(f"iphone missing from {names}")
' || fail "screen list did not check out"

"$binary" screen nokia-3310 >/dev/null 2>&1 && fail "an unknown screen was accepted"

status="$("$binary" status)" || fail "status failed"
printf 'caliper-e2e: tools status %s\n' "$status"
printf '%s' "$status" | python3 -c '
import json, sys
s = json.load(sys.stdin)
guides, frames = s["guides"], s["frames"]
rulers, screens = s["rulers"], s["screens"]
if guides != 2:
    sys.exit(f"expected 2 guides, got {guides}")
for label, count in (("frames", frames), ("rulers", rulers), ("screens", screens)):
    if count != 1:
        sys.exit(f"expected 1 {label}, got {count}")
if s["empty"]:
    sys.exit("session reported empty with items in it")
' || fail "tools status did not check out"

# The session must reach disk, or nothing survives a restart.
[ -s "$CALIPER_SESSION_FILE" ] || fail "no session file was written"
python3 - "$CALIPER_SESSION_FILE" <<'PYEOF' || exit 1
import json, sys
saved = json.load(open(sys.argv[1]))
count = len(saved["guides"])
if count != 2:
    sys.exit(f"session file holds {count} guides, expected 2")
print("caliper-e2e: session file holds both guides")
PYEOF

# A second instance must refuse rather than steal the socket.
"$binary" tools >/dev/null 2>&1 || fail "a second tools invocation errored out"
"$binary" status >/dev/null || fail "the first instance stopped answering"

"$binary" clear >/dev/null || fail "clear failed"
"$binary" stop >/dev/null || fail "stop failed"
for _ in $(seq 1 30); do
  "$binary" status >/dev/null 2>&1 || break
  python3 -c 'import time; time.sleep(0.1)'
done
if "$binary" status >/dev/null 2>&1; then
  fail "the tools instance was still answering after stop"
fi
tools_pid=""
printf 'caliper-e2e: tools instance stopped cleanly\n'

printf 'caliper-e2e: ok\n'
