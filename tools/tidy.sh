#!/usr/bin/env bash
# Runs clang-tidy over the project's own sources and reports what it finds.
#
#   tools/tidy.sh <build directory> [--strict]
#
# clang-tidy reads each file the way the compiler does, so it needs a finished
# build: the build directory holds the list of compile commands
# (compile_commands.json) and the compiled module interfaces those commands
# refer to. Build first, for example with `cmake --workflow --preset dev`, and
# then run `tools/tidy.sh build/dev`.
#
# Which checks run is decided by .clang-tidy at the top of the repository.
#
# Without --strict the findings are advice: they are printed and the script
# succeeds. With --strict any finding is a failure. Either way it fails if
# clang-tidy could not read a file at all, since that means nothing was
# checked. CI runs it without --strict for now; see .github/workflows/ci.yml.
set -euo pipefail

usage="usage: $0 <build directory> [--strict]"
strict=false
build=""
for argument in "$@"; do
  case "$argument" in
    --strict) strict=true ;;
    -*)
      echo "$usage" >&2
      exit 2
      ;;
    *) build=$argument ;;
  esac
done
if [[ -z "$build" ]]; then
  echo "$usage" >&2
  exit 2
fi
if [[ ! -f "$build/compile_commands.json" ]]; then
  echo "$build has no compile_commands.json. Build the project there first." >&2
  exit 2
fi
build=$(cd "$build" && pwd)
root=$(cd "$(dirname "$0")/.." && pwd)

log=$(mktemp)
trap 'rm -f "$log"' EXIT

# run-clang-tidy comes with clang-tidy. It runs one clang-tidy per file, as
# many at once as there are processors. The last argument picks the files, by
# their full paths: ours, and not the libraries' or the generated ones.
status=0
run-clang-tidy -p "$build" -quiet "^$root/(src|app|tests)/" >"$log" 2>&1 || status=$?

# A finding looks like
#   /path/to/file.cpp:12:5: warning: what is wrong [name-of-the-check]
# A file imported by several others is reported once for each, hence the sort.
findings=$(grep -E '^[^ :]+:[0-9]+:[0-9]+: (warning|error): .* \[[^] ]+\]$' "$log" |
  sed "s|^$root/||" | sort -u || true)
count=0
if [[ -n "$findings" ]]; then
  count=$(wc -l <<<"$findings")
fi

if [[ $status -ne 0 ]]; then
  cat "$log"
  echo "clang-tidy could not check every file (see above)." >&2
  exit 1
fi

if [[ $count -eq 0 ]]; then
  echo "clang-tidy: nothing to report."
  exit 0
fi

echo "$findings"
echo
echo "clang-tidy: $count findings, by check:"
sed -E 's/.*\[([^] ]+)\]$/\1/' <<<"$findings" | sort | uniq -c | sort -rn

# On GitHub, mark each finding on the line it is about, and put the list on
# the run's summary page.
if [[ -n "${GITHUB_ACTIONS:-}" ]]; then
  while IFS= read -r finding; do
    if [[ "$finding" =~ ^([^:]+):([0-9]+):([0-9]+):\ [a-z]+:\ (.*)\ \[([^] ]+)\]$ ]]; then
      echo "::warning file=${BASH_REMATCH[1]},line=${BASH_REMATCH[2]},col=${BASH_REMATCH[3]},title=clang-tidy ${BASH_REMATCH[5]}::${BASH_REMATCH[4]}"
    fi
  done <<<"$findings"
  if [[ -n "${GITHUB_STEP_SUMMARY:-}" ]]; then
    {
      echo "### clang-tidy: $count findings"
      echo
      echo '```'
      echo "$findings"
      echo '```'
    } >>"$GITHUB_STEP_SUMMARY"
  fi
fi

if [[ $strict == true ]]; then
  exit 1
fi
echo "These are advice for now and do not fail the run."
