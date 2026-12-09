# Builds and releases

Three kinds of build are published on the repository's Releases page. All of them are made by GitHub Actions; nothing is built or uploaded by hand.

| Kind | When | Where | For |
|---|---|---|---|
| Preview | Every merge to `main` | A `preview-<number>` pre-release; the newest five are kept | Trying the latest state of the game |
| Test build | When you start it, from any branch | A `test-<name>-<number>` pre-release | Trying a branch on another machine, or sending it to someone |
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

**Only you, or the release token, can make a release tag.** A ruleset lets nobody but the repository's administrators create a tag beginning with `v`. The release token (below) acts as you, so release-please can; the token GitHub hands to a workflow cannot, whichever branch the workflow runs from. Without this, anything able to write to the repository could put `vX.Y.Z` on a commit of its choosing before release-please got there, and the tag could never be corrected.

**A published release cannot be changed.** Two things see to that. A second ruleset stops tags beginning with `v` from being moved or deleted from the moment they are made, and nobody is let past that one. And GitHub's "immutable releases" setting is turned on for the repository by `tools/github-settings.sh`: once any release is published with it on, its files cannot be replaced or removed and its tag cannot be moved, by anyone, you included. So a published version always means the same commit and the same two files. A bad release is followed by a new one, not repaired.

What can still be done to a published release: its title and notes can be edited, and it can be deleted. Whether its tag can then be deleted depends on the tag: a preview's or a test build's can, and a `v` tag cannot, because the ruleset forbids it. Either way the name of the tag can never be used again. The setting covers only what is published while it is on. It was turned on in December 2026, by running that script after the change that added it was merged, so `v0.0.1`, `v0.0.2` and the previews published up to then are not covered; those previews are deleted as newer ones arrive. `gh api repos/Alextibtab/airship-delivery/immutable-releases --jq .enabled` says whether it is on, and a release's page shows "Immutable" under its title when it is covered.

**When a release build fails.** The tag `vX.Y.Z` already exists by then, and the release is still a draft that players cannot see. What to do depends on why it failed:

- *Something outside the code* (a download timed out, a runner died): open the failed run and choose "Re-run failed jobs". Not "Re-run all jobs": that would run release-please again, which has already done its part and would report nothing to release, so the build would be skipped.
- *The code is broken*: a re-run builds the same commit again, so it cannot help, and the tag cannot be moved. Delete the draft release (the tag stays, and nothing points at it), merge a `fix:` pull request, then merge the release pull request that follows. The broken version number is simply skipped.

**If a release is not tagged.** After a release pull request is merged, the `Release` run fails in the job "Check the release tag", and nothing is built or published. release-please carries on when it cannot make the tag, so this job looks for the tag before the build starts. Its error says which of two things happened.

- **There is no tag.** The rule about who may make release tags refused the release token. Make the tag yourself with the two commands the error gives (`git tag vX.Y.Z <commit>` and `git push origin vX.Y.Z`), then open the failed run and choose "Re-run failed jobs": the check passes, the build runs and the draft release that is already waiting is published. If your own push is refused as well, set the ruleset "Release tags are made by an administrator only" to "Disabled" under Settings, Rules, Rulesets, push, and set it back to "Active". Every later `Release` run warns for as long as it is left disabled. Either way it means the rule needs another way of letting release-please through, so note it in an issue. Each `Release` run says beforehand, in the step "Check who may create release tags", whether GitHub reports that the token would be let past.
- **The tag is on another commit.** Something other than release-please made it, and it cannot be moved. Do not publish that version. Delete its draft release, find out what made the tag, and release the next version number instead.

## Preview builds

Nothing to do: the `Preview` workflow runs on every merge. It is also what builds and tests `main`, so a red `Preview` run means `main` is broken.

Each merge is published as a pre-release of its own, `preview-<number>`. The number is the run's number in the `Preview` workflow, so it only goes up. The newest five are kept; older ones are deleted, tag included. The newest preview is the one with the highest number on the [Releases page](https://github.com/Alextibtab/airship-delivery/releases), where each is titled "Preview build" and its number. It is not always the first pre-release listed: a test build is a pre-release too, and a newer one comes before it. There is no download link that stays the same from one preview to the next.

A preview is never changed once it is out. It is made as a draft, which only people who can push to the repository can see; the two files are attached to the draft; then it is published. So if the last job of a run ("Publish the preview") fails part way, nothing half-made is visible: open the run and choose "Re-run failed jobs", or merge the next pull request. Starting an old run again does not publish an older build as the newest.

