# Builds and releases

All three kinds are made by GitHub Actions and published on the Releases page.

| Kind | When | Where |
|---|---|---|
| Preview | Every merge to `main` | A `preview-<number>` pre-release; the newest five are kept |
| Test build | When you start it, from any branch | A `test-<name>-<number>` pre-release |
| Release | When you merge the release pull request | `vX.Y.Z` |

Each holds `airship-delivery-<label>-linux-x64.tar.gz` and `airship-delivery-<label>-windows-x64.zip`. Every pull request also has both attached to its CI run, under "Artifacts", for 14 days.

## Making a release

1. After each merge the `Release` workflow updates one standing pull request, `chore(main): release X.Y.Z`, with the version (`version.txt`) and the new section of `CHANGELOG.md`, worked out from the merged pull requests' titles by [release-please](https://github.com/googleapis/release-please).
2. Merge it when you want to release.
3. The workflow tags the merge commit, makes a draft release, builds and tests both platforms, attaches the packages and publishes.

**The version number.** Below 1.0.0, `fix:` and `feat:` both raise the last number and a breaking change (`feat!:`) the middle one. `docs:`, `ci:` and `chore:` do not cause a release on their own. To choose a number yourself, put `Release-As: 0.1.0` on a line of its own in the description of any pull request before merging it.

**A published release cannot be changed.** Tags beginning with `v` cannot be moved or deleted, only an administrator (or the release token, which acts as you) can make one, and GitHub's "immutable releases" is on, so a release's files cannot be replaced by anyone. A bad release is followed by a new one, not repaired. A tag's name can never be used again.

## When it goes wrong

**The release build fails.** The tag exists and the release is still a draft.

- *Something outside the code* (a download timed out, a runner died): "Re-run failed jobs". Not "Re-run all jobs", which would run release-please again, find nothing to release and skip the build.
- *The code is broken*: delete the draft release, merge a `fix:`, then merge the release pull request that follows. The broken number is skipped.

**The job "Check the release tag" fails.** Its error says which:

- *There is no tag.* The ruleset refused the release token. Make the tag with the two commands the error gives, then "Re-run failed jobs". If your own push is refused too, disable the ruleset "Release tags are made by an administrator only", push, and enable it again. Note it in an issue.
- *The tag is on another commit.* Something else made it. Do not publish that version: delete its draft and release the next number.

**A preview's last job fails.** Nothing half-made is visible, since a preview is a draft until its files are attached. "Re-run failed jobs", or merge the next pull request.

## Previews

The `Preview` workflow is also what builds and tests `main`, so a red run means `main` is broken. The newest preview is the one with the highest number; there is no download link that stays the same from one to the next.

## Test builds

Actions, `Test build`, "Run workflow", or:

```sh
gh workflow run test-build.yml --ref my-branch -f name=wind-tuning
gh release delete test-wind-tuning-12 --cleanup-tag --yes   # when done with it
```

## The release token

The `Release` workflow needs a personal access token, the secret `RELEASE_PLEASE_TOKEN` of the `release` environment. GitHub does not start workflows for pull requests opened with a workflow's own token, so the release pull request would never get its checks. Without the token the workflow warns and does nothing; previews and test builds work regardless.

The token expires (a year at most). To make a new one:

1. Your avatar, Settings, Developer settings, Personal access tokens, Fine-grained tokens, "Generate new token".
2. "Only select repositories": this one.
3. **Contents: Read and write** and **Pull requests: Read and write**. Nothing else.
4. In the repository: Settings, Environments, `release`, set `RELEASE_PLEASE_TOKEN`. Not under "Secrets and variables": a repository secret can be read by a workflow on any branch.

It acts as you in this repository: it can push branches, open and merge pull requests that pass their checks, and create tags. It cannot push to `main` or move a `v` tag. If it may have leaked, delete it (it stops working at once) and make another.

## How the workflows fit together

`ci.yml` does all building, testing and packaging. `preview.yml`, `test-build.yml` and `release.yml` each call it and add one job that publishes, so every published build has passed the checks a pull request must pass.

The CI image is stored under a tag made from the Dockerfile's hash, and any branch of this repository can publish under that tag. So `Preview` and `Release` do not trust it: they build the image themselves from the commit's Dockerfile and use it by its digest. That adds about two minutes to each.

`tools/package.sh <preset> [label]` makes and checks a package locally.
