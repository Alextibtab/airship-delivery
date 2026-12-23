# Airship Delivery

A 3D game about flying a cargo airship around an island archipelago and delivering packages. Working title.

Written in C++26 with named modules, rendered with Vulkan. Early days: the plan is in [docs/PLAN.md](docs/PLAN.md), and nothing is playable yet. The [wiki](https://github.com/Alextibtab/airship-delivery/wiki) is the short way in.

## Building

Both platforms need CMake 4.5, Ninja, [Git LFS](https://git-lfs.com) (for the large third-party models under `assets/khronos/`; run `git lfs install` once, before cloning, or `git lfs pull` after), and [vcpkg](https://vcpkg.io) with `VCPKG_ROOT` pointing at it. Linux builds with Clang 23. Windows builds with MSVC from Visual Studio 2026, from a "x64 Native Tools" command prompt so the compiler is on the `PATH`.

```sh
cmake --workflow --preset dev      # configure, build and run the tests (Debug)
cmake --workflow --preset asan     # the same with AddressSanitizer and UBSan
cmake --workflow --preset release  # optimised build
```

On Windows the presets are `windows-dev` and `windows-release`.

The tests open the GPU, so on Linux they need a Vulkan 1.4 driver and the validation layers (`vulkan-validation-layers` on Arch). On Windows those tests are skipped when no Vulkan driver is installed.

To run the game after building:

```sh
./build/dev/app/airship-delivery
```

For now it opens a sky-blue window with two squares passing through each other and a debug panel. Close it with the window's close button or Escape. To look around, hold the right mouse button and move the mouse; W, A, S and D move, Q and E go down and up, and Shift moves faster.

`tools/screenshot.sh [--scene <name>] shot.png` builds the working tree inside the CI's Docker image, runs the game there on a software GPU without opening a window, and saves a screenshot. It needs Docker.

`tools/format.sh` formats the C++ and CMake sources; it needs `clang-format` 23 and [gersemi](https://github.com/BlankSpruce/gersemi). To have every commit checked, enable the pre-commit hook once per clone:

```sh
git config core.hooksPath tools/hooks
```

`tools/tidy.sh build/dev` runs [clang-tidy](https://clang.llvm.org/extra/clang-tidy/) over the sources and lists what it finds. It needs a finished build in the folder it is given, because clang-tidy reads the compiled module interfaces the build leaves there. The checks are chosen in `.clang-tidy`. CI runs it on every pull request, and a finding fails the run; `tools/tidy.sh build/dev --strict` does the same locally. (Test builds only report them.)

To make the archive a player would download, build the `release` preset and then run `tools/package.sh release` (`windows-release` on Windows). It writes the archive to `build/<preset>/packages/` and checks it by extracting it and starting the game. CI does this for every pull request and attaches the archives to the run. How previews, test builds and releases are published is in [docs/RELEASING.md](docs/RELEASING.md).

Build output goes to `build/<preset>/`. To run a single step, use `cmake --preset dev`, `cmake --build --preset dev` or `ctest --preset dev`.

## Claude Code

The official `clangd-lsp` plugin gives Claude Code go-to-definition, hover and diagnostics in `.cpp` files, but it does not list `.cppm`, the extension of our module interface files. The repository carries a small plugin that fills that gap. It needs `clangd` on the `PATH`, and the one that was built together with the compiler. A distribution's packages of one Clang release are built together; on some of them clangd is a package of its own and has to be installed as well. clangd reads the compiled module files that Clang writes and refuses those of any other build, even one with the same version number. The build itself does not need clangd. Install the plugin once per clone:

```sh
claude plugin marketplace add ./tools/claude-plugins --scope local
claude plugin install clangd-modules@airship-delivery --scope local
```

`--scope local` records it in `.claude/settings.local.json`, which is not committed. clangd reads the compile commands and the compiled module files of the `dev` preset (see `.clangd`), so build that preset first, and again after changing a module's interface.

This works on Linux only. The Windows build is MSVC's, whose compiled module files clangd cannot read, and `.clangd` points at `build/dev`, which the Windows presets do not write.

## Licence

The code, and the models and pictures this project made itself, are under the [MIT licence](LICENSE): anyone may use, copy, change and share them, as long as the copyright notice and the licence text stay with the copies. The downloadable packages carry the same text as `LICENSE.txt`.

Assets made by others keep their own licences. Each is listed in [`assets/CREDITS.md`](assets/CREDITS.md), and the libraries the game is built with are listed, with their licences, in the `licenses` folder of every package.
