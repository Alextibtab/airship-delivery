#!/usr/bin/env bash
# Applies the GitHub repository settings this project relies on.
#
# The settings live here so they are reviewed like code and can be reapplied.
# Running it again is safe. It needs `gh` logged in as someone who administers the
# repository. Pass OWNER/REPO to target a repository other than the current one.
set -euo pipefail

cd "$(git rev-parse --show-toplevel)"
repo="${1:-$(gh repo view --json nameWithOwner --jq .nameWithOwner)}"
echo "Applying settings to $repo"

echo "- merging: squash only, PR title and description as the commit, delete merged branches"
echo "- the wiki on (its pages are docs/wiki, copied there by wiki.yml), projects off"
gh api --silent -X PATCH "repos/$repo" \
  -F allow_squash_merge=true \
  -F allow_merge_commit=false \
  -F allow_rebase_merge=false \
  -f squash_merge_commit_title=PR_TITLE \
  -f squash_merge_commit_message=PR_BODY \
  -F delete_branch_on_merge=true \
  -F allow_update_branch=true \
  -F allow_auto_merge=true \
  -F has_wiki=true \
  -F has_projects=false

echo "- security: Dependabot alerts and fixes, private vulnerability reporting, secret scanning"
gh api --silent -X PUT "repos/$repo/vulnerability-alerts"
gh api --silent -X PUT "repos/$repo/automated-security-fixes"
gh api --silent -X PUT "repos/$repo/private-vulnerability-reporting"
gh api --silent -X PATCH "repos/$repo" --input - <<'JSON'
{
  "security_and_analysis": {
    "secret_scanning": { "status": "enabled" },
    "secret_scanning_push_protection": { "status": "enabled" }
  }
}
JSON

echo "- code scanning: CodeQL default setup"
if [[ "$(gh api "repos/$repo/code-scanning/default-setup" --jq .state)" != "configured" ]]; then
  gh api --silent -X PATCH "repos/$repo/code-scanning/default-setup" -f state=configured
fi

echo "- Actions: pinned SHAs only, read-only token, approval for outside contributors"
gh api --silent -X PUT "repos/$repo/actions/permissions" \
  -F enabled=true -f allowed_actions=all -F sha_pinning_required=true
gh api --silent -X PUT "repos/$repo/actions/permissions/workflow" \
  -f default_workflow_permissions=read -F can_approve_pull_request_reviews=false
gh api --silent -X PUT "repos/$repo/actions/permissions/fork-pr-contributor-approval" \
  -f approval_policy=all_external_contributors

# The token release-please uses (docs/RELEASING.md) is stored as a secret of this
# environment. Only workflows running on main may use the environment, so a
# workflow on another branch cannot read the token.
echo "- environment: release, usable from main only"
gh api --silent -X PUT "repos/$repo/environments/release" --input - <<'JSON'
{
  "deployment_branch_policy": { "protected_branches": false, "custom_branch_policies": true }
}
JSON
policies="repos/$repo/environments/release/deployment-branch-policies"
# The only rule allowed is "the branch main". Anything else, such as a branch
# added by hand or a tag rule that happens to be called main, is removed.
# The list is read once, every page of it, into a variable: if the request
# fails the script stops here, before anything is judged from a partial answer.
existing="$(gh api --paginate "$policies" \
  --jq '.branch_policies[] | "\(.id) \(.type) \(.name)"')"
has_main=false
while read -r id type name; do
  [[ -n "$id" ]] || continue
  if [[ "$type" == "branch" && "$name" == "main" ]]; then
    has_main=true
  else
    gh api --silent -X DELETE "$policies/$id"
  fi
done <<<"$existing"
if [[ "$has_main" == false ]]; then
  gh api --silent -X POST "$policies" -f name=main -f type=branch
fi

# Every file in .github/rulesets is one ruleset, matched to the repository's by
# its name: main.json protects the main branch, main-checks.json names the
# checks a pull request must pass before it is merged there, release-tags.json
# stops release tags (v*) from being moved or deleted once made, and
# release-tags-creation.json says who may make one.
#
# Each pair cannot be one ruleset. Whoever is let past a ruleset is let past
# every rule in it. The checks have a ruleset of their own so that the owner,
# as the repository's administrator, can be let past them and nothing else:
# on a pull request GitHub then offers "merge without waiting for requirements
# to be met". It is for one case. After a pull request of a stack is merged,
# main is merged into the next one's branch, which changes none of its files,
# and GitHub would have the same files tested again before the merge. The
# rules in main.json let nobody past: a change still needs a pull request, a
# squash merge and a history in one line. For the tags, nobody may be let past
# "never moved, never deleted".
# Making a tag is the one thing somebody must be allowed to do: the repository's
# administrators are, which in practice means the owner's personal token that
# release-please runs with (docs/RELEASING.md). The token GitHub gives to a
# workflow is not an administrator, so no workflow can make a release tag with
# it, whatever branch it runs from.
for ruleset in .github/rulesets/*.json; do
  name="$(jq -r .name "$ruleset")"
  echo "- ruleset: $name"
  id="$(gh api "repos/$repo/rulesets" --jq ".[] | select(.name == \"$name\") | .id")"
  if [[ -n "$id" ]]; then
    gh api --silent -X PUT "repos/$repo/rulesets/$id" --input "$ruleset"
  else
    gh api --silent -X POST "repos/$repo/rulesets" --input "$ruleset"
  fi
done

# Once a release is published, its files cannot be replaced or removed and its
# tag cannot be moved, by anyone, the owner included. A release published while
# this is on stays that way even if it is later turned off, and the name of its
# tag can never be used again, not even after the release is deleted. Drafts are
# not affected, which is why every workflow that publishes makes a draft,
# attaches the files and publishes last (docs/RELEASING.md).
#
# This comes last so that, if GitHub refuses it, everything above has still
# been applied. The answer is read back: the releases published before it says
# "true" are the ones that stay changeable.
echo "- releases: cannot be changed once published"
gh api --silent -X PUT "repos/$repo/immutable-releases"
if [[ "$(gh api "repos/$repo/immutable-releases" --jq .enabled)" != "true" ]]; then
  echo "error: GitHub accepted the request but does not report immutable releases as on" >&2
  exit 1
fi

echo "Done."
