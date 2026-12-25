# Changes

## 0.2.0 (2026-12-24)

Level with version 0.2.0 of the [Python project](https://github.com/khashayarbadee/factor_tilt_leveraged_tax_optimizer_py).

### Added

- A monthly engine: an index whose members change, mergers, spin-offs, delistings and special payments in the tax lots, and a factor risk model that uses only past data ([guide](docs/monthly_engine.md)).
- `exposure.book_rule`: long and short books held at their set size (`required`, now the default), or as upper limits (`ceiling`, the 0.1.0 behaviour).
- Tilt by a tracking-error target that stops at the most risk the limits allow, or by a set exposure to the signal (`tilt.mode`, `tilt.exposure_bound`); a hard limit on tracking error (`risk.te_limit`); a holding horizon (`risk.horizon_years`). The hard limit and the set exposure give the answers of the Python project's default solver, Clarabel ([how](docs/model.md#4-calibration-and-tracking-error)).
- The `limited_gains` investor: limited outside gains, losses carried forward.
- A start from the final book of an earlier run (`aged`), through the library.
- A lowest cost per trade (`costs.min_cost_bps`), tax savings that grow with the strategy (`tax.savings_growth`), and a choice whether a tax-blind run avoids wash sales (`tax.wash_sale_avoidance`).
- A setting for how many stocks may open new shorts (`exposure.short_zone_share`).
- Reports: the beta band and sector limit at each rebalance, the monthly path of each run, and after-tax results on two more bases.
- A guide to every setting, a change list, citation information, and tests that run on GitHub.

### Changed

- Results differ from 0.1.0 because the books are now held at their set size.
- The long-term-only investor nets short-term gains and losses within a calendar year before a loss is valued at the long-term rate.
- A rebalance that fails only because of the turnover limit is solved again without it, and the run says so.

### Fixed

- A sale down to nothing now sells every lot. Before, a few cents could stay and keep the stock on one side.
- Solver rounding no longer sends a good solution to the fallback.
- A rebalance that OSQP does not settle at its usual pace is solved again at a slower one. Before, about 1 optimization in 400 stopped at the iteration limit, and the engine then kept the holdings, used the first step's trades or lifted the turnover limit where the Python project's default solver found the answer.
- In the monthly engine, stocks without a factor score are ranked as in the Python project. Their signal is zero but for the last digit of a sum, and the two projects added in a different order.
- The dashboard passes the same numbers as a settings file. Before, 23.8% became 0.23799999999999996.
- `scripts/build.ps1` finds CMake in any Visual Studio install, and Makefile and Ninja builds are optimized unless you ask otherwise.
- Parts of the test suite can run at the same time.

### Known weakness

- The `compounded` after-tax result after a final sale overstates the final tax, most at high leverage. It is kept for comparison only ([details](docs/monthly_engine.md#output-files)).

## 0.1.0 (2026-12-20)

First version: the daily engine, tax lots, wash sales, tax-aware optimization, made-up data, dashboard and command line.
