#!/bin/bash
# From the repo root: bash tests/mac-legacy-update.sh 3.3.6 [--live]
# Run the released updaters against isolated installs. Never launch either app.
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
export TEST_OPEN="$work/fake-open"
mkdir "$work/tmp"
cat > "$TEST_OPEN" <<'SH'
#!/bin/sh
set -eu
test "$#" = 1
test "$1" = "$TEST_DEST"
test ! -e "$1/old-install"
test -x "$1/Contents/MacOS/$TEST_EXECUTABLE"
printf '%s\n' "$1" > "$TEST_OPENED"
SH
chmod +x "$TEST_OPEN"

cat > "$work/LegacyTest.swift" <<'SWIFT'
import Foundation
import CryptoKit

@main
struct LegacyTest {
    static func main() async throws {
        let current = CommandLine.arguments[3]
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
            fatalError("v\(current) did not discover \(expected.tag)")
        }
        let bytes = try await client.verifiedArchive(release, current: current)
        let dest = ProcessInfo.processInfo.environment["TEST_DEST"]!
        #if STANDARD_UPDATE
        precondition(release.filename == "OrbitHub-\(release.version)-macOS.zip")
        try bytes.write(to: URL(fileURLWithPath: CommandLine.arguments[4]))
        let source = URL(fileURLWithPath: dest, isDirectory: true)
        let target = try Update.destination(for: source)
        precondition(source == target)
        _ = try Update.apply(zip: bytes, source: source, target: target, info: release)
        #else
        precondition(release.filename == "OrbitHub-\(release.version).zip")
        try Update.apply(zip: bytes, dest: dest, info: release)
        #endif
        print("v\(current) verified \(release.filename) and started the isolated installer")
        // The original installer waits for this process to exit before swapping.
    }
}
SWIFT
exercise_update() {
    local current="$1" layout="$2"
    export TEST_EXECUTABLE="$3"
    export TEST_DEST="$work/$current Applications/$TEST_EXECUTABLE.app"
    export TEST_OPENED="$work/$current-opened"
    mkdir -p "$TEST_DEST/Contents"
    # Team-aware clients read the installed metadata before staging a replacement.
    git show "v$current:macos/Info.plist" > "$TEST_DEST/Contents/Info.plist"
    touch "$TEST_DEST/old-install"

    # Only expose apply() and replace the OS launcher. Keep each original
    # client's URL rules, digest checks, ditto, codesign and swap script.
    git show "v$current:macos/Sources/Update.swift" |
        sed -e 's/private static func apply(/static func apply(/' \
            -e 's|/usr/bin/open|"$TEST_OPEN"|g' > "$work/Update.swift"
    grep -Fq '"$TEST_OPEN" "$DEST"' "$work/Update.swift"
    if grep -Fq /usr/bin/open "$work/Update.swift"; then exit 1; fi
    swiftc -D "$layout" "$work/Update.swift" "$work/LegacyTest.swift" -o "$work/legacy-test"
    TMPDIR="$work/tmp/" "$work/legacy-test" "$version" "$mode" "$current" "$work/standard.zip"
    for ((i=0; i<300; i++)); do
        if [[ -s "$TEST_OPENED" ]] && ! compgen -G "$TEST_DEST.*.old.app" >/dev/null; then
            break
        fi
        sleep 0.1
    done
    if [[ ! -s "$TEST_OPENED" ]] || compgen -G "$TEST_DEST.*.old.app" >/dev/null; then
        echo "v$current installer failed to finish the replacement" >&2
        exit 1
    fi
    grep -Fxq "$TEST_DEST" "$TEST_OPENED"
    codesign --verify --deep --strict "$TEST_DEST"
}

exercise_update 3.0.1 STANDARD_UPDATE OrbitHub
standard="$TEST_DEST"
test ! -e "$standard/Contents/Resources/OrbitHub.zip"
test ! -e "$standard/Contents/MacOS/MonitorInput"

# Exercise previous stable releases and the 3.1.0 beta.
# The previous clients must accept the final tag and unpack the same app.
for previous in 3.0.2 3.1.0-beta.1 3.1.0 3.1.1 3.1.2 3.2.0 3.2.1 3.3.0 3.3.1 3.3.2 3.3.3 3.3.4 3.3.5; do
    if [[ "$previous" == "$version" ]]; then continue; fi
    exercise_update "$previous" STANDARD_UPDATE OrbitHub
    cmp "$standard/Contents/MacOS/OrbitHub" "$TEST_DEST/Contents/MacOS/OrbitHub"
    cmp "$standard/Contents/Info.plist" "$TEST_DEST/Contents/Info.plist"
    echo "v$previous → v$version passed ($mode). No app launched."
done

exercise_update 3.0.0 LEGACY_UPDATE MonitorInput
embedded="$TEST_DEST/Contents/Resources/OrbitHub.zip"
test -f "$embedded"
test ! -L "$embedded"
cmp "$embedded" "$work/standard.zip"
test ! -L "$standard/Contents/MacOS/OrbitHub"
plist="$standard/Contents/Info.plist"
test "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$plist")" = OrbitHub
test "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$plist")" = cn.monitorinput.switcher
test "$(/usr/libexec/PlistBuddy -c 'Print :OrbitHubReleaseVersion' "$plist")" = "$version"
echo "v3.0.1 → v$version passed ($mode). Standard ZIP matches the bridge payload."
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
migrated="$(dirname "$TEST_DEST")/OrbitHub.app"
codesign --verify --deep --strict "$migrated"
cmp "$standard/Contents/MacOS/OrbitHub" "$migrated/Contents/MacOS/OrbitHub"
cmp "$standard/Contents/Info.plist" "$migrated/Contents/Info.plist"
echo "v3.0.0 → v$version passed ($mode). Both app signatures verified. No apps launched."
