#!/usr/bin/env bash
# Builds the working tree inside the CI image and photographs the running game,
# without opening a window on the desktop. The game runs in a display that exists
# only in memory, on a software GPU, with the Vulkan validation layers on: the
# same set-up as CI's render smoke test, whose script this reuses.
#
#   tools/screenshot.sh [--preset release|asan|dev] [--scene <name> | --every-scene] <screenshot.png>
#
# With no scene it photographs the scene the game starts in and checks the picture
# point by point, as CI does. --scene photographs another one
# (docs/notes/scenes.md lists them), and --every-scene sends the game round
# all of them; for both, tools/render-smoke.sh checks everything but what the
# picture shows.
#
# The working tree is used as it is, including uncommitted changes, and nothing
# is written into it: the build lives in a Docker volume, so the second run only
# rebuilds what changed. Each checkout of the repository has a volume of its
# own, named after its path. Two checkouts sharing one would be seen by the
# build as one set of files at one place, and it decides what to rebuild by
# the files' dates alone: a file that differs in the second checkout but is
# older than what the first one built would be passed over, and the picture
# would be of the wrong code. `docker volume ls --filter name=airship-delivery-build`
# lists the volumes and `docker volume rm <name>` discards one.
# The price is that the first run in each checkout builds the dependencies
# again, and that a checkout which is deleted leaves its volume behind.
#
# The exit status is that of tools/render-smoke.sh. When that check fails, for
# instance because the picture has changed on purpose, the last screenshot taken
# is still written. When no picture was taken at all, say because the build
# failed, the script says so and leaves alone whatever is already at that path.
#
# This is a convenience and not a sandbox. The container builds and runs the
# working tree's code as root and on the host's network, which Docker on some
# machines needs to download anything. Use it on code you would build and run
# on this machine anyway.
#
# Needs Docker. The first run builds the image, which takes several minutes.
set -euo pipefail

preset=release
if [[ "${1:-}" == "--preset" ]]; then
  preset=${2:?"--preset needs a name"}
  shift 2
fi
# Handed to tools/render-smoke.sh as it is.
scene=""
if [[ "${1:-}" == "--scene" ]]; then
  scene=${2:?"--scene needs a name"}
  shift 2
elif [[ "${1:-}" == "--every-scene" ]]; then
  scene=--every-scene
  shift
fi
# Also handed on: the game draws with smooth edges.
smooth=""
if [[ "${1:-}" == "--smooth-edges" ]]; then
  smooth=--smooth-edges
  shift
fi
if [[ $# -ne 1 ]]; then
  echo "usage: $0 [--preset release|asan|dev] [--scene <name> | --every-scene]" \
    "[--smooth-edges] <screenshot.png>" >&2
  exit 2
fi

repo=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
build_volume="airship-delivery-build-$(printf '%s' "$repo" | sha256sum | cut -c1-16)"
mkdir -p "$(dirname "$1")"

# The container is given a folder made for this run to put the picture in, and
# the picture is moved to where it was asked for afterwards. Mounting the
# folder it is to end up in would hand the container everything else in that
# folder to write to: the whole checkout, if the picture is wanted there. It
# also means that a picture delivered is one this run took. It is copied and
# not moved: the container runs as root, so the file it wrote is root's, and
# the copy is made by, and so belongs to, whoever ran this script.
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

# Named after the Dockerfile's contents, as in CI, so a changed Dockerfile gets
# a new image and an unchanged one is reused.
image="airship-delivery-ci:$(sha256sum "$repo/.github/ci/Dockerfile" | cut -c1-16)"
if ! docker image inspect "$image" >/dev/null 2>&1; then
  echo "Building $image (first run only)..." >&2
  docker build --network=host --tag "$image" "$repo/.github/ci" >&2
fi

# The source is mounted read-only. The preset's two folders that would land in
# the source tree, the build and vcpkg's installed packages, are redirected into
# the volume.
status=0
docker run --rm --network=host \
  --volume "$repo":/src:ro \
  --volume "$build_volume":/build \
  --volume "$stage":/out \
  --env PRESET="$preset" \
  --env SCENE="$scene" \
  --env SMOOTH="$smooth" \
  "$image" bash -euo pipefail -c '
    cd /src
    cmake --preset "$PRESET" -B "/build/$PRESET" \
      -D VCPKG_INSTALLED_DIR=/build/vcpkg_installed >/build/configure.log 2>&1 ||
      { cat /build/configure.log >&2; exit 1; }
    cmake --build "/build/$PRESET" >/build/build.log 2>&1 ||
      { tail -n 60 /build/build.log >&2; exit 1; }
    tools/render-smoke.sh "/build/$PRESET/app/airship-delivery" /out/screenshot.png \
      ${SCENE:+"$SCENE"} ${SMOOTH:+"$SMOOTH"}
  ' || status=$?

if [[ -e "$stage/screenshot.png" ]]; then
  cp -f "$stage/screenshot.png" "$1"
else
  echo "No screenshot was taken." >&2
  [[ ! -e "$1" ]] || echo "$1 is from an earlier run and has been left alone." >&2
fi
exit "$status"
