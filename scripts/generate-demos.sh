#!/usr/bin/env bash
# Regenerates the demonstration videos from the real application.
#
#   scripts/generate-demos.sh                 # every video
#   scripts/generate-demos.sh --only 01       # one video (id prefix)
#   scripts/generate-demos.sh --only 01 --chapter today
#
# The driver is tests/Desktop/demo_recorder.cpp: it opens the real MainWindow
# over a real SQLite workspace, replays scripted user actions and streams the
# rendered frames to ffmpeg. Nothing here imitates the interface.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

BUILD_DIR="${BUILD_DIR:-$ROOT/build/work-demo}"
ARTIFACTS="${ARTIFACTS_DIR:-$ROOT/artifacts/demos}"
SCRIPTS_DIR="$ROOT/scripts/demos/scripts"
INVENTORY="$ROOT/docs/demos/feature-inventory.json"
COVERAGE="$ROOT/docs/demos/coverage.json"
REQUIREMENT_MAP="$ROOT/scripts/demos/requirement-coverage.json"
NORMALIZER="$ROOT/scripts/demos/normalize-coverage.py"
PYTHON="${PYTHON:-python3}"
JOBS="${JOBS:-8}"
ONLY=""
CHAPTER=""

while [ $# -gt 0 ]; do
    case "$1" in
        --only) ONLY="${2:-}"; shift 2 ;;
        --chapter) CHAPTER="${2:-}"; shift 2 ;;
        --help|-h)
            sed -n '2,9p' "$0"
            exit 0
            ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done

# --- toolchain ---------------------------------------------------------------
QT_PREFIX="${QT_PREFIX:-$ROOT/.deps/Qt/6.8.3/mingw_64}"
MINGW_BIN="${MINGW_BIN:-$ROOT/.deps/Qt/Tools/mingw1310_64/bin}"
if [ -d "$QT_PREFIX/bin" ]; then
    export PATH="$QT_PREFIX/bin:$MINGW_BIN:$PATH"
fi
if [ -d /c/msys64/ucrt64/bin ] && ! command -v ffmpeg >/dev/null 2>&1; then
    export PATH="/c/msys64/ucrt64/bin:$PATH"
fi
for tool in ffmpeg ffprobe cmake; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "required tool not found on PATH: $tool" >&2
        exit 2
    fi
done

# External programs on Windows accept C:/... paths; the shell stays POSIX.
to_native() {
    if command -v cygpath >/dev/null 2>&1; then
        cygpath -m "$1"
    else
        printf '%s' "$1"
    fi
}

# --- build -------------------------------------------------------------------
if [ ! -f "$BUILD_DIR/build.ninja" ]; then
    echo "== configuring $BUILD_DIR"
    cmake -S "$ROOT" -B "$(to_native "$BUILD_DIR")" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        "-DCMAKE_CXX_COMPILER=$(to_native "$MINGW_BIN/g++.exe")" \
        "-DCMAKE_C_COMPILER=$(to_native "$MINGW_BIN/gcc.exe")" \
        "-DCMAKE_PREFIX_PATH=$(to_native "$QT_PREFIX")" \
        -DEQUILORIEN_BUILD_DESKTOP=ON
fi
echo "== building the real application and the demo driver"
cmake --build "$(to_native "$BUILD_DIR")" --target equilorien demo_recorder -j "$JOBS"

DRIVER="$BUILD_DIR/bin/demo_recorder"
if [ -f "$DRIVER.exe" ]; then
    DRIVER="$DRIVER.exe"
fi
if [ ! -f "$DRIVER" ]; then
    echo "demo driver was not built: $DRIVER" >&2
    exit 2
fi
DRIVER="$(to_native "$DRIVER")"

mkdir -p "$ARTIFACTS/db" "$ARTIFACTS/clips" "$ARTIFACTS/logs"

script_id() {
    sed -n 's/^[[:space:]]*"id": *"\([^"]*\)".*/\1/p' "$1" | head -n 1
}

REQUIRED_VIDEOS=(
    01-product-overview
    02-academic-intelligence
    03-decisions-and-mathematics
    04-scheduling-and-coordination
    05-technical-and-operational
)

