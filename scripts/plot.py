#!/usr/bin/env python3
"""Xác minh lại mỗi dòng CSV, thống kê thời gian gốc rồi vẽ các hình CN-06."""

from __future__ import annotations

import argparse
import csv
import json
import re
import sys
from collections import Counter, defaultdict
from pathlib import Path

from benchlib import (
    ALGOS,
    MIB,
    PERFORMANCE,
    RUN_COLUMNS,
    SCHEDULES,
    SUMMARY_COLUMNS,
    aggregate,
    config_id,
    configuration,
    ensure,
    patterns_hash,
    raw_row,
    read_json,
    save_json,
    validate_record,
)


def load(folder):
    """Nối run_id với cả lệnh yêu cầu và báo cáo thật; không dùng số đo làm nóng."""
    import pandas as pd

    manifest = read_json(folder / "manifest.json")
    ensure(
        manifest["complete"] and manifest["schema_version"] == 1, "incomplete experiment or unsupported version"
    )
    configs, meta, requests = manifest["configs"], manifest["metadata"], manifest["requests"]
    source = {item["path"]: item for item in meta["inputs"]}
    ensure(patterns_hash(meta["patterns"]) == meta["pattern_set_sha256"], "pattern set does not match")
    ensure(meta["warmups"] == 3 and meta["requested_runs"] >= 5, "invalid run count")
    rounds = 3 + meta["requested_runs"]
    for key, req in requests.items():
        src = source[req["input"]]
        ensure(
            req["input_id"] == src["sha256"] and req["n_bytes"] == src["n_bytes"], f"{key}: incorrect input"
        )
        ensure(
            req["pattern_set_id"] == meta["pattern_set_sha256"]
            and req["n_patterns"] == len(meta["patterns"]),
            f"{key}: incorrect pattern set",
        )
        ensure(
            req["ignore_case"] is meta["ignore_case"]
            and req["cache_state"] == "warm"
            and req["cores"] == meta["machine"]["physical_cores_visible"],
            f"{key}: incorrect benchmark conditions",
        )
    log, seen, warmed = {}, set(), Counter()
    with (folder / "runs.jsonl").open(encoding="utf-8") as fh:
        for line in fh:
            r = json.loads(line)
            rid, qid, cycle = r["run_id"], r["request_id"], r["round"]
            ensure(re.fullmatch(r"r[0-9]+", rid) and rid not in log, "invalid or duplicate run_id")
            ensure(
                qid in requests
                and type(cycle) is int
                and 1 <= cycle <= rounds
                and (qid, cycle) not in seen,
                f"{rid}: invalid or duplicate request or round",
            )
            ensure(
                r["warmup"] is (cycle <= 3) and type(r["accepted"]) is bool, f"{rid}: invalid run type"
            )
            if r["warmup"] and r["accepted"]:
                warmed[r["config_id"]] += 1
            seen.add((qid, cycle))
            log[rid] = r
    ensure(len(log) == meta["n_sessions"] == len(requests) * rounds, "missing session records")
    ensure(sum(not r["accepted"] for r in log.values()) == meta["n_rejected"], "incorrect rejected-run count")
    valid = {k: r for k, r in log.items() if not r["warmup"] and r["accepted"]}
    raw = pd.read_csv(folder / "bench_runs.csv", dtype=str, keep_default_na=False, encoding="utf-8")
    ensure(tuple(raw.columns) == RUN_COLUMNS, "incorrect 19-column structure")
    ensure(
        raw.run_id.is_unique and set(raw.run_id) == set(valid) and len(raw) == meta["n_measured"],
        "CSV table does not match run log",
    )
    groups = defaultdict(list)
    for record in raw.itertuples(index=False, name=None):
        rid = record[0]
        info = valid[rid]
        key = info["config_id"]
        ensure(warmed[key] == 3, f"{rid}: not exactly 3 valid warmups")
        cfg = configs[key]
        request = requests[info["request_id"]]
        report = read_json(folder / "sessions" / rid / "summary.json")
        ensure(
            cfg == configuration(request, report["config"]["batch_effective"])
            and config_id(cfg) == key,
            f"{rid}: incorrect configuration group",
        )
        fields = validate_record(
            report,
            ",".join(record[-7:]) + "\n",
            info["diagnostics"],
            request,
            meta["patterns"],
            source[cfg["input"]],
        )
        ensure(list(record) == [str(x) for x in raw_row(rid, cfg, fields)], f"{rid}: incorrect CSV row")
        groups[key].append(report["times"])
    return meta, configs, groups


