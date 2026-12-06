#!/usr/bin/env bash
# Runs the game for real, with a window, on a machine that has no display or
# graphics card, and checks that what it draws is right. CI runs this after the
# build; see .github/workflows/ci.yml.
#
#   tools/render-smoke.sh <path to airship-delivery> <screenshot.png>
#
# It starts Xvfb, an X server that draws into memory instead of onto a screen,
# and runs the game in it. Vulkan is provided by Mesa's software GPU (lavapipe)
# with the validation layers on. The test passes if
#   - the centre of the window turns the expected colour within the time limit,
#   - the debug panel is drawn in the top left corner,
#   - the game then quits cleanly and promptly when asked to, and
#   - the validation layers reported nothing, at any point up to the game's exit.
#
# It needs Xvfb, ImageMagick, lavapipe and the Vulkan validation layers, all of
# which are in the CI image. It is not meant for a desktop session: a hardware
# GPU driver generally cannot present to Xvfb.
set -euo pipefail

if [[ $# -ne 2 ]]; then
  echo "usage: $0 <path to airship-delivery> <screenshot.png>" >&2
  exit 2
fi
game=$1
screenshot=$2

# The colour the game clears the window to, as sRGB red,green,blue. Keep it in
# step with `sky` in app/main.cpp until the game draws something more telling.
expected="108,166,217"
# A point inside the debug panel, which sits in the top left corner. It must not
# be the sky colour. See Overlay::debug_panel in src/ui/ui.cpp.
panel_point="60,60"
time_limit_seconds=30
quit_limit_seconds=15

work=$(mktemp -d)
xvfb_pid=""
game_pid=""
# Waits until a process has exited, for at most the given number of seconds.
# Fails if it is still running then.
exited_within() {
  local pid=$1
  local end=$((SECONDS + $2))
  while kill -0 "$pid" 2>/dev/null; do
    ((SECONDS < end)) || return 1
    sleep 0.1
  done
}

# Stops a process: politely first, then by force if it does not respond, as when
# it is stuck inside a driver call. Every wait here has a limit. A process stuck
# inside the kernel cannot exit even when killed, and then it is left behind with
# a warning instead of holding the script up.
stop() {
  local pid=$1
  kill "$pid" 2>/dev/null || true
  if ! exited_within "$pid" 5; then
    kill -KILL "$pid" 2>/dev/null || true
    if ! exited_within "$pid" 5; then
      echo "warning: process $pid did not exit after being killed; leaving it" >&2
      return 0
    fi
  fi
  # It has exited, so this returns at once; it only collects the exit status.
  wait "$pid" 2>/dev/null || true
}

cleanup() {
  # Nothing is left shutting down when the script returns, so that a second run
  # can start straight away.
  for pid in $game_pid $xvfb_pid; do
    stop "$pid"
  done
  rm -rf "$work"
}
trap cleanup EXIT

fail() {
  echo "render smoke test FAILED: $1" >&2
  echo "--- game output ---" >&2
  cat "$work/game.log" >&2 2>/dev/null || true
  exit 1
}

# SDL needs this directory to exist; a bare container has none.
export XDG_RUNTIME_DIR="$work/runtime"
mkdir -m 700 "$XDG_RUNTIME_DIR"

# -displayfd makes Xvfb pick a free display number itself and write it to the
# given file descriptor once it is ready to accept connections.
Xvfb -displayfd 3 -screen 0 1280x720x24 -nolisten tcp 3>"$work/display" >"$work/xvfb.log" 2>&1 &
xvfb_pid=$!
for _ in $(seq 100); do
  [[ -s "$work/display" ]] && break
  sleep 0.1
done
[[ -s "$work/display" ]] || fail "Xvfb did not start: $(cat "$work/xvfb.log")"
display=":$(cat "$work/display")"

# Leak checking is off for the same reason as in the GPU tests: the driver leaves
# memory behind when it unloads. See tests/CMakeLists.txt.
DISPLAY=$display SDL_VIDEO_DRIVER=x11 ASAN_OPTIONS=detect_leaks=0 \
  "$game" >"$work/game.log" 2>&1 &
game_pid=$!

# Take screenshots until the window shows the expected colour and the debug
# panel. Both are checked on the same screenshot, and the panel is waited for like
# the colour is: ImGui does not show a new window on its very first frame.
seen="nothing"
panel="nothing"
deadline=$((SECONDS + time_limit_seconds))
while true; do
  kill -0 "$game_pid" 2>/dev/null || fail "the game exited before drawing anything"
  # `timeout` in case the X server itself has stopped answering.
  if DISPLAY=$display timeout 10 magick import -window root "$screenshot" 2>/dev/null; then
    seen=$(magick "$screenshot" -format \
      '%[fx:round(255*p{640,360}.r)],%[fx:round(255*p{640,360}.g)],%[fx:round(255*p{640,360}.b)]' \
      info:)
    panel=$(magick "$screenshot" -format \
      "%[fx:round(255*p{$panel_point}.r)],%[fx:round(255*p{$panel_point}.g)],%[fx:round(255*p{$panel_point}.b)]" \
      info:)
    [[ "$seen" == "$expected" && "$panel" != "$expected" ]] && break
  fi
  ((SECONDS < deadline)) ||
    fail "the window centre was $seen (expected $expected) and the debug panel point $panel_point was $panel (expected anything else)"
  sleep 0.5
done

# Ask the game to quit the way a desktop would, and collect its verdict.
kill -TERM "$game_pid"
exited_within "$game_pid" "$quit_limit_seconds" ||
  fail "the game was still running $quit_limit_seconds seconds after being asked to quit"
status=0
wait "$game_pid" || status=$?
game_pid=""
[[ $status -eq 0 ]] || fail "the game exited with status $status"

# The game's exit status covers validation messages up to the point where it
# counts them. The last Vulkan objects are destroyed after that, and anything the
# layers say then only reaches the log. on_validation_message in
# src/gfx/device.cpp writes the "[vulkan " prefix.
if grep -q '^\[vulkan ' "$work/game.log"; then
  fail "the Vulkan validation layers reported a problem"
fi

cat "$work/game.log"
echo "render smoke test passed: window centre is $seen, debug panel is $panel, screenshot in $screenshot"
