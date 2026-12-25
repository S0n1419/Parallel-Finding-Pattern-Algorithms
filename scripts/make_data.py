#!/usr/bin/env python3
"""Sinh tệp nhị phân tái lập được, có khớp vắt biên khối và qua biên lô."""

import argparse
import hashlib
import random
from pathlib import Path

from benchlib import MIB, save_json

WORDS = ["log:ERR!", "evt:open", "cache:MISS!!", "txn:commitOK", "LOG:err!"]


def generate(folder, sizes, seed):
    folder.mkdir(parents=True, exist_ok=False)
    (folder / "patterns.txt").write_bytes(("\n".join(WORDS) + "\n").encode("utf-8"))
    files = []
    c = MIB // 4
    placements = [
        (c - 3, 0),
        (2 * c - 3, 1),
        (c + 500, 1),
        (3 * c - 4, 2),
        (200, 2),
        (c + 1000, 2),
        (3 * c + 12000, 3),
        (1200, 3),
        (c + 8000, 3),
    ]
    for size in sizes:
        rng, h = random.Random(seed), hashlib.sha256()
        file = folder / f"data-{size}.bin"
        carry = b""
        with file.open("xb") as f:
            for idx in range(size):
                # Mọi mẫu đều có dấu hai chấm; nền ngẫu nhiên không chứa byte đó.
                data = bytearray(rng.randbytes(MIB).replace(b":", b"."))
                data[: len(carry)] = carry
                for pos, uid in placements + [(MIB - (6 if idx + 1 < size else 24), 3)]:
                    word = WORDS[uid].encode("ascii")
                    cut = min(len(word), MIB - pos)
                    data[pos : pos + cut] = word[:cut]
                    carry = word[cut:]
                f.write(data)
                h.update(data)
        files.append(
            dict(
                file=file.name,
                n_bytes=size * MIB,
                sha256=h.hexdigest(),
                counts=[size, 2 * size, 3 * size, 4 * size, size],
            )
        )
    save_json(folder / "dataset.json", dict(seed=seed, patterns=WORDS, ignore_case=True, files=files))
    return files


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output", type=Path, required=True, help="New directory")
    p.add_argument("--sizes-mib", type=int, nargs="+", default=[1, 4, 16])
    p.add_argument("--seed", type=int, default=2026)
    a = p.parse_args()
    if min(a.sizes_mib) < 1 or len(set(a.sizes_mib)) != len(a.sizes_mib):
        p.error("MiB sizes must be positive and unique")
    if a.output.exists():
        p.error("output directory already exists")
    for item in generate(a.output, a.sizes_mib, a.seed):
        print(item["file"], item["sha256"], item["counts"])


if __name__ == "__main__":
    main()
