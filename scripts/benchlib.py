"""Giao thức 1 phiên và các phép kiểm độc lập. Chỉ phụ thuộc thư viện chuẩn."""

from __future__ import annotations

import hashlib
import json
import math
import re
import statistics
from pathlib import Path

MIB = 1 << 20
ALGOS = ("kmp", "rabin-karp", "aho-corasick")
SCHEDULES = ("static", "dynamic", "guided")
TIMES = ("t_init", "t_io", "t_compute", "t_merge", "t_output", "t_total")
PERFORMANCE = ("t_compute", "t_total")
RUN_COLUMNS = (
    "run_id",
    "algo",
    "mode",
    "schedule",
    "grain_size",
    "n_bytes",
    "n_patterns",
    "threads",
    "cores",
    "chunk_size",
    "batch_chunks",
    "cache_state",
    *TIMES,
    "match_count",
)
SUMMARY_COLUMNS = (
    "config_id",
    "phase",
    "runs",
    "median",
    "min",
    "max",
    "iqr",
    "stddev",
    "speedup",
    "efficiency",
    "throughput",
)
TIMING_RE = re.compile(r"(?:[0-9]+\.[0-9]{6},){6}[0-9]+\n")


def ensure(condition, message):
    if not condition:
        raise ValueError(message)


def read_json(path: Path):
    return json.loads(path.read_text(encoding="utf-8"))


def save_json(path: Path, data):
    path.write_text(
        json.dumps(data, indent=2, ensure_ascii=False, allow_nan=False) + "\n", encoding="utf-8"
    )


def digest(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(4 * MIB), b""):
            h.update(block)
    return h.hexdigest()


def read_words(cli: list[str], pattern_file: Path | None) -> list[str]:
    """Đọc độc lập với C++, không dùng splitlines vì CR đứng một mình là dữ liệu."""
    words = list(cli)
    if pattern_file:
        ensure(pattern_file.is_file(), f"invalid pattern file: {pattern_file}")
        with pattern_file.open("rb") as f:
            i = 0
            while raw := f.readline(4102):
                i += 1
                if i == 1:
                    raw = raw.removeprefix(b"\xef\xbb\xbf")
                if raw.endswith(b"\n"):
                    raw = raw[:-1].removesuffix(b"\r")
                ensure(0 < len(raw) <= 4096, f"{pattern_file}:{i}: invalid pattern length")
                words.append(raw.decode("utf-8"))
                ensure(len(words) <= 10000, "more than 10000 patterns")
    ensure(1 <= len(words) <= 10000, "1..10000 patterns are required before merging")
    ensure(all(0 < len(w.encode("utf-8")) <= 4096 for w in words), "invalid CLI pattern length")
    return words


def patterns_hash(words: list[str]) -> str:
    h = hashlib.sha256()
    for s in words:
        b = s.encode("utf-8")
        h.update(len(b).to_bytes(4, "big"))
        h.update(b)
    return h.hexdigest()


def independent_counts(path: Path, words: list[str], fold: bool, block_size=4 * MIB):
    """Dùng bytes.find; đếm khớp có byte CUỐI thuộc phần vừa đọc, độc lập với owns.

    Không giữ tệp hoặc toàn bộ vị trí trong RAM. Có thể tốn thời gian với tệp dày khớp.
    """
    ensure(path.is_file() and block_size > 0, f"invalid input file or block size: {path}")
    ensure(words and all(words), "empty pattern")
    patterns = [w.encode("utf-8") for w in words]
    if fold:
        patterns = [w.lower() for w in patterns]
    keep = max(map(len, patterns)) - 1
    counts = [0] * len(patterns)
    h, n, tail = hashlib.sha256(), 0, b""
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(block_size), b""):
            n += len(chunk)
            h.update(chunk)
            block = tail + (chunk.lower() if fold else chunk)
            for i, w in enumerate(patterns):
                j = max(0, len(tail) + 1 - len(w))
                while (j := block.find(w, j)) != -1:
                    counts[i] += 1
                    j += 1
            tail = block[-keep:] if keep else b""
    return {"path": str(path), "n_bytes": n, "sha256": h.hexdigest(), "counts": counts}


def unsigned(value):
    return type(value) is int and 0 <= value < (1 << 64)


