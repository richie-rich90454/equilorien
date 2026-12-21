#!/usr/bin/env bash
# Verifies the generated demonstration videos and extracts review material.
#
#   scripts/verify-demos.sh
#
# For every MP4 in artifacts/demos it checks that the file decodes, that the
# stream is 1920x1080 H.264 at 30 fps, that the duration is positive, that the
# chapters embedded by generate-demos.sh are present, and that the picture is
# neither black nor frozen for an implausible stretch. Contact sheets and one
# thumbnail per chapter are written to docs/demos/contact-sheets/.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

ARTIFACTS="${ARTIFACTS_DIR:-$ROOT/artifacts/demos}"
SHEETS="$ROOT/docs/demos/contact-sheets"
INVENTORY="$ROOT/docs/demos/feature-inventory.json"
COVERAGE="$ROOT/docs/demos/coverage.json"
SCRIPTS_DIR="$ROOT/scripts/demos/scripts"
REQUIREMENT_MAP="$ROOT/scripts/demos/requirement-coverage.json"
NORMALIZER="$ROOT/scripts/demos/normalize-coverage.py"
PYTHON="${PYTHON:-python3}"
REPORT="$ARTIFACTS/verification.txt"
VERIFIED="$ARTIFACTS/clips/verified.txt"

QT_PREFIX="${QT_PREFIX:-$ROOT/.deps/Qt/6.8.3/mingw_64}"
MINGW_BIN="${MINGW_BIN:-$ROOT/.deps/Qt/Tools/mingw1310_64/bin}"
if [ -d "$QT_PREFIX/bin" ]; then
    export PATH="$QT_PREFIX/bin:$MINGW_BIN:$PATH"
fi
if [ -d /c/msys64/ucrt64/bin ] && ! command -v ffmpeg >/dev/null 2>&1; then
    export PATH="/c/msys64/ucrt64/bin:$PATH"
fi
for tool in ffmpeg ffprobe; do
    command -v "$tool" >/dev/null 2>&1 || { echo "required tool not found: $tool" >&2; exit 2; }
done

to_native() {
    if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else printf '%s' "$1"; fi
}

mkdir -p "$SHEETS" "$ARTIFACTS"
: > "$REPORT"
: > "$VERIFIED"

