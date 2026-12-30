#!/usr/bin/env -S python3 -I
"""Tests for tools/update/check: what it refuses from outside, and what it does with a verdict. No network, no Docker."""
import importlib.machinery
import importlib.util
import io
import json
import os
import stat
import sys
import tarfile
import tempfile
import unittest
import urllib.request
import zipfile

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.realpath(__file__))
loader = importlib.machinery.SourceFileLoader("check", os.path.join(HERE, "check"))
check = importlib.util.module_from_spec(importlib.util.spec_from_loader("check", loader))
loader.exec_module(check)
Refused = check.Refused

COMMIT = "a" * 40
BUILD = {"channel": "snapshot", "commit": COMMIT, "version": "1.2.3", "new": True}


def feed(**changes):
    artifact = {"os": "linux", "arch": "amd64", "filename": "rex-linux-amd64.zip", "size": 1000, "sha256": "b" * 64,
                "downloadUrl": f"https://blob.superlogical.com/download/rex/snapshot/{COMMIT}/rex-linux-amd64.zip"}
    top = {"schemaVersion": 1, "product": "rex", "channel": "snapshot", "version": "1.2.3-snapshot.4", "commit": COMMIT}
    for key, value in changes.items():
        (artifact if key in artifact else top)[key] = value
    return json.dumps({**top, "artifacts": [{"filename": "rex-darwin-arm64.zip"}, artifact]})


def program(machine=check.MACHINE):
    return b"\x7fELF\x02\x01" + bytes(12) + machine.to_bytes(2, "little") + b"rest"


def captured(**changes):
    files = {name: b"{}" for name in check.CAPTURED}
    files["version.json"] = json.dumps({"commit": COMMIT, "api_revision": 80}).encode()
    files.update(changes)
    return files


class Feed(unittest.TestCase):
    def read(self, **changes):
        return check.read_feed(feed(**changes), "snapshot", "amd64")

    def test_good(self):
        self.assertEqual(self.read()["commit"], COMMIT)

    def test_bad_values(self):
        link = f"/download/rex/snapshot/{COMMIT}/rex-linux-amd64.zip"
        for change in (
            {"product": "other"}, {"channel": "stable"}, {"schemaVersion": 2}, {"commit": "main"}, {"commit": COMMIT + "\n"},
            {"version": "1.0; rm -rf"}, {"version": "1.0\n::set-output"}, {"version": "-x"}, {"sha256": "b" * 63},
            {"sha256": None}, {"size": 0}, {"size": check.MAX_ZIP + 1}, {"size": "10"}, {"size": True},
            {"downloadUrl": "http://blob.superlogical.com" + link}, {"downloadUrl": "https://example.com" + link},
            {"downloadUrl": "https://blob.superlogical.com.example.com" + link},
            {"downloadUrl": "https://blob.superlogical.com@example.com" + link},
            {"downloadUrl": "https://blob.superlogical.com:444" + link}, {"downloadUrl": "file://" + link},
            {"downloadUrl": "https://blob.superlogical.com" + link + "?x=1"},
            {"downloadUrl": "https://blob.superlogical.com" + link.replace("snapshot", "stable")},
            {"filename": "rex-linux-riscv.zip"},
        ):
            with self.subTest(change), self.assertRaises(Refused):
                self.read(**change)

    def test_not_a_feed(self):
        for text in ("", "[]", "null", '{"schemaVersion":1}', "{" * 10000):
            with self.subTest(text[:20]), self.assertRaises(Refused):
                check.read_feed(text, "snapshot", "amd64")

    def test_redirect(self):
        request = urllib.request.Request("https://blob.superlogical.com/x")
        go = check.Redirects().redirect_request
        self.assertEqual(go(request, None, 307, "", {}, "https://dl.superlogical.com/x").full_url, "https://dl.superlogical.com/x")
        for url in ("http://dl.superlogical.com/x", "https://example.com/x", "https://169.254.169.254/"):
            with self.subTest(url), self.assertRaises(Refused):
                go(request, None, 307, "", {}, url)


