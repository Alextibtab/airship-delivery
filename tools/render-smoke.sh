#!/usr/bin/env bash
# Runs the game for real, with a window, on a machine that has no display or
# graphics card, and checks that what it draws is right. CI runs this after the
# build; see .github/workflows/ci.yml.
#
#   tools/render-smoke.sh <path to airship-delivery> <screenshot.png> [<scene> | --every-scene]
#     [--smooth-edges]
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
# That is the test scene the game starts in (`sunlight`). Two other ways to
# run it look at other scenes (docs/notes/scenes.md), and check everything
# above except what the picture shows, of which only the debug panel is
# looked for:
#   - with a scene's name, the game is started in that scene, which is how to
#     get a picture of it: tools/screenshot.sh --scene <name>;
#   - with --every-scene, the game goes round all of its scenes until it has
#     drawn each one and replaced it with the next, twice over, and the test
#     fails if that takes too long. CI runs this to see that each one can be
#     put on the GPU, drawn and taken off. The window is also made smaller and
#     larger again all the while, so that the images the game draws to are
#     replaced under it, and the test fails if the window never changed size.
#
# It needs Xvfb, ImageMagick, lavapipe and the Vulkan validation layers, all of
# which are in the CI image. It is not meant for a desktop session: a hardware
# GPU driver generally cannot present to Xvfb.
set -euo pipefail

