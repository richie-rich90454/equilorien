#!/bin/sh
# Assembles the macOS application bundle. Runtime settings in portable mode
# live in a writable data location, never inside the signed bundle.
# Usage (repository root): packaging/macos/package-app.sh [build-dir]
set -eu

BUILD_DIR="${1:-build/mingw-release}"
APP="dist/Equilorien.app"
BINARY="$BUILD_DIR/bin/equilorien"

if [ ! -f "$BINARY" ]; then
    echo "error: $BINARY not found; build the Release configuration first" >&2
    exit 1
fi

rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp "$BINARY" "$APP/Contents/MacOS/equilorien"

cat > "$APP/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key><string>Equilorien</string>
    <key>CFBundleDisplayName</key><string>Equilorien</string>
    <key>CFBundleIdentifier</key><string>org.equilorien.app</string>
    <key>CFBundleExecutable</key><string>equilorien</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleShortVersionString</key><string>0.1.0</string>
</dict>
</plist>
PLIST

if command -v macdeployqt >/dev/null 2>&1; then
    macdeployqt "$APP"
else
    echo "warning: macdeployqt not found; Qt frameworks must be provided manually" >&2
fi

cp LICENSE THIRD_PARTY_NOTICES.md "$APP/Contents/Resources/" || true
echo "Application bundle written to $APP"
