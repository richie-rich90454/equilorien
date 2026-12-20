# Security policy

## Supported versions

The latest release on `main` receives security fixes.

## Reporting a vulnerability

Please **do not open a public issue** for a security problem. Report it privately
through GitHub's [private vulnerability reporting](../../security/advisories/new)
or by contacting the maintainer listed on the repository profile.

Include the affected version or commit, the platform, a description of the
impact, and steps or a proof of concept to reproduce it.

You can expect an acknowledgement within a few days and a coordinated
disclosure once a fix is available.

## What matters most here

Equilorien is local-first. The highest-impact areas are:

- SQLite file handling: opening, classifying, migrating and restoring databases
  (an unrelated or malicious database must never be overwritten or adopted).
- Imported files: ICS, CSV, JSON interchange and OCR text are untrusted input.
- Path handling in portable mode and attachment references.
- Any future network-facing coordination service (none ships today).

## Scope notes

- The application does not send telemetry or upload data.
- The database is not encrypted by default; it relies on operating-system file
  permissions. Backup destinations are chosen by the user.
- Third-party OCR engines, when configured locally, are outside the project's
  control.
