#!/usr/bin/env bash
# Compiles one or more Slang shaders exactly as the build does, checks the
# result against Vulkan's rules, and prints what each compiled file contains.
#
#   tools/check-shader.sh [--preset dev|asan|release] <name>.slang...
#
# The shader must be listed in shaders/CMakeLists.txt, because this asks the
# build for that one output; the compiler's flags therefore live in one place,
# cmake/CompileShaders.cmake. The build tree is configured first if it is not
# there yet. A shader that is already up to date is not compiled again.
#
# Three things are checked:
#   - the Slang compiler accepts the source (warnings are errors),
#   - spirv-val accepts the compiled file as SPIR-V for Vulkan 1.4, and
#   - nothing else: whether the GPU has the features the shader uses is checked
#     by the test "The GPU driver accepts every compiled shader". The
#     capabilities printed here are what that test will ask the device for.
#
# Needs spirv-val and spirv-dis, from the spirv-tools package or the Vulkan SDK.
set -euo pipefail

preset=dev
if [[ "${1:-}" == "--preset" ]]; then
  preset=${2:?"--preset needs a name"}
  shift 2
fi
if [[ $# -eq 0 ]]; then
  echo "usage: $0 [--preset dev|asan|release] <name>.slang..." >&2
  exit 2
fi

cd "$(dirname "$0")/.."

for tool in spirv-val spirv-dis; do
  command -v "$tool" >/dev/null ||
    {
      echo "$tool was not found. Install spirv-tools (or the Vulkan SDK)." >&2
      exit 1
    }
done

build="build/$preset"
if [[ ! -f "$build/build.ninja" ]]; then
  echo "Configuring the $preset build first..." >&2
  cmake --preset "$preset" >"${TMPDIR:-/tmp}/airship-configure.log" 2>&1 ||
    {
      cat "${TMPDIR:-/tmp}/airship-configure.log" >&2
      exit 1
    }
fi

# Prints the operands of every instruction of one kind, one instruction per line.
instructions() {
  grep -E "^ *$1 " "$2" | sed -E "s/^ *$1 //" || true
}

status=0
for source in "$@"; do
  name=$(basename "$source" .slang)
  # <name>-traced is <name>.slang compiled a second time, for GPUs that
  # follow rays (TRACED_SOURCES in shaders/CMakeLists.txt).
  if [[ ! -f "shaders/${name%-traced}.slang" ]]; then
    echo "$name: shaders/${name%-traced}.slang does not exist" >&2
    status=1
    continue
  fi
  output="app/shaders/$name.spv"

  # Ninja takes the name of an output file as a target, and re-runs CMake first
  # if a CMakeLists.txt has changed, so a shader that was only just added to
  # the list is found.
  if ! log=$(cmake --build "$build" --target "$output" 2>&1); then
    if grep -q "unknown target" <<<"$log"; then
      list=SOURCES
      if [[ "$name" == *-traced ]]; then
        list=TRACED_SOURCES
      fi
      echo "$name: not in the build. Add ${name%-traced}.slang to $list in shaders/CMakeLists.txt." >&2
    else
      # The compiler's diagnostics: what follows "Compiling shader", without
      # Ninja's echo of the command line. If CMake itself failed there is no
      # such line, and everything is shown.
      if grep -q "Compiling shader" <<<"$log"; then
        log=$(sed -n '/Compiling shader/,$p' <<<"$log")
      fi
      grep -v -E '^(\[[0-9/]+\] |FAILED:|cd |ninja: build stopped)' <<<"$log" >&2 || true
      echo "$name: did not compile" >&2
    fi
    status=1
    continue
  fi

  if ! spirv-val --target-env vulkan1.4 "$build/$output"; then
    echo "$name: compiled, but is not valid SPIR-V for Vulkan 1.4" >&2
    status=1
    continue
  fi

  listing=$(mktemp)
  spirv-dis --no-color "$build/$output" -o "$listing"
  echo "$name: ok ($build/$output, $(wc -c <"$build/$output") bytes)"
  echo "  entry points:"
  # An entry point line reads: <stage> %id "name" %interface...
  instructions OpEntryPoint "$listing" | sed -E 's/^([A-Za-z]+) %[^ ]+ "([^"]+)".*/    \2 (\1)/'
  echo "  capabilities: $(instructions OpCapability "$listing" | paste -sd ' ')"
  extensions=$(instructions OpExtension "$listing" | tr -d '"' | paste -sd ' ')
  echo "  extensions: ${extensions:-none}"
  rm -f "$listing"
done
exit $status
