# Settings

Every setting, its default and what it does. A run uses the defaults, then the JSON file given with `--config`, then each `--set section.key=value`. Unknown keys and values outside the allowed range are refused. Rates, weights and returns are decimals (0.05 is 5%). The same list drives both the Python and the C++ project.

"Monthly" marks settings that only the [monthly engine](monthly_engine.md) accepts. "Not Python OSQP" marks settings that the Python project refuses with `--backend osqp`; its default solver and this project accept them.

## Run

| Setting | Default | Meaning |
|---|---|---|
| `run.name` | `run` | A label written to the summary |
| `run.seed` | 42 | Copied to the summary only; the engines use no random numbers |
| `run.start_date`, `run.end_date` | blank | First and last date. Blank uses all the data. The daily engine needs exact trading dates; the monthly engine takes the first rebalance on or after the start and the last one on or before the end |
| `run.initial_nav` | 1000000 | Starting value in dollars. It matters through the size of trades against daily volume |
| `run.rebalance_days` | 21 | Trading days between rebalances. In the monthly engine 21 is every month and 63 every third month |
| `run.start_mode` | `cash` | `cash`; `appreciated` (the index, already held long term at a gain); `file` (daily engine, lots from `lots_init.csv`); `aged` (monthly, the final book of an earlier run, through the library only) |
| `run.embedded_gain` | 0.5 | With `appreciated`: the gain as a share of cost, so 0.5 is a cost of 1/1.5 of today's price |
| `run.liquidate_at_end` | false | Sell everything on the last date and report results before and after |

## Signal and tilt

| Setting | Default | Meaning |
|---|---|---|
| `signal.factor_weights` | 0.25 each for `value`, `momentum`, `quality`, `lowvol` | Weights of the `score_*` columns. They are scaled to add to one; a factor left out gets zero |
| `signal.winsor` | 3 | Scores are cut off at this many standard deviations |
| `tilt.mode` | `scale` | `scale` uses `tilt.strength`; `te_target` searches the strength that gives `tilt.te_target`; `exposure` holds the signal exposure at `tilt.exposure` (monthly, not Python OSQP) |
| `tilt.strength` | 1 | Multiplier on the return forecast. 0 is no tilt |
| `tilt.te_target` | 0.04 | Target yearly tracking error of the ideal portfolio (no taxes or costs, built from cash) |
| `tilt.limit_te_at_target` | false | Also hold the real portfolio's predicted tracking error at or below the target (not Python OSQP) |
| `tilt.ic` | 0.05 | Assumed skill of the signal (information coefficient) in the return forecast |
| `tilt.exposure` | 0 | With `tilt.mode = exposure`: the active exposure to hold, in standard deviations of the signal |
| `tilt.exposure_bound` | `equal` | `equal` holds that exposure; `at_least` treats it as a floor |

## Risk

| Setting | Default | Meaning |
|---|---|---|
| `risk.aversion` | 10 | Weight on tracking-error variance in the objective |
| `risk.te_max` | blank | A soft cap: above it, the rebalance is solved again with risk aversion raised 1.5 times, up to six times |
| `risk.te_limit` | blank | A hard limit on predicted tracking error inside the solve (not Python OSQP) |
| `risk.horizon_years` | blank | Years of forecast return, risk and borrow cost weighed against one-time trading cost and tax. Blank is one rebalance period |

## Books and limits

