# Demonstration videos

Reproducible, headless recordings of the real Equilorien desktop application.
Nothing in this suite imitates the interface: the driver builds the actual
`MainWindow`, connects it to the actual `ApplicationWorkspaceFacade` over an
isolated SQLite workspace, performs scripted user actions and streams the
rendered frames to ffmpeg.

## Deliverables

| Video | Duration | Chapters | Script |
| --- | --- | --- | --- |
| `01-product-overview` | 2:39 | 10 | `scripts/demos/scripts/01-product-overview.json` |
| `02-academic-intelligence` | 2:38 | 10 | `scripts/demos/scripts/02-academic-intelligence.json` |
| `03-decisions-and-mathematics` | 1:41 | 8 | `scripts/demos/scripts/03-decisions-and-mathematics.json` |
| `04-scheduling-and-coordination` | 2:28 | 9 | `scripts/demos/scripts/04-scheduling-and-coordination.json` |
| `05-technical-and-operational` | 2:10 | 9 | `scripts/demos/scripts/05-technical-and-operational.json` |
| `05b-read-only-workspace` (supplement) | 0:30 | 1 | `scripts/demos/scripts/05b-read-only-workspace.json` |

All are 1920x1080, 30 fps, H.264 (`yuv420p`) MP4 with embedded chapter metadata
and burned-in English captions. The durations are shorter than the planning
guidance for the long videos: every feature that is demonstrated is shown
completely, and extending a chapter is a matter of adding actions and holds to
its script. Completeness was preferred over padding.

The MP4 files are **not** committed. They live in `artifacts/demos/` (ignored by
`artifacts/.gitignore`) together with `SHA256SUMS`. The coverage manifest and
contact sheets under `docs/demos/` are committed.

## Regenerating

Prerequisites: the project toolchain (CMake, Ninja, Qt 6.8, MinGW on Windows),
and `ffmpeg`/`ffprobe` on `PATH`.

```sh
# every video, then verification
scripts/generate-demos.sh
scripts/verify-demos.sh

# one video
scripts/generate-demos.sh --only 03

# one chapter of one video; the video is re-assembled from the other clips
scripts/generate-demos.sh --only 05 --chapter undo
```

`generate-demos.sh` builds the real application and the driver
(`tests/Desktop/demo_recorder.cpp`), seeds one database per video, records every
chapter as an independent clip, concatenates them, embeds chapters and writes
`SHA256SUMS` and `docs/demos/coverage.json`. It fails when a chapter cannot be
recorded or when a required video is missing.

Each chapter is recorded in its own process against a fresh copy of the seeded
database, so a chapter never depends on what an earlier chapter changed.

On Linux, run under a virtual display:

```sh
xvfb-run -a -s "-screen 0 1920x1080x24" scripts/generate-demos.sh
```

## The driver and the script format

`demo_recorder` is a small Qt executable linked against `equilorien_ui`. A
script is JSON:

```json
{
  "id": "01-product-overview",
  "title": "Product overview",
  "persona": "high-school",
  "anchor": "2026-12-21",
  "database": "artifacts/demos/db/01-product-overview.db",
  "chapters": [
    { "id": "today", "title": "Today", "caption": "...",
      "actions": [
        { "navigate": 0, "hold": 4 },
        { "combo": { "name": "View mode", "text": "Table" }, "hold": 4 },
        { "click": "Refresh", "hold": 2 }
      ] }
  ]
}
```

An action performs one verb and then holds the resulting state for `hold`
seconds at 30 fps. Holds repeat the *same rendered frame*, so timing comes from
the frame count, not from sleeping. Supported verbs:

| Verb | Meaning |
| --- | --- |
| `navigate` | switch workspace by index |
| `click` | click a visible, enabled button by its text |
| `capture` | type into quick capture and press Capture |
| `search` | set the responsibilities search field |
| `type` | set a line edit by placeholder prefix |
| `combo` | select a combo box by accessible name or visible index, by item index or text |
| `spin` | set a visible spin box or double spin box by index |
| `tab` | switch the visible tab widget |
| `selectRow` | select a row in a visible table or in a list by accessible name |
| `scroll` | set the visible page scroll bar |
| `trigger` | trigger an enabled `QAction` (menus are refreshed first) |
| `waitFor` / `expect` | poll until the UI contains a text, with a bounded timeout |
| `confirm` | let the action confirm the standard question dialog |

A modal dialog that was not requested with `"confirm": true` is closed by a
guard and the action fails. The driver never fabricates an answer to a dialog it
did not script.

`persona` selects a deterministic dataset from `demo_datasets.cpp`; several
personas can be combined with a comma (`"club-leader,tutoring-coordinator"`).
The datasets are synthetic and fixed:

* `high-school` - a student with four demanding courses, competing deadlines
  and an overloaded evening.
* `exam-preparation` - three finals in three days, low preparedness, protected
  rest and tightly packed sessions.
* `club-leader` - six members with availability, roles, skills and fixed
  commitments, plus a bookable workshop room.
* `tutoring-coordinator` - two tutors, three student requests, preferences,
  availability and a tutoring room.
* `research-team` - a supervisor deadline, experiments, reading and team
  meetings.
* `disruption-recovery` - overlapping commitments and planned sessions that no
  longer fit.
* `decision-uncertainty` - competing irreversible options, benefit models,
  decision runs, scenarios and a calibration proposal.

Dates are offsets from `anchor` (`2026-12-21` by default), so the datasets are
fixed. Two deliberate exceptions keep the Today page meaningful on any day:
the "next session" in the exam dataset starts 30 minutes after seeding, and the
Today page itself reads the machine clock. For byte-level reproducibility use
the same anchor date and the same day. The driver forces English formatting and
a scale factor of 1, and isolates `QSettings` through Qt's test mode.

