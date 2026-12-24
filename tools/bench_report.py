"""Compare benchmark CSVs, reporting speed ratios only for matched outcomes."""

import argparse
import csv
from pathlib import Path


def read(path):
    with Path(path).open(encoding="utf-8-sig", newline="") as file:
        return {(r["preset"], r["mode"]): r for r in csv.DictReader(file)}


def make_table(left, right):
    rows = [
        "| Preset | Mode | Assets | Python s | C++ s | Python / C++ | Python median ms | C++ median ms | CAGR agreement | Holds (Py/C++) |",
        "|---|---|---:|---:|---:|---:|---:|---:|---|---|",
    ]
    for key in sorted(
        left.keys() & right.keys(), key=lambda k: (["small", "medium", "large"].index(k[0]), k[1])
    ):
        a, b = left[key], right[key]
        dimensions = all(a[x] == b[x] for x in ("n", "days", "rebalances"))
        matched = dimensions and all(
            abs(float(a[x]) - float(b[x])) <= 0.001 for x in ("cagr_pretax", "cagr_aftertax")
        )
        pa, pb = float(a["total_s"]), float(b["total_s"])
        ratio = f"{pa / pb:.2f}x" if matched and pb else "n/a"
        rows.append(
            f"| {key[0]} | {key[1]} | {a['n']} | {pa:.3f} | {pb:.3f} | {ratio} | "
            f"{float(a['solve_ms_median']):.2f} | {float(b['solve_ms_median']):.2f} | "
            f"{'Pass' if matched else 'Miss'} | {a['failed_hold']}/{b['failed_hold']} |"
        )
    return "\n".join(rows) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("python_csv")
    parser.add_argument("cpp_csv")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    output = make_table(read(args.python_csv), read(args.cpp_csv))
    print(output)
    if args.out:
        args.out.write_text(output, encoding="utf-8")


if __name__ == "__main__":
    main()
