# Building

## Toolchain requirements

From `CMakeLists.txt` and the CI workflows:

- CMake 3.24 or newer (the presets declare the same minimum).
- Ninja (the presets and CI use it).
- A C++20 compiler. CI builds with MSVC on Windows, GCC on Linux and Clang on
  macOS.
- Qt 6.8 with Widgets for the desktop application. LinguistTools is optional;
  without it the translation targets are skipped.
- SQLite is vendored in `third_party/sqlite`, so nothing has to be installed for
  the persistence layer.

The core and the CLI do not need Qt. That is what makes a headless build
possible.

## The CMake options

All are defined at the top level:

| Option | Default | Effect |
|---|---|---|
| `EQUILORIEN_BUILD_DESKTOP` | `ON` | Builds `src/Desktop` (needs Qt 6 Widgets). |
| `EQUILORIEN_BUILD_CLI` | `ON` | Builds `equilorien-cli`. |
| `EQUILORIEN_BUILD_TESTS` | `ON` | Enables CTest and the test tree. |
| `EQUILORIEN_BUILD_BENCHMARKS` | `OFF` | Adds `benchmarks/` when it has a build file. |

## CMake presets

`CMakePresets.json` defines `mingw-debug` and `mingw-release` (plus build and
test presets). They are Windows/MinGW presets and point at project-local
toolchains:

- Compilers: `.deps/Qt/Tools/mingw1310_64/bin/g++.exe` and `gcc.exe`.
- Qt prefix: `.deps/Qt/6.8.3/mingw_64`.
- `PATH` prepends the MinGW and Qt `bin` directories.

```sh
cmake --preset mingw-debug
cmake --build --preset mingw-debug --parallel
ctest --preset mingw-debug
```

`.deps/` is gitignored; it must already exist on the machine (Qt was installed
there with `aqtinstall`, and `.deps/qtvenv` is a Python virtual environment that
holds the pinned formatting tools). The presets do not provision it.

On other platforms, configure directly with the system Qt:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Outputs go to `<build>/bin`: the desktop application `equilorien` and the
headless tool `equilorien-cli`.

## Configuring a headless build

Turn off the desktop target. This is exactly what the sanitizer and static
analysis jobs do:

```sh
cmake -S . -B build-headless -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DEQUILORIEN_BUILD_DESKTOP=OFF
cmake --build build-headless --parallel
ctest --test-dir build-headless --output-on-failure
```

Qt is not required for this configuration because `src/Desktop` is never added.

## Running one module's tests

Each module registers one CTest entry, usually named after the module
(`allocation`, `scheduling`, `persistence`, `application`, `corpus`, ...); the
Responsibilities and Projects entries are named after their test executables
(`equilorien_responsibilities_tests`, `equilorien_projects_tests`). Filter with a
regex:

```sh
# with a preset
ctest --preset mingw-debug -R allocation --output-on-failure

# with a plain build directory
ctest --test-dir build -R scheduling --output-on-failure
```

You can also run the test executable directly, for example
`build/bin/equilorien_allocation_tests` (under a preset,
`build/mingw-debug/bin/equilorien_allocation_tests`). The desktop tests are
separate entries and run offscreen: `desktop_smoke`, `desktop_features`,
`desktop_academic_workflows`.

List everything CTest knows with `ctest --test-dir build -N`. The number of
entries changes as modules land; do not rely on a count quoted in older docs.

## Formatting and static analysis

The exact formatter version used by CI is **clang-format 22.1.8**
(`.github/workflows/quality.yml`). The repository ships `.clang-format`
(C++20, 4-space indent, 120 columns, Allman braces for functions, K&R for
control statements).

On Windows the pinned binary is in the project-local virtual environment:

```powershell
.deps/qtvenv/Scripts/clang-format.exe --dry-run --Werror <files>
```

Anywhere else:

```sh
pip install clang-format==22.1.8
clang-format --dry-run --Werror <files>
```

Static analysis uses `clang-tidy` with `.clang-tidy`. Configure once so
`compile_commands.json` exists (`CMAKE_EXPORT_COMPILE_COMMANDS` is already `ON`
in `CMakeLists.txt`), then:

```sh
clang-tidy -p build src/Application/PlanningPipeline.cpp
```

CI runs both gates only on changed files under `src/Core`, `src/Allocation`,
`src/Scheduling`, `src/Application` and `src/Cli`.
