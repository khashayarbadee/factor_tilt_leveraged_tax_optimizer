# Do the Python and C++ engines agree?

The two projects were written separately from one specification. They read the same files and settings and write the same report files.

**Short answer** (checked on 2026-12-24, version 0.2.0; "Python" is its default solver, Clarabel, unless another is named):

- **Same rules.** The two engines were read side by side, and this one was then made to follow Python's path month by month. From the same portfolio it gives the same answer, for every setting, to about 0.0001 of portfolio value or better ([below](#month-by-month-from-the-same-portfolio)).
- **Tax-blind runs** stay together from start to end on the monthly engine. On the daily example they drift a little.
- **Tax-aware runs** separate after a few rebalances. For a stock that the first optimization step leaves alone, rounding noise in the solver decides on which side of the market the second step may trade it. Both choices are equally good, but the holdings and tax lots differ from then on. The same happens between two solvers, or two tolerances of one solver, inside one language, and between Windows and Linux.
- **On average they agree.** Over 402 ten-year runs on real data the average gap between the two projects, at each level of leverage, is below 0.1 percentage points a year in the pre-tax return and at most 0.03 in the tax benefit.

**What follows for research.** Two correct runs of the same case can differ by a percentage point a year or more on a short sample of few stocks. Take all numbers of one study from one engine and one solver, and compare averages over many start dates, not single runs.

## Month by month from the same portfolio

A whole run mixes two questions: do the engines have the same rules, and do they stay on the same path? To answer the first alone, Python ran first and saved the inputs and the answer of every rebalance. The C++ engine then ran the same case, solved each month itself, and took over Python's trades before going to the next month. So both start every month from the same portfolio.

| | Made-up data | Real data |
|---|---:|---:|
| Cases | 12 settings, 60 months | 8 settings, 60 or 120 months |
| Rebalances | 720 | 900 |
| Largest gap in any input (risk model, tax rates, costs, limits; relative) | 0.000000000000001 | 0.00000000000001 |
| Months where a stock may trade on another side by rule | 0 | 0 |
| Largest gap in taxes, trades and cash (relative) | 0.0000000006 | 0.0000000006 |
| Largest weight gap, months in which both pick the same sides | 0.0001 | 0.00004 |
| Largest gap in the tilt strength that the yearly search finds (relative) | 0.00007 | 0.00004 |
| Months in which only one engine fell back to the first step | 0 | 1 (Python) |

The cases cover 100/0 to 250/150, tax-aware and tax-blind, the three kinds of investor, appreciated and aged starts, a tracking-error target with the hard limit, a pinned signal exposure and an exposure floor.

In the other months the only cause of different trades is the tie described above. Every stock whose side differed had a net first-step trade of at most 0.0001 of portfolio value, nearly always (99%) under 0.000001. Given Python's sides, this engine's second step gives Python's weights too.

In the one month with a fallback, at 250/150, no portfolio can meet the tracking-error limit. The excess then has a large cost, which also enlarges the rounding in the objective, and the test "the second step cannot be better than the first" gives a false alarm. Python kept the first step's portfolio, which is within 0.00001 of the second step's. The same can happen in this engine: once in the 402 ten-year runs below.

This check found three real differences, all fixed in version 0.2.0:

1. The hard tracking-error limit and the pinned signal exposure were refused. They now give Python's answer.
2. OSQP gave up on about 1 optimization in 400, and the engine then kept the holdings, used the first step's trades or lifted the turnover limit without need ([details](solver_agreement_osqp_vs_clarabel.md#months-osqp-does-not-settle-at-its-usual-pace)).
3. Stocks without a factor score have a signal of zero but for the last digit of a sum, and that digit ranks them. The two projects added in a different order, which changed the allowed side of one stock in one month of about 900.

## Whole runs with the same settings

Daily runs: made-up `small` data (50 stocks, seed 42), 2015-01-05 to 2016-12-08. Monthly runs: made-up data from the Python generator (60 stocks, 30 months, seed 7), with `exposure.max_pos_long=0.08`. All engines read the same folder. "Problem months" counts rebalances that were not solved, fell back to the first step, or needed the turnover limit lifted.

