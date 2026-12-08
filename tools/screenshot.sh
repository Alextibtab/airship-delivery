#!/usr/bin/env bash
# Builds the working tree inside the CI image and photographs the running game,
# without opening a window on the desktop. The game runs in a display that exists
# only in memory, on a software GPU, with the Vulkan validation layers on: the
# same set-up as CI's render smoke test, whose script this reuses.
#
#   tools/screenshot.sh [--preset release|asan|dev] <screenshot.png>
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
# is still written.
#
# Needs Docker. The first run builds the image, which takes several minutes.
set -euo pipefail

preset=release
if [[ "${1:-}" == "--preset" ]]; then
  preset=${2:?"--preset needs a name"}
  shift 2
fi
if [[ $# -ne 1 ]]; then
  echo "usage: $0 [--preset release|asan|dev] <screenshot.png>" >&2
  exit 2
fi

repo=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
build_volume="airship-delivery-build-$(printf '%s' "$repo" | sha256sum | cut -c1-16)"
mkdir -p "$(dirname "$1")"
out_dir=$(realpath "$(dirname "$1")")
out_name=$(basename "$1")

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
docker run --rm --network=host \
  --volume "$repo":/src:ro \
  --volume "$build_volume":/build \
  --volume "$out_dir":/out \
  --env PRESET="$preset" --env OUT_NAME="$out_name" --env OWNER="$(id -u):$(id -g)" \
  "$image" bash -euo pipefail -c '
    cd /src
    cmake --preset "$PRESET" -B "/build/$PRESET" \
      -D VCPKG_INSTALLED_DIR=/build/vcpkg_installed >/build/configure.log 2>&1 ||
      { cat /build/configure.log >&2; exit 1; }
    cmake --build "/build/$PRESET" >/build/build.log 2>&1 ||
      { tail -n 60 /build/build.log >&2; exit 1; }
    status=0
    tools/render-smoke.sh "/build/$PRESET/app/airship-delivery" "/out/$OUT_NAME" || status=$?
    # The container runs as root; hand the picture to whoever started it.
    [[ ! -e "/out/$OUT_NAME" ]] || chown "$OWNER" "/out/$OUT_NAME"
    exit $status
  '
