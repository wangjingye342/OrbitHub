#!/bin/bash
# From the repo root: bash tests/mac-legacy-update.sh 3.0.1 [--live]
# Run the released updater against an isolated install. Never launch either app.
set -euo pipefail
mode=local
if [[ $# == 2 && $2 == --live ]]; then
    mode=live
elif [[ $# != 1 ]]; then
    echo "Usage: $0 VERSION [--live]" >&2
    exit 2
fi
version=$1

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export TEST_DEST="$work/Test Applications/MonitorInput.app"
export TEST_OPEN="$work/fake-open"
export TEST_OPENED="$work/opened"
mkdir -p "$TEST_DEST" "$work/tmp"
touch "$TEST_DEST/old-install"
cat > "$TEST_OPEN" <<'SH'
#!/bin/sh
set -eu
test "$1" = "$TEST_DEST"
test ! -e "$1/old-install"
test -x "$1/Contents/MacOS/MonitorInput"
printf '%s\n' "$1" > "$TEST_OPENED"
SH
chmod +x "$TEST_OPEN"

# Only expose apply() and replace the OS launcher. Keep the original client's
# URL rules, digest checks, ditto, codesign and asynchronous swap script.
git show v3.0.0:macos/Sources/Update.swift |
    sed -e 's/private static func apply(/static func apply(/' \
        -e 's|/usr/bin/open|"$TEST_OPEN"|g' > "$work/Update.swift"
grep -Fq '"$TEST_OPEN" "$DEST"' "$work/Update.swift"
if grep -Fq /usr/bin/open "$work/Update.swift"; then exit 1; fi

cat > "$work/LegacyTest.swift" <<'SWIFT'
import Foundation
import CryptoKit

@main
struct LegacyTest {
    static func main() async throws {
        let current = "3.0.0"
        let expected = Update.Info(tag: "v" + CommandLine.arguments[1])!
        let suite = "OrbitHub.LegacyUpdateTest." + UUID().uuidString
        let defaults = UserDefaults(suiteName: suite)!
        defer { defaults.removePersistentDomain(forName: suite) }
        let client: Update.Client
        if CommandLine.arguments[2] == "live" {
            client = Update.Client(defaults: defaults)
        } else {
            let channel = try Data(contentsOf: URL(fileURLWithPath: "channels/beta.txt"))
            let archive = try Data(contentsOf: URL(fileURLWithPath: "macos/" + expected.filename))
            let digest = SHA256.hash(data: archive).map { String(format: "%02x", $0) }.joined()
            let sums = Data("\(digest)  \(expected.filename)\n".utf8)
            client = Update.Client(defaults: defaults, transport: { request, _ in
                let url = request.url!
                let data: Data
                switch url {
                case Update.channel: data = channel
                case expected.checksums: data = sums
                case expected.zip: data = archive
                default: fatalError("Unexpected offline request: \(url)")
                }
                return (data, HTTPURLResponse(url: url, statusCode: 200,
                                              httpVersion: nil, headerFields: nil)!)
            })
        }
        guard let release = try await client.check(current: current), release.tag == expected.tag else {
            fatalError("v3.0.0 did not discover \(expected.tag)")
        }
        let bytes = try await client.verifiedArchive(release, current: current)
        let dest = ProcessInfo.processInfo.environment["TEST_DEST"]!
        try Update.apply(zip: bytes, dest: dest, info: release)
        print("v3.0.0 verified \(release.filename) and started the isolated installer")
        // The original installer waits for this process to exit before swapping.
    }
}
SWIFT
swiftc "$work/Update.swift" "$work/LegacyTest.swift" -o "$work/legacy-test"
TMPDIR="$work/tmp/" "$work/legacy-test" "$version" "$mode"

for ((i=0; i<300; i++)); do
    if [[ -s "$TEST_OPENED" ]] && ! compgen -G "$TEST_DEST.*.old.app" >/dev/null; then
        break
    fi
    sleep 0.1
done
if [[ ! -s "$TEST_OPENED" ]] || compgen -G "$TEST_DEST.*.old.app" >/dev/null; then
    echo "Legacy installer failed to finish the replacement" >&2
    exit 1
fi
grep -Fxq "$TEST_DEST" "$TEST_OPENED"
codesign --verify --deep --strict "$TEST_DEST"

embedded="$TEST_DEST/Contents/Resources/OrbitHub.zip"
test -f "$embedded"
test ! -L "$embedded"
if [[ $mode == local ]]; then
    cmp "$embedded" "macos/OrbitHub-$version-macOS.zip"
fi
ditto -x -k "$embedded" "$work/payload"
app="$work/payload/OrbitHub.app"
test -x "$app/Contents/MacOS/OrbitHub"
test ! -L "$app/Contents/MacOS/OrbitHub"
codesign --verify --deep --strict "$app"
plist="$app/Contents/Info.plist"
test "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$plist")" = OrbitHub
test "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$plist")" = cn.monitorinput.switcher
test "$(/usr/libexec/PlistBuddy -c 'Print :OrbitHubReleaseVersion' "$plist")" = "$version"
sed -e 's|/usr/bin/open|"$TEST_OPEN"|g' -e '/while kill -0 "\$PID"/d' \
    macos/Sources/Update.swift > "$work/Migration.swift"
if grep -Eq '/usr/bin/open|while kill -0' "$work/Migration.swift"; then exit 1; fi
cat > "$TEST_OPEN" <<'SH'
#!/bin/sh
set -eu
if [ "$1" = "$TEST_DEST" ]; then
    test "$2" = --args && test "$3" = --orbit-recovered || exit 1
    printf 'recovered\n' > "$TEST_OPENED"
    exit 0
fi
test -x "$1/Contents/MacOS/OrbitHub"
grep -qx recovered "$TEST_OPENED" || exit 1
printf 'opened\n' > "$TEST_OPENED"
SH
swiftc "$work/Migration.swift" tests/mac-migration.swift -o "$work/migrate-test"
TMPDIR="$work/tmp/" "$work/migrate-test"
codesign --verify --deep --strict "$work/Test Applications/OrbitHub.app"
cmp "$app/Contents/MacOS/OrbitHub" "$work/Test Applications/OrbitHub.app/Contents/MacOS/OrbitHub"
echo "v3.0.0 → v$version passed ($mode). Both app signatures verified. No apps launched."
