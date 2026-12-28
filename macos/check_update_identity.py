"""Compare the release app with its public predecessor. Never launch either."""
import hashlib
import io
import json
import os
import plistlib
import re
import stat
import subprocess
import tempfile
import zipfile
from pathlib import Path
from shutil import copyfileobj


HERE = Path(__file__).resolve().parent
API = ["gh", "api", "--hostname", "github.com", "--method", "GET"]
RELEASES = "repos/wangjingye342/OrbitHub/releases"
LIMIT = 64 * 1024 * 1024


def require(ok, message):
    if not ok:
        raise ValueError(message)


def stable(release):
    return (release.get("draft") is False and release.get("prerelease") is False
            and re.fullmatch(r"v[0-9]+\.[0-9]+\.[0-9]+", release["tag_name"]))


def baselines(version):
    latest = json.loads(subprocess.check_output(API + [RELEASES + "/latest"]))
    require(stable(latest), "Unexpected latest OrbitHub release")
    yield latest
    if latest["tag_name"] == "v" + version:
        # A main build may follow publication. Also check the upgrade from
        # the previous stable version. Checking both protects a rebuild of
        # the first Developer ID release from silently losing its signer.
        items = json.loads(subprocess.check_output(API + [RELEASES + "?per_page=100"]))
        earlier = [item for item in items if stable(item)
                   and item["published_at"] < latest["published_at"]]
        require(earlier, "Cannot establish the previous stable OrbitHub release")
        yield max(earlier, key=lambda r: r["published_at"])


def archive(release):
    name = "OrbitHub-" + release["tag_name"][1:] + "-macOS.zip"
    assets = [a for a in release["assets"] if a["name"] == name and a["state"] == "uploaded"]
    require(len(assets) == 1, "Missing or ambiguous standard Mac ZIP")
    item = assets[0]
    size, asset_id = item["size"], item["id"]
    require(type(size) is int and 0 < size <= LIMIT and type(asset_id) is int and asset_id > 0,
            "Invalid Mac ZIP size or asset ID")
    # Never follow a URL supplied in a release description or asset metadata.
    command = API + ["-H", "Accept: application/octet-stream", f"{RELEASES}/assets/{asset_id}"]
    with subprocess.Popen(command, stdout=subprocess.PIPE) as download:
        data = download.stdout.read(size + 1)
        if len(data) != size:
            download.kill()
            raise ValueError("Mac ZIP length differs from GitHub metadata")
        require(download.wait() == 0, "Failed to download the previous Mac ZIP")
    digest = "sha256:" + hashlib.sha256(data).hexdigest()
    require(item.get("digest") == digest, "Mac ZIP digest differs from GitHub metadata")
    return data


def unpack(data, directory):
    # Only materialize files under the expected bundle. No symlinks,
    # executable permissions, helper scripts or other ZIP metadata.
    with zipfile.ZipFile(io.BytesIO(data)) as package:
        require(sum(item.file_size for item in package.infolist()) <= 4 * LIMIT,
                "Oversized Mac bundle")
        for item in package.infolist():
            path = Path(item.filename)
            require(path.parts and path.parts[0] == "OrbitHub.app" and ".." not in path.parts
                    and not stat.S_ISLNK(item.external_attr >> 16), "Invalid Mac ZIP path")
            if not item.is_dir():
                dest = directory / path
                dest.parent.mkdir(parents=True, exist_ok=True)
                with package.open(item) as src, dest.open("xb") as out:
                    copyfileobj(src, out)
    return directory / "OrbitHub.app"


def identity(app, version):
    info = plistlib.loads((app / "Contents/Info.plist").read_bytes())
    require(info.get("OrbitHubReleaseVersion") == version
            and info.get("CFBundleExecutable") == "OrbitHub"
            and "OrbitHubLegacyUpdate" not in info, "Wrong OrbitHub version or update layout")
    team = info.get("OrbitHubSigningTeam", "")
    # sign-app.sh verifies the identifier and actual certificate chain
    # against this claim, or demands a genuine ad hoc signature.
    subprocess.run(["/bin/bash", HERE / "sign-app.sh", "verify", app], check=True,
                   env=dict(os.environ, ORBITHUB_SIGNING_TEAM=team))
    return team


def compare(previous, old_team, current, team):
    if not old_team:
        if team:
            print("::notice::首次切换到 Developer ID 签名，用户可能需要重新授权一次。")
        else:
            print("::warning::两版均为临时签名。更新时签名身份会变化，原有系统授权可能失效。")
        return
    require(old_team == team, "OrbitHub Developer ID team changed or signature was downgraded")
    # Apple TN3127: test mutual acceptance, not textual equality. A valid
    # certificate renewal can retain a compatible designated requirement.
    for source, target in [(previous, current), (current, previous)]:
        text = subprocess.check_output(["/usr/bin/codesign", "-dr", "-", source], text=True)
        rules = re.findall(r"^(?:# )?designated => (.+)$", text, re.MULTILINE)
        require(len(rules) == 1, "Missing or ambiguous designated requirement")
        subprocess.run(["/usr/bin/codesign", "--verify", "--deep", "--strict",
                        "-R", "=" + rules[0], target], check=True)
    print("Developer ID and both designated requirements verified.")


def main():
    current = HERE / "OrbitHub.app"
    version = plistlib.loads((HERE / "Info.plist").read_bytes())["OrbitHubReleaseVersion"]
    team = identity(current, version)
    for release in baselines(version):
        tag = release["tag_name"]
        print(f"Checking {tag} → v{version}", flush=True)
        with tempfile.TemporaryDirectory() as tmp:
            previous = unpack(archive(release), Path(tmp))
            old_team = identity(previous, tag[1:])
            if old_team or tag != "v" + version:
                compare(previous, old_team, current, team)


if __name__ == "__main__":
    main()
