# Cross-implementation verification

The two programs use independent Python and C++ engines with a shared input/configuration contract and output schema.

**Scope of the results below.** The tables were produced with version 0.1.0, when long and short books were ceilings. Both engines have since moved to required book sizes by default, full sales of closed positions, year-by-year netting for `lt_only` investors, a stage-2 rounding margin and the turnover-limit lift; the tables have not been re-run. A check of the C++ port on 2026-12-20 (small synthetic set, seed 42, first 756 dates, `base` and `ls_250_150` examples, Python with `--backend osqp`) gave identical first-rebalance weights and weights within $2\times10^{-6}$ for the first 7 (`ls_250_150`) and 24 (`base`) of 36 rebalances; after that the discrete stage-2 sign choice flips on one asset and the paths separate, as described in the [divergence note](divergence_note.md). The 100/0 replication run gave the same 2.46e-6 largest tracking error in both engines to six digits.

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
| Maximum ex-ante TE delta | 0 at displayed precision | $1.0\times10^{-11}$ |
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

## Monthly engine

Checked on 2026-12-20 against Python's OSQP backend, with both engines reading the same folder.

**Made-up data** (made by the Python generator: 60 stocks, 30 months, seed 7; 130/30 with an 8% position limit):

| Check | Result |
|---|---|
| Assets and months read | 74 and 30 in both |
| First three rebalances | stage-1 objective and predicted tracking error equal to 10 significant digits; weights within $10^{-11}$ |
| Later rebalances | within $2\times10^{-6}$ to rebalance 7; from rebalance 8 the stage-2 side choice differs on one stock and the paths separate |
| Cash start in month 24 with a 5% tracking-error target | objective and predicted tracking error equal to 10 digits (the target is below the lowest reachable risk in both) |
| Cash start in month 18 with a 9% target | calibrated tilt 6.162297265499 in both (12 digits) |
| Passive run (index weights, no costs or taxes) | the same 1,798 trades, the same corporate actions and the same end value to the cent |

**Real monthly data** (S&P 500 members, 1,606 stocks, 372 months; kept outside the repository), 130/30 with the four-factor mix, the configuration of the Python check run:

| | C++ (OSQP) | Python (OSQP) | Python (Clarabel) |
|---|---:|---:|---:|
| Benchmark CAGR, pre-tax and after tax | same in all three | same | same |
| First three rebalances | equal to 10 digits with Python OSQP | | 6 digits (solver accuracy) |
| Rebalances held because stage 1 failed | 2 (Feb and Mar 2006) | 2 (same months) | 0 |
| Stage-2 fallbacks | 1 | 5 | 0 |
| Turnover limit lifted | 21 | 17 | 0 |
| Months outside the industry limit | 2 (the held months) | 2 | 0 |

From the fourth rebalance the three paths separate, as on the made-up data. Over the 31 years the pre-tax CAGR of the two OSQP runs differs by 0.35 percentage points, and each differs from the Clarabel run by 0.7 to 1.0 points; realized tracking error differs by up to 0.3 points. These are differences between equally valid solver paths, not errors, and they are as large as some effects a study might want to measure: paper results should come from one engine and solver, with the others used as checks. On these data OSQP at `solver.eps` 1e-8 fails on two months that Clarabel solves; both engines hold the portfolio in those months, which leaves it up to about 1% of its value outside a limit (an industry, or the long book after the month's price moves). Run times were not compared: the machine was busy with other work during these runs.

## Monthly engine after the second update

Checked on 2026-12-23 against Python's OSQP backend on the same Python-made data (60 stocks, 30 months, seed 7), one run per new rule:

| Run | What it checks | Result |
|---|---|---|
| 130/30, 8% lowest cost, one-year horizon, short zone 0.5, limited-gains investor with 5% outside gains, savings grown with the strategy, final sale | most new settings at once | first three rebalances: the same weights (to the 10 digits written), stage-1 objective and predicted tracking error; first three rows of `monthly_path.csv` equal |
| 100/0 with a 20% tracking-error target | the new search at an unreachable target | calibrated tilt 21.3333 in both, calibrated tracking error equal to 12 digits, the same three "unreachable" years |
| 130/30 with the tilt off | new shorts ranked by the signal | first three rebalances equal |
| Index weights with taxes, wash sales ignored by the optimizer, final sale | the path, the final sale and the after-tax bases | every row of `monthly_path.csv` within $3\times10^{-9}$ (relative); the compounded and T-bill bases equal to six decimals before and after the sale |

From the fourth rebalance the tilted paths separate, as before: the stage-1 objective agrees to about $10^{-9}$, within the solver's tolerance, and that is enough to change which side the stage-2 step puts a stock on. The tracking-error limit and the pinned exposure need the Clarabel solver in both projects, so they were not compared.

How closely OSQP agrees with Clarabel, why tighter OSQP settings do not stop the paths separating, and why OSQP fails two months of 2006 on the real data: [solver_agreement_osqp_vs_clarabel.md](solver_agreement_osqp_vs_clarabel.md).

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