| Setting | Default | Meaning |
|---|---|---|
| `exposure.long_max`, `exposure.short_max` | 1.3, 0.3 | Size of the long and short books (130/30) |
| `exposure.book_rule` | `required` | `required` holds the books at those sizes; `ceiling` treats them as upper limits |
| `exposure.net_min`, `exposure.net_max` | 0.99, 1.01 | Long minus short |
| `exposure.short_zone_share` | blank | With `required`: the share of stocks, lowest forecast first, in which a new short may open. Blank is short / (long + short) |
| `exposure.beta_tol` | 0.05 | Largest gap between the portfolio's beta and the index's |
| `exposure.sector_active_max` | 0.05 | Largest gap between a sector's weight and its index weight |
| `exposure.max_pos_long`, `exposure.max_pos_short` | 0.05, 0.03 | Largest long and short position. A long position may always reach 1.5 times its index weight |
| `exposure.turnover_max` | 0.3 | Largest one-way turnover at a rebalance. Not used when starting from cash, and lifted for one rebalance, with a warning, when the other limits cannot be met without it |
| `exposure.participation_max` | 0.1 | Largest trade as a share of average daily dollar volume |

## Costs

| Setting | Default | Meaning |
|---|---|---|
| `costs.spread_mult` | 1 | Multiplies each stock's half spread |
| `costs.commission_bps` | 0 | Commission in basis points of the money traded |
| `costs.min_cost_bps` | 0 | Lowest spread plus commission charged on any trade, in basis points |
| `costs.impact_coeff` | 1 | Price impact. Cost grows with the trade's share of daily volume and the stock's volatility |
| `costs.borrow_source` | `flat` | `flat` uses `costs.borrow_cost_annual`; `asset` uses each stock's own fee from the data |
| `costs.borrow_cost_annual` | 0.01 | Yearly fee on the value of shorts |
| `costs.cash_rate_annual` | 0.02 | Yearly interest on cash and on the tax account. The monthly engine ignores it and uses the cash return in the data |
| `costs.financing_spread_annual` | 0 | Extra yearly rate paid on borrowed cash |

## Taxes

| Setting | Default | Meaning |
|---|---|---|
| `tax.st_rate`, `tax.lt_rate`, `tax.div_rate` | 0.408, 0.238, 0.238 | Short-term, long-term and dividend tax rates |
| `tax.schedule_file` | blank | A file in the data folder with rates by year (`year,st_rate,lt_rate,div_rate`); it replaces the three rates |
| `tax.investor_type` | `full` | `full`: every loss is used at once at its own rate. `lt_only`: a net short-term loss of the year is worth only the long-term rate. `limited_gains`: losses offset outside long-term gains of a set size and the rest carries forward |
| `tax.outside_gains_annual` | 0 | With `limited_gains`: outside long-term gains each tax year, as a share of the starting value |
| `tax.aversion` | 1 | Weight on tax in the objective. 0 is a tax-blind optimizer; the ledger still books the tax |
| `tax.wash_sale` | true | Apply the wash-sale rule in the ledger |
| `tax.wash_sale_avoidance` | `always` | `when_tax_aware` lets a tax-blind run trade without steering around wash sales |
| `tax.wash_window_days` | 30 | Calendar days on each side of a sale |
| `tax.lot_policy` | `auto` | Order in which lots are sold: `ltfo` (least tax first), `hifo` (highest cost first), `fifo`. `auto` is `ltfo` when tax-aware and `hifo` when tax-blind. A tax-aware run takes only `auto` or `ltfo` |
| `tax.savings_growth` | `cash` | Tax saved or paid sits in a side account that earns the cash rate, or with `strategy` the strategy's own return (monthly). Trades do not change |
| `tax.deduct_short_dividends` | false | Deduct dividends paid on shorts, at the short-term rate |

## Solver

| Setting | Default | Meaning |
|---|---|---|
| `solver.eps` | 1e-08 | Tolerance, from 1e-10 to 1e-4 |
| `solver.max_iter` | 200000 | Iteration limit of OSQP. Clarabel stops at 500 or this number, whichever is lower |
| `solver.two_stage` | true | Solve each tax-aware rebalance in two steps ([why](model.md#two-stage-relaxation)). `false` solves once and lets every stock with a loss lot only be sold |

The Python command line also takes `--backend clarabel` (the default) or `--backend osqp`. The C++ project always uses OSQP.