Previews work this way because a published release cannot be changed (see "Making a release" above): one `preview` release that was updated on every merge, which is how it used to be, is not possible.

**If your clone has a `preview` tag.** Until December 2026 there was a single `preview` release, updated on every merge, whose tag moved each time. Both are gone. A clone that fetched that tag still has it. And a clone that was given the setting this page used to recommend for it now fails every fetch with "couldn't find remote ref refs/tags/preview". Remove both. Run the first command once for every remote that was given the setting, with that remote's name in place of `origin` (`git config --get-regexp 'remote\..*\.fetch'` lists them), and the second once:

```sh
git config --unset --fixed-value remote.origin.fetch '+refs/tags/preview:refs/tags/preview'
git tag -d preview
```

Neither changes anything if there is nothing for it to remove: the first then prints nothing, and the second says that the tag was not found.

## Test builds

On GitHub: Actions, `Test build`, "Run workflow", pick the branch and type a short name. Or from a terminal:

```sh
gh workflow run test-build.yml --ref my-branch -f name=wind-tuning
```

The result is a pre-release named after your name for it and the run's number, such as `test-wind-tuning-12`; the run's page shows which. Running the workflow again with the same name publishes another and leaves the first as it was. Delete each one when it is no longer needed:

```sh
gh release delete test-wind-tuning-12 --cleanup-tag --yes
```

## One-time set-up: the release token

The `Release` workflow needs a personal access token, stored as the secret `RELEASE_PLEASE_TOKEN` of the `release` environment. Without it the workflow prints a warning and does nothing else; previews and test builds work regardless.

The reason: GitHub does not start workflows for pull requests that a workflow opens with its own built-in token. The release pull request would then never get its CI checks, and the rules on `main` would refuse to merge it. A pull request opened with your token is treated like one you opened yourself.

1. On GitHub: your avatar, Settings, Developer settings, Personal access tokens, Fine-grained tokens, "Generate new token".
2. Repository access: "Only select repositories", then this repository.
3. Repository permissions: **Contents: Read and write** and **Pull requests: Read and write**. Nothing else.
4. Choose an expiry (a year at most) and note the date; the workflow starts failing when the token expires, and the fix is a new token.
5. In the repository: Settings, Environments, `release`, "Add environment secret", named `RELEASE_PLEASE_TOKEN`. Not under "Secrets and variables": a repository secret can be read by a workflow on any branch.

**Do this after `tools/github-settings.sh` has been run**, and check two things first: Settings, Environments, `release` lists `main` as its only deployment branch, and Settings, Rules shows "Release tags are permanent" and "Release tags are made by an administrator only" as active. The `Release` workflow checks the rulesets itself, but only "Release tags are permanent" stops it with an error when missing. For the other it prints a warning and carries on, so a `Release` run that passed does not show that making tags is restricted; look at the run's warnings, or at Settings, Rules. The first keeps the token away from other branches; the second must be in force before the first `v` tag is made.

**What the token can do, and what to do if it leaks.** It acts as you, in this repository only: it can push branches, open and merge pull requests that pass their checks, create tags, and change the files attached to a release. It cannot push to `main` directly or move a `v` tag. The environment stops a workflow on another branch from reading it, but not someone who administers the repository, who could change the environment's rules. If you ever suspect it has been copied, delete it under your avatar, Settings, Developer settings, Personal access tokens (it stops working at once). Then make a new one as above and put it in the same place: Settings, Environments, `release`, edit `RELEASE_PLEASE_TOKEN`. Until the secret holds the new token the `Release` workflow fails. The same goes for a token that has expired.

## How the workflows fit together

`ci.yml` does all building, testing and packaging. On a pull request it runs by itself. `preview.yml`, `test-build.yml` and `release.yml` each call it and then add one small job that publishes the two packages it produced. So every published build has passed exactly the checks a pull request must pass.

**Which toolchain builds the packages.** The Linux jobs run inside a container image built from `.github/ci/Dockerfile` and stored in the repository's package registry under a tag made from a hash of that file. Any run on a branch of this repository can publish under that tag, which is what lets a pull request that changes the Dockerfile test itself. `Preview` and `Release` therefore do not trust the tag. They build the image themselves on every run, from the Dockerfile of the commit being built, and use it by its *digest* (a hash of the image's contents), which cannot be made to point at anything else. That adds about two minutes to each `Preview` and `Release` run. The Dockerfile installs from a dated snapshot of the package archive, so each of those builds gets the same compiler.

`tools/package.sh <preset> [label]` makes and checks a package locally; see `README.md`.
