# Builds and releases

Three kinds of build are published on the repository's Releases page. All of them are made by GitHub Actions; nothing is built or uploaded by hand.

| Kind | When | Where | For |
|---|---|---|---|
| Preview | Every merge to `main` | The `preview` pre-release, replaced each time | Trying the latest state of the game |
| Test build | When you start it, from any branch | A `test-<name>` pre-release | Trying a branch on another machine, or sending it to someone |
| Release | When you merge the release pull request | `vX.Y.Z` | Players |

Each holds two files: `airship-delivery-<label>-linux-x64.tar.gz` and `airship-delivery-<label>-windows-x64.zip`. Every pull request also has both attached to its CI run, under "Artifacts", for 14 days.

## Making a release

1. Merge pull requests as usual. After each merge, the `Release` workflow updates one standing pull request titled `chore(main): release X.Y.Z`. It contains the new version number (in `version.txt`) and the new section of `CHANGELOG.md`, both worked out from the titles of the pull requests merged since the last release. This is done by a tool called [release-please](https://github.com/googleapis/release-please).
2. When you want to release, read that pull request and merge it. That is the whole decision.
3. The `Release` workflow then tags the merge commit `vX.Y.Z`, creates a draft release with the changelog as its notes, builds and tests both platforms, attaches the packages and publishes the release. If the build fails the draft stays a draft: see "When a release build fails" below.

**How the version number is chosen.** From the pull request titles since the last release. The first release is 0.0.1, which is set as `initial-version` in `release-please-config.json`; without it release-please would start at 1.0.0. While the version is below 1.0.0, `fix:` and `feat:` both raise the last number (0.0.1 to 0.0.2) and a breaking change (`feat!:`) raises the middle one. Titles of other types (`docs:`, `ci:`, `chore:`) do not cause a release on their own. To choose a number yourself, such as 0.1.0 for the first public release, put this on a line of its own in the description of any pull request before merging it:

```text
Release-As: 0.1.0
```

**Release tags are permanent.** A ruleset stops tags beginning with `v` from being moved or deleted, so a published version always means the same commit. A bad release is followed by a new one, not replaced.

**When a release build fails.** The tag `vX.Y.Z` already exists by then, and the release is still a draft that players cannot see. What to do depends on why it failed:

- *Something outside the code* (a download timed out, a runner died): open the failed run and choose "Re-run failed jobs". Not "Re-run all jobs": that would run release-please again, which has already done its part and would report nothing to release, so the build would be skipped.
- *The code is broken*: a re-run builds the same commit again, so it cannot help, and the tag cannot be moved. Delete the draft release (the tag stays, and nothing points at it), merge a `fix:` pull request, then merge the release pull request that follows. The broken version number is simply skipped.

## Preview builds

Nothing to do: the `Preview` workflow runs on every merge. It is also what builds and tests `main`, so a red `Preview` run means `main` is broken. The preview only moves forwards: starting an old run again does not put an older build back. The release is updated where it stands, one file at a time, so the links never go away for more than the moment a file is being replaced. If the last job of a `Preview` run ("Publish the preview") fails part way, the two files may be from different builds; open the run and choose "Re-run failed jobs", or merge the next pull request. The download links do not change:

```text
https://github.com/Alextibtab/airship-delivery/releases/download/preview/airship-delivery-preview-linux-x64.tar.gz
https://github.com/Alextibtab/airship-delivery/releases/download/preview/airship-delivery-preview-windows-x64.zip
```

**If `git fetch` or `git pull` starts failing with "would clobber existing tag".** The preview is attached to a Git tag called `preview`, and that tag moves to the newest commit on every merge. Git normally leaves a tag it already has alone, so most clones never notice. A clone set up to fetch every tag (`fetch.pruneTags` in your Git settings, or `git fetch --tags`) tries to update it, refuses because tags are not supposed to move, and reports the whole fetch as failed:

```text
 ! [rejected]        preview    -> preview  (would clobber existing tag)
```

Run this once in the clone. It tells Git that this one tag is allowed to move; the release tags (`v0.1.0` and so on) are still treated as permanent:

```sh
git config --add remote.origin.fetch '+refs/tags/preview:refs/tags/preview'
```

`origin` there is the name of the remote that has the tag, as it is in an ordinary clone of this repository. To take the setting out again:

```sh
git config --unset --fixed-value remote.origin.fetch '+refs/tags/preview:refs/tags/preview'
```

If you work from a fork you have two remotes, and one rule covers them: the setting goes on every remote that has a `preview` tag and on none that has not, with that remote's name in place of `origin` in both commands above. The remote that points here (often called `upstream`) has the tag. A fork has it if the tags were copied when it was made, or if it publishes previews of its own; `git ls-remote --tags origin preview` prints a line if so. On a remote without the tag the setting does harm: every fetch from it fails with "couldn't find remote ref refs/tags/preview". When both remotes have the tag, your own `preview` is whichever was fetched last.

A test build that is run again under the same name moves its `test-<name>` tag in the same way. If that gets in the way, add `'+refs/tags/test-*:refs/tags/test-*'` too.

## Test builds

On GitHub: Actions, `Test build`, "Run workflow", pick the branch and type a short name. Or from a terminal:

```sh
gh workflow run test-build.yml --ref my-branch -f name=wind-tuning
```

The result is the pre-release `test-wind-tuning`. Running it again with the same name replaces it. Delete it when it is no longer needed:

```sh
gh release delete test-wind-tuning --cleanup-tag --yes
```

## One-time set-up: the release token

The `Release` workflow needs a personal access token, stored as the secret `RELEASE_PLEASE_TOKEN` of the `release` environment. Without it the workflow prints a warning and does nothing else; previews and test builds work regardless.

The reason: GitHub does not start workflows for pull requests that a workflow opens with its own built-in token. The release pull request would then never get its CI checks, and the rules on `main` would refuse to merge it. A pull request opened with your token is treated like one you opened yourself.

1. On GitHub: your avatar, Settings, Developer settings, Personal access tokens, Fine-grained tokens, "Generate new token".
2. Repository access: "Only select repositories", then this repository.
3. Repository permissions: **Contents: Read and write** and **Pull requests: Read and write**. Nothing else.
4. Choose an expiry (a year at most) and note the date; the workflow starts failing when the token expires, and the fix is a new token.
5. In the repository: Settings, Environments, `release`, "Add environment secret", named `RELEASE_PLEASE_TOKEN`. Not under "Secrets and variables": a repository secret can be read by a workflow on any branch.

**Do this after `tools/github-settings.sh` has been run**, and check two things first: Settings, Environments, `release` lists `main` as its only deployment branch, and Settings, Rules shows "Release tags are permanent" as active. The `Release` workflow checks the second itself and stops with an error if it is missing. The first keeps the token away from other branches; the second must be in force before the first `v` tag is made.

**What the token can do, and what to do if it leaks.** It acts as you, in this repository only: it can push branches, open and merge pull requests that pass their checks, create tags, and change the files attached to a release. It cannot push to `main` directly or move a `v` tag. The environment stops a workflow on another branch from reading it, but not someone who administers the repository, who could change the environment's rules. If you ever suspect it has been copied, delete it under your avatar, Settings, Developer settings, Personal access tokens (it stops working at once). Then make a new one as above and put it in the same place: Settings, Environments, `release`, edit `RELEASE_PLEASE_TOKEN`. Until the secret holds the new token the `Release` workflow fails. The same goes for a token that has expired.

## How the workflows fit together

`ci.yml` does all building, testing and packaging. On a pull request it runs by itself. `preview.yml`, `test-build.yml` and `release.yml` each call it and then add one small job that publishes the two packages it produced. So every published build has passed exactly the checks a pull request must pass.

**Which toolchain builds the packages.** The Linux jobs run inside a container image built from `.github/ci/Dockerfile` and stored in the repository's package registry under a tag made from a hash of that file. Any run on a branch of this repository can publish under that tag, which is what lets a pull request that changes the Dockerfile test itself. `Preview` and `Release` therefore do not trust the tag. They build the image themselves on every run, from the Dockerfile of the commit being built, and use it by its *digest* (a hash of the image's contents), which cannot be made to point at anything else. That adds about two minutes to each `Preview` and `Release` run. The Dockerfile installs from a dated snapshot of the package archive, so each of those builds gets the same compiler.

`tools/package.sh <preset> [label]` makes and checks a package locally; see `README.md`.
