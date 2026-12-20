"""Cross-engine parity checks on CSV inputs and output reports."""

import argparse
import csv
import json
import math
from pathlib import Path


def csv_rows(path):
    with path.open(encoding="utf-8-sig", newline="") as file:
        return list(csv.DictReader(file))


def near(a, b, tol, relative=False):
    if a is None or b is None:
        return a is b
    try:
        x, y = float(a), float(b)
        if not math.isfinite(x) or not math.isfinite(y):
            return False
        return abs(x - y) <= tol * (max(abs(x), abs(y), 1e-12) if relative else 1)
    except (ValueError, TypeError):
        return a == b


def compare_data(a, b):
    names = [
        "assets.csv",
        "prices.csv",
        "signals.csv",
        "risk_factors.csv",
        "risk_exposures.csv",
        "lots_init.csv",
        "tax_schedule.csv",
    ]
    rows = []
    for name in names:
        if not (a / name).exists() and not (b / name).exists():
            continue
        if not (a / name).exists() or not (b / name).exists():
            rows.append((name, False, "Missing file"))
            continue
        # IDs are identifiers even when they contain digits.
        exact = {"date", "asset_id", "factor", "sector", "year", "acquire_date"}
        with (
            (a / name).open(encoding="utf-8-sig", newline="") as fa,
            (b / name).open(encoding="utf-8-sig", newline="") as fb,
        ):
            from itertools import zip_longest

            ca, cb = csv.DictReader(fa), csv.DictReader(fb)
            ok = ca.fieldnames == cb.fieldnames
            count = 0
            detail = ""
            if ok:
                for count, (x, y) in enumerate(zip_longest(ca, cb), 1):
                    if x is None or y is None:
                        ok = False
                        detail = "Row counts differ"
                        break
                    for k in ca.fieldnames:
                        if x[k] != y[k] if k in exact else not near(x[k], y[k], 1e-9, True):
                            ok = False
                            detail = f"Row {count}: {k}: {x[k]} vs {y[k]}"
                            break
                    if not ok:
                        break
            rows.append((name, ok, detail or f"{count} rows"))
    return rows


def get_metrics(summary):
    return summary.get("post_liquidation", summary["pre_liquidation"])


def compare_runs(a, b):
    sa = json.loads((a / "summary.json").read_text())
    sb = json.loads((b / "summary.json").read_text())
    ca, cb = sa["config_echo"].copy(), sb["config_echo"].copy()
    ca.pop("solver", None)
    cb.pop("solver", None)
    la, lb = csv_rows(a / "rebalance_log.csv"), csv_rows(b / "rebalance_log.csv")
    wa, wb = csv_rows(a / "weights.csv"), csv_rows(b / "weights.csv")
    ea, eb = csv_rows(a / "equity_curve.csv"), csv_rows(b / "equity_curve.csv")
    out = [
        (
            "L0 config and dates",
            ca == cb and [r["date"] for r in la] == [r["date"] for r in lb],
            "exact",
        )
    ]

    def weight_maps(rows, date):
        return {r["asset_id"]: float(r["weight_after"]) for r in rows if r["date"] == date}

    date = la[0]["date"] if la else ""
    x, y = weight_maps(wa, date), weight_maps(wb, date)
    delta = max((abs(x.get(i, 0) - y.get(i, 0)) for i in x.keys() | y.keys()), default=0)
    out.append(("L1 first weights", delta <= 2e-4, f"max abs {delta:.8g}"))
    te = max(
        (abs(float(x["te_exante"]) - float(y["te_exante"])) for x, y in zip(la, lb)), default=0
    )
    out.append(("L2 tracking error", len(la) == len(lb) and te <= 5e-4, f"max abs {te:.8g}"))
    for key, tol in (("nav_pre", 0.005), ("after_tax_value", 0.005), ("bench_pre", 1e-9)):
        out.append(
            (
                f"L2 final {key}",
                near(ea[-1][key], eb[-1][key], tol, True),
                f"{ea[-1][key]} / {eb[-1][key]}",
            )
        )
    ma, mb = get_metrics(sa), get_metrics(sb)
    for key, tol in (
        ("cagr_pretax", 0.001),
        ("cagr_aftertax", 0.001),
        ("tax_alpha", 0.001),
        ("net_capital_loss_pct_final", 0.02),
    ):
        out.append((f"L3 {key}", near(ma[key], mb[key], tol), f"{ma[key]} / {mb[key]}"))
    if any(not ok for _, ok, _ in out[1:]):
        for l in la:
            date = l["date"]
            x, y = weight_maps(wa, date), weight_maps(wb, date)
            delta = max((abs(x.get(i, 0) - y.get(i, 0)) for i in x.keys() | y.keys()), default=0)
            if delta > 1e-3:
                out.append(
                    ("First divergent rebalance", None, f"{date}: max weight delta {delta:.8g}")
                )
                break
    return out


def report(rows):
    return (
        "\n".join(
            [
                "| Check | Result | Detail |",
                "|---|---|---|",
                *[
                    f"| {name} | {'Info' if ok is None else 'Pass' if ok else 'Fail'} | {detail} |"
                    for name, ok, detail in rows
                ],
            ]
        )
        + "\n"
    )


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--data", action="store_true")
    p.add_argument("a", type=Path)
    p.add_argument("b", type=Path)
    args = p.parse_args()
    rows = compare_data(args.a, args.b) if args.data else compare_runs(args.a, args.b)
    result = report(rows)
    print(result)
    (args.a / "compare_report.md").write_text(result, encoding="utf-8")
    return int(any(ok is False and not name.startswith("L3") for name, ok, _ in rows))


if __name__ == "__main__":
    raise SystemExit(main())