shopt -s nullglob
videos=("$ARTIFACTS"/*.mp4)
shopt -u nullglob
if [ "${#videos[@]}" -eq 0 ]; then
    echo "no MP4 files in $ARTIFACTS; run scripts/generate-demos.sh first" >&2
    exit 1
fi

failures=0
for video in "${videos[@]}"; do
    id="$(basename "$video" .mp4)"
    echo "== $id"
    problems=()

    # -- stream facts ---------------------------------------------------------
    width="$(ffprobe -v error -select_streams v:0 -show_entries stream=width -of csv=p=0 "$video")"
    height="$(ffprobe -v error -select_streams v:0 -show_entries stream=height -of csv=p=0 "$video")"
    codec="$(ffprobe -v error -select_streams v:0 -show_entries stream=codec_name -of csv=p=0 "$video")"
    pix_fmt="$(ffprobe -v error -select_streams v:0 -show_entries stream=pix_fmt -of csv=p=0 "$video")"
    fps="$(ffprobe -v error -select_streams v:0 -show_entries stream=r_frame_rate -of csv=p=0 "$video")"
    duration="$(ffprobe -v error -show_entries format=duration -of csv=p=0 "$video")"

    [ "$width" = "1920" ] && [ "$height" = "1080" ] || problems+=("resolution ${width}x${height}")
    [ "$codec" = "h264" ] || problems+=("codec $codec")
    [ "$pix_fmt" = "yuv420p" ] || problems+=("pixel format $pix_fmt")
    [ "$fps" = "30/1" ] || problems+=("frame rate $fps")
    awk -v d="$duration" 'BEGIN { exit !(d > 1) }' || problems+=("duration $duration")

    # -- decodable ------------------------------------------------------------
    decode_errors="$(ffmpeg -hide_banner -v error -i "$video" -f null - 2>&1 || true)"
    [ -z "$decode_errors" ] || problems+=("decode errors")

    # -- chapters -------------------------------------------------------------
    chapter_count="$(ffprobe -v error -show_chapters -of csv=p=0 "$video" | grep -c . || true)"
    expected_chapters=0
    if [ -f "$ARTIFACTS/$id.ffmeta" ]; then
        expected_chapters="$(grep -c '^\[CHAPTER\]' "$ARTIFACTS/$id.ffmeta" || true)"
    fi
    if [ "$chapter_count" -eq 0 ] || { [ "$expected_chapters" -gt 0 ] && [ "$chapter_count" -ne "$expected_chapters" ]; }; then
        problems+=("chapters $chapter_count (expected $expected_chapters)")
    fi

    # -- black frames ---------------------------------------------------------
    black="$(ffmpeg -hide_banner -nostats -i "$video" -vf blackdetect=d=1:pix_th=0.10 -an -f null - 2>&1 \
        | grep 'black_start' || true)"
    if [ -n "$black" ]; then
        problems+=("black frames detected")
        echo "$black" >> "$REPORT"
    fi

    # -- frozen sequences -----------------------------------------------------
    # Static screens are expected in a UI demonstration. A freeze longer than
    # 30 s means the capture stopped following the script.
    freeze_log="$(ffmpeg -hide_banner -nostats -i "$video" -vf freezedetect=n=0.003:d=10 -an -f null - 2>&1 \
        | grep 'freeze_duration' || true)"
    max_freeze="$(printf '%s\n' "$freeze_log" | sed -n 's/.*freeze_duration: *\([0-9.]*\).*/\1/p' \
        | awk 'BEGIN { m=0 } { if ($1 > m) m=$1 } END { print m }')"
    max_freeze="${max_freeze:-0}"
    awk -v m="$max_freeze" 'BEGIN { exit !(m < 30) }' || problems+=("frozen sequence ${max_freeze}s")

    # -- contact sheet and chapter thumbnails ---------------------------------
    ffmpeg -hide_banner -loglevel error -y -i "$video" \
        -vf "fps=1/20,scale=384:-1,tile=5x5" -frames:v 4 \
        "$SHEETS/$id-%02d.png"
    while IFS=, read -r start title; do
        start="${start%$'\r'}"
        title="${title%$'\r'}"
        [ -n "$start" ] || continue
        safe="$(printf '%s' "$title" | tr -c 'A-Za-z0-9._-' '-' | cut -c1-48)"
        ffmpeg -hide_banner -loglevel error -y -ss "$start" -i "$video" -frames:v 1 \
            "$SHEETS/$id-$safe.png"
    done < <(ffprobe -v error -show_entries chapter=start_time:chapter_tags=title \
                 -of csv=p=0 "$video" 2>/dev/null || true)

    if [ "${#problems[@]}" -eq 0 ]; then
        echo "$id" >> "$VERIFIED"
        echo "$id  ok  ${duration}s  ${width}x${height}  ${fps}  chapters=${chapter_count}  maxFreeze=${max_freeze}s" | tee -a "$REPORT"
    else
        failures=$((failures + 1))
        echo "$id  FAILED  ${problems[*]}  (duration=${duration}s chapters=${chapter_count} maxFreeze=${max_freeze}s)" | tee -a "$REPORT"
    fi
done

# --- checksums ---------------------------------------------------------------
if [ -f "$ARTIFACTS/SHA256SUMS" ]; then
    ( cd "$ARTIFACTS" && sha256sum -c SHA256SUMS >/dev/null ) \
        && echo "== SHA256SUMS match" \
        || { echo "== SHA256SUMS do not match" | tee -a "$REPORT"; failures=$((failures + 1)); }
fi

# --- refresh the coverage manifest with the verified flags --------------------
DRIVER="$ROOT/build/work-demo/bin/demo_recorder"
[ -f "$DRIVER.exe" ] && DRIVER="$DRIVER.exe"
if [ -f "$DRIVER" ]; then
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
fi

if [ "$failures" -ne 0 ]; then
    echo "== $failures video(s) failed verification; see $REPORT" >&2
    exit 1
fi
echo "== all videos verified; report at $REPORT"
