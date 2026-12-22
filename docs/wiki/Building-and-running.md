# Building and running

The [README](https://github.com/Alextibtab/airship-delivery#building) is the full account and is kept current with the build. This page is the short of it.

## What you need

- CMake 4.5 and Ninja.
- [vcpkg](https://vcpkg.io), with `VCPKG_ROOT` pointing at it. It fetches and builds the libraries.
- [Git LFS](https://git-lfs.com), for the large third-party test models. Run `git lfs install` once before cloning.
- **Linux:** Clang 23, a Vulkan 1.4 driver and the Vulkan validation layers.
- **Windows:** MSVC from Visual Studio 2026, from an "x64 Native Tools" command prompt.

## Build and test

```sh
cmake --workflow --preset dev      # configure, build, run the tests (Debug)
cmake --workflow --preset release  # optimised
```

On Windows the presets are `windows-dev` and `windows-release`. Output goes to `build/<preset>/`.

## Run

```sh
./build/dev/app/airship-delivery
./build/dev/app/airship-delivery --scene airship
./build/dev/app/airship-delivery --list-scenes
```

Escape or the window's close button quits. What to do once it is open is on [[Looking around]].

## Without building

Every release has packages for Linux and Windows on the [releases page](https://github.com/Alextibtab/airship-delivery/releases). They are test builds of an unfinished thing: a window, the test scenes and the debug panel.
