#!/usr/bin/env bash
# Formats the C++ and CMake sources in place.
# With --check, changes nothing and fails if any file is not formatted.
# CI runs this with --check, so running it before a commit keeps CI green.
set -euo pipefail

cd "$(git rev-parse --show-toplevel)"

check=false
if [[ "${1:-}" == "--check" ]]; then
  check=true
elif [[ $# -gt 0 ]]; then
  echo "usage: tools/format.sh [--check]" >&2
  exit 2
fi

mapfile -d '' cpp_files < <(git ls-files -z -- '*.cpp' '*.cppm')
mapfile -d '' cmake_files < <(git ls-files -z -- 'CMakeLists.txt' '*/CMakeLists.txt' '*.cmake')

status=0
if ((${#cpp_files[@]} > 0)); then
  if $check; then
    clang-format --dry-run --Werror "${cpp_files[@]}" || status=1
  else
    clang-format -i "${cpp_files[@]}"
  fi
fi
if ((${#cmake_files[@]} > 0)); then
  if $check; then
    gersemi --check --diff "${cmake_files[@]}" || status=1
  else
    gersemi --in-place "${cmake_files[@]}"
  fi
fi
exit $status
