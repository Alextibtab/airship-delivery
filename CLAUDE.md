# Airship Delivery

A 3D airship cargo-delivery game in C++26 and Vulkan. The full plan, including milestones and the reasons behind the choices below, is in `docs/PLAN.md`. Read the relevant section before starting a milestone.

## Process

- All changes reach `main` through a pull request. Never push to `main` and never merge a PR; the repository owner reviews and merges.
- Branch names: `feat/…`, `fix/…`, `chore/…`, `docs/…`.
- One idea per PR, aiming for under about 400 changed lines. Split larger work into several PRs.
- PR titles follow Conventional Commits, for example `feat(sim): add wind field`. The title becomes the squash commit and feeds the changelog.
- Open PRs as drafts, wait for CI to pass, then mark them ready. Claude reviews a PR each time it is marked ready (`.github/workflows/claude-review.yml`), except dependabot's, the release PR and PRs from forks. CodeRabbit reviews one PR an hour and only when asked with an `@coderabbitai review` comment, so ask it for the PRs `docs/PLAN.md` ("Reviews") lists, and whenever the owner asks.
- Each PR closes a GitHub issue (`Closes #N` in the description), and issues belong to the milestones in `docs/PLAN.md`.
- The wiki's pages are the files under `docs/wiki`. Change them there, in a pull request; never in the wiki, which is overwritten from them. They say how things are for a newcomer and link to `docs/notes` for the detail; keep them short, and do not write the draft game in `docs/PLAN.md` up as decided.
- Repository settings are changed by editing `tools/github-settings.sh` or a file under `.github/rulesets/` in a PR and running the script, not by hand.
- Every PR description says what changed, why, how it was tested, and has a "what to look at" note naming the two or three places where the real decisions are. Visual changes include a screenshot.
- Answer or fix every review comment, Claude's and CodeRabbit's alike, and say which ones were declined and why.
- The owner wants to follow the code. The first time a Vulkan or C++26 technique appears, explain it in a comment or a note under `docs/`.

## Build

See `README.md` for the commands. To run the game or see what it draws, follow the `run` skill: never open a game window on the owner's desktop; `tools/screenshot.sh` runs it out of sight and saves a picture. The compiler and package toolchain are chosen in `CMakePresets.json`, never in `CMakeLists.txt`.

## Code conventions

- C++26, Clang with libstdc++ on Linux, MSVC on Windows. Do not use contracts or static reflection; Clang does not support them yet.
- Code must build with both compilers. MSVC implements less of C++26 than Clang; if the `Windows (release)` job rejects a feature, do without it and do not add compiler-specific branches.
- Everything is a named module. The standard library is only ever `import std;`.
- A third-party header is included in exactly one module's global module fragment and re-exported through a thin wrapper. No other file includes it. Catch2 in test files is the one exception, and there the includes go before any import. If a third-party header has to be handed functions of ours before it is read (stb_image's memory functions), they go in one private header next to the module, included only by that file, just before the third-party header.
- Module names are `airship.<area>`, partitions are `airship.<area>:<part>`, and the namespace mirrors the module: `airship::<area>`.
- One CMake library target per module, with explicit file lists in `FILE_SET CXX_MODULES`. No globbing.
- `airship.sim`, `airship.game` and `airship.terrain` never import `airship.gfx`, `airship.platform` or `airship.ui`. They must run headless.
- Naming: `CamelCase` types, `snake_case` functions and variables, `m_` prefix on private members.
- Formatting is `clang-format` for C++ and `gersemi` for CMake. Run `tools/format.sh` before committing; CI runs `tools/format.sh --check`.
- GitHub Actions are pinned to a full commit SHA with the version in a trailing comment. The repository rejects unpinned actions.
- New simulation or game logic comes with Catch2 tests under `tests/<area>/`.

## Assets

Every third-party asset is recorded in `assets/CREDITS.md` with its source, author and licence when it is added. The repository is public, so nothing that cannot be redistributed may be committed.
