#!/usr/bin/env bash
# Makes the archive a player downloads from a finished release build, and checks
# it with tools/check-package.sh.
#
#   tools/package.sh <release|windows-release> [label]
#
# The archive is named airship-delivery-<label>-<system>-x64 and extracts to a
# folder of the same name. Without a label it is the version in version.txt.
# Builds that are not releases pass one, such as "preview".
set -euo pipefail

usage() {
  echo "usage: $0 <release|windows-release> [label]" >&2
  exit 2
}

[[ $# -ge 1 && $# -le 2 ]] || usage
preset=$1
label=${2:-}
case "$preset" in
release)
  system=linux
  extension=tar.gz
  ;;
windows-release)
  system=windows
  extension=zip
  ;;
*) usage ;;
esac

cd "$(dirname "$0")/.."

options=()
if [[ -n "$label" ]]; then
  # The label becomes part of a file name and of a release tag.
  if [[ ! "$label" =~ ^[a-z0-9][a-z0-9.-]*$ ]]; then
    echo "error: the label may hold only lower-case letters, digits, dots and dashes: $label" >&2
    exit 2
  fi
  # -D on the command line overrides the name CMake wrote into the configuration.
  options+=(-D "CPACK_PACKAGE_FILE_NAME=airship-delivery-$label-$system-x64")
fi

packages=build/$preset/packages
rm -rf "$packages"
cpack --preset "$preset" "${options[@]}"

archives=("$packages"/airship-delivery-*-"$system"-x64."$extension")
if [[ ${#archives[@]} -ne 1 || ! -f "${archives[0]}" ]]; then
  echo "error: expected one archive in $packages, found: ${archives[*]}" >&2
  exit 1
fi
tools/check-package.sh "${archives[0]}"
