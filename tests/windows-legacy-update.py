"""Exercise the released Windows clients without launching the downloaded installer."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
target = (ROOT / "channels/beta.txt").read_text(encoding="ascii").strip()
if not re.fullmatch(r"v\d+\.\d+\.\d+(?:-beta\.\d+)?", target):
    raise SystemExit("Invalid release tag")
if sys.argv[1:] not in ([], ["--live"]):
    raise SystemExit("Usage: windows-legacy-update.py [--live]")

# v3.1.0 changed the installer and local replacement paths. Build each
# distinct released client with its own original header and transport mock.
clients = (("3.0.0", "3.0.1", "3.0.2", "3.1.0-beta.1"), ("3.1.0", "3.1.1", "3.1.2", "3.2.0", "3.2.1", "3.3.0", "3.3.1", "3.3.2", "3.3.3", "3.3.4", "3.3.5"))


def verify(tmp, versions):
    for path in ("windows/update.c", "windows/update.h", "tests/update.c"):
        originals = {
            subprocess.check_output(["git", "show", f"v{version}:{path}"], cwd=ROOT)
            for version in versions
        }
        if len(originals) != 1:
            raise SystemExit(f"Expected identical {path} for {versions}")
        out = Path(tmp) / path
        out.parent.mkdir(exist_ok=True)
        out.write_bytes(originals.pop())

    # Reuse the original transport mock and rate-limit simulator. Downloads
    # are tested once per route since the clients are byte-for-byte identical.
    test = Path(tmp) / "legacy.c"
    test.write_text(r'''
#define main archived_test_main
#include "tests/update.c"
#undef main

int main(int argc, char **argv) {
    assert(argc >= 4);
    primary = secondary = argv[1];
    int live = !strcmp(argv[2], "--live");
    for (int fallback = 0; fallback <= 1; ++fallback) {
        rawStatus = fallback ? 403 : 200;
        UpdateOnlineInfo info;
        for (int i = 3; i < argc; ++i) {
            time_t retry = 0;
            assert(checkLatest(argv[i], &info, mock, &retry));
            assert(info.hasUpdate && info.isSetup && !!info.viaApi == fallback);
            assert(!strcmp(info.tag, argv[1]));
            printf("v%s -> %s via %s\n", argv[i], info.tag, fallback ? "API" : "raw");
        }
        if (live) {
            time_t retry = 0;
            WCHAR file[MAX_PATH];
            assert(checkLatest(argv[argc - 1], &info, fallback ? limited : fetch, &retry));
            assert(info.hasUpdate && info.isSetup && (!fallback || info.viaApi));
            assert(!strcmp(info.tag, argv[1]));
            assert(Update_Download(&info, file, MAX_PATH));
            assert(DeleteFileW(file));
            puts("Verified installer with the original update client. Not installed.");
        }
    }
    return 0;
}
''', encoding="ascii")
    exe = Path(tmp) / "legacy.exe"
    subprocess.run(["gcc", "-O2", "-static", test, "-o", exe,
                    "-lwinhttp", "-lbcrypt", "-lshell32", "-ladvapi32"], check=True)
    subprocess.run([exe, target, sys.argv[1] if sys.argv[1:] else "--offline", *versions], check=True)


for group in clients:
    origins = [v for v in group if f"v{v}" != target]
    if origins:
        with tempfile.TemporaryDirectory(prefix="OrbitHub upgrade ") as tmp:
            verify(tmp, origins)
