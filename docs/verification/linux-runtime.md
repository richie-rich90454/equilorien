# Linux runtime verification

Date: 2026-06-21. Verified on this machine only; nothing below is copied from other platforms.

## Environment

- Host: Windows, repository at `C:\Users\rjian\Desktop\equilora` (git repo)
- Runtime: WSL 2, distro Ubuntu, kernel `6.6.87.2-microsoft-standard-WSL2` (x86_64)
- User: `rjian`, uid 1000 (non-root, so file permissions are enforced)
- gcc/g++: `gcc (Ubuntu 13.3.0-6ubuntu2~24.04.2) 13.3.0`
- cmake: `cmake version 3.28.3`
- ninja: `1.11.1`
- Qt: not installed in WSL

Note: every `wsl.exe` invocation prints a one-line warning (garbled UTF-16 text about
`localhost` proxy handling). It comes from the WSL host configuration, not from Equilorien,
and does not affect the results.

The working tree also contained concurrent in-progress changes to `src/Coordination`,
`src/Application`, `src/Desktop` and `src/Persistence` made by another agent. This run built
and tested exactly that working tree; nothing in those areas failed.

## Configure and build (headless)

```sh
cd /mnt/c/Users/rjian/Desktop/equilora
cmake -S . -B build/linux-verify -G Ninja -DCMAKE_BUILD_TYPE=Release -DEQUILORIEN_BUILD_DESKTOP=OFF
cmake --build build/linux-verify
```

Result: **PASS**. Configure completed with GNU 13.3.0 (C and C++), pthread found,
`EQUILORIEN_BUILD_DESKTOP=OFF` so `src/Desktop` was not built. Build linked all
products: 296/296 build steps, including `bin/equilorien-cli` and every test
executable. No warnings were reported in the tail of the build log.

## Test suite (ctest)

```sh
ctest --test-dir build/linux-verify --output-on-failure
```

Result: **63/63 ctest entries passed, 0 failed** (`100% tests passed`,
total test time 77.38 s).

Per-suite assertion totals, from running each test executable directly:

| Suite | Tests | Failures |
|---|---|---|
| academics | 135 | 0 |
| allocation | 25 | 0 |
| application | 79 | 0 |
| coordination | 61 | 0 |
| core | 40 | 0 |
| corpus | 84 | 0 |
| decisions | 63 | 0 |
| explanations | 16 | 0 |
| insights | 20 | 0 |
| interoperability | 64 | 0 |
| persistence | 82 | 0 |
| platform | 20 | 0 |
| projects | 16 | 0 |
| responsibilities | 56 | 0 |
| scenarios | 28 | 0 |
| scheduling | 79 | 0 |
| **Total** | **868** | **0** |

The Qt desktop test suite (`tests/Desktop`) was not built because Qt is unavailable.

## CLI runtime checks

Script used: `build/linux-verify/verify-runtime.sh` (throwaway, in the ignored build
directory). Working directory `/tmp/equilorien-verify` (Linux ext4 filesystem) unless noted.
CLI: `build/linux-verify/bin/equilorien-cli`.

### create-database / validate-database

```sh
equilorien-cli create-database main.sqlite
equilorien-cli validate-database main.sqlite
```

PASS. `created=main.sqlite` (exit 0). Validation printed
`kind=current Equilorien database`, `application_id=1162955858`, `user_version=6`,
`equilorien=yes`, `detail=up to date`, `integrity=ok` (exit 0).

### import-ics / export-ics round trip (UTF-8 event + all-day event)

Input ICS had two events:

- UTF-8 timed event: summary `Entretien pédagogique — Séance №3 (数学)`,
  description `Ligne UTF-8: ça marche ✓`, location `Salle Müller`, `DTSTART:20260602T090000Z`
- All-day event: `DTSTART;VALUE=DATE:20260610`, summary `Journée fériée`

```sh
equilorien-cli import-ics utf8.ics main.sqlite
equilorien-cli export-ics main.sqlite out.ics
```

PASS. Import: `events=2 created=2 updated=0 adopted=0 skipped=0 unresolved=0` (exit 0).
Export: `exported=2` (exit 0). The exported file keeps the UID, the exact UTF-8 summary,
description and location, the UTC start/end of the timed event, and the all-day event as
`DTSTART;VALUE=DATE:20260610` with no `DTEND`. `STATUS:confirmed` is added. Text round
trips unchanged. The input fixture used LF line endings and the parser accepted them.

