# Contributing to Equilorien

Thanks for helping. Equilorien is a native C++20/Qt 6 Widgets application with a
strict separation between mathematics and presentation.

## Getting started

```sh
cmake --preset mingw-debug        # or: cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build --preset mingw-debug
ctest --preset mingw-debug
```

The build needs Qt 6.8 (Widgets; LinguistTools optional) and Ninja. Everything
else is vendored or project-local.

## Ground rules

- C++20 only. No C++23, no QML/Qt Quick, no Qt WebEngine, no Electron.
- The core modules must not include Qt. Business mathematics never lives in a
  widget.
- Do not fabricate values. Unknown is represented as unknown, never as zero.
- A heuristic result is never reported as optimal.
- Generated schedules pass the independent validator before they are offered.
- New user-facing strings are wrapped in `tr()`.

## Before opening a pull request

1. Build without warnings (`-Wall -Wextra -Wpedantic -Wshadow`).
2. Run the full suite: `ctest --preset mingw-debug`.
3. Add or update tests for the behavior you change. Mathematical changes need a
   reference fixture or an independently computed expectation.
4. Update the relevant documentation in `docs/` if the architecture or a
   mathematical assumption changes.

## Commit messages

Use Conventional Commits (`feat(scheduling): ...`, `fix(persistence): ...`,
`test(allocation): ...`, `docs: ...`, `build: ...`, `chore: ...`). Keep each
commit focused and explain the *why* in the body when it is not obvious.

## Reporting bugs

Include the platform, the steps to reproduce, the expected and actual behavior,
and - if the workspace is involved - a database you are able to share after
removing private data. Never attach a real personal database without checking
its contents first.

## License

Contributions are accepted under GPL-3.0-or-later, matching the project.
