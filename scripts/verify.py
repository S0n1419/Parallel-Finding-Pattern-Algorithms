#!/usr/bin/env python3
"""Kiểm từng ID và đọc một lượt CSV theo thứ tự đang có, không sắp lại."""

import argparse
import re
from pathlib import Path

from benchlib import ensure, independent_counts, read_json, read_words, validate_summary


def verify(folder, path, words, ignore, expected_mode, check_offsets=False):
    report = read_json(folder / "summary.json")
    c = report["config"]
    ensure(not check_offsets or expected_mode == "full", "--check-offsets is only available in Full mode")
    src = independent_counts(path, words, ignore)
    counts = src["counts"]
    validate_summary(report, words, ignore, src["n_bytes"], counts, expected_mode)
    if expected_mode != "full":
        return sum(counts)  # không đụng matches.csv cũ
    previous = None
    seen = [0] * len(words)
    data = [w.encode("utf-8") for w in words]
    if ignore:
        data = [b.lower() for b in data]
    with (folder / "matches.csv").open("rb") as f, path.open("rb") as src:
        ensure(f.readline(32) == b"pattern_id,offset\n", "incorrect header")
        i = 1
        while line := f.readline(27):
            i += 1
            ensure(re.fullmatch(rb"[0-9]{1,4},[0-9]{1,20}\n", line), f"CSV line {i}: invalid format")
            pid, x = map(int, line.split(b","))
            ensure(
                pid < len(words) and x + len(data[pid]) <= c["file_size"], f"CSV line {i}: out of range"
            )
            ensure(previous is None or (x, pid) > previous, f"CSV line {i}: incorrect order or duplicate")
            if check_offsets:
                src.seek(x)
                actual = src.read(len(data[pid]))
                ensure(
                    (actual.lower() if ignore else actual) == data[pid], f"CSV line {i}: does not match"
                )
            seen[pid] += 1
            previous = (x, pid)
    ensure(counts == seen, "CSV row count differs from original ID counts")
    return sum(counts)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--input", type=Path, required=True)
    p.add_argument("-p", "--pattern", action="append", default=[])
    p.add_argument("--pattern-file", type=Path)
    p.add_argument("--ignore-case", action="store_true")
    p.add_argument("--mode", choices=["full", "counts", "timing"], default="full")
    p.add_argument("--check-offsets", action="store_true", help="Reread each position from the source file")
    p.add_argument("result", type=Path)
    args = p.parse_args()
    try:
        words = read_words(args.pattern, args.pattern_file)
        count = verify(
            args.result, args.input, words, args.ignore_case, args.mode, args.check_offsets
        )
    except (ValueError, OSError, KeyError, TypeError, OverflowError) as e:
        p.error(str(e))
    print(f"OK: {len(words)} IDs, {count} matches, {args.mode}.")


if __name__ == "__main__":
    main()
