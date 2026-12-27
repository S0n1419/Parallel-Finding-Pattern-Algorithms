#!/usr/bin/env python3
"""Chạy psearch thật, tách 3 lượt làm nóng, đối chiếu từng ID và ghi bảng thô."""

from __future__ import annotations

import argparse
import csv
import json
import os
import platform
import random
import subprocess as sp
import sys
from collections import Counter
from pathlib import Path
from time import perf_counter

from benchlib import (
    ALGOS,
    MIB,
    RUN_COLUMNS,
    SCHEDULES,
    config_id,
    configuration,
    digest,
    ensure,
    independent_counts,
    patterns_hash,
    raw_row,
    read_json,
    read_words,
    reference_config,
    save_json,
    validate_record,
)

WARMUPS = 3


def command(*args):
    try:
        return sp.check_output(args, text=True, stderr=sp.DEVNULL, timeout=10).strip()
    except (OSError, sp.SubprocessError):
        return None


def machine(cores_override):
    affinity = sorted(os.sched_getaffinity(0)) if hasattr(os, "sched_getaffinity") else None
    cores = cores_override
    origin = "user"
    cpu = platform.processor() or platform.machine()
    memory = None
    if platform.system() == "Linux":
        info = Path("/proc/cpuinfo").read_text()
        cpu = next(
            (r.split(":", 1)[1].strip() for r in info.splitlines() if r.startswith("model name")), cpu
        )
        memory = int(Path("/proc/meminfo").read_text().split()[1]) * 1024
        if not cores and affinity:
            try:
                topology = set()
                for idx in affinity:
                    base = Path(f"/sys/devices/system/cpu/cpu{idx}/topology")
                    pair = tuple(
                        int((base / key).read_text()) for key in ["physical_package_id", "core_id"]
                    )
                    if min(pair) < 0:
                        raise ValueError("unknown core")
                    topology.add(pair)
                cores = len(topology)
                origin = "OS topology intersected with process affinity"
            except (OSError, ValueError):
                pass
    elif platform.system() == "Darwin":
        if not cores:
            cores = int(command("sysctl", "-n", "hw.physicalcpu") or 0)
            origin = "hw.physicalcpu"
        memory = int(command("sysctl", "-n", "hw.memsize") or 0)
    ensure(cores and cores > 0, "Could not determine the number of physical cores; use --cores.")
    return dict(
        cpu=cpu,
        physical_cores_visible=cores,
        cores_source=origin,
        affinity=affinity,
        ram_bytes=memory,
        os=platform.platform(),
        python=platform.python_version(),
        libgomp_package=command("dpkg-query", "-W", "-f=${Version}", "libgomp1"),
    )


def binary_info(exe):
    version = command(str(exe), "--version")
    ensure(version and version.startswith("psearch "), f"Unrecognized psearch executable: {exe}")
    return dict(file=exe.name, sha256=digest(exe), version=version)


def plan(args, meta):
    jobs = []
    for src in meta["inputs"]:
        for algo in args.algos:
            common = dict(
                input=src["path"],
                input_id=src["sha256"],
                n_bytes=src["n_bytes"],
                n_patterns=len(meta["patterns"]),
                pattern_set_id=meta["pattern_set_sha256"],
                count_only=True,
                csv_timing=True,
                ignore_case=args.ignore_case,
                algo=algo,
                chunk_size=args.chunk_size,
                batch_requested=args.batch_chunks,
                max_memory=args.max_memory,
                cores=meta["machine"]["physical_cores_visible"],
                cache_state="warm",
            )
            jobs.append({**common, "mode": "seq", "threads": 1, "schedule": None, "grain_size": None})
            if args.seq_only:
                continue
            for threads in args.threads:
                schedules = args.schedules
                if threads == 1 and not args.all_at_one:
                    schedules = ["static" if "static" in schedules else schedules[0]]
                for sched in schedules:
                    jobs.append(
                        {
                            **common,
                            "mode": "omp",
                            "threads": threads,
                            "schedule": sched,
                            "grain_size": args.grain_size,
                        }
                    )
    return jobs


def run_one(args, requested, where, env, meta, source):
    exe = args.seq_binary if requested["mode"] == "seq" else args.binary
    cmd = [
        str(exe),
        "--input",
        requested["input"],
        "--output",
        str(where),
        "--mode",
        requested["mode"],
        "--algo",
        requested["algo"],
        "--chunk-size",
        str(args.chunk_size),
        "--batch-chunks",
        str(args.batch_chunks),
        "--max-memory",
        str(args.max_memory),
        "--csv-timing",
        "--diagnostics",
    ]
    if requested["mode"] == "omp":
        cmd.extend(["--threads", str(requested["threads"]), "--schedule", requested["schedule"]])
        if args.grain_size is not None:
            cmd.extend(["--grain-size", str(args.grain_size)])
    for word in args.pattern:
        cmd.extend(["-p", word])
    if args.pattern_file:
        cmd.extend(["--pattern-file", str(args.pattern_file)])
    if args.ignore_case:
        cmd.append("--ignore-case")
    start = perf_counter()
    proc = sp.run(cmd, capture_output=True, env=env, timeout=args.timeout)
    elapsed = perf_counter() - start
    diag_text = proc.stderr.decode("utf-8", errors="replace")
    ensure(proc.returncode == 0, f"exit={proc.returncode}: {diag_text[:512]}")
    ensure({f.name for f in where.iterdir()} == {"summary.json"}, "tệp đầu ra Timing không hợp lệ")
    diag = json.loads(diag_text)
    report = read_json(where / "summary.json")
    line = proc.stdout.decode("ascii")
    fields = validate_record(report, line, diag, requested, meta["patterns"], source)
    return fields, diag, report["config"]["batch_effective"], elapsed