class Files(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.dir = folder.name

    def archive(self, *members):
        path = os.path.join(self.dir, "a.zip")
        with zipfile.ZipFile(path, "w") as z:
            for name, data, mode in members:
                info = zipfile.ZipInfo(name)
                info.external_attr = mode << 16
                z.writestr(info, data)
        return path

    def unpack(self, *members):
        target = os.path.join(self.dir, "rex")
        check.unpack(self.archive(*members), target)
        return target

    def test_archive(self):
        target = self.unpack(("rex", program(), 0o644), ("rex-net-pair", b"x", 0o755))
        self.assertTrue(os.access(target, os.X_OK))
        self.assertEqual(sorted(os.listdir(self.dir)), ["a.zip", "rex"])

    def test_bad_archives(self):
        good = ("rex", program(), 0o755)
        for members in (
            [good, ("../evil", b"", 0o644)], [good, ("/etc/evil", b"", 0o644)], [good, ("a/../../b", b"", 0o644)],
            [good, ("a\\b", b"", 0o644)], [good, ("link", b"/etc/passwd", stat.S_IFLNK | 0o777)],
            [("rex", b"/bin/sh", stat.S_IFLNK | 0o777)], [("other", program(), 0o755)], [("rex", b"#!/bin/sh\n", 0o755)],
            [("rex", program(machine=3), 0o755)], [good] + [(f"f{i}", b"", 0o644) for i in range(100)],
        ):
            with self.subTest(members[-1][0]), self.assertRaises(Refused):
                try:
                    self.unpack(*members)
                finally:
                    if os.path.exists(os.path.join(self.dir, "rex")):
                        os.remove(os.path.join(self.dir, "rex"))

    def test_too_large(self):
        limit, check.MAX_PROGRAM = check.MAX_PROGRAM, 10
        self.addCleanup(setattr, check, "MAX_PROGRAM", limit)
        with self.assertRaises(Refused):
            self.unpack(("rex", program(), 0o755))

    def test_not_an_archive(self):
        path = os.path.join(self.dir, "bad.zip")
        with open(path, "wb") as f:
            f.write(b"not a zip")
        with self.assertRaises(Refused):
            check.unpack(path, os.path.join(self.dir, "rex"))

    def test_checksum(self):
        path = os.path.join(self.dir, "x")
        with open(path, "wb") as f:
            f.write(b"abc")
        good = {"channel": "stable", "size": 3, "sha256": "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"}
        check.check_file(path, good)
        for bad in ({"size": 4}, {"sha256": "0" * 64}):
            with self.assertRaises(Refused):
                check.check_file(path, {**good, **bad})


class Capture(unittest.TestCase):
    def test_good(self):
        check.check_capture(captured(**{"events.jsonl": b'{"a":1}\n{"b":2}\n'}), BUILD)

    def test_bad(self):
        missing = captured()
        del missing["help.json"]
        for files in (
            missing, captured(**{"extra.sh": b"{}"}), captured(**{"help.json": b"[]"}), captured(**{"help.json": b"\xff"}),
            captured(**{"events.jsonl": b"{}\nnope"}), captured(**{"help.json": b"[" * 100000}),
            captured(**{"version.json": json.dumps({"commit": "c" * 40, "api_revision": 80}).encode()}),
            captured(**{"version.json": json.dumps({"commit": COMMIT, "api_revision": "80\nx"}).encode()}),
            captured(**{"version.json": json.dumps({"commit": COMMIT, "api_revision": True}).encode()}),
        ):
            with self.assertRaises(Refused):
                check.check_capture(files, BUILD)

    def tar(self, name, kind=tarfile.REGTYPE):
        out = io.BytesIO()
        with tarfile.open(fileobj=out, mode="w") as t:
            member = tarfile.TarInfo(name)
            member.type = kind
            member.linkname = "/etc/passwd"
            member.size = 2 if kind == tarfile.REGTYPE else 0
            t.addfile(member, io.BytesIO(b"{}"))
        out.seek(0)
        return out

    def test_tar(self):
        self.assertEqual(check.read_capture(self.tar("help.json")), {"help.json": b"{}"})
        for bad in (self.tar("../help.json"), self.tar("evil"), self.tar("help.json", tarfile.SYMTYPE), io.BytesIO(b"x" * 2000)):
            with self.assertRaises(Refused):
                check.read_capture(bad)


class Verdict(unittest.TestCase):
    """What `judge` decides, with everything that needs Docker replaced."""

    def judge(self, breaks=False, test=lambda tree, work: [], regen=0):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        fakes = {"copy_tree": lambda *a: None, "down": lambda *a: None, "place": lambda *a: None, "load_capture": lambda *a: {},
                 "compare": lambda *a: breaks, "test": test, "dev": lambda tree, command: regen if "regen" in command else 0}
        for name, fake in fakes.items():
            self.addCleanup(setattr, check, name, getattr(check, name))
            setattr(check, name, fake)
        check.write_json(os.path.join(folder.name, "builds.json"), [BUILD])
        verdict = check.judge("/nowhere", folder.name)
        with open(os.path.join(folder.name, "report.md"), encoding="utf-8") as f:
            return verdict, f.read()

    def test_pass(self):
        verdict, report = self.judge()
        self.assertEqual(verdict, "pass")
        self.assertIn(check.PROVEN, report)

    def test_something_is_unproven(self):
        verdict, report = self.judge(test=lambda tree, work: ["preview: decoded a terminal's snapshot"])
        self.assertEqual(verdict, "held")
        self.assertIn("- preview: decoded a terminal's snapshot", report)
        self.assertNotIn(check.PROVEN, report)

    def test_breaking_change(self):
        verdict, report = self.judge(breaks=True)
        self.assertEqual(verdict, "held")
        self.assertNotIn(check.CHECKED, report)

    def test_failures(self):
        def failing(tree, work):
            raise check.Held("tests failed")
        self.assertEqual(self.judge(test=failing)[0], "held")
        self.assertEqual(self.judge(regen=1)[0], "held")

    def test_proof(self):
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "stable")
            self.assertFalse(check.proven(path))
            open(path, "w").close()
            self.assertFalse(check.proven(path))
            with open(path, "w") as f:
                f.write("stable")
            self.assertTrue(check.proven(path))


class Report(unittest.TestCase):
    def test_a_code_block_stays_closed(self):
        text = check.fenced("a\n```\n@everyone\x1b[31m")
        self.assertEqual(text.count("```"), 2)
        self.assertNotIn("\x1b", text)

    def test_unknown_channel(self):
        with self.assertRaises(Refused):
            check.known_channel({"channel": "../../x"})


if __name__ == "__main__":
    unittest.main()
