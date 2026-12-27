#!/bin/bash
# Share the Developer ID designated requirement across both update layouts.
# A missing or unusable identity must never downgrade a configured release.
set -euo pipefail
export LC_ALL=C
action=$1
app=$2
plist="$app/Contents/Info.plist"
team=${ORBITHUB_SIGNING_TEAM:-}
identity=${ORBITHUB_SIGNING_IDENTITY:-}
keychain=${ORBITHUB_SIGNING_KEYCHAIN:-}
fail() { echo "OrbitHub signing: $*" >&2; exit 1; }
[[ $action == sign || $action == verify ]] || fail "expected sign or verify"
[[ -z ${ORBITHUB_SIGNING_P12_BASE64:-} && -z ${ORBITHUB_SIGNING_P12_PASSWORD:-} ]] ||
    fail "local signing requires an installed keychain identity"
[[ $(plutil -extract CFBundleIdentifier raw -o - "$plist") == cn.monitorinput.switcher ]] || fail "wrong bundle ID"

if [[ -z $team ]]; then
    [[ -z $identity && -z $keychain ]] || fail "missing ORBITHUB_SIGNING_TEAM"
    if plutil -extract OrbitHubSigningTeam raw -o - "$plist" >/dev/null 2>&1; then
        fail "cannot downgrade a Developer ID build"
    fi
    if [[ $action == sign ]]; then
        codesign --force --sign - "$app"
    fi
    codesign --verify --deep --strict "$app"
    codesign --display --verbose=2 "$app" 2>&1 | grep -Fx 'Signature=adhoc' >/dev/null ||
        fail "expected an ad hoc signature"
    exit 0
fi

[[ $team =~ ^[A-Z0-9]{10}$ ]] || fail "invalid ORBITHUB_SIGNING_TEAM"
if [[ $action == sign ]]; then
    [[ $identity =~ ^[0-9A-Fa-f]{40}$ ]] || fail "expected Developer ID Application certificate fingerprint in ORBITHUB_SIGNING_IDENTITY"
    if ! plutil -extract OrbitHubSigningTeam raw -o - "$plist" >/dev/null 2>&1; then
        plutil -insert OrbitHubSigningTeam -string "$team" "$plist"
    fi
fi
[[ $(plutil -extract OrbitHubSigningTeam raw -o - "$plist") == "$team" ]] || fail "incorrect team in Info.plist"
if [[ $action == sign ]]; then
    args=(--force --options runtime --timestamp --sign "$identity")
    if [[ -n $keychain ]]; then args+=(--keychain "$keychain"); fi
    codesign "${args[@]}" "$app"
fi
# Apple TN3127. Check the actual chain and team, not just the signed label.
requirement='identifier "cn.monitorinput.switcher" and anchor apple generic'
requirement+=' and certificate 1[field.1.2.840.113635.100.6.2.6] exists'
requirement+=' and certificate leaf[field.1.2.840.113635.100.6.1.13] exists'
requirement+=" and certificate leaf[subject.OU] = \"$team\""
codesign --verify --deep --strict -R "=$requirement" "$app"
