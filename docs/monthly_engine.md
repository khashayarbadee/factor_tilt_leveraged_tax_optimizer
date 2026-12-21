# Monthly engine: changing stock list, corporate actions and a dated risk model

The daily engine runs a fixed set of stocks. The monthly engine runs an index whose members change, where companies merge, split off businesses and delist. It uses the same optimizer, tax lots and wash-sale rules. It is a port of the Python sister project's monthly engine, with the same inputs, rules, outputs and summary keys (see [Checked against Python](#checked-against-python)).

Try it on made-up data:

```powershell
.\build\Release\talsopt.exe gen-monthly --out data/monthly_synthetic --stocks 120 --months 60
```

```powershell
.\build\Release\talsopt.exe run --data data/monthly_synthetic --set exposure.max_pos_long=0.08 --out out/monthly_demo
```

`run` and `validate-data` recognize a monthly folder by its file names. The local web UI runs the daily engine only, as in Python.

## Input files

All amounts are per split-adjusted share, so splits need no action. Dates are ISO text. A rebalance date is the day trades happen, at the close.

| File | One row per | Columns read |
|---|---|---|
| `stocks_known_at_each_rebalance.csv` | rebalance date and stock | `date`, `asset_id`, `in_index`, `index_weight`, `tradeable`, `close`, `sector` (0 to 11), `beta`, `idio_vol_annual`, `market_cap_usd`, `adv_usd`, `half_spread_bps`, `borrow_fee_annual`, and any `score_*` |
| `stock_returns_until_next_rebalance.csv` | rebalance date and stock | `date`, `period_end`, `asset_id`, `end_value`, `return_total`, `dividend`, `return_of_capital`, `other_cash`, `distributed_value`, `exit_date`, `exit_type` |
| `dividends_splits_mergers_delistings.csv` | event | `date`, `asset_id`, `event`, `tax_code`, `cash_per_share`, `value_per_share`, `shares_ratio`, `new_asset_id`, `child_cost_share`, `exit_value` |
| `market_returns_rates_vix.csv` | rebalance date | `date`, `period_end`, `sp500_total_return`, `sp500_price_return`, `cash_return` |

The stock file may only hold what was known when trading on that date. A blank score means neutral. A tax schedule file (`year,st_rate,lt_rate,div_rate`) in the same folder can be named in `tax.schedule_file`. Other columns are ignored. Blank cells follow pandas' rules (`NA`, `NaN`, `null` and the like are blank too), so both engines read the same files the same way. Quoted fields are not supported. `in_index` and `tradeable` must not be blank.

## One month

1. Trade on the rebalance date. The stocks considered are that date's members plus everything still held.
2. Stocks that left the index, or were received in a merger or spin-off, may be kept or reduced, not increased.
3. Until the next date: interest on cash at the period's rate, borrow fees on shorts, dividends and returns of capital to whoever held the stock at the start, then events in date order.
4. A holding with no price row on the next date is sold at its last value.

The benchmark is the members at their weights, with the same events and dividend tax.

## Corporate actions

| Event | Treatment |
|---|---|
| Stock-for-stock merger | Lots become lots of the new stock with the same total cost and holding period |
| Cash and stock, stock at least 40% of the price | Gain is taxed up to the cash received; a loss waits; holding period carries over |
| Mostly cash, or the new stock has no usable price | Sold at the exit value (and any new shares bought at their value) |
| Cash takeover, delisting, end of prices | Sold at the exit value |
| Spin-off and securities distribution | Cost is split by `child_cost_share`; the holding period carries over; without prices for the child it is taken as cash |
| Return of capital, non-taxable distribution | Lowers the cost basis; anything beyond the basis is a gain |
| Capital gain distribution | Long-term gain (a short position books a short-term loss) |
| Other cash on a stock that keeps trading | Gain up to the cash, the rest lowers the basis |

A short position pays what a long position receives. A share ratio is used only when ratio times the new price is between half and twice the stated value. A securities distribution with no `distributed_value` in the returns file is an exchange offer that was not taken, and is skipped. Every action is listed in `corporate_actions.csv`, and `summary.json` counts them by treatment.

## Risk model

Each month, one regression of member returns (above cash) on:

- market beta,
- 12 industries, whose cap-weighted returns add to zero,
- the value, momentum, quality and low-volatility scores,
- size, size cubed and stock-specific volatility. These three are used for risk only.

