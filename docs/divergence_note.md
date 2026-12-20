# Numerical divergence in repeated tax-aware backtests

The mathematical QP is identical across implementations. Numerical paths can diverge when the reference CVXPY/Clarabel solver and OSQP choose slightly different weights or net quantities in the relaxed problem. Subsequent decisions depend on the exact lot history.

In the seed-42 eight-security synthetic example, the first two rebalances agree closely. On February 3, 2015 Clarabel executes an additional $24.33 purchase of A0001, while native OSQP executes no trade in that asset. At the next rebalance on March 4 the reference path has a recent replacement lot for A0001. Its conservative lookback flag suppresses negative tax coefficients for that entire asset, changing the relaxation and the target trade. The native path closes approximately $83,234 of A0001 at a loss. This creates the first large weight difference and different downstream tax lots. A similar piecewise path dependence appears in the small example.

The $1 net-trade cutoff, conservative wash flags and stage-2 direction heuristic are part of the specified model. The reference backend remains an independent solver. Python's explicitly assembled direct OSQP option uses the same sparse formulation and settings as native C++, giving matched results within all prescribed tolerances on the checked datasets.

Log relaxation bounds, statuses, and actual trade history when interpreting comparisons. The known-answer unit tests verify the underlying optimization and tax formulas separately from repeated solver paths.


## Larger timing scenarios

The larger shared-input timing experiments use a fully appreciated starting book. The affected paired runs are reproduced through the CLI using the same CSV data and configuration. All first-rebalance weight checks and all final benchmark-value checks passed.

| Scenario | First material weight difference | Max weight delta on that date | Python / C++ after-tax CAGR |
|---|---|---:|---:|
| 200 assets, tax-aware | 2015-12-23 | 0.003468 | 29.7822% / 29.4457% |
| 500 assets, tax-agnostic | 2015-03-04 | 0.011184 | -0.3762% / -0.4968% |
| 500 assets, tax-aware | 2016-02-19 | 0.009729 | 6.8556% / 6.5975% |

The medium tax-aware run records one relaxed fallback in each engine, on different dates (July 29, 2015 in Python and April 19, 2016 in C++). The large tax-agnostic path still uses the configured wash-sale flags and actual tax-lot inventory despite the zero tax term in the QP. The large tax-aware runs both log failed holds on their first three rebalance dates. They retain the current book on those dates and resume successful optimization afterwards. The benchmark report presents these cases without a speed ratio because the outcome tolerances were exceeded.

The example results, the solver precision controls and recorded warnings are available for further numerical investigation.
