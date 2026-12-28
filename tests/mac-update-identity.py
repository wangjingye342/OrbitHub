"""Offline signing continuity tests. No GitHub calls or real credentials."""
import contextlib
import hashlib
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "macos"))
import check_update_identity as check


class IdentityTests(unittest.TestCase):
    def test_stable_predecessor(self):
        old = dict(tag_name="v3.3.4", draft=False, prerelease=False, published_at="2026-10-01")
        latest = dict(old, tag_name="v3.3.5", published_at="2026-10-15")
        items = [latest, dict(old, draft=True, published_at=None),
                 dict(old, prerelease=True, published_at="2026-10-14"), old]
        with patch.object(subprocess, "check_output", side_effect=map(json.dumps, [latest, items, latest])):
            self.assertEqual(list(check.baselines("3.3.5")), [latest, old])
            self.assertEqual(list(check.baselines("3.3.6")), [latest])

    def test_asset(self):
        data = b"example"
        item = dict(name="OrbitHub-3.3.4-macOS.zip", id=42, state="uploaded",
                    size=len(data), digest="sha256:" + hashlib.sha256(data).hexdigest())
        release = dict(tag_name="v3.3.4", assets=[item])
        with patch.object(subprocess, "Popen") as download:
            process = download.return_value.__enter__.return_value
            process.stdout.read.return_value = data
            process.wait.return_value = 0
            self.assertEqual(check.archive(release), data)
            self.assertEqual(download.call_args[0][0][-1], "repos/wangjingye342/OrbitHub/releases/assets/42")
            for changes in [dict(size=check.LIMIT + 1), dict(size=1), dict(digest=""),
                            dict(id="../../"), dict(name="OrbitHub-3.3.4.zip")]:
                with self.assertRaises(ValueError):
                    check.archive(dict(release, assets=[dict(item, **changes)]))

    def test_zip(self):
        for name in ("OrbitHub.app/Contents/Info.plist", "../escape", "OrbitHub.app/../escape", "Other.app/x"):
            data = io.BytesIO()
            with zipfile.ZipFile(data, "w") as package:
                package.writestr(name, b"sample")
            with tempfile.TemporaryDirectory() as tmp:
                if name.endswith("Info.plist"):
                    app = check.unpack(data.getvalue(), Path(tmp))
                    self.assertEqual((app / "Contents/Info.plist").read_bytes(), b"sample")
                else:
                    with self.assertRaises(ValueError):
                        check.unpack(data.getvalue(), Path(tmp))

    def test_signing_transitions(self):
        team = "AB1234CDEF"
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            check.compare("old", "", "new", "")
            check.compare("old", "", "new", team)
        self.assertIn("::warning::", output.getvalue())
        self.assertIn("::notice::", output.getvalue())
        for new_team in ("", "ZZ1234CDEF"):
            with self.assertRaises(ValueError):
                check.compare("old", team, "new", new_team)

    def test_mutual_requirements(self):
        def display(argv, **kwargs):
            return ("# " if argv[-1] == "old" else "") + "designated => rule-" + argv[-1] + "\n"
        with patch.object(subprocess, "check_output", side_effect=display), patch.object(subprocess, "run") as verify:
            for failure in (None, 0, 1):
                verify.reset_mock()
                if failure is None:
                    with contextlib.redirect_stdout(io.StringIO()):
                        check.compare("old", "AB1234CDEF", "new", "AB1234CDEF")
                    self.assertEqual([c[0][0][-3:] for c in verify.call_args_list],
                                     [["-R", "=rule-old", "new"], ["-R", "=rule-new", "old"]])
                    self.assertTrue(all(c[1]["check"] for c in verify.call_args_list))
                else:
                    verify.side_effect = [None] * failure + [subprocess.CalledProcessError(1, "codesign")]
                    with self.assertRaises(subprocess.CalledProcessError):
                        check.compare("old", "AB1234CDEF", "new", "AB1234CDEF")


if __name__ == "__main__":
    unittest.main()
