# Speed

Measured on 2026-12-24 with version 0.2.0 on an Intel Core i9-14900K with 64 GB of memory and Windows 11. C++ is the Release build of Visual Studio with OSQP 1.0.0. Python is 3.13 with OSQP 1.1.3, or CVXPY 1.9.4 and Clarabel 0.11.1. Other programs were running, so read the times as a rough guide.

Each case is a daily-engine run of 504 trading days with 24 rebalances: made-up data (seed 42), a 130/30 book, and a start from an appreciated portfolio. Tax-aware is `tax.aversion=1`, tax-blind is 0. Times are the fastest of three full runs in seconds, without loading the data. All three columns read the same data folders.

| Stocks | Run | Python, Clarabel (default) | Python, OSQP | C++, OSQP |
|---:|---|---:|---:|---:|
| 50 | tax-blind | 0.9 | 2.2 | 0.5 |
| 50 | tax-aware | 1.7 | 13.9 | 3.6 |
| 200 | tax-blind | 1.7 | 1.3 | 0.7 |
| 200 | tax-aware | 3.6 | 11.3 | 5.9 |
| 500 | tax-blind | 3.1 | 3.2 | 2.1 |
| 500 | tax-aware | 7.9 | 11.6 | 11.1 |

- Clarabel is the faster choice for tax-aware runs. OSQP needs many iterations on a few hard rebalances, which can take seconds each.
- C++ is faster than Python with OSQP mostly because it stops hard problems early and solves them again at a slower pace ([details](solver_agreement_osqp_vs_clarabel.md#months-osqp-does-not-settle-at-its-usual-pace)). Nearly all the time is spent in the solver, so where that does not matter the two are close.
- All rebalances were solved, and none fell back to the first step.
- With OSQP the yearly returns of Python and C++ are within 0.15 percentage points in five of the six cases. The 50-stock tax-aware runs separate by about 1 point, for the reason given in [cross_check.md](cross_check.md).

A ten-year run of the monthly engine on 120 made-up stocks (the README example) takes about 20 seconds in Python with Clarabel and about 45 seconds in C++.

## Repeat the test

Python:

```powershell
.\.venv\Scripts\python.exe -m talsopt gen --preset small --seed 42 --out data/synth_small
.\.venv\Scripts\python.exe -m talsopt bench --preset small --backend osqp --data data/synth_small --out out/speed_python.csv
```

C++:

```powershell
.\build\Release\talsopt.exe bench --preset small --data data/synth_small --out out/speed_cpp.csv
```

The presets are `small`, `medium` and `large` (50, 200 and 500 stocks). `python tools/bench_report.py out/speed_python.csv out/speed_cpp.csv` puts two result files side by side, and gives a speed ratio only where the yearly returns agree.
