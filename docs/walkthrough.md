# Walkthrough — run and inspect a scenario

This guide uses the two independent implementations of the same tax-aware optimizer. The public demo uses seeded synthetic equities. For paired numerical comparisons, select the direct OSQP backend in Python; C++ always uses the sparse OSQP formulation. Python's CVXPY/Clarabel reference backend is also available.

## 1. Start the dashboard

Use the installation and launch commands in [README](../README.md). In the local interface:

1. Select **tiny** (8 assets and 252 trading dates) or **small** (50 assets and 1,260 trading dates). Use seed 42 and click **Generate / load dataset**.
2. Set the simulation length to 126 dates for a quick run or 504 for two years.
3. Set the exposure preset to 130/30. Set the multiplier to 1.0, risk aversion to 10, tax aversion to 1, and tax rates to 40.8% short term, 23.8% long term and 23.8% dividends.
4. Enable wash-sale rules; choose cash start and the auto lot policy. Leave optional liquidation off.
5. Select **Also run tax-agnostic scenario** if you want a paired comparison. Run the backtest.

![Dashboard example](img/dashboard.png)

The 130/30 setting holds 130% long and 30% short. Choose the **ceiling** leverage rule to treat those figures as upper limits and let the optimizer use less.

## 2. Read the output

![Equity results](img/equity.png)

| View | What to inspect |
|---|---|
| Summary | Annualized pre-tax and after-tax portfolio and benchmark returns, tax alpha, net loss ratio, tracking error, trading and borrowing costs |
| Equity | Pre-tax portfolio NAV, after-tax value including the tax account, and matching benchmark curves |
| Tax | Recognized gain/loss buckets, wash-disallowed losses, dividend taxes and realized net capital losses |
| Weights and exposures | Last rebalance weights and daily long, short and net exposures |
| Rebalance log | Stage-1 and stage-2 objectives, constraint residuals, solved risk coefficient, turnover and solve times |
| Compare | Up to five recent scenarios and optional tax-aware versus tax-agnostic value series |

![Tax results](img/tax.png)

Tax alpha measures after-tax excess CAGR minus pre-tax excess CAGR. A positive value indicates that tax cash flows improve relative performance for the simulated investor. The tax account is segregated from portfolio positions, so a tax credit raises after-tax wealth through that account.

The optimizer warnings and status field identify a relaxed fallback, a failed solve, the remaining tracking-error-cap violation, a book short of its required size, or a rebalance where the turnover limit was lifted. Review these flags alongside the exposure/turnover results. Positive net capital losses represent losses recognized by the simulator and available for the assumed offset treatment.

## 3. Reproduce the experiment from the command line

From the repository root, use the CLI executable or the Python module to generate and validate a dataset, run a config, and write a report folder. The [README](../README.md) contains commands for this language.

Examples:

- examples/base.json — defaults.
- examples/long_only_100_0.json — long-only book.
- examples/ls_130_30.json — moderate long/short book.
- examples/ls_250_150.json — larger book, a stronger tilt, and wider position limits so it fits 50 assets.
- examples/pilot.json — a local dataset example using the optional calendar-year tax schedule.

The same config can run in both repositories. Use dotted overrides, e.g. `--set tax.aversion=0` or `--set run.rebalance_days=5`. JSON rates are decimals; slider labels display percentages. The Python CLI's `--backend osqp` enables matched sparse-matrix comparisons.

## 4. Follow the algorithm

![Data flow](figures/data-flow.svg)

The UI or CLI passes a validated dataset and resolved JSON config to the daily simulation loop. On a rebalance date the engine calculates cap weights, composite factor forecasts, the risk inputs, and tax coefficients from all open lots. It constructs a constrained sparse convex QP.

![Two-stage optimization](figures/optimization-flow.svg)

The first optimization permits simultaneous additions and reductions. A deterministic direction guess is formed from the relaxed quantities. The second QP fixes directions where losses are available, and the ledger executes net trades, reductions before increases. Cash, positions, tax balance and loss records become the next date's state.

![Tax lot wash example](figures/wash-sale-example.svg)

A forward wash sale transfers a deferred loss into the basis of a replacement lot. This transactional state can affect future optimizer decisions, so reproducibility includes the lot ledger and solver formulation.

For derivations and worked numerical examples, read [Mathematical model](model.md). For input files and assumptions, read [Data contract](data_contract.md).

### Editable diagrams

- [Data and simulation flow](figures/data-flow.excalidraw)
- [Rebalance optimization](figures/optimization-flow.excalidraw)
- [Forward wash sale](figures/wash-sale-example.excalidraw)

Download an Excalidraw file and use the Excalidraw editor's open-file control. The SVG previews work directly in GitHub Markdown.

## 5. Files for quantitative review

The command-line run writes seven files. The Python dashboard exports them together as a ZIP. The C++ dashboard writes them to the selected local output root and provides individual download links.

| Output | Content |
|---|---|
| summary.json | Resolved configuration, data metadata, metrics, numerical backend, warnings, counts and timing |
| equity_curve.csv | Daily NAV, tax account, benchmark values and exposures |
| weights.csv | Current and executed target weights on rebalance dates, in pre-trade NAV units |
| trades.csv | Executed trades, trading costs, recognized capital amounts and wash adjustments |
| tax_ledger.csv | Period tax flows and cumulative net-loss ratio |
| rebalance_log.csv | Objectives, solver status, tracking error and constraint checks |
| limits_check.csv | At each rebalance: the index's beta, the portfolio's beta, their gap and the largest industry gap |

Use `tools/compare_runs.py` to verify matching data folders or compare produced report folders. See [Cross-implementation checks](cross_check.md) and [Benchmarks](benchmarks.md) for the actual verification outcomes.

## 6. Research boundaries

Use the synthetic demo for algorithm verification. A historical paper backtest requires a dated universe and validated point-in-time signals plus explicit handling of corporate actions and changing membership. The local CSV interface supports carefully chosen fixed-cohort historical exercises under the version-one assumptions.

This is a simulation for research. It is not tax or investment advice.
