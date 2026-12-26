"""Check the two native release versions before naming artifacts."""
from pathlib import Path
import plistlib
import re

root = Path(__file__).resolve().parents[1]
info = plistlib.loads((root / "macos/Info.plist").read_bytes())
for key in ("CFBundleName", "CFBundleDisplayName", "CFBundleExecutable"):
    if info.get(key) != "OrbitHub":
        raise SystemExit(f"Unexpected macOS {key}")
if info.get("CFBundleIdentifier") != "cn.monitorinput.switcher" or "OrbitHubLegacyUpdate" in info:
    raise SystemExit("Unexpected macOS application identity")
version = info["OrbitHubReleaseVersion"]
component = r"(?:0|[1-9][0-9]{0,8})"
match = re.fullmatch(rf"({component}\.{component}\.{component})(?:-beta\.([1-9][0-9]{{0,8}}))?", version)
if not match or info["CFBundleShortVersionString"] != match[1]:
    raise SystemExit("Invalid or inconsistent macOS release version")
if info["CFBundleVersion"] != match[1] + ("b" + match[2] if match[2] else ""):
    raise SystemExit("Inconsistent macOS bundle build number")
windows_files = {
    "windows/tray.c": "APP_VERSION",
    "windows/installer.iss": "MyAppVersion",
}
for path, key in windows_files.items():
    source = (root / path).read_text(encoding="utf-8-sig")
    if re.findall(rf'^\s*#define\s+{key}\s+"([^"]+)"', source, re.MULTILINE) != [version]:
        raise SystemExit(f"Expected {key} {version} in {path}")
rc = (root / "windows/app.rc").read_text(encoding="utf-8-sig")
for field in ("FileVersion", "ProductVersion"):
    if re.findall(rf'VALUE\s+"{field}",\s*"([^"]+)"', rc) != [version]:
        raise SystemExit(f"Expected {field} {version} in windows/app.rc")
if (root / "channels/beta.txt").read_text(encoding="utf-8").strip() != "v" + version:
    raise SystemExit("Update channel and packaged version disagree")
print(version)