# --smooth-edges, last, has every scene drawn with smooth edges, each frame
# mixed into the ones before it. Without it the game is told
# --no-smooth-edges: smooth edges are on unless it is, and the plain way of
# drawing is checked too.
smooth_edges=false
if [[ $# -gt 0 && "${!#}" == "--smooth-edges" ]]; then
  smooth_edges=true
  set -- "${@:1:$#-1}"
fi
if [[ $# -lt 2 || $# -gt 3 ]]; then
  echo "usage: $0 <path to airship-delivery> <screenshot.png> [<scene> | --every-scene]" \
    "[--smooth-edges]" >&2
  exit 2
fi
game=$1
screenshot=$2
# What the game is started with, and whether the picture is of the scene the
# game starts in and so is checked point by point.
game_options=()
starting_scene=true
every_scene=false
if [[ "${3:-}" == "--every-scene" ]]; then
  # A new scene every 30 frames. On the software GPU that is many a second.
  # And another window size every 45, so that the two do not keep step: some
  # scenes are replaced just as the window's images are. And frame 20 made to
  # fail once: the renderer must put back what the frame took and draw on
  # (the game reports it and goes on). If it did not, the next frame in that
  # slot would wait for ever, and the run would time out.
  game_options=(--next-scene-every 30 --resize-every 45 --fail-frame 20)
  starting_scene=false
  every_scene=true
elif [[ -n "${3:-}" ]]; then
  game_options=(--scene "$3")
  starting_scene=false
fi
if [[ "$smooth_edges" == true ]]; then
  game_options+=(--smooth-edges)
  # With the camera moving by itself, so that the frames before are read from
  # somewhere other than the same pixel. Not in the starting scene, whose
  # picture is checked point by point: the points are where things are with
  # the camera where the scene puts it.
  if [[ "$starting_scene" == false ]]; then
    game_options+=(--camera-drifts)
  fi
else
  game_options+=(--no-smooth-edges)
fi

# What the picture must show. Points are x,y in a 1280 by 720 window, colours
# are sRGB red,green,blue. Update these when the game draws something else.
#
# A point with nothing in front of the background, and the colour the game
# clears the window to: `clear_sky` in src/demo/demo.cpp.
sky_point="1100,100"
expected_sky="108,166,217"
# The picture is rounded to the screen's 8 bits through a little noise
# (docs/notes/tone-mapping.md, "Rounding to the window's 8 bits"), which moves
# a colour by at most one step either way.
sky_tolerance=1
# The test scene `sunlight` in src/demo/demo.cpp, which is the one the game
# starts in: a one-metre square at the world's origin
# with red, green, blue and yellow corners (clockwise from the top left), and a
# larger square standing across it that shows assets/textures/uv-checker.png,
# so that half of each is in front of half of the other. The scene's camera
# is at (1.2, 0.9, 2.0), looking at the origin with a 60 degree
# field of view; the pixels below are where its view and projection matrices
# put the points named.
#
# Everything is lit by the scene's sun, a default gfx::Sun
# (src/gfx/frame.cppm). To a first reckoning a surface's own colour is
# multiplied by
#   ambient + sun colour * max(0, cosine of the angle between the direction
#                                 the surface faces and the direction to the sun)
# in linear light, and the result is encoded as sRGB. The coloured square faces
# +Z and the textured one +X, for which the cosines are 0.497 and 0.348, and
# the light comes to (0.623, 0.638, 0.673) and (0.511, 0.530, 0.576).
#
# The shader does a little more than that (docs/notes/materials.md): every
# surface also reflects a few hundredths of the light off its top, uncoloured,
# and how much depends on where it is seen from. Nothing here is metal or
# smooth, so the colours below are within a few 255ths of that first
# reckoning, most in the dark and strongly coloured places.
#
# The expected colours are not copied from what the renderer drew.
# tools/smoke-colours.py works them out apart from it, from this scene, the
# camera, the airship's file and the full formula, and prints the two lists
# below. Run it again when the lighting or the scene changes.
#
# Three points of the coloured square, which check depth:
#   - (0.25, 0.25, 0): in front of the textured square. Half green and a
#     quarter each of red and blue: 0.25, 0.5, 0.25 before lighting.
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
# file to linear light and back: the red top left corner (230, 60, 60 in the
# file), the dark cell below it (90), the light cell diagonally in from the
# corner (200), and the blue bottom left corner (60, 90, 230). Mirrored or
# upside down, the corners would be green or yellow.
# A little slack allows for how different GPUs round, and one step more for
# the noise the picture is rounded through.
square_points=("698,309" "591,403" "693,458" "519,213" "523,279" "563,267" "545,590")
expected_square=("111,153,116" "148,151,157" "112,83,188" "170,51,53" "69,71,73" "148,151,156"
  "50,71,180")
square_tolerance=4
# The placeholder airship, assets/models/airship.glb, placed by the same
# function. Each part is its material's colour from
# tools/blender/make-airship.py, lit as above. Four points, which between
# them check that the model's parts are where the file puts them, each in its
# own colour, and that each face is lit by the way it faces:
#   - the envelope ("Canvas": 0.85, 0.78, 0.62) on its near side, on a face
#     turned up towards the sun,
#   - the envelope again lower down, on a face turned towards the ground,
#     which is darker,
#   - the gondola's side ("Wood": 0.35, 0.20, 0.10), and
#   - the top tail fin ("Paint": 0.70, 0.12, 0.10), which faces the same way
#     as the gondola's side.
# The expected colours come from tools/smoke-colours.py, which finds the
# triangle of the model file behind each point and lights it by the formula.
airship_points=("987,355" "1000,395" "950,438" "1126,290")
expected_airship=("231,222,202" "183,179,168" "135,107,83" "183,87,84")
# A point inside the debug panel, which sits in the top left corner. It must not
# be the sky colour. See Overlay::debug_panel in src/ui/ui.cpp. In a scene
# other than the starting one, whose sky may be any colour, it must be the panel's
# own colour: Theme::panel in src/ui/theme.cppm, 0x1C2128, which is 28,33,40,
# as near as ImGui draws it (docs/notes/ui.md, "Colour"). The point is in the
# strip between the panel's left edge and what is in it, below its title, where
# there is never a word or a control.
panel_point="18,100"
expected_panel="28,34,38"
# With --every-scene: how many times each scene must have been drawn and then
# replaced, and how long the game has for each scene to get there. Twice, so
# that each is also built a second time after having been taken off the GPU.
# The time is per scene, so that adding a scene does not eat into the others':
# the sanitizer build with smooth edges on CI's software GPU needs four to
# seven seconds a scene, more since the scenes with a sea, an island and a
# sky of clouds in them (150 to 185 seconds for 25 scenes, measured over
# several runs, where eight seconds each allowed 200). Eleven each comes to
# 275 seconds for 25 scenes, and with the waits for the game to start and to
# quit (the two limits below) to 320. That must stay under the limit of the
# CI steps that run this (.github/workflows/ci.yml, seven minutes), so that a
# stuck game fails here, where the scenes not drawn are named, and is not cut
# off by the step.
every_scene_rounds=2
every_scene_seconds_each=11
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

# The scenes --every-scene must see, asked for before the game is started for
# real. The answer is checked: a list that could not be had, or an empty one,
# would otherwise leave nothing to look for and so nothing to fail.
scene_names=""
if [[ $every_scene == true ]]; then
  scene_names=$("$game" --list-scenes) || fail "the game could not list its scenes"
  [[ -n "$scene_names" ]] || fail "the game listed no scenes"
fi

# Prints the scenes the game has not yet drawn and replaced often enough, one
# to a line. The game says "Drew <name> <n> times." each time it replaces a
# scene (app/main.cpp). A scene that was shown but of which no frame was drawn
# does not count.
scenes_still_to_draw() {
  local name
  while read -r name; do
    if (($(grep -cE "^Drew $name [1-9][0-9]* times\.\$" "$work/game.log") < every_scene_rounds)); then
      echo "$name"
    fi
  done <<<"$scene_names"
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
  "$game" "${game_options[@]}" >"$work/game.log" 2>&1 &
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
    if [[ $starting_scene == false ]]; then
      # In another scene only the panel says that the game is drawing.
      close_to "$panel" "$expected_panel" "$square_tolerance" && break
    else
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
      # Where the panel is missing its point shows the sky, noise and all, so
      # a colour one step from the sky's is still the sky.
      if close_to "$sky" "$expected_sky" "$sky_tolerance" &&
        ! close_to "$panel" "$expected_sky" "$sky_tolerance" &&
        [[ $square_ok == true && $airship_ok == true ]]; then
        break
      fi
    fi
  fi
  if ((SECONDS >= deadline)); then
    [[ $starting_scene == true ]] ||
      fail "the debug panel at $panel_point was $panel, expected $expected_panel"
    fail "the picture is not as expected:
  sky at $sky_point was $sky, expected $expected_sky give or take $sky_tolerance
$(for i in "${!square_points[@]}"; do
      echo "  square at ${square_points[i]} was ${square[i]:-nothing}, expected ${expected_square[i]} give or take $square_tolerance"
    done)
$(for i in "${!airship_points[@]}"; do
      echo "  airship at ${airship_points[i]} was ${airship[i]:-nothing}, expected ${expected_airship[i]} give or take $square_tolerance"
    done)
  debug panel at $panel_point was $panel, expected anything but the sky colour give or take $sky_tolerance"
  fi
  sleep 0.5
done

if [[ $every_scene == true ]]; then
  # Let it go round until every scene has been drawn and replaced, however
  # long a frame takes on this machine, then take the picture again so that it
  # is a recent one.
  every_scene_limit_seconds=$((every_scene_seconds_each * $(wc -l <<<"$scene_names")))
  deadline=$((SECONDS + every_scene_limit_seconds))
  while true; do
    kill -0 "$game_pid" 2>/dev/null || fail "the game exited while changing scenes"
    still_to_draw=$(scenes_still_to_draw)
    [[ -n "$still_to_draw" ]] || break
    ((SECONDS < deadline)) ||
      fail "after $every_scene_limit_seconds seconds these scenes had not been drawn and replaced $every_scene_rounds times: ${still_to_draw//$'\n'/, }"
    sleep 0.5
  done
  DISPLAY=$display timeout 10 magick import -window root "$screenshot" 2>/dev/null || true
fi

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

if [[ $every_scene == true ]]; then
  # The game says "Window: <width> by <height>." each time its window changes
  # size (app/main.cpp). Two different sizes mean it changed at least once.
  window_sizes=$({ grep '^Window: ' "$work/game.log" || true; } | sort -u | wc -l)
  ((window_sizes >= 2)) ||
    fail "the window was to change size during the run and did not"
  # And the frame made to fail did, once: the checks above then show the game
  # drew on after it.
  failed=$({ grep -c '^Frame [0-9]* failed, as asked: ' "$work/game.log" || true; })
  ((failed == 1)) || fail "a frame was to fail once on purpose, and $failed did"
fi

cat "$work/game.log"
if [[ $starting_scene == true ]]; then
  echo "render smoke test passed: sky $sky, square ${square[*]}, airship ${airship[*]}, debug panel $panel, screenshot in $screenshot"
elif [[ $every_scene == true ]]; then
  echo "render smoke test passed: every scene drawn and replaced $every_scene_rounds times, $window_sizes window sizes, debug panel $panel, screenshot in $screenshot"
else
  echo "render smoke test passed: debug panel $panel, screenshot in $screenshot"
fi
