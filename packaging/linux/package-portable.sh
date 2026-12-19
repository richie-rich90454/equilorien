#!/bin/sh
# Assembles the Linux portable archive. Requirements: a built Release binary,
# Qt 6 development/runtime libraries, and optionally linuxdeploy for bundling.
# Usage (repository root): packaging/linux/package-portable.sh [build-dir]
set -eu

BUILD_DIR="${1:-build/mingw-release}"
OUT_DIR="dist/Equilorien-linux"
BINARY="$BUILD_DIR/bin/equilorien"

if [ ! -f "$BINARY" ]; then
    echo "error: $BINARY not found; build the Release configuration first" >&2
    exit 1
fi

rm -rf "$OUT_DIR"
mkdir -p "$OUT_DIR/lib" "$OUT_DIR/Data/settings" "$OUT_DIR/Data/logs" "$OUT_DIR/Data/cache" "$OUT_DIR/Data/backups"
cp "$BINARY" "$OUT_DIR/"
cp LICENSE THIRD_PARTY_NOTICES.md "$OUT_DIR/"
: > "$OUT_DIR/portable.flag"

# Collect the shared libraries the binary actually needs. This keeps the
# archive portable across machines without a system-wide Qt installation.
if command -v ldd >/dev/null 2>&1; then
    ldd "$BINARY" | awk '{ if ($2 == "=>") print $3 }' | grep -E 'libQt6|libicudata|libicui18n|libicuuc|libpcre|libdouble-conversion|libzstd|libb2|libmd4c|libxkbcommon|libglib' | sort -u | while read -r lib; do
        [ -f "$lib" ] && cp "$lib" "$OUT_DIR/lib/"
    done
fi

if command -v patchelf >/dev/null 2>&1; then
    patchelf --set-rpath '$ORIGIN/lib' "$OUT_DIR/equilorien"
else
    echo "warning: patchelf not found; set the library path manually or bundle with linuxdeploy" >&2
fi

tar -czf "$OUT_DIR.tar.gz" -C dist "$(basename "$OUT_DIR")"
echo "Portable archive written to $OUT_DIR.tar.gz"
