# Airship Delivery

A 3D game about flying a cargo airship around an island archipelago and delivering packages. Working title.

Written in C++26 with named modules, rendered with Vulkan. Early days: the plan is in [docs/PLAN.md](docs/PLAN.md), and nothing is playable yet.

## Building

Linux needs Clang 23, CMake 4.5, Ninja, and [vcpkg](https://vcpkg.io) with `VCPKG_ROOT` pointing at it. Windows presets are not there yet.

```sh
cmake --workflow --preset dev      # configure, build and run the tests (Debug)
cmake --workflow --preset asan     # the same with AddressSanitizer and UBSan
cmake --workflow --preset release  # optimised build
```

`tools/format.sh` formats the C++ and CMake sources; it needs `clang-format` 23 and [gersemi](https://github.com/BlankSpruce/gersemi). To have every commit checked, enable the pre-commit hook once per clone:

```sh
git config core.hooksPath tools/hooks
```

Build output goes to `build/<preset>/`. To run a single step, use `cmake --preset dev`, `cmake --build --preset dev` or `ctest --preset dev`.
