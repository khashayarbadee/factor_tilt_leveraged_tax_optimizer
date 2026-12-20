"""Tests for cross-run checks using hand-built small input and report fixtures."""

import csv
import json
import tempfile
import unittest
from pathlib import Path

from compare_runs import compare_data, compare_runs


def write_csv(path, columns, rows):
    with path.open("w", newline="", encoding="utf-8") as file:
        w = csv.writer(file)
        w.writerow(columns)
        w.writerows(rows)


def report(folder, delta=0):
    folder.mkdir()
    summary = {
        "config_echo": {"run": {"name": "test"}},
        "pre_liquidation": {
            "cagr_pretax": 0.1,
            "cagr_aftertax": 0.08,
            "tax_alpha": 0.01,
            "net_capital_loss_pct_final": 0.02,
        },
    }
    (folder / "summary.json").write_text(json.dumps(summary), encoding="utf-8")
    write_csv(folder / "rebalance_log.csv", ["date", "te_exante"], [["2015-01-05", 0.02]])
    write_csv(
        folder / "weights.csv",
        ["date", "asset_id", "weight_after"],
        [["2015-01-05", "A1", 0.5 + delta]],
    )
    write_csv(
        folder / "equity_curve.csv",
        ["date", "nav_pre", "after_tax_value", "bench_pre"],
        [["2015-01-05", 110, 108, 105]],
    )


class CompareTests(unittest.TestCase):
    def test_run_and_weight_difference(self):
        with tempfile.TemporaryDirectory() as temp:
            a, b, c = (Path(temp) / s for s in ("a", "b", "c"))
            report(a)
            report(b)
            report(c, 0.01)
            self.assertTrue(all(ok for _, ok, _ in compare_runs(a, b)))
            row = next(row for row in compare_runs(a, c) if row[0].startswith("L1"))
            self.assertFalse(row[1])

    def test_data_identifier_exactness(self):
        with tempfile.TemporaryDirectory() as temp:
            a, b = (Path(temp) / s for s in ("a", "b"))
            a.mkdir()
            b.mkdir()
            columns = ["asset_id", "shares_out"]
            write_csv(a / "assets.csv", columns, [["001", 100]])
            write_csv(b / "assets.csv", columns, [["001", 100.00000001]])
            self.assertTrue(compare_data(a, b)[0][1])
            write_csv(b / "assets.csv", columns, [["1", 100]])
            self.assertFalse(compare_data(a, b)[0][1])


if __name__ == "__main__":
    unittest.main()
