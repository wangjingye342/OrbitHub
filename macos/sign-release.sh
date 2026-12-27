#!/bin/bash
# GitHub-hosted macOS runner only. No private material during build or tests.
set +x
set -euo pipefail
export LC_ALL=C
team=${ORBITHUB_SIGNING_TEAM:-}
certificate=${ORBITHUB_SIGNING_P12_BASE64:-}
password=${ORBITHUB_SIGNING_P12_PASSWORD:-}
unset ORBITHUB_SIGNING_P12_BASE64 ORBITHUB_SIGNING_P12_PASSWORD
if [[ -z $team && -z $certificate && -z $password ]]; then
    echo "Developer ID not configured. Keeping the tested ad hoc packages."
    exit 0
fi
if [[ ! $team =~ ^[A-Z0-9]{10}$ || -z $certificate || -z $password ]]; then
    echo "Configure ORBITHUB_SIGNING_TEAM and both ORBITHUB_SIGNING_P12 secrets together." >&2
    exit 1
fi

cd "$(dirname "$0")"
original_umask=$(umask)
umask 077
work=$(mktemp -d)
keychain="$work/signing.keychain-db"
cleanup() {
    security delete-keychain "$keychain" >/dev/null 2>&1 || true
    rm -rf "$work"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
printf '%s' "$certificate" | base64 -D > "$work/id.p12"
unset certificate
pass=$(openssl rand -hex 32)
security create-keychain -p "$pass" "$keychain"
security unlock-keychain -p "$pass" "$keychain"
security import "$work/id.p12" -f pkcs12 -k "$keychain" -P "$password" -T /usr/bin/codesign
unset password
rm -f "$work/id.p12"
security set-key-partition-list -S apple-tool:,apple: -s -k "$pass" "$keychain" >/dev/null
unset pass
umask "$original_umask"

# Restrict selection to exactly one valid Developer ID Application identity
# from the imported file. Do not change the runner's keychain search list.
identity=$(security find-identity -v -p codesigning "$keychain" |
    awk -v team="$team" '/"Developer ID Application: / && index($0, " (" team ")\"") {print $2}')
[[ $identity =~ ^[0-9A-Fa-f]{40}$ ]] || {
    echo "Expected one valid Developer ID Application identity for the configured team." >&2
    exit 1
}
export ORBITHUB_SIGNING_IDENTITY="$identity" ORBITHUB_SIGNING_KEYCHAIN="$keychain"
bash sign-app.sh sign OrbitHub.app
bash make-updates.sh "$(plutil -extract OrbitHubReleaseVersion raw -o - OrbitHub.app/Contents/Info.plist)"
echo "team=$team" >> "$GITHUB_OUTPUT"
