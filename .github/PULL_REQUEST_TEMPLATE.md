## What changed

Describe the change and why it is needed.

## How it was verified

- [ ] Builds without warnings
- [ ] `ctest` passes
- [ ] New or updated tests cover the change
- [ ] Mathematical changes include a reference or independently computed expectation

## Checklist

- [ ] C++20 only; no Qt in the core modules
- [ ] Unknown values stay unknown (no fabricated zero)
- [ ] Heuristic results are not reported as optimal
- [ ] Generated schedules are validated independently
- [ ] User-facing strings use `tr()`
- [ ] Documentation updated when assumptions changed
