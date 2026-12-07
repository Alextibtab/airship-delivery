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
#   - within the time limit the window shows the sky colour, the two squares
#     in the middle, each in front where it should be, the airship to their
#     right, and the debug panel in the top left corner,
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

# What the picture must show. Points are x,y in a 1280 by 720 window, colours
# are sRGB red,green,blue. Update these when the game draws something else.
#
# A point with nothing in front of the background, and the colour the game
# clears the window to: `sky` in app/main.cpp.
sky_point="1100,100"
expected_sky="108,166,217"
# The scene from src/gfx/renderer.cpp: a one-metre square at the world's origin
# with red, green, blue and yellow corners (clockwise from the top left), and a
# larger square standing across it that shows assets/textures/uv-checker.png,
# so that half of each is in front of half of the other. The camera in
# app/main.cpp is at (1.2, 0.9, 2.0), looking at the origin with a 60 degree
# field of view; the pixels below are where its view and projection matrices
# put the points named.
#
# Three points of the coloured square, which check depth:
#   - (0.25, 0.25, 0): in front of the textured square. Half green and a
#     quarter each of red and blue, and 0.25, 0.5 and 0.75 are 137, 188 and 225
#     once encoded as sRGB.
#   - (-0.25, -0.25, 0): behind the textured square, so the pixel is the
#     texture's: a light grey cell.
#   - (0.25, -0.375, 0): in front of the textured square, in the triangle that
#     uses the fourth vertex. Three quarters blue and an eighth each of red and
#     yellow, which is 0.25, 0.125, 0.75.
# The textured square is drawn second. Without a depth test the first point
# would be grey; with the squares drawn in the other order the second would be
# coloured. Only testing depth at every pixel gets both right.
#
# Four cells of the texture, each sampled at its centre, which check that the
# texture is the right way round and its colours survive the trip from sRGB
# file to linear light and back: the red top left corner, the dark cell below
# it, the light cell diagonally in from the corner, and the blue bottom left
# corner. Mirrored or upside down, the corners would be green or yellow.
# A little slack allows for how different GPUs round.
square_points=("698,309" "591,403" "693,458" "519,213" "523,279" "563,267" "545,590")
expected_square=("137,188,137" "200,200,200" "137,99,225" "230,60,60" "90,90,90" "200,200,200"
  "60,90,230")
square_tolerance=3
# The placeholder airship, assets/models/airship.glb, placed by
# airship_placement in src/gfx/renderer.cpp. It is not lit yet, so each part is
# exactly its material's colour from tools/blender/make-airship.py, encoded as
# sRGB. Three parts, which between them check that the model's parts are where
# the file puts them and each in its own colour:
#   - the envelope, at the point on its near side level with its middle
#     ("Canvas": 0.85, 0.78, 0.62),
#   - the gondola's side ("Wood": 0.35, 0.20, 0.10), and
#   - the top tail fin ("Paint": 0.70, 0.12, 0.10).
airship_points=("987,355" "950,438" "1126,290")
expected_airship=("237,229,206" "160,124,89" "218,97,89")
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

# Prints the colour of one pixel of the screenshot as "red,green,blue".
pixel() {
  magick "$screenshot" -format \
    "%[fx:round(255*p{$1}.r)],%[fx:round(255*p{$1}.g)],%[fx:round(255*p{$1}.b)]" info:
}

# Succeeds if two "red,green,blue" colours differ by no more than the third
# argument in any of the three.
close_to() {
  local actual expected i difference
  IFS=, read -r -a actual <<<"$1"
  IFS=, read -r -a expected <<<"$2"
  for i in 0 1 2; do
    difference=$((actual[i] - expected[i]))
    ((difference >= -$3 && difference <= $3)) || return 1
  done
}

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

# Take screenshots until the window shows what it should. Everything is checked
# on the same screenshot, and all of it is waited for: ImGui, for one, does not
# show a new window on its very first frame.
sky="nothing"
square=()
airship=()
panel="nothing"
deadline=$((SECONDS + time_limit_seconds))
while true; do
  kill -0 "$game_pid" 2>/dev/null || fail "the game exited before drawing anything"
  # `timeout` in case the X server itself has stopped answering.
  if DISPLAY=$display timeout 10 magick import -window root "$screenshot" 2>/dev/null; then
    sky=$(pixel "$sky_point")
    panel=$(pixel "$panel_point")
    square=()
    square_ok=true
    for i in "${!square_points[@]}"; do
      square[i]=$(pixel "${square_points[i]}")
      close_to "${square[i]}" "${expected_square[i]}" "$square_tolerance" || square_ok=false
    done
    airship=()
    airship_ok=true
    for i in "${!airship_points[@]}"; do
      airship[i]=$(pixel "${airship_points[i]}")
      close_to "${airship[i]}" "${expected_airship[i]}" "$square_tolerance" || airship_ok=false
    done
    if [[ "$sky" == "$expected_sky" && "$panel" != "$expected_sky" && $square_ok == true &&
      $airship_ok == true ]]; then
      break
    fi
  fi
  ((SECONDS < deadline)) || fail "the picture is not as expected:
  sky at $sky_point was $sky, expected $expected_sky
$(for i in "${!square_points[@]}"; do
    echo "  square at ${square_points[i]} was ${square[i]:-nothing}, expected ${expected_square[i]} give or take $square_tolerance"
  done)
$(for i in "${!airship_points[@]}"; do
    echo "  airship at ${airship_points[i]} was ${airship[i]:-nothing}, expected ${expected_airship[i]} give or take $square_tolerance"
  done)
  debug panel at $panel_point was $panel, expected anything but the sky colour"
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
echo "render smoke test passed: sky $sky, square ${square[*]}, airship ${airship[*]}, debug panel $panel, screenshot in $screenshot"
