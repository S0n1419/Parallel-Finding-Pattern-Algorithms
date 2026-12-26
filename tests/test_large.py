#!/usr/bin/env python3
"""Đọc thực từ đầu đến cuối một tệp thưa. Không cần cấp N byte vật lý."""

import argparse
import json
import subprocess
import tempfile
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("--bytes", type=int, default=(1 << 32) + 4096)
    parser.add_argument("--threads", type=int, help="Enable OpenMP instead of seq")
    parser.add_argument("--tmpdir", type=Path)
    args = parser.parse_args()
    n = args.bytes
    word = b"PS-TEST!"
    positions = [(1 << 20) - 3, (1 << 24) - 3, (1 << 32) + 107, n - len(word)]
    if args.threads is not None and args.threads <= 0:
        parser.error("--threads must be positive")
    if n < (1 << 32) + 256:
        parser.error("More than 4 GiB is required for KT-08")
    mode = ["--mode", "omp", "--threads", str(args.threads)] if args.threads else ["--mode", "seq"]
    with tempfile.TemporaryDirectory(prefix="ps-large-", dir=args.tmpdir) as d:
        root = Path(d)
        # Không vô tình lấp đĩa trên hệ tệp không hỗ trợ lỗ thưa.
        probe = root / "probe.bin"
        with probe.open("xb") as stream:
            stream.seek(8 << 20)
            stream.write(b"x")
        if getattr(probe.stat(), "st_blocks", 1 << 20) * 512 >= 1 << 20:
            parser.error("A filesystem with sparse-file and st_blocks support is required; try another --tmpdir")
        probe.unlink()
        data, out = root / "sparse.bin", root / "result"
        with data.open("xb") as fw:
            for pos in positions:
                fw.seek(pos)
                fw.write(word)
        actual = data.stat()
        cmd = [
            args.binary.resolve(),
            "--input",
            data,
            "--output",
            out,
            "-p",
            word.decode(),
            *mode,
            "--max-memory",
            "33554432",
            "--diagnostics",
            "--format",
            "json",
        ]
        result = subprocess.run(cmd, capture_output=True, text=True, timeout=900)
        if result.returncode:
            raise RuntimeError(result.stderr)
        report = json.loads((out / "summary.json").read_text(encoding="utf-8"))
        stats = json.loads(result.stderr)
        csv = "pattern_id,offset\n" + "".join(f"0,{x}\n" for x in positions)
        if (
            actual.st_size != n
            or report["config"]["file_size"] != n
            or report["matches"] != 4
            or report["status"] != "ok"
            or report["patterns"] != [{"pattern_id": 0, "pattern": word.decode(), "count": 4}]
            or report["config"]["count_only"]
            or report["config"]["threads"] != (args.threads or 1)
            or stats["chunks"] != (n + (1 << 20) - 1) // (1 << 20)
            or (out / "matches.csv").read_bytes() != csv.encode()
            or json.loads(result.stdout)[0]["offsets"] != positions
            or stats["peak_bytes"] > 33554432
            or stats["discarded_batches"] == 0
        ):
            raise ValueError("KT-08: lỗi đọc, vị trí, số đếm hoặc giới hạn bộ nhớ")
        report["config"]["input"] = data.name
        print(
            json.dumps(
                dict(
                    verification="OK",
                    sparse=True,
                    offsets=positions,
                    allocated_bytes=getattr(actual, "st_blocks", 0) * 512,
                    report=report,
                    diagnostics=stats,
                ),
                indent=2,
            )
        )


if __name__ == "__main__":
    main()