The regression weights each stock by the square root of its market value and clips returns at the 1st and 99th percentiles for the factor returns only. The industry constraint is imposed through an orthonormal basis of the industry returns that add to zero (a Householder reflection); the least-squares problem is solved by a one-sided Jacobi singular value decomposition, which gives the minimum-norm answer when an industry is empty, as numpy's `lstsq` does. The factor covariance uses up to 120 finished months with a 36-month half-life, mixed with a fixed starting guess while history is short (weight of 24 months). Stock-specific risk is each stock's trailing residual volatility, rescaled by how large the regression residuals have been. Nothing uses data from the trading month or later. The covariance is turned into independent factors with a Jacobi eigenvalue decomposition before it goes to the optimizer.

The summary reports `risk_model_check`: predicted tracking error, the realized tracking error of the same holdings, and a bias statistic (1 means the size of the predicted risk was right). The table `risk_check.csv` gives the monthly values.

## Beta band and industry limit

Two limits keep the portfolio close to the index in its market risk and its industry mix. Both are hard limits in every monthly solve.

| Setting | Default | Meaning |
|---|---|---|
| `exposure.beta_tol` | 0.05 | The portfolio's beta must stay within this distance of the index's own beta on that date. With an index beta of 1.00 this is the band 0.95 to 1.05. Beta is the `beta` column of the stock file. |
| `exposure.sector_active_max` | 0.05 | Each of the 12 industries may differ from its index weight by at most this share of the portfolio value, up or down. |

The summary reports `limits_check`: the allowed values, the largest gap seen at any rebalance, and the number of months outside the limit (0 when the solver succeeded). The table `limits_check.csv` gives, for each rebalance, the index's beta, the portfolio's beta, their difference and the largest industry gap.

## Settings that behave differently here

| Setting | Monthly engine |
|---|---|
| `run.rebalance_days` | 21 is every month, 63 every third month |
| `costs.cash_rate_annual` | ignored: the data gives each period's cash return |
| `tilt.mode = te_target` | the tilt is reset every 12 months so a tax-free, cost-free portfolio built from cash has the target risk; the taxed portfolio that is actually held can differ. The search doubles the tilt until the target is passed and then uses regula falsi with the Illinois rule, to within 0.001. A target that the limits cannot reach, or one below the lowest risk they allow, is reported as a warning, not an error |
| `exposure.turnover_max` | lifted for one month, and reported, only when the other limits cannot be met without it |
| `run.start_mode` | `cash` or `appreciated` |
| `run.start_date`, `run.end_date` | the first rebalance date on or after the start; the last one on or before the end. Without an end date the run goes to the end of the last period |

## Output files

The run folder has the daily engine's files (`equity_curve.csv`, `weights.csv`, `trades.csv`, `tax_ledger.csv`, `rebalance_log.csv`, `limits_check.csv`, `summary.json`) plus `corporate_actions.csv` and `risk_check.csv`. `summary.json` adds `risk_model_check`, `corporate_actions` and `counts.turnover_limit_lifted`. Annual figures use 12 periods a year.

## Checked against Python

On the same files the two engines read the same assets and months, and build the same optimizer inputs: on Python-made synthetic data (60 stocks, 30 months, seed 7), the stage-1 objective and the predicted tracking error of the first rebalances agree to 10 significant digits with Python's OSQP backend, also for a cash start after 23 months of risk-model history, and the calibrated tilt for a 9% target agrees to 12 digits. The passive run (index weights, no costs or taxes) gives the same trades, corporate actions and end value to the cent. Later in a run the paths separate the way the daily engines do: rounding in the solver changes which side one stock is put on in stage 2, and from then on the holdings differ. See [cross_check.md](cross_check.md) for the numbers on the real data.

The made-up data from `gen-monthly` follow the Python recipe, but the random numbers come from this project's own generator, so the same seed gives different data in the two languages. To compare the engines, give both the same folder.

## Limits of the model

- Realized losses are assumed usable at once against gains elsewhere (same as the daily engine).
- Share classes of one company count as different securities for the wash-sale rule.
- Cash from sales and dividends earns nothing until the next rebalance date.
- A security received during a month earns no dividends until the next date.
- All spin-offs are treated as tax-free.
- The tax rules are research approximations, not advice.
