#!/usr/bin/env python3
"""Đối chiếu Full trên những tập tệp dùng cho Timing. Chạy từ thư mục chứa corpus/ và dense/."""

import argparse
import filecmp
import json
import os
import subprocess
import sys
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--src",
        type=Path,
        default=Path(__file__).resolve().parents[1],
        help="Unpacked project directory",
    )
    parser.add_argument("--build", type=Path, required=True, help="Directory containing psearch and psearch-seq")
    parser.add_argument("--output", type=Path, required=True, help="New directory")
    parser.add_argument("--skip-dense", action="store_true", help="Skip the 1 GiB section")
    args = parser.parse_args()
    sys.path.insert(0, str(args.src.resolve() / "scripts"))
    from benchlib import (
        ALGOS,
        digest,
        ensure,
        read_json,
        read_words,
        save_json,
        validate_summary,
    )
    from verify import verify

    out = args.output
    out.mkdir(exist_ok=False, parents=True)
    cases = [
        (
            "corpus",
            16,
            1 << 18,
            8,
            ALGOS,
            [(1, "static"), (2, "static"), (2, "dynamic"), (2, "guided")],
        )
    ]
    if not args.skip_dense:
        cases.append(
            (
                "dense",
                1024,
                1 << 20,
                16,
                ["aho-corasick"],
                [(1, "static"), (2, "static")],
            )
        )
    rows = []
    for data_dir, n, chunk, limit, algos, parallel in cases:
        root = Path(data_dir)
        data = root / f"data-{n}.bin"
        pattern_file = root / "patterns.txt"
        words = read_words([], pattern_file)
        spec = next(
            info for info in read_json(root / "dataset.json")["files"] if info["file"] == data.name
        )
        ensure(
            digest(data) == spec["sha256"] and spec["n_bytes"] == n * 2**20,
            "sai dữ liệu",
        )
        ref = None
        for algo in algos:
            for p, schedule in [(1, None), *parallel]:
                name = f"{n}MiB-{algo}-" + (f"omp{p}-{schedule}" if schedule else "seq")
                session = out / name
                exe = args.build / ("psearch" if schedule else "psearch-seq")
                mode = "omp" if schedule else "seq"
                extra = (
                    ["--threads", str(p), "--schedule", schedule, "--grain-size", "1"]
                    if schedule
                    else []
                )
                cmd = [
                    exe,
                    "--mode",
                    mode,
                    "--algo",
                    algo,
                    "--ignore-case",
                    "--input",
                    data,
                    "--pattern-file",
                    pattern_file,
                    "--output",
                    session,
                    "--chunk-size",
                    str(chunk),
                    "--batch-chunks",
                    str(limit),
                    "--format",
                    "json",
                    "--max-memory",
                    str(64 * 2**20),
                    "--diagnostics",
                    *extra,
                ]
                r = subprocess.run(
                    cmd,
                    check=True,
                    capture_output=True,
                    timeout=180,
                    env={
                        **os.environ,
                        "OMP_PROC_BIND": "close",
                        "OMP_PLACES": "threads",
                        "OMP_WAIT_POLICY": "PASSIVE",
                    },
                )
                ensure(
                    {x.name for x in session.iterdir()} == {"summary.json", "matches.csv"},
                    "sai tập tệp",
                )
                report = read_json(session / "summary.json")
                validate_summary(report, words, True, spec["n_bytes"], spec["counts"], "full")
                config = report["config"]
                ensure(
                    (
                        config["algo"],
                        config["mode"],
                        config["threads"],
                        config["schedule"],
                    )
                    == (algo, mode, p, schedule),
                    "sai cấu hình",
                )
                diag = json.loads(r.stderr)
                ensure(
                    diag["peak_bytes"] <= diag["limit_bytes"] and diag["threads_stable"],
                    "sai tài nguyên",
                )
                path = session / "matches.csv"
                if ref is None:
                    # Số đếm bằng bytes.find + thứ tự và byte gốc tại MỖI vị trí.
                    verify(session, data, words, True, "full", True)
                    ref = path
                else:
                    ensure(
                        filecmp.cmp(ref, path, shallow=False),
                        f"{name}: khác nội dung CSV",
                    )
                preview = [{**record, "offsets": []} for record in report["patterns"]]
                with path.open("rb") as f:
                    next(f)
                    for line in f:
                        i, x = map(int, line.split(b","))
                        if len(preview[i]["offsets"]) < 20:
                            preview[i]["offsets"].append(x)
                ensure(json.loads(r.stdout) == preview, "sai phần xem trước")
                rows.append(
                    dict(
                        session=name,
                        csv_sha256=digest(path),
                        rows=report["matches"],
                        counts=spec["counts"],
                        reference=str(ref.relative_to(out)),
                        diagnostics=diag,
                    )
                )
                print(
                    name,
                    path.stat().st_size,
                    rows[-1]["csv_sha256"][:16],
                    "OK",
                    flush=True,
                )
    save_json(out / "results.json", dict(verification="OK", sessions=rows))


if __name__ == "__main__":
    main()