def validate_summary(report, words, ignore, n_bytes, counts, policy):
    """Kiểm hợp đồng summary.json dùng chung cho benchmark và bộ kiểm CSV.

    Không dùng == đơn thuần để kiểm kiểu trên JSON: trong Python True == 1.
    """
    ensure(report["status"] == "ok", "status is not ok")
    cfg, times, pats = report["config"], report["times"], report["patterns"]
    ensure(isinstance(cfg["input"], str) and cfg["input"], "missing input path")
    ensure(unsigned(cfg["file_size"]) and cfg["file_size"] == n_bytes, "incorrect file size")
    ensure(cfg["ignore_case"] is ignore, "ASCII case policy mismatch")
    ensure(
        cfg["count_only"] is (policy != "full") and cfg["csv_timing"] is (policy == "timing"),
        "output mode mismatch",
    )
    ensure(cfg["algo"] in ALGOS and cfg["mode"] in ("omp", "seq"), "unknown algorithm or mode")
    for name in ("threads", "batch_effective", "batch_requested", "max_memory", "chunk_size"):
        ensure(unsigned(cfg[name]) and cfg[name] > 0, f"{name} must be a positive integer")
    ensure(cfg["threads"] < (1 << 31), "thread count out of range")
    if cfg["mode"] == "seq":
        ensure(
            cfg["threads"] == 1 and cfg["schedule"] is None and cfg["grain_size"] is None,
            "invalid seq configuration",
        )
    else:
        grain = cfg["grain_size"]
        ensure(cfg["schedule"] in SCHEDULES, "invalid schedule")
        ensure(grain is None or (type(grain) is int and 0 < grain < (1 << 31)), "invalid grain_size")
    ensure(n_bytes or cfg["threads"] == 1, "thread count for an empty file must be 1")
    ensure(isinstance(pats, list) and len(pats) == len(words) == len(counts), "incorrect number of original pattern IDs")
    m = max(len(w.encode("utf-8")) for w in words)
    ensure(m < cfg["chunk_size"] <= 64 * MIB, "chunk_size out of range")
    ensure(cfg["batch_requested"] * cfg["chunk_size"] + m - 1 < (1 << 64), "overflow in B*C+O")
    ensure(cfg["batch_effective"] <= cfg["batch_requested"], "batch_effective out of range")
    for idx, (p, word, expected) in enumerate(zip(pats, words, counts)):
        ensure(set(p) == {"pattern_id", "pattern", "count"}, f"invalid pattern report fields at ID {idx}")
        ensure(
            type(p["pattern_id"]) is int and p["pattern_id"] == idx and p["pattern"] == word,
            f"incorrect pattern at ID {idx}",
        )
        ensure(unsigned(p["count"]) and p["count"] == expected, f"incorrect count for ID {idx}")
    ensure(unsigned(report["matches"]) and report["matches"] == sum(counts), "incorrect total matches")
    ensure(set(times) == set(TIMES), "missing or extra timing phase")
    for phase, value in times.items():
        ensure(
            type(value) in (int, float) and math.isfinite(value) and value >= 0,
            f"invalid timing: {phase}",
        )
    ensure(not cfg["count_only"] or times["t_output"] == 0, "count-only mode has CSV output time")
    ensure(sum(times[k] for k in TIMES[:-1]) <= times["t_total"] + 1e-9, "timing phases overlap")


def validate_record(report, line, diag, wanted, words, source):
    """Không nhận lượt chỉ đúng tổng, lệch đội luồng, sai định dạng hoặc khác đầu vào."""
    ensure(TIMING_RE.fullmatch(line), "stdout does not match the 7-field protocol")
    validate_summary(
        report, words, wanted["ignore_case"], source["n_bytes"], source["counts"], "timing"
    )
    cfg, times = report["config"], report["times"]
    for key in (
        "input",
        "mode",
        "algo",
        "threads",
        "schedule",
        "grain_size",
        "chunk_size",
        "batch_requested",
        "max_memory",
        "ignore_case",
    ):
        ensure(cfg[key] == wanted[key], f"{key}: {cfg[key]!r} != {wanted[key]!r}")
    for key in ("discarded_batches", "peak_bytes", "limit_bytes", "chunks"):
        ensure(unsigned(diag[key]), f"{key} is not a valid integer")
    ensure(
        (cfg["batch_effective"] < cfg["batch_requested"]) == (diag["discarded_batches"] > 0),
        "B_eff does not match retry log",
    )
    ensure(diag["threads_stable"] is True, "thread count changed between batches")
    ensure(diag["peak_bytes"] <= diag["limit_bytes"] == cfg["max_memory"], "incorrect memory budget")
    n, c = cfg["file_size"], cfg["chunk_size"]
    ensure(diag["chunks"] == (n + c - 1) // c, "incorrect chunk count")
    fields = line.rstrip("\n").split(",")
    ensure(int(fields[-1]) == report["matches"], "incorrect total matches on stdout")
    for phase, value in zip(TIMES, fields):
        ensure(abs(float(value) - times[phase]) < 5.0001e-7, f"incorrect rounding for {phase} on stdout")
    return fields


def configuration(wanted, effective):
    # Dùng cùng tập máy, môi trường và cặp bản dựng trong một manifest duy nhất.
    return {**wanted, "batch_effective": effective}


def config_id(cfg):
    return "cfg-" + hashlib.sha256(json.dumps(cfg, sort_keys=True).encode()).hexdigest()[:16]


def reference_config(cfg):
    return {**cfg, "mode": "seq", "threads": 1, "schedule": None, "grain_size": None}


def raw_row(rid, cfg, fields):
    return [
        rid,
        cfg["algo"],
        cfg["mode"],
        cfg["schedule"] or "",
        cfg["grain_size"] or "",
        cfg["n_bytes"],
        cfg["n_patterns"],
        cfg["threads"],
        cfg["cores"],
        cfg["chunk_size"],
        cfg["batch_effective"],
        cfg["cache_state"],
        *fields,
    ]


def aggregate(configs, groups, minimum=5):
    """groups chứa thời gian gốc theo từng config_id, không lấy từ CSV đã làm tròn."""
    ready = {key: values for key, values in groups.items() if len(values) >= minimum}
    rows = []
    for key in sorted(ready):
        cfg = configs[key]
        baseline = ready.get(config_id(reference_config(cfg)))
        for phase in TIMES:
            values = [t[phase] for t in ready[key]]
            q1, median, q3 = statistics.quantiles(values, n=4, method="inclusive")
            speedup = efficiency = throughput = None
            if phase in PERFORMANCE:
                denominator = max(median, 1e-9)
                throughput = cfg["n_bytes"] / MIB / denominator
                if baseline:
                    speedup = statistics.median(t[phase] for t in baseline) / denominator
                    efficiency = 100 * speedup / cfg["threads"]
            row = [
                key,
                phase,
                len(values),
                median,
                min(values),
                max(values),
                q3 - q1,
                statistics.stdev(values),
                speedup,
                efficiency,
                throughput,
            ]
            rows.append(dict(zip(SUMMARY_COLUMNS, row)))
    return rows
