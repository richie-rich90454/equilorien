# ADR 0001: Layered modules with a Qt-free core

## Status
Accepted.

## Context
The product spans mathematical optimization, persistence, interchange formats
and a native desktop interface. Embedding business mathematics in widgets would
make it untestable and impossible to run headless; making the core depend on Qt
would contaminate the mathematical layer with GUI types.

## Decision
- Dependencies point downward only: Core -> domain modules -> decision and
  optimization -> analysis -> persistence/interoperability -> application ->
  desktop.
- No module below `Desktop` includes Qt. The mathematical core is independently
  executable and tested through a dependency-free harness.
- The desktop reads through the narrow `WorkspaceFacade` interface and never
  talks to SQLite directly.
- One static library per module (not per source directory), with a single
  include root `src`.
- A headless `equilorien-cli` exposes the same core for validation, scripting
  and debugging.

## Consequences
The optimization and persistence layers are testable without a display, and the
UI can be rebuilt without touching the mathematics. The boundary is enforced by
build targets, not by convention alone.