def experiment(args):
    ensure(not args.output.exists(), "--output must be a new directory")
    words = read_words(args.pattern, args.pattern_file)
    ensure(
        max(len(s.encode("utf-8")) for s in words) < args.chunk_size <= 64 * MIB,
        "C must be greater than the longest pattern and no more than 64 MiB",
    )
    ensure(
        args.batch_chunks * args.chunk_size + max(len(s.encode()) for s in words) - 1 < 1 << 64,
        "overflow in B*C+O",
    )
    machine_info = machine(args.cores)
    inputs = []
    for path in args.input:
        ensure(path.is_file() and path.stat().st_size > 0, f"non-empty file required: {path}")
        src = independent_counts(path, words, args.ignore_case)
        src["storage"] = args.storage or command("df", "-P", str(path.resolve())) or "unknown"
        src["matches_per_mib"] = sum(src["counts"]) * MIB / src["n_bytes"]
        inputs.append(src)
    by_path = {s["path"]: s for s in inputs}
    binaries = {"seq": binary_info(args.seq_binary)}
    if not args.seq_only:
        binaries["omp"] = binary_info(args.binary)
        ensure("OpenMP" in binaries["omp"]["version"], "Use --seq-only with a build without OpenMP")
        seq_ver = binaries["seq"]["version"]
        omp_ver = binaries["omp"]["version"]
        seq_build = seq_ver.rsplit(" | ", 1)[0] if " | " in seq_ver else "\n".join(seq_ver.splitlines()[:-1])
        omp_build = omp_ver.rsplit(" | ", 1)[0] if " | " in omp_ver else "\n".join(omp_ver.splitlines()[:-1])
        ensure(
            seq_build == omp_build, "seq and omp builds differ in version, compiler, or optimization flags"
        )
    omp_env = {key: val for key, val in os.environ.items() if key.startswith(("OMP_", "GOMP_"))}
    if os.name != "nt":
        omp_env.setdefault("OMP_PROC_BIND", "close")
        omp_env.setdefault("OMP_PLACES", "threads")
    omp_env.setdefault("OMP_WAIT_POLICY", "PASSIVE")
    omp_env.update(OMP_DYNAMIC="FALSE", LC_ALL="C")
    environment = {**os.environ, **omp_env}
    encoded = [s.encode("utf-8") for s in words]
    unique = {w.lower() if args.ignore_case else w for w in encoded}
    meta = dict(
        machine=machine_info,
        environment=omp_env,
        binaries=binaries,
        seed=args.seed,
        warmups=WARMUPS,
        requested_runs=args.runs,
        patterns=words,
        n_patterns=len(words),
        n_unique=len(unique),
        distinct_lengths=sorted({len(w) for w in unique}),
        pattern_set_sha256=patterns_hash(words),
        ignore_case=args.ignore_case,
        inputs=inputs,
        policy="Timing",
        units={"times": "s", "throughput": "MiB/s", "efficiency": "%"},
        cache="warm: read entire input during oracle pass, 3 warmups per job; no forced eviction",
        order="shuffled independently per round; one process at a time",
        statistics="original float seconds in each summary.json; not the 6-place stdout",
    )
    jobs = plan(args, meta)
    configs, requests = {}, {f"q{i:04d}": job for i, job in enumerate(jobs, 1)}
    dest = args.output
    dest.mkdir(parents=True, exist_ok=False)
    sessions = dest / "sessions"
    sessions.mkdir()
    manifest = dict(
        schema_version=1, metadata=meta, requests=requests, configs=configs, complete=False
    )
    save_json(dest / "manifest.json", manifest)
    order = list(requests)
    rng = random.Random(args.seed)
    counts, warmed, accepted = Counter(), Counter(), Counter()
    rejected, number = 0, 0
    with (
        (dest / "bench_runs.csv").open("w", newline="", encoding="utf-8") as raw,
        (dest / "runs.jsonl").open("w", encoding="utf-8") as index,
        (dest / "rejected.jsonl").open("w", encoding="utf-8") as bad,
    ):
        writer = csv.writer(raw, lineterminator="\n")
        writer.writerow(RUN_COLUMNS)
        for turn in range(WARMUPS + args.runs):
            warm = turn < WARMUPS
            rng.shuffle(order)
            for qid in order:
                job = requests[qid]
                number += 1
                rid = f"r{number:06d}"
                row = dict(run_id=rid, request_id=qid, round=turn + 1, warmup=warm)
                try:
                    fields, diag, eff, elapsed = run_one(
                        args, job, sessions / rid, environment, meta, by_path[job["input"]]
                    )
                    cfg = configuration(job, eff)
                    key = config_id(cfg)
                    ensure(configs.setdefault(key, cfg) == cfg, "trùng khóa cấu hình")
                    if warm:
                        warmed[key] += 1
                    else:
                        ensure(warmed[key] == WARMUPS, "thiếu 3 lượt làm nóng hợp lệ cùng cấu hình")
                    row.update(accepted=True, config_id=key, diagnostics=diag, t_process=elapsed)
                    if not warm:
                        writer.writerow(raw_row(rid, cfg, fields))
                        counts[key] += 1
                        accepted[qid] += 1
                except (
                    ValueError,
                    KeyError,
                    TypeError,
                    OverflowError,
                    OSError,
                    sp.SubprocessError,
                ) as exc:
                    row.update(accepted=False, reason=str(exc))
                    bad.write(json.dumps(row, ensure_ascii=False) + "\n")
                    rejected += 1
                index.write(json.dumps(row, ensure_ascii=False) + "\n")
            print(
                f"{turn + 1:2d}/{WARMUPS + args.runs}: {number} runs, {sum(counts.values())} valid measured runs, {rejected} errors",
                flush=True,
            )
            index.flush()
            raw.flush()
    # Giữ manifest chưa hoàn tất nếu tệp có thay đổi, không sinh biểu đồ sai.
    for src in inputs:
        ensure(digest(Path(src["path"])) == src["sha256"], f"Input file changed: {src['path']}")
    ensure(read_words(args.pattern, args.pattern_file) == words, "Pattern set has changed")
    for label, entry in binaries.items():
        exe = args.seq_binary if label == "seq" else args.binary
        ensure(digest(exe) == entry["sha256"], f"{label} build has changed")
    low = {key: counts[key] for key in configs if counts[key] < 5}
    short = {qid: accepted[qid] for qid in requests if accepted[qid] < args.runs}
    unpaired = [
        k
        for k, cfg in configs.items()
        if counts[k] >= 5 and counts[config_id(reference_config(cfg))] < 5
    ]
    meta.update(
        n_sessions=number,
        n_measured=sum(counts.values()),
        n_rejected=rejected,
        insufficient_groups=low,
        incomplete_requests=short,
        missing_baseline=unpaired,
    )
    manifest["complete"] = True
    save_json(dest / "manifest.json", manifest)
    if rejected or low or unpaired:
        print(
            "Runs failed, groups are incomplete, or a baseline is missing. See rejected.jsonl and manifest.json.",
            file=sys.stderr,
        )
        return 2
    print(f'{len(configs)} configurations. Run: python3 scripts/plot.py "{dest}"')
    return 0