NAVY = "#1F2A44"
BLUE = "#2769AE"
GREEN = "#217D5A"
ORANGE = "#BE571F"
GRAY = "#7A879E"
VIOLET = "#724EAD"
NAMES = dict(zip(ALGOS, ["KMP", "Rabin–Karp", "Aho–Corasick"]))
PHASES = {"t_compute": "Quét khối", "t_total": "Toàn phiên"}
MARKERS = ["o", "s", "^", "D", "v", "P", "X"]
PALETTE = [BLUE, GREEN, ORANGE, VIOLET, "#00838F", "#8F4566", "#667035"]


def size_label(n):
    return f"{n // MIB} MiB" if not n % MIB else f"{n:,} byte".replace(",", " ")


def label(cfg, effective=False):
    if cfg["mode"] == "seq":
        text = "Tuần tự"
    else:
        text = f"{cfg['threads']} · {cfg['schedule']}"
    if effective and cfg["batch_effective"] != cfg["batch_requested"]:
        text += f" · B={cfg['batch_effective']}"
    return text


def render(out, configs, groups, summary):
    import matplotlib

    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from matplotlib.lines import Line2D
    from matplotlib.patches import Patch
    from matplotlib.ticker import FuncFormatter, MaxNLocator

    plt.rcParams.update(
        {
            "font.family": "DejaVu Sans",
            "axes.edgecolor": "#CED7E4",
            "axes.titlecolor": NAVY,
            "text.color": NAVY,
            "xtick.color": "#405471",
            "ytick.color": "#405471",
            "axes.labelcolor": NAVY,
            "font.size": 10,
            "axes.spines.top": False,
            "axes.spines.right": False,
            "axes.titleweight": "bold",
            "axes.titlesize": 11.4,
            "axes.titlepad": 9,
            "axes.grid": True,
            "axes.axisbelow": True,
            "grid.color": "#DFE5ED",
            "grid.linewidth": 0.7,
            "axes.grid.axis": "y",
            "figure.facecolor": "white",
        }
    )
    fmt = FuncFormatter(lambda x, _: f"{x:g}".replace(".", ","))
    table = {(r["config_id"], r["phase"]): r for r in summary}
    ids = sorted(
        {r["config_id"] for r in summary},
        key=lambda k: (
            configs[k]["n_bytes"],
            ALGOS.index(configs[k]["algo"]),
            configs[k]["mode"] != "seq",
            configs[k]["threads"],
            SCHEDULES.index(configs[k]["schedule"]) if configs[k]["schedule"] else -1,
            configs[k]["batch_effective"],
        ),
    )
    input_order = sorted({(configs[k]["n_bytes"], configs[k]["input"]) for k in ids})

    cores = configs[ids[0]]["cores"]

    # Đánh dấu cả các điểm chạy quá số nhân vật lý thấy được. Không vẽ ngưỡng PC-04 cho máy ảo.
    def cpu_note(points):
        if any(configs[k]["threads"] > cores for k in points):
            return f"   /   p > {cores}: vượt số nhân vật lý khả dụng."
        return ""

    def val(k, ph, field="median"):
        return table[k, ph][field]

    def tools(sub):
        return [a for a in ALGOS if any(configs[k]["algo"] == a for k in sub)]

    def panel(algos, step=2.65):
        h = len(algos) * step + 1.96
        fig, axes = plt.subplots(len(algos), 2, figsize=(12.5, h), squeeze=False)
        fig.subplots_adjust(
            left=0.087, right=0.965, bottom=0.93 / h, top=1 - 1.32 / h, hspace=0.74, wspace=0.24
        )
        return fig, axes

    def save(fig, path, title, note, handles=()):
        h = fig.get_figheight()
        fig.text(0.045, 1 - 0.32 / h, title, fontsize=16.5, fontweight="bold", va="center")
        fig.text(0.045, 1 - 0.635 / h, note, fontsize=9.6, color="#445972", va="center")
        if handles:
            fig.legend(
                handles=handles,
                loc="lower center",
                ncol=min(6, len(handles)),
                frameon=False,
                bbox_to_anchor=(0.5, 0.035 / h),
                fontsize=9,
            )
        path.parent.mkdir(parents=True, exist_ok=True)
        fig.savefig(path, dpi=144, facecolor="white", bbox_inches="tight", pad_inches=0.27)
        plt.close(fig)

    def style(ax, algo, phase, units):
        ax.set_title(f"{NAMES[algo]}   /   {PHASES[phase]} · {units}", loc="left")
        ax.yaxis.set_major_formatter(fmt)
        ax.yaxis.set_major_locator(MaxNLocator(nbins=5))

    def line(idx):
        return dict(
            color=PALETTE[idx % len(PALETTE)],
            marker=MARKERS[idx % len(MARKERS)],
            linewidth=1.85,
            markersize=6.2,
            markeredgewidth=0.6,
            markeredgecolor="white",
        )

    def legend(ways):
        return [Line2D([], [], label=way, **line(i)) for i, way in enumerate(ways)]

    # Cùng tên tệp/khung đo mới được nối điểm. Mỗi đường theo N tách riêng nếu B_eff khác.
    all_algos = tools(ids)
    ways = list(dict.fromkeys(label(configs[k], True) for k in ids))
    fig, axes = panel(all_algos)
    for i, algo in enumerate(all_algos):
        for j, ph in enumerate(PERFORMANCE):
            ax = axes[i, j]
            style(ax, algo, ph, "ms")
            for wi, way in enumerate(ways):
                sub = [
                    k for k in ids if configs[k]["algo"] == algo and label(configs[k], True) == way
                ]
                if not sub:
                    continue
                xs = [configs[k]["n_bytes"] / MIB for k in sub]
                kw = line(wi)
                if len(set(xs)) < len(xs):
                    kw["linestyle"] = "none"
                ax.plot(xs, [val(k, ph) * 1000 for k in sub], **kw)
            ax.set_xlabel("Dung lượng tệp (MiB)")
            ax.set_ylim(bottom=0)
            ax.set_xticks(sorted({n / MIB for n, _ in input_order}))
            ax.xaxis.set_major_formatter(fmt)
    save(
        fig,
        out / "time_by_size.png",
        "Thời gian theo dung lượng tệp",
        "Trung vị. Nhãn OpenMP: số luồng · lịch. Không nội suy cho tệp chưa đo." + cpu_note(ids),
        legend(ways),
    )

    for idx, (n, path) in enumerate(input_order, 1):
        selected = [k for k in ids if configs[k]["input"] == path]
        algos = tools(selected)
        dest = out if idx == len(input_order) else out / f"input-{idx:02d}"
        basename = Path(path).name.replace("\n", " ").replace("$", "\\$")
        if len(basename) > 30:
            basename = basename[:27] + "…"
        caption = f"{basename}   /   {size_label(n)}   /   Timing, cache ấm" + cpu_note(selected)
        threads = sorted({configs[k]["threads"] for k in selected if configs[k]["mode"] == "omp"})
        schedules = sorted(
            {
                (configs[k]["schedule"], configs[k]["batch_effective"])
                for k in selected
                if configs[k]["mode"] == "omp"
            },
            key=lambda x: (SCHEDULES.index(x[0]), x[1]),
        )
        for metric, filename, title, units in [
            ("speedup", "speedup.png", "Mức tăng tốc so với bản tuần tự", "lần"),
            ("efficiency", "efficiency.png", "Hiệu suất theo số luồng thực", "%"),
            ("median", "time_by_threads.png", "Thời gian theo số luồng thực", "ms"),
        ]:
            fig, axes = panel(algos)
            for i, algo in enumerate(algos):
                for j, ph in enumerate(PERFORMANCE):
                    ax = axes[i, j]
                    style(ax, algo, ph, units)
                    sub = [k for k in selected if configs[k]["algo"] == algo]
                    plotted = False
                    for wi, (sched, batch) in enumerate(schedules):
                        series = [
                            k
                            for k in sub
                            if configs[k]["schedule"] == sched
                            and configs[k]["batch_effective"] == batch
                            and val(k, ph, metric) is not None
                        ]
                        if not series:
                            continue
                        plotted = True
                        ax.plot(
                            [configs[k]["threads"] for k in series],
                            [
                                val(k, ph, metric) * (1000 if metric == "median" else 1)
                                for k in series
                            ],
                            **line(wi),
                        )
                    if metric == "median":
                        for k in sub:
                            if configs[k]["mode"] == "seq":
                                ax.axhline(val(k, ph) * 1000, ls="--", lw=1.4, color=GRAY, zorder=1)
                    elif metric == "efficiency":
                        ax.axhline(100, ls="--", lw=1.4, color=GRAY, zorder=1)
                    elif threads:
                        xs = [1, max(2, max(threads))]
                        ax.plot(xs, xs, ls="--", lw=1.4, color=GRAY, zorder=1)
                    if not plotted:
                        msg = (
                            "Chỉ có số đo tuần tự" if not threads else "Thiếu đối chứng cùng cấu hình"
                        )
                        ax.text(0.5, 0.2, msg, transform=ax.transAxes, ha="center", color=GRAY)
                    ax.set_xticks(threads or [1])
                    ax.set_xlabel("Số luồng OpenMP")
                    ax.set_ylim(bottom=0)
            reference = {
                "speedup": "Lý tưởng S = p",
                "efficiency": "Lý tưởng 100%",
                "median": "Tuần tự",
            }[metric]
            handles = legend([f"{sched} · B={b}" for sched, b in schedules])
            if threads or metric == "median":
                handles.append(Line2D([], [], ls="--", color=GRAY, label=reference))
            save(fig, dest / filename, title, caption + "   /   B là giới hạn lô hiệu lực.", handles)

        rows_per_algo = max(sum(configs[k]["algo"] == a for k in selected) for a in algos)
        fig, axes = panel(algos, max(2.9, 0.35 * rows_per_algo + 1.15))
        for i, algo in enumerate(algos):
            sub = [k for k in selected if configs[k]["algo"] == algo]
            for j, ph in enumerate(PERFORMANCE):
                ax = axes[i, j]
                style(ax, algo, ph, "ms")
                for y, k in enumerate(sub):
                    lo, mid, hi = [val(k, ph, x) * 1000 for x in ("min", "median", "max")]
                    color = BLUE if configs[k]["mode"] == "omp" else GRAY
                    ax.errorbar(
                        mid,
                        y,
                        xerr=[[max(0, mid - lo)], [max(0, hi - mid)]],
                        fmt="o",
                        color=color,
                        capsize=3.6,
                        lw=1.5,
                        markersize=6,
                    )
                ax.set_yticks(list(range(len(sub))), [label(configs[k], True) for k in sub])
                ax.invert_yaxis()
                ax.xaxis.set_major_formatter(fmt)
                ax.yaxis.grid(False)
                ax.xaxis.grid(True)
                ax.margins(x=0.09, y=0.15)
        fig.subplots_adjust(left=0.136, wspace=0.42)
        save(
            fig,
            dest / "min_max.png",
            "Trung vị và khoảng nhỏ nhất – lớn nhất",
            caption + "   /   Thanh ngang là khoảng quan sát, không phải khoảng tin cậy.",
        )

        # Một phiên thật cho mỗi thanh. Không cộng trung vị các pha của các lượt khác nhau.
        h = max(4.1, 2.1 + 0.43 * len(selected))
        fig, ax = plt.subplots(figsize=(12.5, h))
        fig.subplots_adjust(left=0.26, right=0.96, top=1 - 1.04 / h, bottom=0.91 / h)
        colors = [GRAY, GREEN, BLUE, VIOLET, ORANGE, "#EFBD6F"]
        titles = ["Khởi tạo", "Đọc", "Quét", "Gộp", "Ghi CSV", "Phần dư"]
        for y, k in enumerate(selected):
            rep = min(groups[k], key=lambda r: abs(r["t_total"] - val(k, "t_total")))
            phases = [rep[x] for x in ("t_init", "t_io", "t_compute", "t_merge", "t_output")]
            phases.append(max(0, rep["t_total"] - sum(phases)))
            start = 0.0
            for color, v in zip(colors, phases):
                ax.barh(y, v * 1000, left=start, height=0.64, color=color)
                start += v * 1000
        ax.set_yticks(
            range(len(selected)),
            [f"{NAMES[configs[k]['algo']]}  /  {label(configs[k], True)}" for k in selected],
        )
        ax.invert_yaxis()
        ax.yaxis.grid(False)
        ax.xaxis.grid(True)
        ax.xaxis.set_major_formatter(fmt)
        ax.set_xlabel("Thời gian (ms)")
        save(
            fig,
            dest / "phase_breakdown.png",
            "Thời gian từng pha của một lượt đại diện",
            caption + "   /   Lượt có tổng thời gian gần trung vị nhất.",
            [Patch(facecolor=c, label=t) for c, t in zip(colors, titles)],
        )


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("folder", type=Path, help="Directory created by run_bench.py")
    args = ap.parse_args()
    root = args.folder
    try:
        meta, configs, groups = load(root)
        rows = aggregate(configs, groups)
        ensure(rows, "No groups have at least 5 valid runs. No synthetic data will be created.")
        with (root / "bench_summary.csv").open("w", newline="", encoding="utf-8") as f:
            w = csv.DictWriter(f, fieldnames=SUMMARY_COLUMNS, lineterminator="\n")
            w.writeheader()
            w.writerows(rows)
        save_json(root / "bench_summary.json", dict(metadata=meta, configs=configs, rows=rows))
        render(root / "plots", configs, groups, rows)
        print(f"{len(rows)} summary rows, {len(rows) // 6} configurations; plots: {root / 'plots'}")
        if meta["missing_baseline"]:
            print(
                "Missing seq baseline under the same conditions: " + ", ".join(meta["missing_baseline"]),
                file=sys.stderr,
            )
            return 2
        if meta["insufficient_groups"] or meta["n_rejected"]:
            print("Check manifest.json: groups have too few runs or some runs were rejected.", file=sys.stderr)
            return 2
    except ImportError as exc:
        ap.error(f"{exc}. Run python3 -m pip install -r requirements.txt")
    except (ValueError, OSError, KeyError, TypeError, OverflowError) as exc:
        ap.error(str(exc))
    return 0


if __name__ == "__main__":
    sys.exit(main())