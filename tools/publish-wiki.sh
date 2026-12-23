#!/usr/bin/env bash
# Copies the pages in docs/wiki to the repository's wiki.
#
#   tools/publish-wiki.sh --check              only check the pages
#   tools/publish-wiki.sh <the wiki's address> check them, then publish
#
# A GitHub wiki is a git repository of its own, beside the code's: for
# OWNER/REPO it is https://github.com/OWNER/REPO.wiki.git, with one Markdown
# file a page. The pages are written in docs/wiki so that they are reviewed
# like everything else, and this script makes the wiki exactly what that
# folder holds: a page changed or deleted there is changed or deleted here.
# Anything written in the wiki by hand is lost the next time it runs.
#
# The check: every [[link]] between pages names a page that exists. A wiki
# shows a link to a missing page as an invitation to write it, which is not
# what a typing mistake should turn into.
#
# The wiki's repository does not exist until its first page has been made in
# the browser (the repository's Wiki tab, "Create the first page"). That has
# to be done once by hand; what the page says does not matter.
set -euo pipefail

cd "$(git rev-parse --show-toplevel)"
pages=docs/wiki

if [[ $# -ne 1 ]]; then
  echo "usage: tools/publish-wiki.sh --check | <the wiki's git address>" >&2
  exit 2
fi

# A link is [[Page name]] or [[words shown|Page name]], and the page's file is
# its name with hyphens for spaces.
missing=0
while IFS= read -r found; do
  file="${found%%:*}"
  link="${found#*:}"
  link="${link#\[\[}"
  link="${link%\]\]}"
  page="${link##*|}"
  if [[ ! -f "$pages/${page// /-}.md" ]]; then
    echo "error: $file links to [[$page]], and there is no $pages/${page// /-}.md" >&2
    missing=1
  fi
done < <(grep -o '\[\[[^]]*\]\]' "$pages"/*.md || true)
if [[ ! -f "$pages/Home.md" ]]; then
  echo "error: there is no $pages/Home.md, the page a wiki opens on" >&2
  missing=1
fi
if [[ $missing -ne 0 ]]; then
  exit 1
fi
echo "The pages' links to each other are sound."

if [[ "$1" == "--check" ]]; then
  exit 0
fi

commit="$(git rev-parse --short HEAD)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

if ! git clone --quiet --depth 1 "$1" "$work/wiki"; then
  echo "error: the wiki could not be fetched from $1." >&2
  echo "If it has never had a page, make the first one in the browser: see the top of this script." >&2
  exit 1
fi

# Everything but git's own folder goes, and the pages are copied in. git then
# sees what was changed, added and deleted.
find "$work/wiki" -mindepth 1 -maxdepth 1 ! -name .git -exec rm -rf {} +
cp -R "$pages"/. "$work/wiki/"

cd "$work/wiki"
git add --all
if git diff --cached --quiet; then
  echo "The wiki already holds these pages."
  exit 0
fi
# The name and address GitHub gives its own Actions bot, so the wiki's history
# says the pages were copied by a workflow and not written by a person.
git -c user.name="github-actions[bot]" \
  -c user.email="41898282+github-actions[bot]@users.noreply.github.com" \
  -c commit.gpgsign=false \
  commit --quiet -m "Copy docs/wiki as of $commit"
git push --quiet origin HEAD
echo "Published docs/wiki as of $commit."
