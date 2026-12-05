#!/usr/bin/env bash
# Formats the C++ and CMake sources.
#
#   tools/format.sh           format every tracked file in place
#   tools/format.sh --check   change nothing; fail if any tracked file is unformatted (CI)
#   tools/format.sh --staged  change nothing; fail if any staged change is unformatted
#                             (the pre-commit hook)
set -euo pipefail

cd "$(git rev-parse --show-toplevel)"

mode=fix
case "${1:-}" in
  "") ;;
  --check) mode=check ;;
  --staged) mode=staged ;;
  *)
    echo "usage: tools/format.sh [--check | --staged]" >&2
    exit 2
    ;;
esac
if [[ $# -gt 1 ]]; then
  echo "usage: tools/format.sh [--check | --staged]" >&2
  exit 2
fi

cpp_patterns=('*.cpp' '*.cppm')
cmake_patterns=('CMakeLists.txt' '*/CMakeLists.txt' '*.cmake')

if [[ $mode == staged ]]; then
  # Git commits what is staged, which can differ from the files on disk. Export the
  # staged content to a temporary directory and check that. Only files this commit
  # adds or changes are checked, with the exceptions below; every CMake file and the
  # formatter configuration are exported as well, because the formatters read them.
  staged=(git diff --cached --name-only -z --diff-filter=ACMR --)
  mapfile -d '' cpp_files < <("${staged[@]}" "${cpp_patterns[@]}")
  mapfile -d '' cmake_files < <("${staged[@]}" "${cmake_patterns[@]}")
  # Some changes alter the verdict for files the commit does not touch, so they
  # widen the check to every tracked file of that kind: a change to a formatter's
  # configuration, and any CMake change, since gersemi formats calls to our own
  # functions according to their definitions.
  if ! git diff --cached --quiet -- .clang-format; then
    mapfile -d '' cpp_files < <(git ls-files -z -- "${cpp_patterns[@]}")
  fi
  if ((${#cmake_files[@]} > 0)) || ! git diff --cached --quiet -- .gersemirc; then
    mapfile -d '' cmake_files < <(git ls-files -z -- "${cmake_patterns[@]}")
  fi
  if ((${#cpp_files[@]} + ${#cmake_files[@]} == 0)); then
    exit 0
  fi

  export_dir="$(mktemp -d)"
  trap 'rm -rf "$export_dir"' EXIT
  {
    git ls-files -z -- .clang-format .gersemirc "${cmake_patterns[@]}"
    if ((${#cpp_files[@]} > 0)); then
      printf '%s\0' "${cpp_files[@]}"
    fi
  } | git checkout-index -z --stdin --prefix="$export_dir/"
  cd "$export_dir"
else
  mapfile -d '' cpp_files < <(git ls-files -z -- "${cpp_patterns[@]}")
  mapfile -d '' cmake_files < <(git ls-files -z -- "${cmake_patterns[@]}")
fi

status=0
if ((${#cpp_files[@]} > 0)); then
  if [[ $mode == fix ]]; then
    clang-format -i "${cpp_files[@]}"
  else
    clang-format --dry-run --Werror "${cpp_files[@]}" || status=1
  fi
fi
if ((${#cmake_files[@]} > 0)); then
  if [[ $mode == fix ]]; then
    gersemi --in-place "${cmake_files[@]}"
  else
    gersemi --check --diff "${cmake_files[@]}" || status=1
  fi
fi
exit $status
