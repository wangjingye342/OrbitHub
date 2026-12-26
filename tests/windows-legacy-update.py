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

# These releases shipped the same updater. Check that before compiling it
# once and testing every installed version against the exact candidate feed.
versions = ("3.0.0", "3.0.1", "3.0.2", "3.1.0-beta.1")
with tempfile.TemporaryDirectory(prefix="OrbitHub upgrade ") as tmp:
    for path in ("windows/update.c", "windows/update.h", "tests/update.c"):
        originals = {
            subprocess.check_output(["git", "show", f"v{version}:{path}"], cwd=ROOT)
            for version in versions
        }
        if len(originals) != 1:
            raise SystemExit(f"Expected identical 3.0.x and 3.1.0-beta.1 sources for {path}")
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
    origins = [v for v in versions if f"v{v}" != target]
    subprocess.run([exe, target, sys.argv[1] if sys.argv[1:] else "--offline", *origins], check=True)