recorded=()
for script in "$SCRIPTS_DIR"/*.json; do
    [ -f "$script" ] || continue
    vid="$(script_id "$script")"
    [ -n "$vid" ] || { echo "no id in $script" >&2; exit 2; }
    if [ -n "$ONLY" ] && [ "${vid#"$ONLY"}" = "$vid" ]; then
        continue
    fi

    echo "== $vid"
    db="$ARTIFACTS/db/$vid.db"
    "$DRIVER" --script "$(to_native "$script")" --seed-only \
        --database "$(to_native "$db")" | tee "$ARTIFACTS/logs/$vid-seed.log"

    chapters="$("$DRIVER" --script "$(to_native "$script")" --list-chapters | tr -d '\r')"
    [ -n "$chapters" ] || { echo "$vid has no chapters" >&2; exit 3; }

    clip_dir="$ARTIFACTS/clips/$vid"
    mkdir -p "$clip_dir"
    for chapter in $chapters; do
        if [ -n "$CHAPTER" ] && [ "$chapter" != "$CHAPTER" ]; then
            continue
        fi
        # Every chapter starts from the same seeded state, so recording order
        # cannot change what is demonstrated.
        cp "$db" "$ARTIFACTS/db/$vid.$chapter.db"
        "$DRIVER" --script "$(to_native "$script")" --chapter "$chapter" \
            --database "$(to_native "$ARTIFACTS/db/$vid.$chapter.db")" \
            --out "$(to_native "$clip_dir/$chapter.mp4")" \
            | tee "$ARTIFACTS/logs/$vid-$chapter.log"
    done

    # A video is only assembled when every chapter exists; a partial run is a
    # failure, never a shorter silent video.
    missing=0
    : > "$clip_dir/concat.txt"
    for chapter in $chapters; do
        if [ ! -f "$clip_dir/$chapter.mp4" ]; then
            echo "missing chapter clip: $vid/$chapter" >&2
            missing=1
        fi
        printf "file '%s.mp4'\n" "$chapter" >> "$clip_dir/concat.txt"
    done
    if [ "$missing" -ne 0 ]; then
        exit 3
    fi

    "$DRIVER" --script "$(to_native "$script")" --ffmeta \
        --clips "$(to_native "$ARTIFACTS/clips")" --output "$(to_native "$ARTIFACTS/$vid.ffmeta")"

    ffmpeg -hide_banner -loglevel error -y \
        -f concat -safe 0 -i "$clip_dir/concat.txt" \
        -i "$ARTIFACTS/$vid.ffmeta" \
        -map 0 -map_metadata 1 -map_chapters 1 \
        -c copy "$ARTIFACTS/$vid.mp4"
    recorded+=("$vid")
done

if [ -z "$ONLY" ] && [ -z "$CHAPTER" ]; then
    for required in "${REQUIRED_VIDEOS[@]}"; do
        found=0
        for vid in "${recorded[@]:-}"; do
            [ "$vid" = "$required" ] && found=1
        done
        if [ "$found" -eq 0 ]; then
            echo "required demonstration was not generated: $required" >&2
            exit 4
        fi
    done
fi

# --- checksums ---------------------------------------------------------------
if compgen -G "$ARTIFACTS/*.mp4" > /dev/null; then
    ( cd "$ARTIFACTS" && sha256sum ./*.mp4 > SHA256SUMS )
    echo "== wrote $ARTIFACTS/SHA256SUMS"
fi

# --- coverage manifest -------------------------------------------------------
# The driver reports the inventory verbatim; the normalizer turns that into the
# certified shape (existing video/evidence paths, one resolvable spec ref) and
# adds one feature per user-facing ledger requirement.
RAW_COVERAGE="$ARTIFACTS/coverage.raw.json"
"$DRIVER" --coverage \
    --inventory "$(to_native "$INVENTORY")" \
    --scripts "$(to_native "$SCRIPTS_DIR")" \
    --clips "$(to_native "$ARTIFACTS/clips")" \
    --output "$(to_native "$RAW_COVERAGE")"
"$PYTHON" "$(to_native "$NORMALIZER")" \
    --root "$(to_native "$ROOT")" \
    --coverage "$(to_native "$RAW_COVERAGE")" \
    --ledger "$(to_native "$ROOT/docs/requirements/ledger.json")" \
    --scripts "$(to_native "$SCRIPTS_DIR")" \
    --clips "$(to_native "$ARTIFACTS/clips")" \
    --artifacts "$(to_native "$ARTIFACTS")" \
    --mapping "$(to_native "$REQUIREMENT_MAP")" \
    --output "$(to_native "$COVERAGE")"

echo "== done: ${recorded[*]:-}"
