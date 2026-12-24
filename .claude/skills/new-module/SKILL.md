---
name: new-module
description: Scaffold a new C++ module (airship.<area>) with its CMake library target and Catch2 test target, following this project's conventions. Use when adding a new area such as sim, game or audio, or a new partition to an existing module.
---

# Adding a module

Read the "Code conventions" section of `CLAUDE.md` first; this skill is the mechanical part. `src/core` is the smallest complete example and `src/platform` shows a module that wraps a third-party library.

In what follows `<area>` is the module's short name, for example `sim`.

## A new module

1. **`src/<area>/<area>.cppm`**, the primary interface. Start it with a comment saying what the module is for and what it must not depend on.

   ```cpp
   // airship.<area>: <one sentence>.
   export module airship.<area>;

   import std;

   export namespace airship::<area> {

   } // namespace airship::<area>
   ```

   If the module will have several parts, make each part a partition file (see below) and have this file only re-export them, as `src/core/core.cppm` does.

2. **`src/<area>/CMakeLists.txt`**. List every file by name; no globbing. Interface files (`.cppm`) go in the `CXX_MODULES` file set, implementation files (`.cpp`) under `PRIVATE`.

   ```cmake
   add_library(airship_<area>)
   add_library(airship::<area> ALIAS airship_<area>)

   target_sources(airship_<area> PUBLIC FILE_SET CXX_MODULES FILES <area>.cppm)
   target_link_libraries(airship_<area> PUBLIC airship::core)

   airship_target_warnings(airship_<area>)
   ```

   A module named in an `import` inside a `.cppm` file is a `PUBLIC` dependency. One imported only by `.cpp` files is `PRIVATE`.

3. **Top-level `CMakeLists.txt`**: add `add_subdirectory(src/<area>)` after the modules it depends on.

4. **`tests/<area>/<area>.test.cpp`**. Catch2 is the one place where `#include` is allowed outside a wrapper module, and the includes go before the imports.

   ```cpp
   #include <catch2/catch_test_macros.hpp>

   import std;
   import airship.<area>;

   TEST_CASE("<what is true>", "[<area>]") {
   }
   ```

5. **`tests/CMakeLists.txt`**:

   ```cmake
   airship_add_test(<area>_tests SOURCES <area>/<area>.test.cpp LIBRARIES airship::<area>)
   ```

   Add `LOADS_GPU_DRIVER` only if the tests create a `gfx::Device`.

6. Format, build and check:

   ```sh
   git add -N src/<area> tests/<area>
   tools/format.sh
   cmake --workflow --preset dev
   tools/tidy.sh build/dev
   ```

   `tools/format.sh` only looks at files Git knows about, so new files are skipped until Git is told of them. `git add -N` does that and no more: it records that the files exist without staging their contents, so what goes into the commit is still decided when committing. Git refuses to stash while files are in that state; `git add` them, or `git reset` them, first. The formatter also decides how the CMake calls above are wrapped. A new module means a fresh configure, which the workflow does. CI runs clang-tidy over every file, and it should have nothing to say about a new one.

   On Windows the preset is `windows-dev`; `dev` is for Linux only. The scripts under `tools/` are Bash, so they need one there (Git for Windows comes with one); `tools/format.sh` has not been tried on Windows, and CI's Format job judges the formatting either way. `tools/tidy.sh` is not run there: it reads a Clang build, and CI's Linux job covers it.

7. Update the module table in `docs/PLAN.md` section 3 if the module is not already in it, and the CodeRabbit path instructions in `.coderabbit.yaml` if the module has rules of its own.

## A new partition in an existing module

1. `src/<area>/<part>.cppm` beginning `export module airship.<area>:<part>;`.
2. `export import :<part>;` in `src/<area>/<area>.cppm`.
3. Add the file to the `CXX_MODULES` list in `src/<area>/CMakeLists.txt`.
4. If it has an implementation file, that file begins `module airship.<area>;` (no partition name) and is listed under `PRIVATE`.

## Rules that are easy to break

- `airship.sim`, `airship.game` and `airship.terrain` must not import `airship.gfx`, `airship.platform` or `airship.ui`, directly or through another module. They have to run headless.
- A third-party header is included in exactly one module's global module fragment (the part between `module;` and `export module ...;`), and that module re-exports what the rest of the code needs. If the new module wraps a library, add the library to `vcpkg.json`, `find_package` it in the top-level `CMakeLists.txt`, link it `PRIVATE`, and record it in `docs/PLAN.md` section 2.
- The standard library is only ever `import std;`.
- Vectors and matrices are GLM's, through `import glm;`. Link `glm::module`, and link it `PUBLIC` if a `.cppm` file imports it, as `src/scene/CMakeLists.txt` does.
- The code has to build with MSVC as well as Clang. The `Windows (release)` job is the judge; do not add compiler-specific branches.
- New simulation or game logic comes with tests.
