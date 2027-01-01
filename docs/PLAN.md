# Airship Delivery — Project Plan

Working title.

**What is decided and what is not.** The technology, the architecture, the way of working and the CI in sections 2 to 5 are decided and in use. The game itself is not. The pitch, the core loop, the flight model, the world and the art direction in sections 1 and 7 were written by Claude to have something to plan against, and the owner has not chosen them. They are marked **(draft)**. Until the owner decides otherwise:

- nothing is built that only that game would need;
- the milestones in section 6 put first what any game needs;
- a piece of work that would settle a question of game design by the way (a model's look, how a camera follows, what a unit of the world is) says so in its pull request.

---

## 1. The game (draft)

Not decided. This section describes one game that could be made with what is being built. It is here to be argued with.

**Pitch.** You fly a small cargo airship around an island archipelago, taking delivery contracts between ports. The skill is in reading the wind and loading the ship sensibly: a heavy hold climbs slowly, a headwind burns fuel, and a fragile crate does not forgive a hard docking.

**Core loop (about 5–10 minutes per cycle).**

1. Dock at a port and pick contracts from the board (destination, payout, deadline, cargo traits).
2. Load cargo. Weight and volume are limited, and weight changes how the ship handles.
3. Plan a route on the map using the wind forecast, then fly it.
4. Dock, or airdrop by parachute where there is no dock, and get paid.
5. Spend on fuel, repairs and upgrades; new islands and contract types unlock.

**Pillars.**

- *Flight feels good on its own.* Buoyancy, momentum and wind make simply flying around pleasant.
- *A readable world.* A handful of distinct islands you learn by sight, rather than an endless procedural sea. (The owner has asked for a generator that makes an island's base from noise, to be finished by hand later: M3b in section 6. How many islands there are and what is on them is open.)
- *Small and finishable.* Every milestone ends in something playable.

**Flight model (arcade, not simulation).** Throttle, rudder and climb/descend. Buoyant lift against total weight, propeller thrust, high drag, and a wind field of a prevailing wind plus local gusts and updrafts near islands.

**Cargo traits** give contracts variety without new systems: *heavy*, *fragile* (impact limit), *perishable* (timer), *airdrop* (no dock at destination).

**Out of scope for 0.1.** Multiplayer, combat, walking around on foot, procedural infinite worlds, story and dialogue systems, modding.

**Version 0.1 is done when:** one airship, 4–5 islands with 3 ports, wind, contracts with at least three cargo traits, money, one upgrade track, fuel, a HUD and map, save/load, sound, and a packaged Linux and Windows build.

---

## 2. Technology

| Area | Choice | Notes |
|---|---|---|
| Language | C++26, named modules, `import std;` | |
| Compiler | Clang 23 + libstdc++ 16 on Linux, MSVC on Windows | See below |
| Build | CMake 4.5 + Ninja + presets | |
| Packages | vcpkg manifest mode, pinned baseline | |
| Window, input, gamepad | SDL3 | Gamepad mapping, audio devices, and better Wayland and Steam Deck behaviour than GLFW |
| Graphics API | Vulkan 1.4 via the Vulkan-Hpp module (`import vulkan;`, `vk::raii`) | The module is still marked experimental upstream |
| GPU memory | Vulkan Memory Allocator | |
| Shaders | Slang, compiled to SPIR-V at build time | `slangc` comes from vcpkg's `shader-slang` as a host tool (about 500 MB in vcpkg's cache) |
| Math | GLM | Ships its own module interface, built by `cmake/GlmModule.cmake` |
| Debug UI | Dear ImGui, docking branch, SDL3 + Vulkan backends | Built from a pinned download (`cmake/ImGui.cmake`), not vcpkg, whose port would make the game link the Vulkan loader |
| Models | glTF 2.0 through fastgltf; pictures through stb_image | |
| Tests | Catch2 v3 + CTest | |
| Not yet in use | EnTT (entities), Jolt (collision), miniaudio (audio), Tracy (profiling) | Each arrives with the M4 work that needs it |

**Why Clang with libstdc++.** It has the wider C++26 library (`std::inplace_vector`, `std::function_ref`), and vcpkg's dependencies link against it with the default triplet. The cost is that CI needs libstdc++ 16, which stock runners lack, so CI runs in a pinned container image (section 5). Contracts and reflection are GCC-only for now and stay off the table: losing clangd and clang-tidy is not worth it.

**Two rules for the build.**

1. *No compiler set inside `CMakeLists.txt`.* The compiler and vcpkg toolchain live in `CMakePresets.json`, so CI and Windows can choose differently.
2. *One library target per module, with explicit file lists.* This gives real dependency boundaries and makes each module testable alone.

**Third-party headers.** Each is included in exactly one module's global module fragment and re-exported through a thin wrapper. The standard library is only ever `import std;`.

---

## 3. Architecture

```
airship.core       types, time, small helpers
airship.platform   window, input                            (wraps SDL3)
airship.gfx        device, swapchain, passes                (wraps Vulkan, VMA)
airship.assets     glTF models, pictures
airship.scene      cameras
airship.sim        waves, floating                          (no graphics imports)
airship.terrain    the ground as heights made from noise    (no graphics imports)
airship.ui         ImGui integration, the debug panel
airship.demo       test scenes: what is drawn, the camera, the light
app/               the executable: main loop and wiring
tools/             scripts for formatting, checks, packaging, models
tests/             one test executable per module
```

Planned and not yet there: `airship.game` and `airship.audio`.

The important boundary: `sim`, `game` and `terrain` never import `gfx`, `platform` or `ui`. They run headless, which is what makes real unit tests possible in CI.

**Frame structure.** Input, then zero or more fixed 60 Hz simulation steps, then a render.

---

## 4. How we work

`CLAUDE.md` has the rules as they are followed. In short:

- Trunk-based. `main` is protected and always builds. Short-lived branches `feat/…`, `fix/…`, `chore/…`, `docs/…`.
- One idea per PR, under roughly 400 changed lines; larger features are a chain of PRs. The title follows Conventional Commits and becomes the squash commit.
- Claude opens the PR and answers the reviews (section 5, "Reviews"). **The owner reviews and merges.**
- Each PR closes an issue, and issues belong to the milestones in section 6.
- Every PR description has a "what to look at" note, and a new Vulkan or C++26 technique gets a comment or a note under `docs/` the first time it appears.

**Done, for a PR:** builds on Linux and Windows, tests pass, formatting clean, no validation-layer messages, new simulation or game logic has tests, visual changes have a screenshot.

**Locally.** `cmake --workflow --preset dev` configures, builds and tests. A pre-commit hook checks formatting; enable it once per clone with `git config core.hooksPath tools/hooks`.

**Claude Code.**

- Plugins: `clangd-lsp` and `coderabbit` from the official marketplace, and the repository's own `clangd-modules` (`tools/claude-plugins/`), which runs clangd for `.cppm` files, since the official plugin's list leaves them out. `README.md` has the install commands.
- Project skills under `.claude/skills/`: `run`, `new-module`, `shader`, `model`.
- `tools/screenshot.sh` builds the working tree in the CI image and runs the render smoke test there, in a display that exists only in memory.

---

## 5. CI/CD and review

### Repository settings

Applied by `tools/github-settings.sh`, with the rulesets in `.github/rulesets/`, so they are reviewed like code.

- Squash merge only; the PR title becomes the commit message; branches are deleted on merge.
- `main`: changes only through PRs, linear history, no force pushes. Zero required approvals, since the owner is the only human.
- A second ruleset on `main` holds the required checks. The owner, as administrator, is let past this one, for one case: after a PR of a stack is squash-merged and `main` is merged into the next one's branch without changing its files, GitHub wants a full run for an answer already known.
- Release tags (`v*`) cannot be moved or deleted, and only an administrator can make one.
- The wiki's pages are the files under `docs/wiki`; `wiki.yml` copies them over, and anything written in the wiki by hand is overwritten. GitHub's "Restrict editing to collaborators only" stays ticked; it can only be set in the browser.
- Dependabot keeps GitHub Actions current. Actions are pinned by commit SHA.

### Workflows

| Workflow | Runs on | What it does |
|---|---|---|
| `ci.yml` | Every PR, and called by the three below | The jobs listed below. A published build has passed the same checks as a PR |
| `preview.yml` | Push to `main` | Publishes the Linux and Windows packages as a pre-release, `preview-<number>`, keeping the newest five |
| `test-build.yml` | Manual, any branch | Publishes a `test-<name>-<number>` pre-release |
| `release.yml` | Push to `main` | release-please keeps a release PR open; merging it tags `vX.Y.Z` and attaches both builds to a GitHub Release (`docs/RELEASING.md`) |
| `wiki.yml` | A change to `docs/wiki` | Checks the links between pages on a PR; copies the pages to the wiki on `main` |
| `pr-title.yml` | A PR's title | The Conventional Commits check, apart so that editing a title does not rebuild the project |
| `claude-review.yml`, `ocr-review.yml` | See "Reviews" | |

**Jobs in `ci.yml`**, all required:

| Job | Detail |
|---|---|
| `format` | `clang-format` and `gersemi` in check mode |
| `Linux (asan)` | AddressSanitizer and UBSan, warnings as errors, all tests |
| `Linux (release)` | Optimised build and tests; then `cpack` makes the archive a player would download and `tools/check-package.sh` starts the game from it |
| `Windows (release)` | MSVC + Ninja, tests, and the same packaging, with Microsoft's C++ runtime DLLs |
| Render smoke test | A step in both Linux jobs. `tools/render-smoke.sh` runs the game in Xvfb on Mesa's software Vulkan driver with the validation layers on. It fails on a wrong colour, an unclean exit or any validation message, and uploads the pictures |
| `clang-tidy` | A plain debug build (clang-tidy needs the compiled module interfaces), then `tools/tidy.sh --strict`. Advice only in test builds |

### CI environment

- **A container image of our own**, `.github/ci/Dockerfile`, based on Arch to match the development machine. It pins the base image, a dated snapshot of the package archive and the vcpkg commit. CI's first job builds and pushes it only if the Dockerfile's hash is new, so the toolchain changes only when the Dockerfile does, and a failing job can be reproduced locally in the same image.
- **GPU tests** run on Mesa's software driver (lavapipe). The Linux presets set `AIRSHIP_TESTS_REQUIRE_VULKAN`, which turns a missing driver into a failure. GitHub's Windows runners have no Vulkan driver, and there the same tests are skipped. LeakSanitizer is off for tests that load a GPU driver, since the drivers leave memory behind.
- **vcpkg's cache** is its `files` directory saved with `actions/cache`, keyed on `vcpkg.json` and the baseline.

### Windows

- CMake supports `import std` on Windows only with MSVC and a Ninja generator.
- CMake has no C++26 flag for MSVC yet, so the build maps it to `/std:c++latest`. "Latest" moves with each MSVC release, so a runner update can change what compiles.
- The code must stay within what both compilers implement. Nothing lists that in advance: the Windows job fails, and the PR does without the feature. The fallback, if that becomes too limiting, is Clang under MSYS2.

### Reviews

| | Claude | CodeRabbit |
|---|---|---|
| Reviews | Every pull request of ours, each time it is marked ready | The ones listed below, when asked with `@coderabbitai review` |
| How soon | Ten to fifteen minutes | One review an hour for the whole repository |
| Costs | The owner's Claude subscription | Nothing: the free plan for public repositories |
| Runs as | `.github/workflows/claude-review.yml` | CodeRabbit's GitHub app, settings in `.coderabbit.yaml` |

Claude's review is not independent: it is a model of the same family as the one that wrote the code. CodeRabbit is the unrelated one, and its hour is spent where that matters most. **CodeRabbit is asked for a pull request that:**

- changes how the GPU's resources are made, kept or destroyed, or a shader and the C++ that has to match it;
- changes CI, releases, repository settings, or anything that holds a secret;
- is over the size a pull request aims for;
- or that the owner asks it to read.

The rest go ahead on Claude's review.

**Claude's review.**

- It signs in with the secret `CLAUDE_CODE_OAUTH_TOKEN`. To set it, in a terminal outside Claude Code: `claude setup-token`, then `gh secret set CLAUDE_CODE_OAUTH_TOKEN --repo Alextibtab/airship-delivery`. Without the secret the workflow passes and reviews nothing.
- Its instructions are in the workflow. It asks five questions of the change one at a time (does it do what it says; what does it take for granted that nothing checks; what does it hold and for how long; do the two sides agree; does it break a rule in `CLAUDE.md`), tries to disprove each finding, and reports what is left.
- It always leaves one comment headed "Claude review", so a pull request without one was not reviewed.
- For a second look after a fix, make the pull request a draft and mark it ready again.
- Forks, dependabot and the release PR are skipped. Its token cannot push or merge.

**Why the instructions are these.** The first were one quick pass told to leave out anything it was not sure of. What CodeRabbit then found and Claude did not was nearly all of one kind: something the new code takes for granted that nothing checks, which is exactly what "leave out what you are not sure of" screens out. Three past pull requests where CodeRabbit had found six such problems were reviewed again:

| Instructions | Of the six found | Usage, at API prices |
|---|---|---|
| One pass, quiet when unsure | 0 | $0.29 to $0.67 |
| Five questions, then knock each down (these) | 3 | $0.66 to $1.38 |
| The same, each question and finding given to a separate helper | 3 or 4 | $6.46 to $10.71 |

**A third reviewer, on trial: [open-code-review](https://github.com/alibaba/open-code-review)**, a free tool from Alibaba run on [OpenCode Go](https://opencode.ai/go), a fixed $10 a month that stops at its allowance. What the trial is for: whether, on this repository's C++, Vulkan and shaders, it finds what CodeRabbit finds and Claude does not, without more noise than that is worth.

- It reviews a pull request given the label `ocr-review`, or `ocr-review:<model>` or `ocr-review:<model>:<thinking>`. `.github/workflows/ocr-review.yml` says what each setting is for, and `.opencodereview/rule.json` what it reads.
- The key is the secret `OPENCODE_API_KEY`: make one in OpenCode's console, copy it, and run `wl-paste -n | gh secret set OPENCODE_API_KEY --repo Alextibtab/airship-delivery`.

### CodeRabbit

Free with full reviews because the repository is public; a private one would need a paid plan. While the repository has fewer than ten stars it reviews only when asked. `.coderabbit.yaml`:

- Drafts and release pull requests are not reviewed.
- Build output, `vcpkg_installed`, compiled shaders and binary assets are excluded.
- Path instructions tell it our rules, and it reads `CLAUDE.md`.
- Its clang-tidy is off: it needs compiled module interfaces, and CodeRabbit does not build the project. CI runs clang-tidy.

Its security and architecture findings are in its summary comment, not in review threads.

### Asset storage

- Models we generate and CC0 low-poly models are small and go in plain git.
- Git LFS is set up for large files that are not ours, under `assets/khronos/` (`.gitattributes`). There are none at present.
- Paid or otherwise non-redistributable assets never go into a public repository.

---

## 6. Milestones

Each is a GitHub milestone made of small PRs. The order is what matters: the owner chose to build first what any game needs and what makes any game look good, and then the game, once its direction is chosen.

| Milestone | State |
|---|---|
| **M0 — Foundations** | Done |
| **M1 — Renderer basics** | Done |
| **M2 — Renderer groundwork** | Done |
| **M3 — Sky and atmosphere** | In progress |
| **M3b — Sea and islands** | In progress |
| **M4 — General systems** | Not started, bar the pieces named below |
| **M5 — The game (draft)** | Not scheduled |
| **M6 — Release 0.1** | Not scheduled |

**M0 — Foundations.** Repository, build, CI on Linux and Windows, a window, a Vulkan device and swapchain, the render smoke test, ImGui, releases.

**M1 — Renderer basics.** Shader pipeline, depth, camera, textured meshes, glTF loading, a sun.

**M2 — Renderer groundwork.** Frames in flight and deferred destruction; passes to images of our own; HDR and tone mapping; physically based materials lit by the sun and the surroundings; shadows from the sun; smooth edges by a temporal method; GPU timers for each pass and a frame budget on screen. The GPU the budget is set for is still to be chosen (decision 14).

**M3 — Sky and atmosphere.**

- Built: a physically based sky with the time of day, the moon and stars; aerial perspective; the sky lighting the scene; a sky of volumetric clouds, drawn at half size, with their shadows on what is below; shadows by following rays where the GPU can.
- Open: the clouds' shape and light worked out ahead into 3D pictures, and detail close up (#323); ray shadows that soften with distance (#437); noisy edges on moving map shadows (#302); the clouds' shadows stepping under a fast clock (#398).

*Gate: sky and clouds together stay within the frame budget, on the GPU that budget is set for, with each one's cost on screen.*

**M3b — Sea and islands.**

- Built: a sea that reaches the horizon, reflects the sky, ripples, and has waves the simulation can ask about; things that float; an island made from noise.
- Open: shallows and foam where the sea meets land, and seeing into it (#347); the rest of the island generator (#325). Waves from a spectrum (FFT) can follow if the simpler waves are not enough.
- Later, and not scheduled: a tool for painting islands, which the owner would like. It takes a generated island and lets it be finished by hand, with markers for buildings and scripted events.

*Gate: an island in the sea, under the sky and the clouds, within the frame budget, with each one's cost on screen.*

**M4 — General systems.** What a game needs that is not drawing.

- Input mapping: actions bound to keys, mouse and gamepad, rebindable.
- A scene of objects with transforms and parents, and components (EnTT); a scene file format of our own (#116).
- An asset pipeline: assets prepared at build time, found by name, and reloaded while the game runs.
- Audio (miniaudio).
- Saving and loading.
- Physics and collision (Jolt).
- Large ground: heights drawn finer near the camera and coarser far off (#349).

Already there from this list: the debug panel, and saved views and recordings (`docs/notes/view-notes.md`).

**M5 — The game (draft).** The earlier plan for the game in section 1, kept for when its direction is chosen. None of it is scheduled.

- *Flight prototype.* A greybox airship and island, flight model, wind, chase camera, gamepad. *Gate: is flying fun? If not, we stay here.*
- *The world.* Several islands, instanced props, wind made visible.
- *The delivery loop.* Ports and docking, contracts, cargo and weight, money, fuel, HUD and map.
- *Feel and content.* Upgrades, weather, more islands and contracts, first real art.

**M6 — Release 0.1.** Settings menu, key rebinding, packaging, store page, public build. What it contains depends on the game.

---

## 7. Art and assets

The pipeline is decided and in use. The art direction, and so the choice of packs and what to commission, is not.

**Pipeline.** Blender to glTF 2.0 (`.glb`) to `assets/`. Conventions: 1 unit = 1 m, +Y up, −Z forward, transforms applied, pivots at base centre, separate named nodes for moving parts (propellers, rudder), collision hulls suffixed `_COL`. Every third-party file is logged in `assets/CREDITS.md` with source, author and licence on the day it is added.

**Generated models, in use.** The two airships are made by Python scripts in `tools/blender/`, run in Blender without a window, so they are reproducible from the repository and carry no licence questions.

**Art direction (draft).** One suggestion: flat-shaded low-poly with one shared palette, bright sky and sea. The renderer does not assume it.

**Free packs (draft).** Chosen to match that suggestion; checked on 2026-12-05.

| Pack | Licence | Use |
|---|---|---|
| [Quaternius Pirate Kit](https://quaternius.com/packs/piratekit.html), [Stylized Nature MegaKit](https://quaternius.com/packs/stylizednaturemegakit.html), [Ultimate Stylized Nature](https://quaternius.com/packs/ultimatestylizednature.html) | CC0 | Island vegetation, rocks, characters |
| [Kenney Pirate Kit](https://kenney.nl/assets/pirate-kit), [Watercraft Kit](https://kenney.nl/assets/watercraft-kit), [Fantasy Town Kit](https://kenney.nl/assets/fantasy-town-kit), [Nature Kit](https://kenney.nl/assets/nature-kit) | CC0 | Boats, villages, more nature |
| [KayKit Forest Nature](https://kaylousberg.itch.io/kaykit-forest), [KayKit Medieval Hexagon](https://kaylousberg.itch.io/kaykit-medieval-hexagon) | CC0, free tier | Buildings, windmill, water pieces |
| [Kenney UI Pack](https://kenney.nl/assets/ui-pack) and [audio packs](https://kenney.nl/assets/category:Audio) | CC0 | HUD and interface sounds |
| [Sonniss GDC bundles](https://sonniss.com/gameaudiogdc/), [Freesound](https://freesound.org/help/faq/) (CC0 or CC-BY only) | Royalty-free / per sound | Wind, engines, gulls, harbour ambience |

**Things to watch.**

- No free CC0 airship was found. The generated ones stand in until one is commissioned.
- Many recent itch.io packs are labelled AI-assisted, and Steam requires disclosing AI-generated content that ships in the game.
- CGTrader's royalty-free licence requires models to be shipped in a protected format, not as loose `.glb` files.

**Commissioning (draft; once there is a game).** Rough figures from one rate guide, not quotes: a hero airship $200–500 on a budget marketplace or $600–2,000 from an experienced freelancer; a 30–50 prop island kit $1,000–8,000. Send a one-page style sheet, the conventions above and triangle budgets; pay for one test asset first, and in stages; the contract assigns copyright on final payment.

---

## 8. Risks

| Risk | Mitigation |
|---|---|
| The Vulkan-Hpp module is experimental and could change. | Vulkan headers are pinned by the vcpkg baseline; all Vulkan use sits behind `airship.gfx`. |
| Mixing `#include` of a library that pulls in std headers with `import std` in one file. | The one-wrapper-module rule in section 2. Catch2 test files are the known exception; includes always go before imports. |
| Renderer work swallows the project. | Accepted: the owner chose the renderer and general systems before the game. Each renderer milestone has a gate and a measured cost, and the lists in section 6 are the whole of it. |
| vcpkg's SDL3 build for Linux leaves out client-side window decorations on Wayland (libdecor) and several X11 extensions. | Acceptable for now: compositors that draw decorations themselves are unaffected, and players can substitute their system's SDL3 with `SDL3_DYNAMIC_API`. |
| With vertical sync on Wayland, some drivers stop handing out swapchain images while the window is hidden. | Acquiring an image waits a tenth of a second at most, then the loop carries on without drawing. Not covered: a driver that blocks in the present call. |
| The Linux build needs a glibc as new as the CI image's, so it does not start on older distributions. | Accepted while builds are for us and for testers. Before a public release the Linux build moves to an older baseline, most likely the Steam Runtime's container (decision 11). |
| Asset licences. | `assets/CREDITS.md`. |
| Scope. | For the foundations, the lists in section 6. For the game, a definition of 0.1 agreed when its direction is chosen. |

---

## 9. Open decisions

The numbers are kept from earlier drafts, since code and issues cite them.

| # | Decision | State | Why |
|---|---|---|---|
| 1 | Public or private repository | **Decided: public** | CodeRabbit's full reviews and GitHub Actions are free. Paid assets must be kept out |
| 2 | Code licence | **Decided: MIT**, for the code and the assets the project makes itself | Third-party assets keep their own licences |
| 3 | Windows builds | **Decided: from the start** | Keeping a second platform working is far cheaper than adding it later |
| 4 | Standard library on Linux | **In use: Clang + libstdc++** | Section 2 |
| 5 | SDL3 or GLFW | **Decided: SDL3** | Gamepad support and audio devices |
| 6 | Art direction | **Not decided.** Draft: flat-shaded low-poly, shared palette | Section 7 |
| 7 | Tone of flight | **Not decided.** Draft: cozy arcade | |
| 8 | Islands hand-placed or procedural | **Partly decided.** A generator makes an island's base from noise; finishing by hand with a painting tool is wanted, not scheduled. Where the islands are in the world is open | The owner's choice |
| 9 | Where releases go | GitHub Releases now; itch.io and Steam are for when there is a game | |
| 10 | Is this meant to be sold eventually | Assume yes when choosing assets | It only costs keeping `CREDITS.md` and avoiding non-commercial licences |
| 11 | Which Linux systems the builds run on | Recent distributions only until M6, then an older baseline | |
| 12 | What the game is | **Not decided.** Section 1 is one draft | |
| 13 | Renderer and systems before the game | **Decided: foundations first** | The owner wants to explore directions without being held to early choices |
| 14 | The GPU the frame budget is set for | **Not decided.** Placeholder: 60 frames a second, meant for an RTX 3060-class card (`frame_budget_milliseconds` in `app/main.cpp`) | The number can only be checked on that card |
