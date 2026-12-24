# Do the Python and C++ engines agree?

The two projects were written separately from one specification. They read the same files and settings and write the same report files.

**Short answer** (checked on 2026-12-24, version 0.2.0, Python with `--backend osqp`, so both use the same solver):

- Every run below starts with the same trades: the first rebalance agrees to $2\times10^{-11}$ of portfolio value or better.
- Tax-blind runs agree from start to end.
- Tax-aware runs agree for 3 to 24 rebalances and can then separate. Rounding noise in the solver decides on which side of the market the second optimization step may trade a stock that the first step left alone. From there the holdings, and so the tax lots, differ. The same happens between two solvers, or two tolerances of one solver, inside one language.
- The C++ project has OSQP only. The two settings that need Clarabel (the hard tracking-error limit and the pinned signal exposure) are refused, with the same message as Python's OSQP option.

**What follows for research.** Two correct runs of the same case can differ by a percentage point a year or more on a short sample of few stocks. Take all numbers of one study from one engine and one solver, and compare averages over many start dates, not single runs.

## The same settings in both engines

Daily runs: made-up `small` data (50 stocks, seed 42), 2015-01-05 to 2016-12-08, 24 rebalances. Monthly runs: made-up data from the Python generator (60 stocks, 30 months, seed 7), with `exposure.max_pos_long=0.08`. Both engines read the same folder. "Same for" counts the rebalances from the start in which no weight differs by more than 0.00001.

| Run | Settings changed | Same for | Largest weight gap later | After-tax CAGR, Python / C++ |
|---|---|---:|---:|---:|
| Daily 130/30 | `examples/base.json` | 24 of 24 | 0.000002 | 12.55% / 12.55% |
| Daily 130/30, tax-blind | `tax.aversion=0` | 24 of 24 | 0.00000000001 | 8.68% / 8.68% |
| Daily, books as upper limits | `exposure.book_rule=ceiling` | 24 of 24 | 0.00000000001 | 14.21% / 14.21% |
| Daily 100/0 | `examples/long_only_100_0.json` | 21 of 24 | 0.001 | 14.33% / 14.32% |
| Daily 250/150 | `examples/ls_250_150.json` | 7 of 24 | 0.19 | 25.50% / 25.67% |
| Daily, long-term-only investor | `tax.investor_type=lt_only` | 8 of 24 | 0.08 | 8.66% / 10.20% |
| Daily, appreciated start and final sale | `run.start_mode=appreciated`, `run.liquidate_at_end=true` | 6 of 24 | 0.06 | 12.26% / 11.71% |
| Monthly 130/30 | none | 7 of 30 | 0.05 | 21.09% / 20.73% |
| Monthly, tax-blind | `tax.aversion=0`, `tax.wash_sale_avoidance=when_tax_aware`, `tax.lot_policy=ltfo` | 30 of 30 | 0.000006 | 16.22% / 16.22% |
| Monthly, 9% tracking-error target | `tilt.mode=te_target`, `tilt.te_target=0.09` | 15 of 30 | 0.02 | 25.44% / 25.82% |
| Monthly, one-year horizon, 1 bp lowest cost, savings reinvested, final sale | `risk.horizon_years=1`, `costs.min_cost_bps=1`, `tax.savings_growth=strategy`, `run.liquidate_at_end=true` | 3 of 30 | 0.03 | 21.74% / 22.45% |
| Monthly, limited outside gains | `tax.investor_type=limited_gains`, `tax.outside_gains_annual=0.05` | 3 of 30 | 0.04 | 16.29% / 15.19% |
| Monthly, wider short zone | `exposure.short_zone_share=0.5` | 8 of 29 | 0.03 | 24.96% / 24.83% |
| Monthly, no tilt | `tilt.strength=0` | 3 of 30 | 0.08 | 15.57% / 17.10% |

The benchmark is the same in all runs. After-tax CAGR is before any final sale.

## Python's two solvers

The Python project's default is Clarabel, called through CVXPY. On the same data:

| Run | Largest gap at the first rebalance | No gap above 0.001 for | After-tax CAGR, Clarabel / OSQP |
|---|---:|---:|---:|
| Daily 130/30 | 0.00009 | 2 of 24 | 15.20% / 12.55% |
| Daily 130/30, tax-blind | 0.00009 | 7 of 24 | 9.47% / 8.68% |
| Monthly 130/30 | 0.000005 | 2 of 30 | 18.38% / 21.09% |

Tax-blind runs separate here too. A position of a few dollars that is left in one run and not in the other keeps its side of the market at the next rebalance. [How closely OSQP and Clarabel agree](solver_agreement_osqp_vs_clarabel.md) follows single optimizations and whole paths in detail.

## Synthetic data

Both generators for the daily engine use the same seed, xoshiro256** random stream, Box-Muller normal draws and draw order. The `tiny` (8 stocks) and `small` (50 stocks) sets agree in every cell to a relative $10^{-9}$. The monthly generators follow one recipe but use different random numbers, so give both engines the same folder to compare them.

## Real monthly data

Checked on 2026-12-20 with an earlier version, on index members over 372 months (1,606 stocks; licensed data, kept outside the repositories), 130/30 with the four-factor mix:

| | C++ (OSQP) | Python (OSQP) | Python (Clarabel) |
|---|---:|---:|---:|
| First three rebalances against Python (OSQP) | equal to 10 digits | | equal to 6 digits |
| Rebalances not solved, holdings kept | 2 | 2 (same months) | 0 |
| Second step failed, first step used | 1 | 5 | 0 |
| Turnover limit lifted | 21 | 17 | 0 |

Over the 31 years the pre-tax CAGR of the two OSQP runs differs by 0.35 percentage points, and each differs from Clarabel by 0.7 to 1.0 points. OSQP does not solve February and March 2006 within its iteration limit; Clarabel does.

## Repeat a comparison

In the Python project:

```powershell
.\.venv\Scripts\python.exe -m talsopt gen --preset small --seed 42 --out data/synth_small
.\.venv\Scripts\python.exe -m talsopt run --backend osqp --data data/synth_small --config examples/base.json --set run.end_date=2016-12-08 --out out/matched
```

In the C++ project, with the same data folder:

```powershell
.\build\Release\talsopt.exe run --data path_to_the_same_data --config examples/base.json --set run.end_date=2016-12-08 --out out/matched
```

Then, in either project:

```powershell
python tools/compare_runs.py path_to_python_report path_to_cpp_report
python tools/compare_runs.py --data path_to_python_data path_to_cpp_data
```

The script fails when settings, dates, first weights, tracking error or final values differ by more than its limits, and names the first rebalance with a gap above 0.001. It needs Python only, no packages. It can fail for the runs above that separate; that is expected.
