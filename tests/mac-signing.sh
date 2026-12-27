#!/bin/bash
# Shell-level regression tests. All signing tools and both credentials are fake.
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cp macos/{sign-app,sign-release,make-updates}.sh "$work"
cd "$work"
app=OrbitHub.app
mkdir -p bin tmp "$app/Contents/"{Resources,MacOS}
touch "$app/Contents/MacOS/OrbitHub" "$app/Contents/Info.plist"
cat > tool <<'SH'
#!/bin/bash
set -eu
[[ -z ${ORBITHUB_SIGNING_P12_BASE64:-} && -z ${ORBITHUB_SIGNING_P12_PASSWORD:-} ]]
case "${0##*/}" in
    security)
        case $1 in
            find-identity) echo '1) 0123456789ABCDEF0123456789ABCDEF01234567 "Developer ID Application: Example (AB1234CDEF)"' ;;
            import) [[ $* == *'-T /usr/bin/codesign' ]] ;;
            delete-keychain) echo removed >> cleaned ;;
            create-keychain|unlock-keychain|set-key-partition-list) ;;
            *) exit 1 ;;
        esac ;;
    openssl) echo test ;;
    base64) cat ;;
    plutil)
        case "$1:$2" in
            -extract:CFBundleIdentifier) echo cn.monitorinput.switcher ;;
            -extract:OrbitHubReleaseVersion) echo 1.2.3 ;;
            -extract:OrbitHubSigningTeam) grep . "$6" ;;
            -insert:OrbitHubSigningTeam) echo "$4" > "$5" ;;
            -replace:CFBundleExecutable|-insert:OrbitHubLegacyUpdate) ;;
            *) exit 1 ;;
        esac ;;
    codesign)
        echo "$*" >> calls
        case $1 in
            --display) echo Signature=adhoc ;;
            --verify)
                if [[ -n ${ORBITHUB_SIGNING_TEAM:-} ]]; then
                    [[ $* == *'-R =identifier "cn.monitorinput.switcher" and anchor apple generic'* &&
                       $* == *'1.2.840.113635.100.6.1.13] exists and certificate leaf[subject.OU] = "AB1234CDEF"'* &&
                       -z ${INVALID_CERT:-} ]]
                fi ;;
            --force) ;;
            *) exit 1 ;;
        esac ;;
    stat) echo 256 ;;
    ditto)
        if [[ $1 == -c ]]; then cp "$5/Contents/Info.plist" "$6"; else cp -R "$1" "$2"; fi ;;
esac
SH
for tool in security openssl base64 plutil codesign stat ditto; do
    cp tool "bin/$tool"
    chmod +x "bin/$tool"
done
test_sign() { env -i PATH="$PWD/bin:$PATH" TMPDIR="$PWD/tmp" GITHUB_OUTPUT="$PWD/out" "$@"; }
reject() {
    if test_sign "$@" >error 2>&1; then echo "Unexpected signing success" >&2; exit 1; fi
}
team=ORBITHUB_SIGNING_TEAM=AB1234CDEF
secret=(ORBITHUB_SIGNING_P12_BASE64=dGVzdA== ORBITHUB_SIGNING_P12_PASSWORD=test)
test_sign bash sign-app.sh sign "$app"
test_sign bash sign-release.sh
grep -Fxq -- "--force --sign - $app" calls
reject "$team" bash sign-app.sh sign "$app"
reject "${secret[@]}" bash sign-app.sh sign "$app"
reject ORBITHUB_SIGNING_IDENTITY=- bash sign-app.sh sign "$app"
reject "$team" bash sign-release.sh
reject "${secret[@]}" bash sign-release.sh
reject "$team" "${secret[0]}" bash sign-release.sh
reject ORBITHUB_SIGNING_TEAM=ZZ1234CDEF "${secret[@]}" bash sign-release.sh
test ! -s out
test_sign "$team" "${secret[@]}" bash sign-release.sh
grep -Fxq 'team=AB1234CDEF' out
grep -Fxq AB1234CDEF OrbitHub-1.2.3-macOS.zip
cmp OrbitHub-1.2.3-macOS.zip OrbitHub-1.2.3.zip
test "$(grep -c '^--force --options runtime --timestamp --sign .* --keychain ' calls)" -eq 2
test "$(grep -c '^removed$' cleaned)" -eq 2
test -z "$(ls -A tmp)"
reject bash sign-app.sh sign "$app"
reject ORBITHUB_SIGNING_TEAM=ZZ1234CDEF bash sign-app.sh verify "$app"
reject "$team" INVALID_CERT=1 bash sign-app.sh verify "$app"
test_sign "$team" bash sign-app.sh verify "$app"
echo "Developer ID configuration, both package layouts and downgrade checks passed (mock tools)."