| Run | Settings changed | Rebalances | After-tax CAGR: Python, Clarabel | C++ | Python, OSQP | Problem months: Clarabel / C++ / Python OSQP | Largest weight gap at the first rebalance, C++ to Clarabel |
|---|---|---:|---:|---:|---:|---:|---:|
| Daily 130/30 | `examples/base.json` | 24 | 15.20% | 14.32% | 12.55% | 0 / 0 / 1 | 0.00009 |
| Daily 130/30, tax-blind | `tax.aversion=0` | 24 | 9.47% | 8.68% | 8.68% | 0 / 0 / 0 | 0.00009 |
| Daily, books as upper limits | `exposure.book_rule=ceiling` | 24 | 13.23% | 14.21% | 14.21% | 0 / 0 / 0 | 0.00009 |
| Daily 100/0 | `examples/long_only_100_0.json` | 24 | 13.89% | 14.14% | 14.33% | 0 / 0 / 1 | 0.00001 |
| Daily 250/150 | `examples/ls_250_150.json` | 24 | 30.65% | 24.84% | 25.50% | 0 / 0 / 2 | 0.0000003 |
| Daily, long-term-only investor | `tax.investor_type=lt_only` | 24 | 11.19% | 9.91% | 8.66% | 0 / 0 / 0 | 0.00009 |
| Daily, appreciated start and final sale | `run.start_mode=appreciated`, `run.liquidate_at_end=true` | 24 | 10.03% | 11.21% | 12.26% | 0 / 0 / 4 | 0.0001 |
| Monthly 130/30 | none | 30 | 18.38% | 20.63% | 21.09% | 0 / 0 / 3 | 0.000005 |
| Monthly, tax-blind | `tax.aversion=0`, `tax.wash_sale_avoidance=when_tax_aware`, `tax.lot_policy=ltfo` | 30 | 16.22% | 16.22% | 16.22% | 0 / 0 / 0 | 0.000005 |
| Monthly, 9% tracking-error target | `tilt.mode=te_target`, `tilt.te_target=0.09` | 30 | 25.28% | 25.25% | 25.44% | 0 / 0 / 3 | 0.0000009 |
| Monthly, one-year horizon, 1 bp lowest cost, savings reinvested, final sale | `risk.horizon_years=1`, `costs.min_cost_bps=1`, `tax.savings_growth=strategy`, `run.liquidate_at_end=true` | 30 | 22.66% | 22.77% | 21.74% | 0 / 0 / 0 | 0.0000008 |
| Monthly, limited outside gains | `tax.investor_type=limited_gains`, `tax.outside_gains_annual=0.05` | 30 | 15.78% | 15.22% | 16.29% | 0 / 0 / 4 | 0.000005 |
| Monthly, wider short zone | `exposure.short_zone_share=0.5` | 29 | 24.37% | 24.79% | 24.96% | 2 / 2 / 7 | 0.00001 |
| Monthly, no tilt | `tilt.strength=0` | 30 | 14.96% | 16.30% | 15.57% | 0 / 0 / 4 | 0.00002 |
| Monthly, tax-blind, hard 6% limit | as tax-blind, and `risk.te_limit=0.06`, `risk.horizon_years=1` | 30 | 16.04% | 16.04% | refused | 0 / 0 / - | 0.00000001 |
| Monthly, hard 6% limit | `risk.te_limit=0.06`, `risk.horizon_years=1` | 30 | 18.22% | 18.11% | refused | 0 / 0 / - | 0.00000001 |
| Monthly, tax-blind, exposure pinned at 0.5 | as tax-blind, and `tilt.mode=exposure`, `tilt.exposure=0.5` | 30 | 14.36% | 14.52% | refused | 0 / 0 / - | 0.00001 |
| Monthly, exposure pinned at 0.5 | `tilt.mode=exposure`, `tilt.exposure=0.5` | 30 | 16.88% | 15.63% | refused | 0 / 0 / - | 0.00001 |

The benchmark is the same in all runs. After-tax CAGR is before any final sale. C++ and Clarabel have the same problem months everywhere. In the short-zone run the limits cannot all be met in one stretch, so every engine has problem months there. The returns of the tax-aware runs show how far apart equally valid paths of 50 or 60 stocks can end; they are not a ranking of the engines.

### Against Python's OSQP option

With `--backend osqp` Python uses the same solver as this project, so the first rebalances are equal to the last digits. "Same for" counts the rebalances from the start in which no weight differs by more than 0.00001. Python's OSQP option still gives up on the hard months, so the paths can part there as well.

