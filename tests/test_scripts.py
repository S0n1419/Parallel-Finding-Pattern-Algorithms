#!/usr/bin/env python3
import copy
import csv
import os
import subprocess as sp
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPTS = Path(__file__).resolve().parents[1] / "scripts"
sys.path.insert(0, str(SCRIPTS))
from benchlib import (
    RUN_COLUMNS,
    SUMMARY_COLUMNS,
    TIMES,
    aggregate,
    config_id,
    independent_counts,
    patterns_hash,
    read_json,
    read_words,
    reference_config,
    validate_record,
)
from verify import verify


class Test(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="psearch-scripts-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def test_stats(self):
        omp = dict(
            mode="omp",
            threads=8,
            schedule="static",
            grain_size=1,
            n_bytes=1 << 30,
            input_id="abc",
            pattern_set_id="p",
            batch_effective=12,
            algo="kmp",
        )
        seq = reference_config(omp)
        baseline = config_id(seq)
        key = config_id(omp)
        data = {
            baseline: [dict.fromkeys(TIMES, 5.6) for _ in range(5)],
            key: [dict.fromkeys(TIMES, t) for t in [0.8, 0.9, 1.0, 1.1, 1.2]],
        }
        configs = {baseline: seq, key: omp}
        rows = aggregate(configs, data)
        self.assertEqual(len(rows), 12)
        row = next(row for row in rows if row["config_id"] == key and row["phase"] == "t_compute")
        for item, expected in [
            ("speedup", 5.6),
            ("efficiency", 70.0),
            ("throughput", 1024.0),
            ("iqr", 0.2),
            ("stddev", 0.158113883),
            ("median", 1.0),
        ]:
            self.assertAlmostEqual(row[item], expected)
        self.assertTrue(all(row["speedup"] is None for row in rows if row["phase"] == "t_io"))
        # Không ghép seq khác B_eff dù cùng số byte và cùng P.
        diff = dict(omp, batch_effective=6)
        alt = config_id(diff)
        configs[alt] = diff
        data[alt] = data[key]
        rows = aggregate(configs, data)
        self.assertTrue(all(r["speedup"] is None for r in rows if r["config_id"] == alt))
        data[baseline] = data[baseline][:4]
        self.assertTrue(all(r["speedup"] is None for r in aggregate(configs, data)))
        self.assertNotEqual(patterns_hash(["a", "bc"]), patterns_hash(["ab", "c"]))

    def test_filter(self):
        src = dict(counts=[2, 0], n_bytes=2)
        cfg = dict(
            input="data",
            threads=2,
            mode="omp",
            schedule="static",
            algo="kmp",
            grain_size=None,
            chunk_size=4,
            batch_requested=3,
            batch_effective=3,
            max_memory=102400,
            ignore_case=False,
            file_size=2,
            count_only=True,
            csv_timing=True,
        )
        diag = dict(
            threads_stable=True, peak_bytes=20101, limit_bytes=102400, discarded_batches=0, chunks=1
        )
        ok = dict(
            status="ok",
            matches=2,
            config=cfg,
            times=dict.fromkeys(TIMES, 0.0),
            patterns=[
                dict(pattern_id=0, pattern="a", count=2),
                dict(pattern_id=1, pattern="b", count=0),
            ],
        )
        line = "0.000000," * 6 + "2\n"
        args = (line, diag, cfg, ["a", "b"], src)
        self.assertEqual(len(validate_record(ok, *args)), 7)
        wrong = copy.deepcopy(ok)
        wrong["patterns"][0]["count"] = wrong["patterns"][1]["count"] = 1
        with self.assertRaises(ValueError):
            validate_record(wrong, *args)
        for error in [
            dict(ok, matches=1),
            dict(ok, matches=2.0),
            dict(ok, times=dict(ok["times"], t_compute=False)),
            dict(ok, config=dict(cfg, ignore_case=0)),
            dict(ok, status="fail"),
            dict(ok, config=dict(cfg, threads=1)),
            dict(ok, config=dict(cfg, batch_effective=0)),
        ]:
            with self.assertRaises(ValueError):
                validate_record(error, *args)
        with self.assertRaises(ValueError):
            validate_record(ok, line, dict(diag, threads_stable=False), *args[2:])
        with self.assertRaises(ValueError):
            validate_record(ok, line + "\n", *args[1:])

    def test_checker(self):
        file = self.root / "in"
        pf = self.root / "pattern"
        pf.write_bytes(b"\xef\xbb\xbfa\r\naa\nA\n\x00\n")
        words = read_words([], pf)
        self.assertEqual(words, ["a", "aa", "A", "\0"])
        file.write_bytes(b"aAaA\0AA")
        for block in (1, 2, 4, 1024):
            self.assertEqual(independent_counts(file, words, True, block)["counts"], [6, 4, 6, 1])
        out = self.root / "result"
        sp.run(
            [SEQ, "--input", file, "--pattern-file", pf, "--ignore-case", "--output", out],
            check=True,
            capture_output=True,
        )
        self.assertEqual(verify(out, file, words, True, "full", True), 17)
        path = out / "matches.csv"
        lines = path.read_bytes().splitlines(keepends=True)
        # Sửa offset nhưng vẫn đúng thứ tự và tổng: cần đối chiếu lại byte nguồn.
        moved = [b"3,3\n" if v == b"3,4\n" else v for v in lines]
        path.write_bytes(b"".join(moved))
        self.assertEqual(verify(out, file, words, True, "full"), 17)
        with self.assertRaises(ValueError):
            verify(out, file, words, True, "full", True)
        lines[1], lines[2] = lines[2], lines[1]
        path.write_bytes(b"".join(lines))
        with self.assertRaises(ValueError):
            verify(out, file, words, True, "full")

    def test_rejections(self):
        # Chạm trần trước khi nạp mẫu ở cả tám lượt của cùng cấu hình.
        # Không tạo số đo với giá trị giả 0; bảo toàn nhật ký và mã thoát.
        text = self.root / "in"
        text.write_bytes(b"ababa")
        failed = self.root / "failed"
        cmd = [
            sys.executable,
            SCRIPTS / "run_bench.py",
            "--binary",
            SEQ,
            "--input",
            text,
            "-p",
            "aba",
            "--max-memory",
            "1",
            "--seq-only",
            "--algos",
            "kmp",
            "--cores",
            "1",
            "--runs",
            "5",
            "--output",
            failed,
        ]
        r = sp.run(cmd, capture_output=True)
        self.assertEqual(r.returncode, 2, r.stderr)
        meta = read_json(failed / "manifest.json")["metadata"]
        self.assertEqual((meta["n_sessions"], meta["n_rejected"], meta["n_measured"]), (8, 8, 0))
        self.assertEqual(meta["incomplete_requests"], {"q0001": 0})
        reasons = (failed / "rejected.jsonl").read_text(encoding="utf-8").splitlines()
        self.assertEqual(len(reasons), 8)
        self.assertTrue(all("exit=3" in row for row in reasons))
        self.assertEqual(len((failed / "bench_runs.csv").read_text().splitlines()), 1)
        snapshot = (failed / "manifest.json").read_bytes()
        self.assertNotEqual(sp.run(cmd, capture_output=True).returncode, 0)
        self.assertEqual((failed / "manifest.json").read_bytes(), snapshot)
        if APP != SEQ:
            folder = self.root / "limited"
            r = sp.run(
                [
                    sys.executable,
                    SCRIPTS / "run_bench.py",
                    "--binary",
                    APP,
                    "--seq-binary",
                    SEQ,
                    "--input",
                    text,
                    "-p",
                    "a",
                    "--threads",
                    "2",
                    "--schedules",
                    "static",
                    "--algos",
                    "kmp",
                    "--runs",
                    "5",
                    "--cores",
                    "1",
                    "--output",
                    folder,
                ],
                env={**os.environ, "OMP_THREAD_LIMIT": "1"},
                capture_output=True,
            )
            self.assertEqual(r.returncode, 2, r.stderr)
            meta = read_json(folder / "manifest.json")["metadata"]
            self.assertEqual((meta["n_sessions"], meta["n_rejected"], meta["n_measured"]), (16, 8, 5))
            self.assertEqual(meta["incomplete_requests"], {"q0002": 0})
            self.assertIn("threads: 1 != 2", (folder / "rejected.jsonl").read_text(encoding="utf-8"))

    def test_pipeline(self):
        corp = self.root / "data"
        folder = self.root / "results"
        sp.run(
            [sys.executable, SCRIPTS / "make_data.py", "--output", corp, "--sizes-mib", "1"],
            check=True,
        )
        extra = ["--seq-only"] if APP == SEQ else ["--threads", "1", "2", "--schedules", "static"]
        cmd = [
            sys.executable,
            SCRIPTS / "run_bench.py",
            "--binary",
            APP,
            "--seq-binary",
            SEQ,
            "--input",
            corp / "data-1.bin",
            "--pattern-file",
            corp / "patterns.txt",
            "--ignore-case",
            "--cores",
            "1",
            "--runs",
            "5",
            "--chunk-size",
            "262144",
            "--algos",
            "aho-corasick",
            "--output",
            folder,
            *extra,
        ]
        sp.run(cmd, check=True)
        meta = read_json(folder / "manifest.json")["metadata"]
        n = 1 if APP == SEQ else 3
        self.assertEqual(meta["n_sessions"], n * 8)
        self.assertEqual(meta["n_measured"], n * 5)
        self.assertEqual(meta["n_rejected"], 0)
        self.assertEqual(meta["inputs"][0]["counts"], [1, 2, 3, 4, 1])
        self.assertEqual(len(list((folder / "sessions").glob("*/summary.json"))), n * 8)
        sp.run([sys.executable, SCRIPTS / "plot.py", folder], check=True)
        saved = read_json(folder / "bench_summary.json")
        self.assertEqual(saved["metadata"], meta)
        self.assertEqual(len(saved["rows"]), n * 6)
        for file, cols, count in [
            ("bench_runs.csv", RUN_COLUMNS, n * 5),
            ("bench_summary.csv", SUMMARY_COLUMNS, n * 6),
        ]:
            with (folder / file).open(newline="", encoding="utf-8") as f:
                rows = list(csv.reader(f))
            self.assertEqual(tuple(rows[0]), cols)
            self.assertEqual(len(rows), count + 1)
            self.assertTrue(all(len(r) == len(cols) for r in rows))
        self.assertEqual(len(list((folder / "plots").glob("*.png"))), 6)
        # Thay đổi CSV thô phải bị phát hiện trước khi thống kê lại.
        raw = folder / "bench_runs.csv"
        with raw.open("a", encoding="utf-8") as f:
            f.write(raw.read_text(encoding="utf-8").splitlines()[1] + "\n")
        r = sp.run([sys.executable, SCRIPTS / "plot.py", folder], capture_output=True)
        self.assertNotEqual(r.returncode, 0)


if __name__ == "__main__":
    APP = Path(sys.argv[1]).resolve()
    SEQ = Path(sys.argv[2]).resolve()
    unittest.main(argv=[sys.argv[0], *sys.argv[3:]], verbosity=2)