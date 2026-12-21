# Cross-implementation verification

The two programs use independent Python and C++ engines with a shared input/configuration contract and output schema.

**Scope of the results below.** The tables were produced with version 0.1.0, when long and short books were ceilings. Both engines have since moved to required book sizes by default, full sales of closed positions, year-by-year netting for `lt_only` investors, a stage-2 rounding margin and the turnover-limit lift; the tables have not been re-run. A check of the C++ port on 2026-12-21 (small synthetic set, seed 42, first 756 dates, `base` and `ls_250_150` examples, Python with `--backend osqp`) gave identical first-rebalance weights and weights within $2\times10^{-6}$ for the first 7 (`ls_250_150`) and 24 (`base`) of 36 rebalances; after that the discrete stage-2 sign choice flips on one asset and the paths separate, as described in the [divergence note](divergence_note.md). The 100/0 replication run gave the same 2.46e-6 largest tracking error in both engines to six digits.

## Synthetic data agreement

The generators use the same seed, xoshiro256** random stream, Box–Muller normal draws and documented draw order.

| Preset | Assets | Price rows | Signal rows | Data comparison |
|---|---:|---:|---:|---|
| tiny | 8 | 2,016 | 96 | Passed |
| small | 50 | 63,000 | 3,000 | Passed |

The comparison checks each of the five required CSVs cell by cell at a relative tolerance of $10^{-9}$. The date labels and asset identifiers are exact.

## Direct OSQP comparison

The checked runs use the same CSV folder and resolved config, with Python's direct sparse OSQP backend and the native C++ OSQP backend. Both implementations explicitly assemble the same QP variable layout, constraint rows, bounds and coefficient vectors.

| Comparison | Tiny, 252 dates | Small, 504 dates |
|---|---:|---:|
| Config and rebalance dates | Exact | Exact |
| Maximum first-rebalance weight delta | 0 at displayed precision | 0 at displayed precision |
| Maximum ex-ante TE delta | 0 at displayed precision | (1.0	imes10^{-11}) |
| Final pre-tax NAV, Python / C++ | $847,081.5205 / $847,081.5205 | $1,249,121.171 / $1,249,121.171 |
| Final after-tax value, Python / C++ | $898,683.9826 / $898,683.9826 | $1,306,384.142 / $1,306,384.142 |
| Benchmark ending value | Matched | Matched |
| CAGR, tax alpha and net loss targets | All passed | All passed |

The small check uses 2015-01-05 through 2016-12-08. The tiny check uses its full sample. The reference tolerances are 0.0002 first weight, 0.0005 annual tracking error, 0.5% relative ending values, and 0.10 percentage points for CAGR and tax alpha (2 percentage points for cumulative net losses).

## Clarabel reference behavior

The independent CVXPY/Clarabel path matches the known-answer closed-form and lot-aware QP cases. Its default repeated-backtest path can diverge because optimizer residuals and degenerate sign decisions change exact execution and subsequent wash-sale eligibility.

| Reference comparison, Clarabel vs native OSQP | Tiny | Small |
|---|---:|---:|
| First-rebalance maximum weight delta | 0.00000000016 | 0.00009120723 |
| Maximum subsequent TE delta | 0.018609063 | 0.002774929 |
| First rebalance with weight delta > 0.001 | 2015-03-04 | 2015-04-02 |
| Clarabel after-tax CAGR | -13.3064% | 13.3446% |
| Native OSQP after-tax CAGR | -10.1698% | 14.3275% |

For reproducible paired runs, select Python's direct OSQP backend. The Clarabel results remain useful independent reference solutions, with the observed repeated-run divergence documented in [the divergence note](divergence_note.md). The benchmark is independent of the solver and matched in all these experiments.

## Reproduce

Generate identical synthetic data or use the same local data directory in the two engines. From Python:

```powershell
.\.venv\Scripts\python.exe -m talsopt run --backend osqp --data data/synth_small --config examples/base.json --set run.end_date=2016-12-08 --out out/matched
```

From C++:

```powershell
.\build\Release\talsopt.exe run --data data/synth_small --config examples/base.json --set run.end_date=2016-12-08 --out out/matched
```

Then run the shared comparison script, supplying the two report directories.

```powershell
python tools/compare_runs.py path_to_python_report path_to_cpp_report
python tools/compare_runs.py --data path_to_python_data path_to_cpp_data
```

The script emits a Markdown report. It treats configuration and date disagreement and the specified Level 1–2 tolerances as hard failures, with Level 3 metric targets explicitly reported.
