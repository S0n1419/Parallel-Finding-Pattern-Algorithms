#!/usr/bin/env python3
"""Kiểm CLI bằng tiến trình thật. Không đọc mã nguồn hay sắp lại CSV thu được."""

import csv
import io
import json
import math
import os
import random
import re
import signal
import subprocess as sp
import sys
import tempfile
import unittest
from pathlib import Path

ALGOS = ("kmp", "rabin-karp", "aho-corasick")
TIMES = ("t_init", "t_io", "t_compute", "t_merge", "t_output", "t_total")
HEADER = b"pattern_id,offset\n"


def oracle(data, words, ignore):
    # So trực tiếp trên các ID ban đầu. bytes.lower chỉ chuyển ASCII.
    if ignore:
        data = data.lower()
        words = [w.lower() for w in words]
    positions = [[] for _ in words]
    rows = bytearray(HEADER)
    for x in range(len(data)):
        for idx, word in enumerate(words):
            if data.startswith(word, x):
                positions[idx].append(x)
                rows += f"{idx},{x}\n".encode("ascii")
    return positions, bytes(rows)


def cli_words(words):
    return [part for word in words for part in ("-p", word.decode("utf-8"))]


class Test(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="ps-e2e-")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.data = self.root / ('dữ liệu, 1.bin' if os.name == 'nt' else 'dữ liệu, "1".bin')
        self.patterns = self.root / "mẫu.txt"
        self.data.write_bytes(b"AbAB")
        self.counter = 0

    def new(self):
        self.counter += 1
        return self.root / f"out-{self.counter}"

    def launch(self, args, rc=0, binary=None, **kw):
        command = list(map(str, [binary or APP, *args]))
        p = sp.run(command, cwd=self.root, capture_output=True, timeout=45, **kw)
        self.assertEqual(p.returncode, rc, (command[:22], p.stdout[:160], p.stderr[:500]))
        if rc:
            self.assertTrue(p.stderr)
            self.assertEqual(p.stdout, b"")
        return p

    def good(self, data, words, flags=(), *, supplied=None, binary=None, expected_threads=None, **kw):
        self.data.write_bytes(data)
        out = self.new()
        args = [
            "--input",
            self.data,
            "--output",
            out,
            "--diagnostics",
            *(cli_words(words) if supplied is None else supplied),
            *flags,
        ]
        proc = self.launch(args, binary=binary, **kw)
        diag = json.loads(proc.stderr)
        self.assertLessEqual(diag["peak_bytes"], diag["limit_bytes"])
        self.assertTrue(diag["threads_stable"])
        report = json.loads((out / "summary.json").read_bytes())
        self.assertEqual(set(report), {"status", "times", "config", "matches", "patterns"})
        self.assertEqual(report["status"], "ok")
        config = report["config"]
        self.assertEqual(config["input"], str(self.data))
        self.assertEqual(config["file_size"], len(data))
        self.assertEqual(config["max_memory"], diag["limit_bytes"])
        self.assertTrue(1 <= config["batch_effective"] <= config["batch_requested"])
        self.assertEqual(config["ignore_case"], "--ignore-case" in flags)
        if expected_threads is not None:
            self.assertEqual(config["threads"], expected_threads)
        is_timing = "--csv-timing" in flags
        full = not (is_timing or "--count-only" in flags)
        self.assertEqual(config["count_only"], not full)
        self.assertEqual(config["csv_timing"], is_timing)
        times = report["times"]
        self.assertEqual(set(times), set(TIMES))
        self.assertTrue(all(x >= 0 and math.isfinite(x) for x in times.values()))
        self.assertLessEqual(sum(times[k] for k in TIMES[:-1]), times["t_total"] + 1e-8)
        offsets, csv_bytes = oracle(data, words, "--ignore-case" in flags)
        records = [
            dict(pattern_id=i, pattern=w.decode("utf-8"), count=len(offsets[i]))
            for i, w in enumerate(words)
        ]
        self.assertEqual(report["patterns"], records)
        self.assertEqual(report["matches"], sum(len(v) for v in offsets))
        self.assertEqual(self.data.read_bytes(), data)
        files = {"summary.json"}
        if full:
            files.add("matches.csv")
            self.assertEqual((out / "matches.csv").read_bytes(), csv_bytes)
            for idx, row in enumerate(records):
                row["offsets"] = offsets[idx][:20]
        else:
            self.assertEqual(times["t_output"], 0)
        self.assertEqual(set(path.name for path in out.iterdir()), files)
        text = proc.stdout.decode("utf-8")
        if is_timing:
            self.assertIsNotNone(re.fullmatch(r"(?:\d+\.\d{6},){6}\d+\n", text))
            fields = text.strip().split(",")
            for field, phase in zip(fields, TIMES):
                self.assertAlmostEqual(float(field), times[phase], delta=5.00001e-7)
            self.assertEqual(int(fields[-1]), report["matches"])
        elif "--format" in flags and flags[flags.index("--format") + 1] == "json":
            self.assertEqual(json.loads(text), records)
        elif "--format" in flags and flags[flags.index("--format") + 1] == "csv":
            rows = list(csv.reader(io.StringIO(text, newline="")))
            self.assertEqual(rows[0], list(records[0]))
            self.assertEqual(len(rows), len(words) + 1)
            for rec, row in zip(records, rows[1:]):
                self.assertEqual([str(rec[k]) for k in list(rec)[:3]], row[:3])
                if full:
                    self.assertEqual(json.loads(row[3]), rec["offsets"])
                else:
                    self.assertEqual(len(row), 3)
        else:
            lines = text.split("\n")
            self.assertEqual(len(lines), len(words) + 2)
            self.assertEqual("offsets" in lines[0], full)
            self.assertNotIn("\x1b", text)
            for i, rec in enumerate(records):
                fields = lines[i + 1].split("\t")
                self.assertEqual(int(fields[2]), rec["count"])
                if full and not rec["count"]:
                    self.assertEqual(fields[3], "-")
        return report, diag

    def test_controls(self):
        self.assertIn(b"--chunk-size", self.launch(["--help"]).stdout)
        self.assertIn(b"C++17", self.launch(["--version"]).stdout)
        self.assertNotIn(b"OpenMP", self.launch(["--version"], binary=SEQ).stdout)
        self.launch([], 1)
        self.launch(["--input", self.data], 1)
        self.launch(["-p", "a"], 1)
        base = ["--input", self.data, "-p", "aa"]
        for bad in (
            ["--what"],
            ["--format"],
            ["--pattern", ""],
            ["--input", self.data],
            ["--grain-size", "0"],
            ["--grain-size", "-1"],
            ["--threads", "0"],
            ["--max-memory", "0"],
            ["--max-memory", "1GiB"],
            ["--algo", "other"],
            ["--schedule", "unknown"],
            ["--threads", "2147483648"],
            ["--threads", "5.2"],
            ["--chunk-size", "2"],
            ["--chunk-size", "67108865"],
            ["--batch-chunks", "0"],
            ["--batch-chunks", str(1 << 64)],
            ["--chunk-size", "3", "--batch-chunks", str(((1 << 64) - 1) // 3)],
            ["--schedule", "static", "--mode", "seq"],
            ["--mode", "seq", "--grain-size", "1"],
            ["--mode", "seq", "--schedule", "static"],
            ["--csv-timing", "--format", "xml"],
            ["--max-memory", "2048", "--max-memory=4096"],
            ["--format", "xml"],
            ["--output", ""],
        ):
            with self.subTest(args=bad):
                self.launch([*base, *bad], 1)
        self.launch([*base, "--mode", "omp"], 1, binary=SEQ)
        r, _ = self.good(
            b"--max-memory",
            [b"--max-memory"],
            ["--mode", "seq", "--threads", "4", "--max-memory=1048576", "--format", "json"],
            expected_threads=1,
        )
        self.assertEqual((r["config"]["schedule"], r["config"]["grain_size"]), (None, None))
        r, _ = self.good(b"xyz", [b"x"], [])
        c = r["config"]
        self.assertEqual(
            (c["mode"], c["algo"], c["batch_effective"], c["chunk_size"], c["max_memory"]),
            ("omp" if HAS_OMP else "seq", "aho-corasick", 64, 1 << 20, 2 << 30),
        )
        self.assertEqual(c["schedule"], "static" if HAS_OMP else None)
        self.assertIsNone(c["grain_size"])

    def test_sources(self):
        self.patterns.write_bytes(b"\xef\xbb\xbfab\r\na\n")
        flags = [
            "--ignore-case",
            "--chunk-size",
            "3",
            "--batch-chunks",
            "1",
            "--mode",
            "seq",
            "--format",
            "json",
        ]
        supplied = ["--pattern-file", self.patterns, "--pattern", "A"]
        r, _ = self.good(b"AbAB", [b"A", b"ab", b"a"], flags, supplied=supplied)
        self.assertEqual(r["matches"], 6)
        self.good(b"AbAB", [b"A", b"ab", b"a"], flags[1:], supplied=supplied)
        # Chỉ bỏ BOM đầu tệp, giữ CR riêng, tab, NUL và dòng cuối thiếu LF.
        mixed = [b" ", b"\t", b"\x00X", b"a\rb", b"\xef\xbb\xbfX", b"last\r"]
        self.patterns.write_bytes(b"\xef\xbb\xbf" + b"\n".join(mixed))
        for fmt in ["csv", "json", "table"]:
            self.good(b" ".join(mixed), mixed, ["--format", fmt], supplied=supplied[:2])
        for bad in (
            b"\n",
            b"\xc1\xbf\n",
            b"\xe0\x80\x80",
            b"\xed\xa0\x80",
            b"\xf4\x90\x80\x80",
            b"\xff",
            b"\xf0\x80",
            b"\nX",
            b"\r\n",
            b"x" * 4097,
            b"b" * (1 << 20),
        ):
            self.patterns.write_bytes(b"good\n" + bad)
            p = self.launch(["--input", self.data, *supplied], 1)
            self.assertIn(b":2:", p.stderr)
        self.patterns.write_bytes(b"")
        self.launch(["--input", self.data, *supplied[:2]], 1)
        self.good(b"AbAB", [b"A"], flags, supplied=supplied)
        # KT-21: nhận đúng 4096 byte dù có BOM và CRLF.
        limit = b"z" * 4096
        self.patterns.write_bytes(b"\xef\xbb\xbf" + limit + b"\r\n")
        self.good(limit + b"z", [limit], ["--chunk-size", "4097"], supplied=supplied[:2])
        self.patterns.write_bytes(b"q\n" * 10000)
        self.good(b"q", [b"q"] * 10000, ["--count-only", "--format", "json"], supplied=supplied[:2])
        self.assertIn(b"10000", self.launch(["--input", self.data, *supplied], 1).stderr)

        # P = U = 10 000: nhiều tiền tố chung không được thay đổi các ID gốc.
        many = [f"mã:{i:04d}".encode("utf-8") for i in range(10000)]
        self.patterns.write_bytes(b"\n".join(many))
        for algo in ALGOS:
            self.good(
                b"--" + many[-1] + many[132] + b"\xff" + many[0],
                many,
                [
                    "--algo",
                    algo,
                    "--chunk-size",
                    "10",
                    "--batch-chunks",
                    "2",
                    "--format",
                    "json",
                    "--threads",
                    "2",
                ],
                supplied=supplied[:2],
            )

    def test_modes(self):
        words = [b"a", b"ab", b"a"]
        for fmt in ["table", "json", "csv"]:
            for flags in [[], ["--count-only"], ["--csv-timing"], ["--count-only", "--csv-timing"]]:
                r, _ = self.good(b"ab", words, ["--format", fmt, *flags])
                self.assertEqual(r["matches"], 3)
        special = ['a,"b"', "x\ny", "a\\b", "\x1b[2J", "Đ", "\t", "\r\n", " 😀 "]
        for fmt in ["table", "json", "csv"]:
            self.good(" ".join(special).encode(), [w.encode() for w in special], ["--format", fmt])
        for fmt in ["json", "csv", "table"]:
            self.good(
                b"a" * 25, [b"a", b"z"], ["--chunk-size", "4", "--batch-chunks", "2", "--format", fmt]
            )
        for algo in ALGOS:
            for extra in [[], ["--count-only"], ["--csv-timing"]]:
                self.good(
                    b"",
                    [b"long", b"X"],
                    ["--algo", algo, "--threads", "4", *extra],
                    expected_threads=1,
                )
        # Vẫn kiểm C với tệp rỗng.
        self.launch(["-p", "x", "--chunk-size", "1", "--input", self.data], 1)

    def test_edges(self):
        cases = [
            (b"AAAAA", [b"AAA"], 4),
            (b"abababa", [b"aba"], 4),
            (b"ushers", [b"he", b"she", b"hers"], 5),
            (b"xxabcdxx", [b"abc"], 4),
            (b"AbC", [b"abc"], 4),
            (b"ab", [b"abc"], 4),
            (b"xxabc", [b"abc", b"c"], 4),
            (b"A\0a\r\nA", [b"a", b"\r\n"], 3),
            (b"vphqxff", [b"obbpdlx", b"vphqxff"], 8),
            (b"\xef\xbb\xbfAb", [b"Ab"], 3),
            ("ĐđAéé".encode(), [w.encode() for w in ("đ", "Đ", "a", "é", "é")], 4),
        ]
        for algo in ALGOS:
            for data, words, c in cases:
                for b in [1, 2]:
                    extra = (
                        ["--mode", "omp", "--threads", "4", "--schedule", "guided"]
                        if HAS_OMP and b == 1
                        else ["--mode", "seq"]
                    )
                    self.good(
                        data,
                        words,
                        [
                            "--algo",
                            algo,
                            "--chunk-size",
                            str(c),
                            "--batch-chunks",
                            str(b),
                            "--format",
                            "json",
                            *extra,
                            *(["--ignore-case"] if b == 1 else []),
                        ],
                        expected_threads=4 if HAS_OMP and b == 1 else 1,
                    )
        if HAS_OMP:
            self.good(
                b"xxabc",
                [b"abc", b"c"],
                ["--mode", "omp", "--threads", "4", "--chunk-size", "4", "--batch-chunks", "1"],
                expected_threads=1,
                env={**os.environ, "OMP_THREAD_LIMIT": "1"},
            )

    def test_random(self):
        rng = random.Random(2026)
        alphabet = b"abABcxyz"
        for i in range(8):
            raw = bytes(rng.choice(alphabet + b"\0\xff\r\n") for _ in range(43 + i * 31))
            words = [bytes(rng.choice(alphabet) for _ in range(rng.randint(1, 6))) for _ in range(10)]
            words.extend([words[0], b"A", b"a", b"ab", b"baa"])
            data = raw + b"abaaA" + words[0]
            ways = [(SEQ, ["--mode", "seq"], 1)]
            if HAS_OMP:
                for sched in ["static", "dynamic", "guided"]:
                    p = 1 + i % 3
                    ways.append(
                        (
                            APP,
                            [
                                "--mode",
                                "omp",
                                "--threads",
                                str(p),
                                "--schedule",
                                sched,
                                "--grain-size",
                                str(1 + i % 4),
                            ],
                            p,
                        )
                    )
            for algo in ALGOS:
                for exe, mode, p in ways:
                    flags = [
                        "--algo",
                        algo,
                        "--chunk-size",
                        str(7 + i),
                        "--batch-chunks",
                        str(1 + i % 5),
                        "--format",
                        "json",
                        *mode,
                    ]
                    if i % 2:
                        flags.append("--ignore-case")
                    self.good(data, words, flags, binary=exe, expected_threads=p)

    def test_memory(self):
        # PMR thật: không dùng hook. Mật độ cao buộc hạ lô sau khi đã bắt đầu quét.
        for algo in ALGOS:
            for flags, cap in [([], 49152), (["--csv-timing"], 15000), (["--count-only"], 15000)]:
                r, d = self.good(
                    b"a" * 8192,
                    [b"a", b"aa", b"aaa", b"a"],
                    [
                        "--algo",
                        algo,
                        "--chunk-size",
                        "128",
                        "--batch-chunks",
                        "64",
                        "--threads",
                        "2",
                        "--max-memory",
                        str(cap),
                        *flags,
                    ],
                )
                self.assertEqual(r["matches"], 32765)
                self.assertGreater(d["discarded_batches"], 0)
                self.assertLess(r["config"]["batch_effective"], 64)
        self.data.write_bytes(b"a" * 8192)
        base = ["--input", self.data, "--algo", "aho-corasick"]
        for extra in [
            ["-p", "a", "--max-memory", "1"],
            ["-p", "a" * 4096, "--count-only", "--max-memory", "32768"],
            ["-p", "a", "--chunk-size", "8192", "--max-memory", "16384"],
        ]:
            out = self.new()
            self.launch([*base, *extra, "--output", out], 3)
            self.assertFalse(out.exists() and list(out.iterdir()))

    def test_files(self):
        base = ["--input", self.data, "-p", "A"]
        for src in [self.root / "missing", self.root]:
            self.launch(["--input", src, "-p", "X"], 2)
            self.launch([*base, "--pattern-file", src], 2)
        self.launch([*base, "--output", self.data], 2)
        out = self.new()
        out.mkdir()
        old = out / "matches.csv"
        old.write_bytes(b"old")
        self.launch([*base, "--output", out], 2)
        self.launch([*base, "--output", out, "--count-only"])
        summary = (out / "summary.json").read_bytes()
        self.launch([*base, "--output", out, "--csv-timing"], 2)
        self.assertEqual(old.read_bytes(), b"old")
        self.assertEqual((out / "summary.json").read_bytes(), summary)
        if os.name == "posix":
            other = self.new()
            other.mkdir()
            (other / "summary.json").symlink_to(self.root / "dangling")
            self.launch([*base, "--output", other, "--csv-timing"], 2)
            self.assertTrue((other / "summary.json").is_symlink())
        self.assertEqual(self.data.read_bytes(), b"AbAB")

    @unittest.skipUnless(os.name == "posix", "RLIMIT_FSIZE is POSIX only")
    def test_disk_failure(self):
        import resource

        def limit_output():
            signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
            resource.setrlimit(resource.RLIMIT_FSIZE, (128, 128))

        self.data.write_bytes(b"a" * 1000)
        for extra in [[], ["--csv-timing"], ["--count-only"]]:
            out = self.new()
            self.launch(
                ["--input", self.data, "-p", "a", "--mode", "seq", "--output", out, *extra],
                2,
                preexec_fn=limit_output,
            )
            self.assertEqual(list(out.iterdir()), [])

    def test_race(self):
        out = self.new()
        self.data.write_bytes(b"a" * 20000)
        cmd = [APP, "--mode", "seq", "--input", self.data, "-p", "a", "--output", out]
        trials = [sp.Popen(cmd, cwd=self.root, stdout=sp.PIPE, stderr=sp.PIPE) for _ in range(6)]
        for p in trials:
            stdout, stderr = p.communicate(timeout=40)
            if p.returncode:
                self.assertTrue(stderr)
                self.assertFalse(stdout)
        self.assertEqual(sorted(p.returncode for p in trials), [0, 2, 2, 2, 2, 2])
        self.assertEqual(sorted(f.name for f in out.iterdir()), ["matches.csv", "summary.json"])
        self.assertEqual(json.loads((out / "summary.json").read_bytes())["matches"], 20000)
        self.assertEqual((out / "matches.csv").read_bytes(), oracle(b"a" * 20000, [b"a"], False)[1])


if __name__ == "__main__":
    APP, SEQ = (Path(name).resolve() for name in sys.argv[1:3])
    HAS_OMP = APP != SEQ
    unittest.main(argv=[sys.argv[0], *sys.argv[3:]], verbosity=2)
