#!/usr/bin/env bash
# v3.0.0 checks both the ZIP filename and the executable path. Only its
# compatibility download has the old layout. Both install the very same app.
set -euo pipefail
cd "$(dirname "$0")"
version=$(/usr/libexec/PlistBuddy -c 'Print :OrbitHubReleaseVersion' OrbitHub.app/Contents/Info.plist)
test "$1" = "$version"
zip="OrbitHub-$version-macOS.zip"
legacyZip="OrbitHub-$version.zip"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

codesign --verify --strict --deep OrbitHub.app
ditto -c -k --sequesterRsrc --keepParent OrbitHub.app "$zip"

# This is a functional copy too, so a failed migration can reopen it.
legacy="$tmp/MonitorInput.app"
ditto OrbitHub.app "$legacy"
mv "$legacy/Contents/MacOS/OrbitHub" "$legacy/Contents/MacOS/MonitorInput"
plutil -replace CFBundleExecutable -string MonitorInput "$legacy/Contents/Info.plist"
plutil -insert OrbitHubLegacyUpdate -bool YES "$legacy/Contents/Info.plist"
cp "$zip" "$legacy/Contents/Resources/OrbitHub.zip"
codesign --force --sign - "$legacy"
codesign --verify --deep --strict "$legacy"
ditto -c -k --sequesterRsrc --keepParent "$legacy" "$legacyZip"
test "$(stat -f %z "$legacyZip")" -le 67108864