def positive(s):
    n = int(s)
    if n <= 0:
        raise argparse.ArgumentTypeError("a positive integer is required")
    return n


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--binary", type=Path, default=Path("build/psearch"))
    p.add_argument("--seq-binary", type=Path, help="Default: same executable, --mode seq")
    p.add_argument("--seq-only", action="store_true")
    p.add_argument("--input", type=Path, action="append", required=True, help="Repeat the option for each file")
    p.add_argument("-p", "--pattern", action="append", default=[])
    p.add_argument("--pattern-file", type=Path)
    p.add_argument("--ignore-case", action="store_true")
    p.add_argument("--algos", choices=ALGOS, nargs="+", default=ALGOS)
    p.add_argument("--threads", type=positive, nargs="+", default=[1, 2])
    p.add_argument("--schedules", choices=SCHEDULES, nargs="+", default=SCHEDULES)
    p.add_argument(
        "--all-at-one", action="store_true", help="Measure all schedules when p=1; default is static if available"
    )
    p.add_argument("--grain-size", type=positive)
    p.add_argument("--chunk-size", type=positive, default=MIB)
    p.add_argument("--batch-chunks", type=positive, default=64)
    p.add_argument("--max-memory", type=positive, default=2**31)
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--runs", type=positive, default=7, help="At least 5, after 3 warmups")
    p.add_argument("--seed", type=int, default=2026)
    p.add_argument(
        "--timeout", type=positive, default=1800, help="Per-process timeout in seconds"
    )
    p.add_argument(
        "--cores", type=positive, help="Number of available physical cores if automatic detection fails"
    )
    p.add_argument("--storage", help="Description of the storage device used for benchmarking")
    args = p.parse_args()
    args.binary = args.binary.resolve()
    args.seq_binary = (args.seq_binary or args.binary).resolve()
    if args.runs < 5:
        p.error("at least 5 measured runs are required")
    if any(len(set(a)) != len(a) for a in (args.algos, args.threads, args.schedules, args.input)):
        p.error("algorithms, thread counts, schedules, and file paths must not be repeated in the matrix")
    if (
        max(args.threads) > 2**31 - 1
        or (args.grain_size or 1) > 2**31 - 1
        or args.max_memory >= 2**64
    ):
        p.error("configuration is out of integer range")
    try:
        return experiment(args)
    except (OSError, ValueError, KeyError) as e:
        p.error(str(e))


if __name__ == "__main__":
    sys.exit(main())