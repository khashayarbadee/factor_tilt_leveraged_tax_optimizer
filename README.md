# Tax-aware long/short factor-tilt optimizer (C++)

[![tests](https://github.com/khashayarbadee/factor_tilt_leveraged_tax_optimizer/actions/workflows/tests.yml/badge.svg?branch=main)](https://github.com/khashayarbadee/factor_tilt_leveraged_tax_optimizer/actions/workflows/tests.yml)

A portfolio optimizer and backtester for a taxable investor who holds an index with a factor tilt, long only or with a short book. At each rebalance it weighs the factor forecast, tracking error, trading and borrowing costs, and the tax on every lot it could sell. Between rebalances it keeps the books: cash, tax lots, dividends, borrow fees, taxes and wash sales.

It answers questions such as: how much does tax-aware trading add after tax, how does that change from 100/0 to 250/150, and what is left after a final sale?

![Dashboard](docs/img/dashboard.png)

The picture shows made-up data. This repository holds no market data.

## What it does

- Long and short books of a set size, from 100/0 to 250/150 or any other, or as upper limits.
- Tilt set by strength, by a tracking-error target, or by the exposure to the signal.
- Limits on beta, sectors, positions, turnover and share of daily volume.
- Tax lots with short- and long-term rates, wash sales, and three kinds of investor: all losses usable, long-term gains only, or limited outside gains with losses carried forward.
- Tax-aware and tax-blind runs of the same case, starts from cash or from an appreciated portfolio, and an optional final sale.
- Two engines. The **daily** engine runs a fixed list of stocks. The **monthly** engine runs an index whose members change, with mergers, spin-offs, delistings and a factor risk model that uses only past data.

There is a [Python version](https://github.com/khashayarbadee/factor_tilt_leveraged_tax_optimizer_py) with the same settings, files and rules. This one solves with OSQP only. From the same portfolio it gives the answer of the Python version's default solver, Clarabel, for every setting ([how this was checked](docs/cross_check.md)). Whole tax-aware runs still separate after a few rebalances (see Limits).

## Build

You need a C++20 compiler, CMake 3.24 or later and Git. The first build downloads the pinned libraries (OSQP, nlohmann/json, cpp-httplib, doctest); after that the programs run offline.

On Windows, install Visual Studio 2022 or later, or its Build Tools, with "Desktop development with C++". Then in PowerShell, from the repository folder:

```powershell
.\scripts\build.ps1
```

The script finds the CMake that comes with Visual Studio. If CMake is on your PATH, this does the same:

```powershell
cmake -S . -B build
cmake --build build --config Release --parallel
```

On Linux the same two `cmake` lines work, and the programs are in `build/` instead of `build\Release\`. Keep the folder path short on Windows.

## Run the dashboard

```powershell
.\scripts\run_ui.ps1
```

Then open [http://127.0.0.1:8765](http://127.0.0.1:8765). The program behind it is `talsopt_ui --port 8765 --data-root data --out-root out/ui`. It answers only to your own computer. The dashboard uses the daily engine.

## Run from the command line

Daily engine, a few seconds:

```powershell
.\build\Release\talsopt.exe gen --preset small --seed 42 --out data/synth_small
.\build\Release\talsopt.exe run --data data/synth_small --config examples/base.json --set run.end_date=2016-12-08 --out out/demo
```

Monthly engine, ten years, under a minute:

```powershell
.\build\Release\talsopt.exe gen-monthly --stocks 120 --months 121 --seed 42 --out data/monthly_synthetic
.\build\Release\talsopt.exe run --data data/monthly_synthetic --set exposure.max_pos_long=0.08 --out out/monthly_demo
```

Each run prints its main results and writes `summary.json` and CSV tables to the `--out` folder. Change any setting with `--set section.key=value`, for example `--set tax.aversion=0` for the tax-blind twin. `talsopt --help` lists all commands.

## Guides

- [Walkthrough](docs/walkthrough.md): run a case and read the output
- [Settings](docs/settings.md): every setting, its default and what it does
- [Mathematical model](docs/model.md), with worked examples
- [Monthly engine](docs/monthly_engine.md): input files, corporate actions, risk model
- [Data files of the daily engine](docs/data_contract.md)
- [Do the Python and C++ engines agree?](docs/cross_check.md)
- [How closely OSQP and Clarabel agree](docs/solver_agreement_osqp_vs_clarabel.md)
- [Speed](docs/benchmarks.md)

## Tests

```powershell
ctest --test-dir build -C Release -L fast --output-on-failure
ctest --test-dir build -C Release --parallel 6 --output-on-failure
```

The first line takes about 20 seconds, the second a minute or two. `ctest` comes with CMake. Without CMake on your PATH, run `.\build\Release\talsopt_tests.exe` from the repository folder: the same tests, one after another, in about five minutes. The tests check hand-calculated tax, wash-sale, merger and portfolio examples, the cash books, that later data never changes earlier trades, and stored results of four cases. GitHub runs them on Windows and Linux. The holdings after the first three rebalances must match the stored ones on both; the three-year results of the same four cases are compared on Windows only, because rounding differs between compilers (see Limits). `python tools/ui_smoke.py build/Release/talsopt_ui.exe` tries the dashboard's server.

## Folders

```text
include/talsopt/   headers
src/               the engines, optimizer, tax lots and made-up data
apps/cli/          command line
apps/ui/, web/     dashboard
config/            list of settings, shared with the Python version
examples/          settings files to start from
docs/              guides
tests/             tests
tools/             compare two runs, check the repository for private content
scripts/, cmake/   build and start scripts
data/, out/        your data and results; Git ignores both
```

## Limits you should know

- A research simulation, not a trading system: it sends no orders.
- Taxes are simplified. Flat rates, or one set of rates a year; no state detail. Losses are used at once unless you choose the `limited_gains` investor. The wash-sale rule is applied per security in one account.
- Shares are fractional, and trades fill at the close plus a cost model.
- The daily engine assumes a fixed list of stocks, no splits or mergers, and a fixed risk model. For history, use the monthly engine.
- The buy-or-sell side of each stock is chosen by a two-step rule, not by an exact search. Small rounding differences can send a long run down another path, so single runs are noisy. In the three-year test cases (50 made-up stocks), nine random changes of prices and signals by at most one part in 100 billion moved the pre-tax return by up to 0.1 percentage points a year at 100/0, 1.3 at 130/30 and 4.5 at 250/150. Compare averages over many start dates, from one solver ([details](docs/cross_check.md)).
- In the monthly engine, the after-tax results after a final sale whose names end in `_compounded` overstate the final tax, most at high leverage. They are kept for comparison only ([details](docs/monthly_engine.md#output-files)).
- The made-up data shows how the method works. It says nothing about real returns.
- Rebalances that could not be solved, books short of their size and lifted limits are listed under `warnings` in `summary.json`. Read them before you use a result.

## Cite

If you use this code, please cite it. GitHub's "Cite this repository" button gives the entry, from [CITATION.cff](CITATION.cff). Name the version you used, such as v0.2.0. Changes are listed in [CHANGELOG.md](CHANGELOG.md).

## Research behind the method

- Constantinides, G. (1983). Capital market equilibrium with personal tax. *Econometrica*, 51(3).
- Boyd, S., et al. (2017). Multi-period trading via convex optimization. *Foundations and Trends in Optimization*, 3(1).
- Moehle, N., Kochenderfer, M., Boyd, S. and Ang, A. (2021). Tax-aware portfolio construction via convex optimization. *Journal of Optimization Theory and Applications*, 189.
- Goldberg, L., Cai, T. and Schneider, B. (2024). *Journal of Asset Management*, 25, 445-459.
- Krasner, S. and Sosner, N. (2024). *Journal of Wealth Management*, 27(1).

## License

MIT, see [LICENSE](LICENSE). This is a simulation for research. It is not tax or investment advice.