| Run | Same for | Largest weight gap later |
|---|---:|---:|
| Daily 130/30 | 7 of 24 | 0.08 |
| Daily 130/30, tax-blind | 24 of 24 | 0.00000000001 |
| Daily, books as upper limits | 24 of 24 | 0.00000000001 |
| Daily 100/0 | 10 of 24 | 0.05 |
| Daily 250/150 | 11 of 24 | 0.2 |
| Daily, long-term-only investor | 13 of 24 | 0.07 |
| Daily, appreciated start and final sale | 3 of 24 | 0.06 |
| Monthly 130/30 | 7 of 30 | 0.04 |
| Monthly, tax-blind | 30 of 30 | 0.000005 |
| Monthly, 9% tracking-error target | 14 of 30 | 0.04 |
| Monthly, one-year horizon, 1 bp lowest cost, savings reinvested, final sale | 3 of 30 | 0.08 |
| Monthly, limited outside gains | 3 of 30 | 0.04 |
| Monthly, wider short zone | 8 of 29 | 0.04 |
| Monthly, no tilt | 3 of 30 | 0.08 |

[How closely OSQP and Clarabel agree](solver_agreement_osqp_vs_clarabel.md) follows single optimizations and whole paths in detail.

### Windows and Linux, and tiny changes in the data

The same C++ code on the same settings (daily engine, 50 made-up stocks, 36 rebalances, tax-aware) gives holdings that agree between Windows and Linux to $10^{-10}$ or better for the first five rebalances and to $10^{-5}$ for the first 20. Then they separate. (This was tested just before the second fix above.) On Windows alone, with version 0.2.0, prices and signals were changed nine times by random amounts of at most one part in $10^{15}$ to $10^{11}$. The holdings of most runs separated, after 7 to 35 rebalances. Over the three years this moved the pre-tax return of a single run by up to 0.1 percentage points a year at 100/0, 1.3 at 130/30 and 4.5 at 250/150. So the repository's tests compare the first three rebalances on every system, and the stored three-year results on Windows only.

## Synthetic data

Both generators for the daily engine use the same seed, xoshiro256** random stream, Box-Muller normal draws and draw order. The `tiny` (8 stocks) and `small` (50 stocks) sets agree in every cell to a relative $10^{-9}$. The monthly generators follow one recipe but use different random numbers, so give both engines the same folder to compare them.

## Real monthly data

Index members over 372 months (1,604 stocks; licensed data, kept outside the repositories), 130/30 with the four-factor mix, 2026-12-24:

| | C++ | Python, Clarabel |
|---|---:|---:|
| Rebalances not solved, holdings kept | 0 | 0 |
| Second step failed, first step used | 0 | 0 |
| Turnover limit lifted | 0 | 0 |

Over the 31 years the pre-tax CAGR of the two runs differs by 0.10 percentage points and the yearly tax benefit by 0.04. In a check on 2026-12-20, with an earlier version of this engine and of the data, the three counts were 2, 1 and 21, and the CAGR was 0.7 to 1.0 points from Clarabel's. One pair of runs has a good deal of chance in it, so do not read the whole change as the effect of the fix.

The same comparison on 402 ten-year runs of the Python project (22 start dates, one factor or the four-factor mix, 100/0 to 250/150, a predicted tracking-error limit or a pinned exposure). All C++ runs of this section were made just before the third fix above. Gaps are C++ minus Python in percentage points a year; standard errors in brackets, with runs that share a start date and factor averaged first.

| Books | Tax-blind runs | Largest gap in pre-tax active return | Tax-aware runs | Average gap in pre-tax active return | Average gap in tax benefit | Typical gap of one run (median) |
|---|---:|---:|---:|---:|---:|---:|
| 100/0 | 13 | 0.00 | 66 | -0.01 (0.02) | +0.01 (0.01) | 0.06 |
| 130/30 | 13 | 0.00 | 66 | +0.03 (0.04) | -0.01 (0.01) | 0.18 |
| 150/50 | 13 | 0.01 | 66 | +0.01 (0.05) | -0.01 (0.01) | 0.16 |
| 200/100 | 13 | 0.07 | 70 | +0.04 (0.08) | -0.03 (0.01) | 0.39 |
| 250/150 | 13 | 0.06 | 69 | +0.07 (0.13) | +0.00 (0.02) | 0.59 |

No average gap in the pre-tax active return is clear. Two of the five in the tax benefit are about two standard errors from zero, with opposite signs: +0.01 at 100/0 and -0.03 at 200/100. The second is less than half a percent of the tax benefit itself. A single tax-aware run at 200/100 or 250/150 is typically half a point a year away from its twin.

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