### Database path with spaces and non-ASCII characters

Path: `/tmp/equilorien-verify/space dir/café ünï/évaluation.sqlite`.

PASS. `create-database` (exit 0), `validate-database` (integrity ok, exit 0),
`import-ics` (`created=2`, exit 0) and `export-ics` to
`space dir/café ünï/export ok.ics` (`exported=2`, exit 0) all work with the combined
space + accented + non-ASCII path.

### Read-only directory (chmod 555)

```sh
mkdir ro-dir && chmod 555 ro-dir
equilorien-cli create-database ro-dir/new.sqlite
```

PASS (correct rejection). Exit 1 with `error: open database: unable to open database file`.
No file was created.

### Read-only database (chmod 444)

Database created, then `chmod 444`:

- Write (`import-ics ... ro.sqlite`): correctly rejected, exit 1,
  `error: step: attempt to write a readonly database`.
- Read (`validate-database ro.sqlite`): PASS, exit 0, same fields as above with
  `integrity=ok`.
- Read (`export-ics ro.sqlite ro-out.ics`): PASS, exit 0, `exported=0` (the database was
  empty because the write above failed).

So reads work on a read-only file and writes fail with a clear error instead of corrupting
it.

### import-csv / export-csv (responsibility family)

CSV: `id,title,status,deadline,description,notes` with one row
`11111111-1111-4111-8111-111111111111,Corriger copies,active,2026-07-01T00:00:00Z,Devoir n°3,priorité haute`.

PASS. Import: `kind=responsibility rows=1 imported=1 skipped=0 duplicates=0` (exit 0).
Export reproduced the same row exactly (UTF-8 `n°3`, `priorité haute` intact). Importing
the same file again: `imported=0 skipped=1 duplicates=1` (exit 0), i.e. duplicate
detection works.

First attempt used `status=open`, which the CLI rejected
(`row 2 status: expected one of: inbox, active, scheduled, in_progress, blocked, completed, archived`,
exit 1, nothing imported). That was invalid fixture data, not a defect; the fixture was
changed to `active`.

### prepare-transfer then validate-database on the copy

```sh
equilorien-cli prepare-transfer main.sqlite transfer/copy.sqlite
equilorien-cli validate-database transfer/copy.sqlite
```

PASS. `prepared=transfer/copy.sqlite kind=current Equilorien database
application_id=1162955858 user_version=6 integrity=ok` (exit 0). The copy validates
(`integrity=ok`, exit 0) and `export-ics` on the copy returns the same 2 events.

## Time zone and DST behavior

The DST-sensitive recurrence tests are in the scheduling suite, which passed (79/79).
The two DST-specific tests report OK:

- `recurrenceKeepsLocalTimeAcrossDst` (`tests/Scheduling/RecurrenceTests.cpp`)
- `recurrence_keeps_wall_clock_time_across_dst_transitions` (`tests/Scheduling/RecurrenceReferenceTests.cpp`)

Both build a minimal DST-aware zone in the test itself (UTC+1 winter / UTC+2 summer with a
spring-forward transition), so they exercise the recurrence logic deterministically and do
not depend on the system tz database or the `TZ` variable. The ICS CLI path uses UTC
(floating times are declared UTC at import; no TZID database is consulted), which is
consistent with the UTF-8 round trip above.

## Linux filesystem behavior demonstrated

- **Case sensitivity**: on ext4 (`/tmp`) `CaseProbe.txt` exists but `case[P]robe.txt` does not
  (`ls` exit 2). On the Windows mount (`/mnt/c`, DrvFs) the lowercase name resolves to the
  same file (`ls` exit 0). The build and runtime work on both filesystems, so the product
  does not rely on case-insensitive lookup.
- **Permissions**: `chmod 555` on an ext4 directory is enforced (`touch` inside →
  `Permission denied`), and the CLI's read-only checks above behave accordingly. On
  DrvFs (`/mnt/c`) file modes are ignored (a write into a `chmod 555` directory succeeds),
  so permission checks were deliberately run on `ext4` under `/tmp`.

## Not verified

- **Qt desktop application**: not built or run, because Qt is not installed in this WSL
  environment (`EQUILORIEN_BUILD_DESKTOP=OFF`; `tests/Desktop` was not built).
- **macOS**: not tested at all.
- **Windows**: not part of this run (only the WSL Linux side was exercised).
