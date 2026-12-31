# Airship Delivery — Project Plan

Working title. Draft 2, 2026-12-14: the game's design is marked as undecided and the milestones are reordered (see below). On 2026-12-23 the owner set what follows the sky: clouds, the sea, and islands made from noise (M3 and M3b in section 6). Draft 1 was 2026-12-05, with the first decisions recorded the same day: the repository is public, there is no licence file for now (changed on 2026-12-09: the MIT licence), and Windows and Linux are both built from the first milestone.

Items marked **(decide)** are yours to choose; each has a recommendation, and they are collected in [section 9](#9-open-decisions-and-your-to-do-list).

**What is decided and what is not (2026-12-14).** The technology, the architecture, the way of working and the CI in sections 2 to 5 are decided and in use. The game itself is not. The pitch, the core loop, the flight model, the world and the art direction in sections 1 and 7 were written by Claude when this plan was drafted, to have something to plan against, and the owner has not chosen them. They are kept as one possible direction and marked **(draft)**. Until the owner decides otherwise:

- nothing is built that only that game would need;
- the milestones in section 6 put first what any game needs, so that the direction stays open;
- a piece of work that would settle a question of game design by the way (a model's look, how a camera follows, what a unit of the world is) says so in its pull request.

---

## 1. The game (draft)

Not decided: see the note at the top. This section describes one game that could be made with what is being built. It is here to be argued with.

**Pitch.** You fly a small cargo airship around an island archipelago, taking delivery contracts between ports. The skill is in reading the wind and loading the ship sensibly: a heavy hold climbs slowly, a headwind burns fuel, and a fragile crate does not forgive a hard docking.

**Core loop (about 5–10 minutes per cycle).**

1. Dock at a port and pick contracts from the board (destination, payout, deadline, cargo traits).
2. Load cargo. Weight and volume are limited, and weight changes how the ship handles.
3. Plan a route on the map using the wind forecast, then fly it.
4. Dock, or airdrop by parachute where there is no dock, and get paid.
5. Spend on fuel, repairs and upgrades; new islands and contract types unlock.

**Pillars.**

- *Flight feels good on its own.* Buoyancy, momentum and wind make simply flying around pleasant. This is prototyped first, in greybox, before any content.
- *A readable world.* A handful of distinct, hand-placed islands you learn by sight, rather than an endless procedural sea. (On 2026-12-23 the owner asked for a basic generator that makes an island's base from noise, and would like to finish generated islands by hand later. That is M3b in section 6; how many islands there are and what is on them is still open.)
- *Small and finishable.* Every milestone ends in something playable.

**Flight model (arcade, not simulation).** Controls are throttle, rudder (yaw) and climb/descend (ballast and elevator combined). Forces are buoyant lift against total weight (hull, cargo, fuel), propeller thrust, high drag, and a wind field made of a prevailing wind plus local gusts and updrafts near islands. It runs at a fixed 60 Hz step, independent of rendering, so it is deterministic and unit-testable.

**Cargo traits** give contracts variety without new systems: *heavy*, *fragile* (impact limit), *perishable* (timer), *airdrop* (no dock at destination).

**Out of scope for 0.1.** Multiplayer, combat, walking around on foot, procedural infinite worlds, story and dialogue systems, modding.

**Version 0.1 ("vertical slice") is done when:** one airship, 4–5 islands with 3 ports, wind, contracts with at least three cargo traits, money, one upgrade track, fuel, a HUD and map, save/load, sound, and a packaged Linux and Windows build.

---

## 2. Technology

Everything in the "verified" column was built and run on your machine today (Arch, RTX 4090, Vulkan 1.4 driver).

| Area | Choice | Notes |
|---|---|---|
| Language | C++26, named modules, `import std;` | Verified: Clang 23.1.5 + libstdc++ 16, Clang + libc++, and GCC 16.2 all build a partitioned-module test with `import std`. |
| Compiler | Clang 23 + libstdc++ 16 on Linux **(decide)** | This is what your existing projects already use (Arch's Clang defaults to libstdc++). See the comparison below. |
| Build | CMake 4.5 + Ninja + presets | `import std` is no longer experimental in 4.5, so the UUID line in your older projects goes away. |
| Packages | vcpkg manifest mode, pinned baseline | Same as your existing projects. |
| Window, input, gamepad | SDL3 | Decided. Your earlier projects use GLFW; SDL3 adds gamepad mapping, rumble, audio devices and better Wayland and Steam Deck behaviour, which a flying game wants. |
| Graphics API | Vulkan 1.4 via the Vulkan-Hpp module (`import vulkan;`, `vk::raii`) | Verified: builds from vcpkg's `vulkan-headers` 1.4.363 and enumerates the GPU. The module is still marked experimental upstream. |
| GPU memory | Vulkan Memory Allocator | From vcpkg. One allocator per device; `docs/notes/vulkan.md` ("GPU memory") explains it. |
| Shaders | Slang, compiled to SPIR-V at build time | Matches the current Khronos tutorial your `cxx-vulkan-template` follows. `slangc` is not installed system-wide (Arch's `slang` package is an unrelated library), so it comes from vcpkg's `shader-slang`, as a host tool. The package is large (about 500 MB in vcpkg's cache, most of it debug symbols for the compiler). `docs/notes/shaders.md` explains the build step. |
| Math | GLM | Ships its own module interface, built by `cmake/GlmModule.cmake`. The coordinate and depth conventions are in `docs/notes/maths.md`. |
| Tools and debug UI | Dear ImGui 1.93, docking branch, SDL3 + Vulkan backends | Also the first HUD; a proper game UI comes later. Built from a pinned download (`cmake/ImGui.cmake`), not vcpkg, whose port would make the game link the Vulkan loader. |
| Entities | EnTT | Small entity counts, so this is for structure rather than speed. |
| Physics | Custom flight model; Jolt for collision from M4 | Jolt is not needed until ships can hit islands and cargo can shift. |
| Models | glTF 2.0 through fastgltf | Textures start as PNG via stb_image, move to KTX2 later. |
| Audio | miniaudio | Single-file, has 3D spatialisation. |
| Tests | Catch2 v3 + CTest | Test files `#include` Catch2 and `import` our modules. |
| Profiling | Tracy | From M2, with the GPU timers. |

**Which standard library.** I probed C++26 support on your machine:

| | Clang 23 + libstdc++ 16 | Clang 23 + libc++ 23 | GCC 16 |
|---|---|---|---|
| `import std`, partitions, pack indexing, `#embed`, `flat_map`, `mdspan` | yes | yes | yes |
| `std::inplace_vector`, `std::function_ref` | yes | no | yes |
| Contracts (`pre`/`post`) | no | no | yes |
| Static reflection (`^^T`, `<meta>`) | no | no | yes |
| Works with vcpkg's default Linux triplet | yes | no, needs a custom triplet | yes |
| clangd, clang-tidy, clang-format understand the code | yes | yes | not for contracts or reflection |

Recommendation: Clang + libstdc++. It has the wider C++26 library, and vcpkg's dependencies (built with GCC by default) link against it without extra work. The cost is that CI needs libstdc++ 16, which the stock Ubuntu runners do not have, so CI runs inside a pinned container image (section 5). Contracts and reflection stay off the table until Clang has them, because losing clangd and clang-tidy is not worth it.

**Two things that differ from your existing CMake projects, and why.**

1. *No compiler set inside `CMakeLists.txt`.* The compiler and vcpkg toolchain live in `CMakePresets.json`, so CI and Windows can choose differently without editing the build.
2. *One library target per module, with explicit file lists, instead of one executable with a glob.* This gives real dependency boundaries (the simulation cannot accidentally import the renderer) and makes each module testable alone.

**Rule for third-party headers.** Each C or header-only library is included in exactly one module's global module fragment and re-exported through a thin wrapper. No other file uses `#include` for it. The standard library is only ever `import std;`.

---

## 3. Architecture

```
airship.core       types, logging, assertions, time, handles
airship.platform   window, input, gamepad, paths            (wraps SDL3)
airship.gfx        device, swapchain, frame graph, passes   (wraps Vulkan, VMA)
airship.assets     glTF, textures, shader blobs, registry
airship.scene      components, transforms, camera           (wraps EnTT)
airship.sim        flight model, wind, cargo physics        (no graphics imports)
airship.terrain    the ground as heights made from noise    (no graphics imports)
airship.game       contracts, economy, ports, progression, save
airship.audio      (wraps miniaudio)
airship.ui         ImGui integration, debug panels, HUD
airship.demo       test scenes: what is drawn, the camera, the light
app/               the executable: main loop and wiring
tools/             asset cooker and other command-line tools
tests/             one test executable per module
```

`airship.sim` and `airship.game` are described by the draft game of section 1. Their place in the structure is decided; what goes in them is not.

The important boundary: `sim`, `game` and `terrain` never import `gfx`, `platform` or `ui`. They can run headless, which is what makes real unit tests possible in CI without a GPU.

**Frame structure.** Input, then zero or more fixed 60 Hz simulation steps, then an interpolated render.

**Renderer, in the order it gets built.** Dynamic rendering, forward shading and one sun light are done (M1). Then, as in section 6: several frames in flight, offscreen passes, an HDR target with tone mapping, physically based materials, shadows and smooth edges (M2), then sky, atmosphere and clouds (M3; your `clouds` project is a head start), then the sea and islands made from noise (M3b). Instanced props and anything else particular to a world wait for the game to be chosen.

**Repository layout.**

```
CMakeLists.txt  CMakePresets.json  vcpkg.json  vcpkg-configuration.json
cmake/          Warnings, Sanitizers, CompileShaders, VulkanModule
src/<module>/   *.cppm interfaces and *.cpp implementations
app/  shaders/  assets/  tests/  tools/  docs/
.github/        workflows, PR template, issue templates
.claude/        project skills and settings
CLAUDE.md       conventions for me to follow in every session
```

---

## 4. How we work

**Branching.** Trunk-based. `main` is protected and always builds. Work happens on short-lived branches named `feat/…`, `fix/…`, `chore/…`, `docs/…`.

**Pull requests.**

- One idea per PR, aiming for under roughly 400 changed lines so you can actually read it. Larger features are split into a chain of PRs.
- The PR title follows Conventional Commits (`feat(sim): add wind field`). It becomes the squash commit and feeds the changelog.
- The PR description uses a template: what changed, why, how it was tested, and a screenshot or clip for anything visual.
- I open the PR. Claude reviews it, and CodeRabbit too when it is asked (section 5, "Reviews"). I answer or fix their comments. **You review and merge; I never merge.**
- Each PR links to a GitHub issue, and issues are grouped into the milestones in section 6.

**Because you want to follow the code,** every PR description also carries a short "what to look at" note pointing to the two or three places where the real decisions are, and new Vulkan or C++26 techniques get a comment or a `docs/` note the first time they appear.

**Definition of done for a PR.** Builds on Linux and Windows, tests pass, formatting clean, no new validation-layer messages, new simulation or game logic has tests, visual changes have a screenshot.

**Local workflow.** `cmake --workflow --preset dev` configures, builds and tests. A git pre-commit hook checks the formatting of what is staged, so CI never fails on formatting; enable it once per clone with `git config core.hooksPath tools/hooks`.

**Claude Code setup.**

- Installed today from the official marketplace: `clangd-lsp` (go-to-definition and diagnostics in C++) and `coderabbit` (local CodeRabbit review before a PR). The clangd plugin's file-type list covers `.cpp` and `.hpp` but not `.cppm`, and Claude Code has no project setting that extends a plugin's list. So the repository carries a one-file plugin of its own, `clangd-modules` under `tools/claude-plugins/`, which runs clangd for `.cppm` files. It is installed once per clone; the commands are in `README.md`.
- Looked for and found nothing trustworthy: there are no official skills for CMake, Vulkan or shaders, and the community ones could not be vetted, so I am not installing any. Blender has an official MCP connector if you later want me to drive Blender interactively; the headless scripts in section 7 do not need it.
- Already built in and used here: `/code-review`, `/security-review`, `/simplify`, `/ship` and `/steward` (the last two are yours to type; they push, open the PR and watch CI and review comments).
- Project skills under `.claude/skills/`: `run` (build, run, and capture a screenshot so I can see my own changes, without opening a window on your desktop), `new-module` (scaffold a module plus test target) and `shader` (compile and validate one Slang file, and see which GPU features it needs).
- `tools/screenshot.sh` is what the `run` skill uses to see the game: it builds the working tree in the CI image and runs the render smoke test there, in a display that exists only in memory.
- `CLAUDE.md` records the conventions in this plan so they hold across sessions.

---

## 5. CI/CD and review

Facts in this section were checked against the tools' own documentation on 2026-12-05. Anything not confirmed is marked *unverified* and gets proven in M0.

### Repository settings

Applied by `tools/github-settings.sh`, with the rulesets in `.github/rulesets/`, so the settings are reviewed like code and can be reapplied:

- Squash merge only, PR title becomes the commit message, branches deleted on merge.
- The wiki is on, since 2026-12-22, for a short way in for a newcomer. Its pages are the files under `docs/wiki` and are changed there, by pull request; `wiki.yml` copies them to the wiki, and anything written in the wiki by hand is overwritten the next time. GitHub's setting "Restrict editing to collaborators only" stays ticked; it has no place in the settings script, because GitHub offers no way to set it but the browser.
- A ruleset on release tags (`v*`): once made they cannot be moved or deleted.
- A second ruleset on release tags: only a repository administrator can make one, which lets the release token through and no workflow's own token.
- A ruleset on `main`: changes only through PRs, linear history, no force pushes or deletion. Zero required approvals, since you are the only human; you still do the merging. Nobody is let past it.
- A second ruleset on `main`: the checks a pull request must pass before it is merged. You, as the repository's administrator, are let past this one, since 2026-12-23: the pull request's page offers you "merge without waiting for requirements to be met". It is meant for one case. After one pull request of a stack is squash-merged, I merge `main` into the next one's branch and check that this changed none of its files; GitHub still wants a full run on the new commit, 15 to 25 minutes for an answer already known. When I have said the files are unchanged, you can merge without waiting. For anything else, wait for the checks: nothing but your own care stops the box being ticked on a pull request whose checks are failing.
- Dependabot keeps GitHub Actions versions current. Actions are pinned by commit SHA.

### Workflows

| Workflow | Runs on | What it does |
|---|---|---|
| `ci.yml` | Every PR, and called by the three workflows below | The jobs listed below. All blocking jobs are required checks. The publishing workflows call it as their build step, so a published build has passed the same checks as a PR. |
| `preview.yml` | Push to `main` | Runs CI on the new commit and publishes its Linux and Windows packages as a pre-release of their own, `preview-<number>`, keeping the newest five. This is also the CI run for `main`. |
| `test-build.yml` | Manual, any branch | Publishes a `test-<name>-<number>` pre-release from a feature branch, for trying something out or sending a build to a friend. |
| `release.yml` | Push to `main` | release-please keeps a "release PR" open with the version bump and changelog generated from the Conventional Commit titles. Merging that PR tags `vX.Y.Z`, builds both platforms and attaches them to a GitHub Release. How to use all three is in `docs/RELEASING.md`. Later it also pushes to itch.io with `butler`. |
| `wiki.yml` | A PR or a push to `main` that touches `docs/wiki`, and by hand | On a PR, `tools/publish-wiki.sh --check` sees that every link between the pages names a page that exists. On `main` it then copies the pages to the wiki, which is a git repository beside this one, pushing with the job's own token. Not a required check: it runs only when the pages change. |

**Jobs in `ci.yml`.**

| Job | Blocking | Detail |
|---|---|---|
| `format` | yes | `clang-format` 23 in check mode; `gersemi --check` for CMake files. |
| `PR title` | yes | Conventional Commits check on the PR title. It lives in its own small workflow, `pr-title.yml`, so that editing a title does not rebuild the project. |
| `linux-debug` | yes | Build with AddressSanitizer and UBSan, warnings as errors, run all tests. |
| `linux-release` | yes | Optimised build and tests. Then `cpack --preset release` makes the archive a player would download, `tools/check-package.sh` extracts it into an empty folder and starts the game from there, and the archive is uploaded as an artifact. |
| `Windows (release)` | yes | MSVC + Ninja, tests, then the same packaging and check, producing a zip that includes Microsoft's C++ runtime DLLs. |
| render smoke test | yes | A step in both Linux jobs, after the tests. `tools/render-smoke.sh` runs the game with a real window inside Xvfb (a display that exists only in memory) on Mesa's software Vulkan driver, with the validation layers on. It fails if the window does not show the expected colour, if the game does not quit cleanly, or if the validation layers report anything. The screenshot is uploaded as an artifact, so a PR's visual result can be seen without building it. |
| `clang-tidy` | yes, since 2026-12-19 (advice only in test builds) | A job of its own beside the builds: it makes a plain debug build, because clang-tidy needs the compiled module interfaces, and then runs `tools/tidy.sh --strict`. It was the last step of the `asan` job until that made every run five minutes longer. Verified: clang-tidy 23 reads our named modules and `import std` from the build's compile commands. Test builds pass `advisory_tidy` and only report. |

So every PR has downloadable Linux and Windows builds, every merge publishes a new preview build, and a real release is one merge of the release PR.

### CI environment

- The stock `ubuntu-26.04` runner has CMake 4.5.1 and Ninja 1.13.2 but Clang only up to 22, and not libstdc++ 16.
- **Plan:** CI runs in our own container image, defined by `.github/ci/Dockerfile` and based on Arch so it matches your machine. The Dockerfile pins the base image, a dated snapshot of the Arch package archive, and the vcpkg commit, so rebuilding it gives the same toolchain. The first job of `ci.yml` tags the image with a hash of the Dockerfile, builds and pushes it to GitHub's container registry only if that tag does not exist yet, and passes its digest to the other jobs. The toolchain therefore changes only when the Dockerfile does. Docker is installed locally, so a failing CI job can be reproduced on your machine in the same image.
- **GPU tests.** The CI image includes Mesa's software Vulkan driver (lavapipe) and the validation layers, so tests that open a GPU run on Linux runners, which have no graphics card. The Linux presets set `AIRSHIP_TESTS_REQUIRE_VULKAN`, which turns a missing driver into a test failure. GitHub's Windows runners have no Vulkan driver, and there the same tests are reported as skipped. LeakSanitizer is off for tests that load a GPU driver, because both the NVIDIA driver and lavapipe leave memory behind when they are unloaded; the other sanitizer checks stay on.
- **Fallback:** the stock runner plus Clang 23 from apt.llvm.org with libc++, at the cost of the custom vcpkg triplet described in section 2.
- **vcpkg caching:** vcpkg's old GitHub Actions cache provider was removed in 2025. We use vcpkg's `files` cache directory saved with `actions/cache`, keyed on `vcpkg.json` and the baseline.

### Windows

Proven in M0 PR 5: the `windows-2025-vs2026` runner (Visual Studio 2026, MSVC 19.52, CMake 4.5.0) builds the modules with `import std` and passes the tests.

- CMake supports `import std` on Windows only with MSVC and a Ninja generator, so that is the route.
- CMake has no C++26 flag for MSVC yet and rejects `CMAKE_CXX_STANDARD 26` there. The build defines that mapping itself, to `/std:c++latest`, MSVC's newest language mode. Because "latest" moves with each MSVC release, an update to the runner image can change what compiles.
- The consequence is that the code must stay within what both Clang and MSVC implement. Nothing tells us that list in advance; the Windows job fails when a PR uses something MSVC lacks, and that PR then has to do without it. If that becomes too limiting, the fallback is Clang under MSYS2.

### Reviews

Two reviewers read a pull request before you do. A third is on trial and reads only the pull requests it is asked to ("A third reviewer, on trial", below).

| | Claude | CodeRabbit |
|---|---|---|
| Reviews | Every pull request of ours, when it is marked ready | The ones listed below, when asked |
| How soon | Two to five minutes | One review an hour for the whole repository, a second look after a fix included |
| Costs | Nothing beyond your Claude subscription, whose usage it draws on | Nothing: the free plan for public repositories |
| Runs as | `.github/workflows/claude-review.yml` | CodeRabbit's GitHub app, settings in `.coderabbit.yaml` |

Claude's review is quick but it is not independent: the reviewer is a model of the same family as the one that wrote the code, and is likely to share its blind spots. CodeRabbit is the unrelated one, and its hour is spent where that matters most. **CodeRabbit is asked for a pull request that:**

- changes how the GPU's resources are made, kept or destroyed, or a shader and the C++ that has to match it;
- changes CI, releases, repository settings, or anything that holds a secret;
- is over the size a pull request aims for;
- or that you ask it to read.

The rest, small fixes and documentation among them, go ahead on Claude's review.

**Setup for Claude's review.** Two steps are yours, because the token must not pass through me. Run them in a terminal of your own, not from inside a Claude Code session, where the token would be printed into the conversation:

1. `claude setup-token` signs in with your Claude subscription in the browser and prints a token.
2. `gh secret set CLAUDE_CODE_OAUTH_TOKEN --repo Alextibtab/airship-delivery` asks for it; paste it there.

Until the secret is set the workflow passes with a note saying so, and reviews nothing. To stop the reviews, delete the secret.

**A third reviewer, on trial: open-code-review.** CodeRabbit's hour is short, and its paid plan is $30 a month. [open-code-review](https://github.com/alibaba/open-code-review) is a free tool from Alibaba that reviews a pull request with whatever model it is given, so it can be an unrelated reviewer too, on models far cheaper than Claude's. It is run here on [OpenCode Go](https://opencode.ai/go), a plan with a fixed price of $10 a month that covers a set of such models up to a monthly allowance and then stops, so there is no bill to run up. `.github/workflows/ocr-review.yml` is the workflow, and its comments say what each setting is for.

- It reviews a pull request only when the pull request is given the label `ocr-review`, and the label comes off again when the review ends. `ocr-review:<model>` reviews with another of the plan's models, for example `ocr-review:deepseek-v4.1-flash`; plain `ocr-review` uses the one the workflow names, `qwen3.8-flash`, which did best in the tool's own measurements. A third part says how hard the model thinks before it answers, `ocr-review:<model>:<thinking>`, from `off` to `max`; left out it is `high`. DeepSeek's models are refused until they are allowed in the plan's privacy settings.
- What it reads and is told to look for is in `.opencodereview/rule.json`. Left alone it skips module files (`.cppm`), shaders (`.slang`) and tests, which is most of this repository, so that file adds them. A change to a Markdown file is not reviewed, though the tool can open the notes, and does, to hold the code against what they say.
- It leaves comments on lines and one summary, under the name `github-actions`. Every one is answered or fixed, like any other reviewer's.
- The key is yours to set, in a terminal of your own: make an API key in OpenCode's console, copy it, and run `wl-paste -n | gh secret set OPENCODE_API_KEY --repo Alextibtab/airship-delivery`, which takes it from the clipboard without showing it. Until the secret is set the workflow passes with a note saying so. To stop the reviews, delete the secret.
- By its makers' own measurements (151 pull requests, the model and the setting used here), it makes about seven comments a pull request, a third of them about a problem that was known to be there, and finds four in ten of the known problems, using about 1.3 million tokens a review. The noise is the reason it runs only when asked. Its first review here, of the pull request that added it, took under two minutes and 840,000 tokens, nine tenths of them read again from the plan's cache: about three cents at the model's listed prices, against the $30 of that model's use the plan covers in a month. What the trial is for: whether, on this repository's C++, Vulkan and shaders, it finds what CodeRabbit finds and Claude does not, without more noise than that is worth.

**What Claude's review does and does not do.**

- It reads `CLAUDE.md`, so the conventions are written once for both reviewers.
- What it looks for is written in the workflow, as its instructions. It lists what the change adds, then asks five questions of it one at a time, reading the code round the change for each: does it do what it says, with awkward values; what does it take for granted that nothing checks; what does it hold and for how long; do the two sides (shader and C++, caller and function, comment and code, test and what it is named for) agree; and does it break a rule in `CLAUDE.md`. Then it tries to prove each thing it found wrong, and reports what is left, however narrow the case, marked major, minor or note. It leaves out style and whatever CI already checks.
- It always leaves one comment headed "Claude review", findings or none, so that a pull request with no such comment is one that was not reviewed. Major and minor findings are also comments on their lines. The summary ends with what it looked at and set aside, so that a quiet review can be told from a shallow one.
- It reviews each time a pull request becomes ready, not on every push. For a second look after a fix I make the pull request a draft and mark it ready again.
- It reviews only pull requests from branches of this repository. One from a fork is skipped: GitHub gives a fork's run no secrets, and the text of a stranger's pull request should not be handed to a reviewer that holds a token. Dependabot's pull requests are skipped for the first of those reasons, and the release pull request because release-please writes it and nothing in it is ours to change, as for CodeRabbit. A draft is not reviewed until it is marked ready.
- It can read the checked-out code and the pull request, and write comments on lines, and nothing else: the job's token cannot push or merge, the reviewer is refused any tool that is not on the workflow's short list, and it is refused files outside the checkout. The workflow, not the reviewer, posts the summary.
- Its comments appear under the name `github-actions`.

**Why the instructions are these.** The first instructions were one quick pass (about a minute, at the model's default effort) that was told to leave out anything it was not sure of, because "a comment that turns out wrong costs the owner more than a missed one". Over its first 31 pull requests it reported findings on 8, and on the 10 that both reviewers read and CodeRabbit commented on, CodeRabbit left 27 comments on lines to its 4. What CodeRabbit found and it did not were nearly all of one kind: something the new code takes for granted (a queue that can run compute shaders, a format that can be kept, a value in range) that nothing checks. That is exactly what "leave out what you are not sure of" screens out.

Three past pull requests where CodeRabbit had found six such problems (#299, #318, #320) were reviewed again as they stood before the fixes, once with each set of instructions, on the same model:

| Instructions | Of the six found | Time for a review | Usage, at API prices |
|---|---|---|---|
| The first: one pass, quiet when unsure | 0 | 0.5 to 1.5 minutes | $0.29 to $0.67 |
| Five questions, then knock each down; one reviewer thinking harder (these) | 3 | 2 to 5 minutes | $0.66 to $1.38 |
| The same, each question given to a separate helper and each finding to another to disprove | 3 or 4 | about 30 minutes of model time | $6.46 to $10.71 |

Both new sets also raised findings that neither reviewer had reported; I have not checked each of those against the code. The third costs ten times the second for at most one more of the six, so the second is the one in the workflow. Three pull requests reviewed once each is a small measure: it shows the direction, not a rate. The shape of the instructions follows the published ones that work this way: OpenAI's review rubric for Codex ("all findings that the original author would fix if they knew"), Qodo's PR-Agent ("do not skip a genuine problem just because the trigger scenario is narrow"), Anthropic's own code-review plugin (try to disprove each finding before reporting it) and Gemini's review command (a severity on every finding). CodeRabbit is still the independent reviewer, for the reason above.

**The review loop for each PR.**

1. I open a draft PR; CI runs.
2. When CI is green I mark it ready; Claude reviews, and I ask CodeRabbit if the pull request is one of those above.
3. I fix or answer each review comment and say which I disagreed with and why.
4. You read the description's "what to look at" notes, the diff, and the review threads, then merge or ask for changes.

### CodeRabbit

**Cost depends on repository visibility.** The repository is public, so the left column applies.

| | Public repo | Private repo |
|---|---|---|
| CodeRabbit | Free, full line-by-line reviews, at a rate that goes by the repository's stars: one an hour for this one, asked for by hand while it has fewer than ten | Free plan gives PR summaries only. Full reviews need a paid plan, from $24 per month billed annually or $30 monthly. A 14-day trial comes first. |
| GitHub Actions | Free | A monthly allowance of free minutes; check the current figure. |

**Setup.** One step is yours: sign in at coderabbit.ai with GitHub and install the app on this repository only. Everything else is a `.coderabbit.yaml` file I add in M0 PR 4:

- Review profile `chill` to start; `assertive` is available if you want more comments.
- Drafts are not reviewed, so I can open a draft PR, let CI run, and mark it ready when it is worth your time.
- Build output, `vcpkg_installed`, compiled shaders and binary assets are excluded.
- Path instructions tell it our rules: modules and `import std` only, RAII ownership of Vulkan handles, shader bindings matching the C++ side, target-based CMake.
- Its bundled linters for shell scripts, workflow files, YAML, Markdown and leaked secrets are on, plus cppcheck. Its clang-tidy integration is off: it needs the compiled module interfaces that only a build produces, and CodeRabbit does not build the project. Our own CI job runs clang-tidy instead.
- Release pull requests are not reviewed: release-please writes them, and their description becomes the release notes.
- It never pauses of its own accord. While the repository has fewer than ten stars it reviews only when asked, though, so a push is reviewed again when I ask.
- It reads `CLAUDE.md` by default, so the conventions are written once.

**Useful comments on a PR:** `@coderabbitai review`, `full review`, `pause`, `resume`, `resolve`, `summary`. You can also just ask it questions in a review thread.

**Before CI exists.** M0 PRs 1 and 2 are opened before PR 3 adds the CI workflow. For those two, local runs stand in for CI: I run the `dev`, `asan` and `release` workflows and the format check, and report the results in the PR description.

**Review before the PR.** CodeRabbit also has a command-line tool and a Claude Code plugin, so I can run a CodeRabbit pass locally before pushing. The plugin is installed; it needs the CLI installed and logged in with your account (section 9).

### Asset storage

- Generated and CC0 low-poly models are a few kilobytes to a few hundred kilobytes each, so they go in plain git to begin with.
- Git LFS (10 GiB storage and 10 GiB monthly bandwidth free) keeps large files that are not ours, under `assets/khronos/`: added on 2026-12-19 for Khronos' MetalRoughSpheres test model (11 MB, nearly all of it geometry). The rest stays in plain git until audio and textures make the repo heavy.
- Paid or otherwise non-redistributable assets never go into a public repository. If we buy any, they live in a separate private repository that CI fetches with a token.

---

## 6. Milestones

Each milestone is a GitHub milestone made of small PRs. Estimates are deliberately omitted; the order is what matters.

The order was changed on 2026-12-14. It used to go from the first renderer straight to a flight prototype, on the grounds that gameplay should be proven in greybox before the renderer grows. The owner chose the other way round: first the foundations that any game needs and that make any game look good, then the game, once its direction has been chosen. M2 to M4 below are those foundations; what was M2 to M5 is kept after them as a draft, as M5.

**M0 — Foundations.** The process works end to end before any game code exists.

1. Repository, licence, `.gitignore`, `.clang-format`, `.clang-tidy`, `CLAUDE.md`, this plan.
2. CMake presets, vcpkg manifest, `airship.core` with one test.
3. CI: format, build, test on Linux.
4. CodeRabbit configuration, PR and issue templates, branch ruleset.
5. Windows build in CI.
6. `airship.platform`: an SDL3 window and event loop.
7. `airship.gfx`, in three PRs: the Vulkan device with validation layers, the window surface, then the swapchain and clear colour.
8. In two PRs: a render smoke test in CI under a software renderer, then ImGui on screen.
9. Release workflow, proven with a `v0.0.1` tag.

**M1 — Renderer basics.** Shader pipeline, triangle, depth, camera, textured mesh, glTF loading, sun light.

**M2 — Renderer groundwork.** What every later picture is built on, and the means to measure it.

- Several frames in flight, and GPU objects destroyed only once no frame uses them (issue #39).
- Drawing to an image of our own instead of straight to the window, in more than one pass: the base of everything below.
- Light kept in its real range (HDR) and brought to the screen by tone mapping, with exposure.
- Physically based materials: metal, roughness and normal maps from glTF, lit by the sun and by the surroundings (image-based lighting).
- Shadows from the sun (cascaded shadow maps).
- Smooth edges, by a temporal method: chosen on 2026-12-18, for the reasons in `docs/notes/anti-aliasing.md`.
- Measurement: GPU timers for each pass, a frame-time graph in the debug panel, and a budget, in milliseconds, on a GPU weaker than the development machine's.
- A test scene for each of these (`docs/notes/scenes.md`), with standard test models whose licences allow it.

*Gate: a standard test model looks right beside its reference pictures, and each pass's cost is on screen.*

**M3 — Sky and atmosphere.** The owner wants to try published techniques here, with their cost measured against the budget from M2.

- A physically based sky and aerial perspective (for example Hillaire's 2020 method), with the time of day.
- Volumetric clouds (for example Schneider's "Nubis" work); the owner's `clouds` project is a head start, and so is the `cloud-lab` project the owner pointed to (github.com/lovisdotio/cloud-lab, MIT).
- Distance fog, and the sky lighting the scene.

The clouds come in steps (issue #323), each a picture that can be judged before the next: one cloud drawn by marching through it; lit by the sun and the sky; seen through the air in front of it; its shape and light worked out ahead into 3D pictures; drawn at half size and brought up; many clouds; their shadows on what is below; flying through them.

*Gate: sky and clouds together stay within the frame budget set in M2, on the GPU that budget was set for, with each one's cost on screen.*

**M3b — Sea and islands.** Added on 2026-12-23, when the owner set the order after the sky: clouds, then the sea, then islands. It comes before the general systems because it is what the sky and the clouds are seen over, and its cost belongs in the same budget.

- The sea, in steps: a flat sea that reflects the sky; small ripples from pictures of bumps; a surface that reaches the horizon with few triangles; waves that move the surface; shallows and foam where it meets land; seeing into it. Waves worked out from a spectrum (FFT) can follow if the simpler waves are not enough.
- Islands from noise: a basic generator first. An outline from noise that falls away to the sea, a height from each place's distance to the coast along a curve, and relief on top that fades out at the shore. An island is written to a small file, a description and a picture of heights, so that one that is liked can be kept.
- Later, and not scheduled: a tool for painting islands, which the owner would like. It takes a generated island and lets it be finished by hand with brushes, with markers for where buildings and scripted events go. The generator's files are meant to be what that tool edits, so they keep what was generated apart from what was changed by hand.

*Gate: an island in the sea, under the sky and the clouds, within the frame budget, with each one's cost on screen.*

**M4 — General systems.** What a game needs that is not drawing.

- Input mapping: actions bound to keys, mouse and gamepad, rebindable.
- A scene of objects with transforms and parents, and components (EnTT).
- An asset pipeline: assets prepared at build time, found by name, and reloaded while the game runs.
- Audio (miniaudio).
- Saving and loading.
- Physics and collision (Jolt).
- Large ground: heightmaps made by offline tools and drawn at a distance, as a tool for whatever world is chosen. The islands of M3b are the first use of it.

**M5 — The game (draft).** What follows is the earlier plan for the game in section 1, kept for when its direction is chosen. None of it is scheduled, and it will be split into milestones of its own once there is a game to plan.

- *Flight prototype.* Greybox airship and one greybox island. Flight model, wind, chase camera, gamepad, an ImGui panel for tuning. *Gate: is flying fun? If not, we stay here.*
- *The world.* Several islands, ocean, instanced props, world-space wind visualisation.
- *The delivery loop.* Ports and docking, contracts, cargo and weight, money, fuel, HUD and map.
- *Feel and content.* Upgrades, weather, more islands and contracts, first real art in place of greybox.

**M6 — Release 0.1.** Settings menu, key rebinding, packaging, store page, public build. What it contains depends on the game.

---

## 7. Art and assets

The pipeline below is decided and in use. The art direction, and so the choice of packs and what to commission, is not: see the note at the top. Those parts are marked **(draft)**.

**Art direction (decide, draft).** One suggestion: flat-shaded low-poly with one shared colour palette, bright sky and sea. It is the style where free packs, generated placeholders and commissioned work can sit together without clashing, and it keeps the renderer simple. The renderer planned in section 6 does not assume it: physically based materials and a physical sky suit a realistic or a stylised look alike.

**Pipeline.** Blender to glTF 2.0 (`.glb`) to `assets/`. Conventions: 1 unit = 1 m, +Y up, −Z forward, transforms applied, pivots at base centre, separate named nodes for moving parts (propellers, rudder), collision hulls suffixed `_COL`. Every third-party file is logged in `assets/CREDITS.md` with source, author and licence on the day it is added.

**Stage 1: generated models, in use.** Blender 5.3 on your machine exports glTF headlessly (verified), so greybox models are produced by Python scripts in `tools/blender/` and are reproducible from the repo: an airship (envelope, gondola, propellers, fins), island meshes from heightmaps, docks, crates, a mooring mast. These are ours, carry no licence questions, and are enough to prove the game.

**Stage 2: free packs (draft).** These were chosen to match the suggested art direction. All checked on 2026-12-05.

| Pack | Licence | Use |
|---|---|---|
| [Quaternius Pirate Kit](https://quaternius.com/packs/piratekit.html), [Stylized Nature MegaKit](https://quaternius.com/packs/stylizednaturemegakit.html), [Ultimate Stylized Nature](https://quaternius.com/packs/ultimatestylizednature.html) | CC0 | Island vegetation, rocks, characters. Ship glTF directly. |
| [Kenney Pirate Kit](https://kenney.nl/assets/pirate-kit), [Watercraft Kit](https://kenney.nl/assets/watercraft-kit), [Fantasy Town Kit](https://kenney.nl/assets/fantasy-town-kit), [Nature Kit](https://kenney.nl/assets/nature-kit) | CC0 | Boats, villages, more nature. |
| [KayKit Forest Nature](https://kaylousberg.itch.io/kaykit-forest), [KayKit Medieval Hexagon](https://kaylousberg.itch.io/kaykit-medieval-hexagon) | CC0, free tier | Buildings, windmill, water pieces. |
| [Kenney UI Pack](https://kenney.nl/assets/ui-pack) and [audio packs](https://kenney.nl/assets/category:Audio) | CC0 | HUD and interface sounds. |
| [Poly Haven](https://polyhaven.com/license) sky HDRIs | CC0 | Sky lighting reference and skyboxes. |
| [Sonniss GDC bundles](https://sonniss.com/gameaudiogdc/), [Freesound](https://freesound.org/help/faq/) (CC0 or CC-BY only) | Royalty-free / per sound | Wind, engines, gulls, harbour ambience. |

**The airship is the gap.** No free CC0 airship was found; Kenney and Quaternius have none. Options, in order of preference:

1. Keep the generated placeholder until the game is proven, then commission a hero airship (below).
2. A CC-BY model with credit, for example [Steampunk Balloon Airship](https://sketchfab.com/3d-models/steampunk-balloon-airship-edea200b5b9c442fb417eb663edb933e) (3.7k triangles, untextured, easy to recolour) or [Lowpoly Flying Ship](https://sketchfab.com/3d-models/lowpoly-flying-ship-7ef264221c6d41bf82fcf0c58915ad91) (13.6k).
3. [Beelim Steampunk & Clockpunk Aircraft Pack](https://beelim-solutions.itch.io/3d-models-steampunk-fliers), about $4, CC BY 4.0, GLB included: nine dirigibles at roughly 1k polygons, good for background air traffic.

**Cheap paid filler.** [RG Poly Low Poly Island Mega Pack](https://rg-poly.itch.io/low-poly-island-mega-pack-rg), $5, CC0, 118 island models.

**Things to watch.**

- Many late-2026 itch.io packs are labelled AI-assisted. Steam's content survey requires disclosing AI-generated content that ships in the game, so I would avoid those packs unless you are happy to disclose.
- Synty's licence allows custom engines, but prices and file contents could not be confirmed today (their site rate-limited the check). Verify before buying.
- CGTrader's royalty-free licence requires models to be shipped in a protected format, not as loose `.glb` files.
- AI mesh generators (Meshy, Rodin) are usable for blockouts only: messy topology, and licence terms vary by tier.

**Stage 3: commissioning (draft; once the game is proven).**

- *Who.* Kay Lousberg (KayKit) is not taking projects but refers to [Isa Lousberg](https://www.isalousberg.com/), who does custom low-poly game assets in a KayKit-compatible style, which would match the free packs above. Quaternius takes custom requests through Patreon. General venues are ArtStation, Polycount, r/gameDevClassifieds and Fiverr; their current rules could not be checked today.
- *Budget.* These are rough estimates from one rate guide, not quotes: a hero airship $200–500 on a budget marketplace or $600–2,000 from an experienced freelancer; a 30–50 prop island kit $1,000–8,000; a simple rigged character $150–2,500.
- *How.* A one-page style sheet with reference screenshots of the packs being matched, the palette texture, an itemised list, and the technical conventions above plus triangle budgets (airship 8–15k, props 100–1,500). Pay for one test asset first. Pay in stages (for example 30/40/30). The contract assigns copyright on final payment, with a portfolio right for the artist and a warranty that the work is original.

---

## 8. Risks

| Risk | Mitigation |
|---|---|
| Module tooling is still rough at the edges (clangd, clang-tidy, Windows). | Proven early in M0 PRs 2, 3 and 5. clang-tidy starts as advisory, not blocking. |
| The Vulkan-Hpp module is experimental and could change. | Vulkan headers are pinned by the vcpkg baseline; all Vulkan use sits behind `airship.gfx`. |
| Mixing `#include` of a library that pulls in std headers with `import std` in one file. | The one-wrapper-module rule in section 2. Catch2 test files are the known exception; I verified today that a Catch2 test which includes Catch2 and then imports `std` and our module builds and passes. Includes always go before imports. |
| Renderer work swallows the project. | Accepted on 2026-12-14: the owner chose to build the renderer and the general systems before the game (section 6). What keeps it in hand: each renderer milestone has a gate and a measured cost, each feature has a test scene, and the list in M2, M3 and M3b is the whole of it; anything else waits for the game. |
| vcpkg's SDL3 build for Linux leaves out some optional parts: client-side window decorations on Wayland (libdecor) and several X11 extensions, including XInput2 and XRandR. | Acceptable for now: Wayland compositors that draw decorations themselves are unaffected, and players can substitute their system's SDL3 at run time with `SDL3_DYNAMIC_API`. If it bites, switch Linux to an overlay port or the system SDL3. |
| With vertical sync on Wayland, some drivers stop handing out swapchain images while the window is hidden, so the frame loop would block until it is shown again. | Acquiring an image waits a tenth of a second at most, after which the loop carries on without drawing. Not covered: a driver that blocks in the present call instead. Not yet observed; if the game appears to hang while minimised, that is the place to look. |
| The Linux build needs a C library (glibc) as new as the CI image's, currently 2.43, so it does not start on older distributions such as Ubuntu 24.04. The C++ standard library is linked into the game and is not affected. | Accepted while builds are for us and for testers; the package's readme says so. Before the public 0.1 release the Linux build moves to an older baseline, most likely the Steam Runtime's container. Decision 11. |
| Asset licences. | Every third-party asset is recorded in `assets/CREDITS.md` with source and licence when it is added. |
| Scope. | For the foundations, the lists in section 6. For the game, a definition of 0.1 agreed when its direction is chosen; the one in section 1 is a draft. |

---

## 9. Open decisions and your to-do list

**Decisions.** Those marked decided are settled; the rest can wait until the milestone that needs them.

| # | Decision | Recommendation or outcome | Why |
|---|---|---|---|
| 1 | Public or private repository | **Decided: public** | CodeRabbit's full reviews and GitHub Actions are free. The catch: paid assets must be kept out of it. |
| 2 | Code licence, if public | **Decided 2026-12-09: MIT**, for the code and the assets the project makes itself. Before that there was no licence file (source visible, all rights reserved). | Short, and what most of the libraries used here have. It cannot be taken back for what has been published under it. Third-party assets keep their own licences (`assets/CREDITS.md`). |
| 3 | Windows builds from M0, or Linux only at first | **Decided: both from M0** | Keeping a second platform working is far cheaper than adding it later, and it is where most players are. |
| 4 | Standard library on Linux | Clang + libstdc++ | Section 2. |
| 5 | SDL3 or GLFW | **Decided: SDL3** | Gamepad support and audio devices. |
| 6 | Art direction | **Not decided.** Draft suggestion: flat-shaded low-poly, shared palette | Section 7. |
| 7 | Tone of flight | **Not decided.** Draft suggestion: cozy arcade | A simulation needs much more tuning and UI to be fun. |
| 8 | Islands hand-placed or procedural | **Partly decided 2026-12-23.** A basic generator makes an island's base from noise (M3b). The owner would like to finish generated islands by hand later, with a painting tool; that is wanted, not scheduled. Where the islands are in the world is open | The owner's choice. A generated base is quick to get and to throw away, and finishing by hand keeps the geography memorable. |
| 12 | What the game is: its core loop, its world, what the player does | **Not decided.** Section 1 is one draft | To be chosen by the owner once the foundations in section 6 are far enough along to try ideas in. |
| 13 | Renderer and systems before the game, or a gameplay prototype first | **Decided 2026-12-14: foundations first** | The owner wants to explore directions for the game without being held to choices made early, and to try published rendering techniques. The risk is in section 8. |
| 14 | The GPU the frame budget is set for (M2, Measurement) | **Not decided.** Placeholder: 60 frames a second (16.7 ms), meant for an RTX 3060-class card | The debug panel draws the budget across its graphs of frame times (`frame_budget_milliseconds` in `app/main.cpp`). The number can only be checked on that card. |
| 9 | Where releases go | GitHub Releases now, itch.io at 0.1, Steam later | Each adds process; none is needed before there is a game. |
| 10 | Is this meant to be sold eventually | Assume yes when choosing assets | It only costs keeping `CREDITS.md` and avoiding non-commercial licences. |
| 11 | Which Linux systems the builds run on | Recent distributions only until M6, then an older baseline | Building against an old C library means a second toolchain image, and Clang 23 with libstdc++ 16 is not packaged for old distributions. Not worth it before the builds are meant for the public. |

**Only you can do these.**

1. Install the CodeRabbit GitHub app on that repository (coderabbit.ai, sign in with GitHub, "Only select repositories").
2. Optional, for local CodeRabbit reviews: install its command-line tool and run `coderabbit auth login`. I have not run its installer, since it is a script piped from the internet and needs your account anyway.
3. Create the personal access token the release workflow needs and store it as the `RELEASE_PLEASE_TOKEN` secret. The steps are in `docs/RELEASING.md`. Previews and test builds work without it.
4. Make the token Claude's review signs in with and store it as the `CLAUDE_CODE_OAUTH_TOKEN` secret: the two commands under "Reviews" in section 5. Pull requests are not reviewed by Claude without it; nothing else is affected.

**What happens next.** M0 is nine small PRs (section 6), each going through the loop in section 5 (the first two with local checks standing in for CI), so the process itself is tested before the first line of game code.
