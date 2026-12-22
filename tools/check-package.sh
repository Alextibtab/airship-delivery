#!/usr/bin/env bash
# Checks an archive made by `cpack`, the way a player would meet it: extracts it
# into an empty folder and starts the game from there. Used by CI.
#
#   tools/check-package.sh <archive>
#
# It fails unless:
#   - the archive holds exactly one folder,
#   - the game, the readme, our licence, the third-party licences and the
#     compiled shaders are in it,
#   - on Linux, the game needs no shared library beyond the C library itself,
#   - on Windows, the Microsoft C++ runtime DLLs are next to the game,
#   - the extracted game starts and exits cleanly. It is started headless, so
#     this does not show that it can open a window.
set -euo pipefail

if [[ $# -ne 1 ]]; then
  echo "usage: $0 <archive>" >&2
  exit 2
fi

fail() {
  echo "package check FAILED: $1" >&2
  exit 1
}

[[ -f "$1" ]] || fail "$1 is not a file"
archive=$(realpath "$1")

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
# CMake's own extractor reads both .tar.gz and .zip, on both systems.
cmake -E tar xf "$archive"

entries=(*)
[[ ${#entries[@]} -eq 1 && -d "${entries[0]}" ]] ||
  fail "expected one folder in the archive, found: ${entries[*]}"
root=$work/${entries[0]}

windows=false
game=$root/airship-delivery
if [[ -f "$game.exe" ]]; then
  windows=true
  game=$game.exe
fi
[[ -f "$game" ]] || fail "the game executable is missing"

for file in README.txt LICENSE.txt licenses/fastgltf.txt licenses/glm.txt licenses/imgui.txt licenses/sdl3.txt \
  licenses/simdjson.txt licenses/stb.txt licenses/vulkan-headers.txt \
  licenses/vulkan-memory-allocator.txt \
  assets/CREDITS.md assets/fonts/B612-Bold.ttf assets/fonts/B612-Regular.ttf assets/fonts/OFL.txt \
  assets/models/airship.glb assets/models/airship-mk2.glb \
  assets/textures/uv-checker.png; do
  [[ -s "$root/$file" ]] || fail "$file is missing or empty"
done

# The compiled shaders, which the game loads from a folder next to itself. The
# headless run below does not draw, so it would not notice them missing.
shaders=("$root"/shaders/*.spv)
[[ -s "${shaders[0]}" ]] || fail "there are no compiled shaders in shaders/"

if $windows; then
  for dll in vcruntime140.dll msvcp140.dll; do
    [[ -f "$root/$dll" ]] || fail "$dll is missing"
  done
else
  [[ -x "$game" ]] || fail "the game is not marked executable"
  # The shared libraries the game cannot start without. Anything outside the C
  # library would have to be installed by the player or shipped in the archive.
  # (SDL finds the window system and Vulkan at run time and is not listed here.)
  allowed='^(libc\.so\.6|libm\.so\.6|ld-linux-x86-64\.so\.2)$'
  needed=$(readelf -d "$game" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')
  extra=$(grep -Ev "$allowed" <<<"$needed" || true)
  [[ -z "$extra" ]] || fail "the game needs shared libraries a player may not have: ${extra//$'\n'/ }"
  # The newest C library version the game asks for: it will not start on a
  # system with an older one. Printed for the record, not checked.
  glibc=$(objdump -T "$game" | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1)
  echo "needs glibc ${glibc#GLIBC_} or newer"
fi

# Started from another folder, to show it does not depend on where it is run from.
(cd / && "$game" --headless --frames 30) || fail "the extracted game did not run"

echo "package check passed: $(basename "$archive") ($(du -h "$archive" | cut -f1))"
echo "contents:"
(cd "$root" && find . -type f | sort | sed 's/^/  /')
