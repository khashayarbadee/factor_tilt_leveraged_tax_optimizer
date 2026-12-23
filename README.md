# Tax-aware long/short factor-tilt optimizer

Research code for monthly or configurable single-period portfolio optimization with factor forecasts, tracking error, capital gain and loss tax lots, wash-sale accounting, trading and borrowing costs, and exposure limits.

![Dashboard](docs/img/dashboard.png)

The public example is generated locally from a deterministic synthetic market. The same documented CSV schema accepts user-supplied fixed-cohort historical data. A separate monthly engine runs point-in-time data for an index whose members change, with mergers, spin-offs, special payments and delistings, and a dated factor risk model. The interfaces support long/short books from 100/0 to 250/150 (held at that size by default, or used as ceilings), custom limits, factor weights, tax rates, rebalance frequency, investor types, start mode and optional final liquidation.

The sister GitHub repository for the Python implementation is `factor_tilt_leveraged_tax_optimizer_py`.

## Read the model

- [Step-by-step demonstration](docs/walkthrough.md)
- [Mathematical formulation and worked examples](docs/model.md)
- [CSV input schema and data preparation](docs/data_contract.md)
- [Monthly engine: changing stock list, corporate actions and risk model](docs/monthly_engine.md)
- [Cross-implementation verification](docs/cross_check.md)
- [How closely OSQP and Clarabel agree](docs/solver_agreement_osqp_vs_clarabel.md)
- [Performance measurements](docs/benchmarks.md)

## C++ implementation

C++20. The core assembles a sparse diagonal-Hessian QP and calls OSQP 1.0.0 directly. The web UI is compiled into a local executable using embedded HTML, JavaScript and CSS. Dependencies are pinned in CMake and the application runs offline after the source build.

### Build on Windows

Install a C++20-capable Visual Studio toolchain with CMake 3.24 or later. From the repository root in PowerShell:

```powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

For Visual Studio 2022, replace the generator with `Visual Studio 17 2022`. Alternatively run `scripts/build.ps1` (set `-Generator "Visual Studio 17 2022"` as needed). CMake presets for Visual Studio and Ninja are provided. A short checkout path helps Windows toolchains handle dependency paths.

### Open the UI

```powershell
.\scripts\run_ui.ps1
```

Or run:

```powershell
.\build\Release\talsopt_ui.exe --port 8765 --data-root data --out-root out/ui
```

Open [http://127.0.0.1:8765](http://127.0.0.1:8765). The server listens on loopback. Enter a folder name inside the configured data root to load a local dataset, or generate a synthetic preset. Results are written to the output root and can be downloaded in the browser.

### Run without the UI

```powershell
.\build\Release\talsopt.exe gen --preset small --seed 42 --out data/synth_small
.\build\Release\talsopt.exe validate-data --data data/synth_small
.\build\Release\talsopt.exe run --data data/synth_small --config examples/base.json --out out/demo --set run.end_date=2016-12-08
```

Monthly data with a changing stock list (see [the monthly engine](docs/monthly_engine.md)):

```powershell
.\build\Release\talsopt.exe gen-monthly --stocks 120 --months 60 --seed 42 --out data/monthly_synthetic
.\build\Release\talsopt.exe run --data data/monthly_synthetic --set exposure.max_pos_long=0.08 --out out/monthly_demo
```

### Verify the installation

```powershell
ctest --test-dir build -C Release -L fast --output-on-failure
ctest --test-dir build -C Release -L all --output-on-failure
python tools/check_hygiene.py
python tools/test_hygiene.py
python tools/ui_smoke.py build/Release/talsopt_ui.exe
```

The command `talsopt bench` runs the two-year timing protocol. See the measured [benchmark results](docs/benchmarks.md).

### Repository layout

```text
include/talsopt/   public model and engine headers
src/               sparse QP, generator, ledger and simulation
apps/cli/          native command line
apps/ui/           embedded local web server and job processing
web/               local browser UI and charts
cmake/             pinned C++ dependencies and web asset embedding
config/            shared version-one configuration specification
examples/          portable scenarios
docs/              model, demonstration, diagrams, verification
tests/             numerical and integration tests
tools/             hygiene, report comparison and UI API smoke test
scripts/           local Windows build and launch utilities
data/              git-ignored local input datasets
out/               git-ignored reports
bench/             git-ignored timing results
```

## Configuration and reports

The JSON defaults and validation rules are shared with the sister implementation. Use `examples/base.json` or one of the leverage scenarios. Any config key can be overridden using `--set section.key=value`. The engine exports `summary.json`, `equity_curve.csv`, `weights.csv`, `trades.csv`, `tax_ledger.csv`, `rebalance_log.csv` and `limits_check.csv`; the monthly engine adds `corporate_actions.csv`, `risk_check.csv` and `monthly_path.csv` (one row per month, from which `summary.json` scores after-tax results on the compounded basis used in published studies). The summary includes the numerical backend, diagnostics and `limits_check`, which says whether the beta band and the industry limit held at every rebalance.

For paired runs, Python's direct OSQP backend uses the same sparse variable and row ordering as C++. Both implementations pass the data and matched-backend comparison protocol on the checked examples. The CVXPY/Clarabel reference offers a second numerical solution. For one optimization the two solvers agree to about $10^{-6}$ at the default tolerance and $10^{-9}$ at the tightest; whole backtests still separate after a few rebalances, because the buy-or-sell choice for stocks the first step left untouched is decided by rounding noise ([details](docs/solver_agreement_osqp_vs_clarabel.md)). This engine has no Clarabel backend, so it refuses the two settings that need one (the tracking-error limit and the pinned signal exposure), as Python's OSQP option does.

## Scope and assumptions

Both engines use fractional shares and immediate use of realized loss credits. The daily engine assumes a fixed universe and fixed benchmark share counts, daily complete prices and dividends, and static factor covariance and specific risk. The monthly engine handles a changing stock list, corporate actions and a dated risk model ([details and its own limits](docs/monthly_engine.md)). Detailed household tax rules, loss carryforwards and live order execution require further modeling. With `exposure.book_rule` set to `required` (the default) the long and short books are held at their configured sizes whenever the other limits allow; with `ceiling` they are upper limits only. Infeasible rebalances and residual tracking-error-cap breaches appear in the diagnostics.

## Research references

- Moehle, Kochenderfer, Boyd and Ang (2021), *Journal of Optimization Theory and Applications*, tax-aware portfolio construction via convex optimization.
- Boyd et al. (2017), *Foundations and Trends in Optimization*, multi-period trading via convex optimization.
- Goldberg, Cai and Schneider (2024), *Journal of Asset Management*, 25, 445–459.
- Krasner and Sosner (2024), *Journal of Wealth Management*, 27(1).
- Constantinides (1983), *Journal of Political Economy*, capital gain/loss timing.

This is a simulation for research. It is not tax or investment advice.

## License

MIT. See [LICENSE](LICENSE).