## Coverage

`docs/demos/coverage.json` is produced in two steps. `demo_recorder
--coverage` reads `docs/demos/feature-inventory.json` and the durations of the
recorded chapter clips and writes a raw manifest; then
`scripts/demos/normalize-coverage.py` turns it into the shape the requirements
certifier accepts:

* `video` is the real file path (`artifacts/demos/<id>.mp4`), not a bare name;
* `evidence` is a non-empty list of existing files (the chapter clip and its
  `.chapter.json` timing record);
* `specificationRef` is one ledger requirement id (`PLAN-61`), resolved from the
  first section named by the inventory reference, so it always matches exactly
  one requirement;
* `startSeconds`/`endSeconds` come from the recorded chapter timing, so
  `endSeconds > startSeconds >= 0`;
* one feature per user-facing ledger requirement is added from
  `scripts/demos/requirement-coverage.json`, which maps each requirement to the
  chapter that shows its user-facing surface.

Features whose chapter was never recorded are omitted instead of being emitted
with `-1..-1` and `verified: false`: the certifier treats an unverified feature
as a failure, and a feature that was not recorded must not claim a time range.

```json
{
  "schemaVersion": 1,
  "inventory": "feature-inventory.json",
  "features": [
    {
      "id": "requirement.PLAN-61",
      "title": "Calendar views",
      "specificationRef": "PLAN-61",
      "video": "artifacts/demos/04-scheduling-and-coordination.mp4",
      "chapter": "calendar-views",
      "startSeconds": 0.0,
      "endSeconds": 20.0,
      "scenario": "The 'calendar-views' chapter shows the user-facing surface of Calendar views.",
      "expectedBehavior": "...",
      "evidence": [
        "artifacts/demos/clips/04-scheduling-and-coordination/calendar-views.mp4",
        "artifacts/demos/clips/04-scheduling-and-coordination/calendar-views.mp4.chapter.json"
      ],
      "verified": true,
      "status": "covered"
    }
  ],
  "summary": { "total": 179, "covered": 179, "verified": 179, "notCovered": 0 }
}
```

`verified` is true only when `verify-demos.sh` passed for that video in the same
artifacts directory.

Not covered by a recorded chapter, and why:

* The CLI is headless and has no window to record; `requirement.PLAN-127` points
  at the Settings/About surface, and the commands themselves are covered by the
  CLI test suite.
* The first-launch dialog appears only without a workspace and is modal;
  `requirement.PLAN-101` points at the Settings workspace tab, which shows the
  same workspace-choice surface, not the modal itself.
* Modal editors (new responsibility, bulk edit, participant dialogs, import
  dialogs, timetable OCR) and the command palette would need scripted dialog
  interaction; the driver refuses to fake it.
* The workspace and Edit menus cannot be captured with `QWidget::grab()`
  because menus are separate top-level windows; undo/redo is still shown through
  the real `QAction`.

Adding a demonstration for one of these means adding the corresponding actions
to a script (and, for dialogs, adding a scripted dialog interaction to the
driver) - never drawing the dialog by hand.

## Verification

`verify-demos.sh` checks every MP4 with ffprobe/ffmpeg:

* it decodes without errors;
* the video stream is H.264, 1920x1080, `yuv420p`, 30 fps;
* the duration is positive;
* the number of embedded chapters matches the generated ffmetadata;
* `blackdetect` finds no black interval of a second or more;
* `freezedetect` reports no frozen sequence of 30 seconds or more (static
  screens are expected in a UI demonstration; a long freeze means the capture
  stopped following the script);
* `SHA256SUMS` still matches.

It then extracts a contact sheet (one frame every 20 s, 5x5 tiles) and one
thumbnail per chapter into `docs/demos/contact-sheets/`, and refreshes the
`verified` flags of the coverage manifest. The per-video report is written to
`artifacts/demos/verification.txt`.

## Publishing

The videos are build outputs, not source. To publish them:

* as CI artifacts: upload `artifacts/demos/*.mp4` and `SHA256SUMS` from the demo
  job (the integrator owns `.github/workflows`; see the proposal below);
* as release assets: `gh release upload <tag> artifacts/demos/*.mp4 artifacts/demos/SHA256SUMS`.

Suggested CI job (not added here because workflows are owned by the
integrator):

```yaml
  demos:
    runs-on: ubuntu-24.04
    steps:
      - uses: actions/checkout@v4
      - name: Install tools
        run: sudo apt-get update && sudo apt-get install -y ninja-build ffmpeg xvfb qt6-base-dev
      - name: Build
        run: |
          cmake -S . -B build/work-demo -G Ninja -DCMAKE_BUILD_TYPE=Release \
            -DEQUILORIEN_BUILD_DESKTOP=ON
          cmake --build build/work-demo --target demo_recorder
      - name: Record and verify
        run: |
          xvfb-run -a -s "-screen 0 1920x1080x24" scripts/generate-demos.sh
          xvfb-run -a -s "-screen 0 1920x1080x24" scripts/verify-demos.sh
      - uses: actions/upload-artifact@v4
        with:
          name: equilorien-demos
          path: |
            artifacts/demos/*.mp4
            artifacts/demos/SHA256SUMS
            docs/demos/coverage.json
            docs/demos/contact-sheets/
```

## Platform notes

The offscreen Qt platform on the development machine has no font database and
renders every glyph as a box, so recordings use the native platform on Windows
and `xvfb-run` with the `xcb` platform on Linux. On a machine without a display
or fonts, the video would be unreadable even though the driver would succeed -
run `verify-demos.sh` and inspect a contact sheet before publishing.
