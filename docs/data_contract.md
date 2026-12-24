# Data files of the daily engine

The Python and C++ projects read the same folder of UTF-8 CSV files. Make synthetic data with the command line, or prepare a folder of your own with these columns. The monthly engine has [its own files](monthly_engine.md#input-files). Dates use ISO format YYYY-MM-DD, rates are decimals and money is in dollars. Use simple unquoted IDs and comma-separated rows.

| File | Exact header | Meaning |
|---|---|---|
| assets.csv | asset_id,sector,shares_out,half_spread_bps,borrow_fee_annual,idio_vol_annual | Asset order, fixed initial share counts, average half-spread in basis points, annual borrow fee and annual specific volatility |
| prices.csv | date,asset_id,close,dividend,adv_usd | As-traded close, cash dividend per share on ex-date, trailing daily dollar-volume estimate |
| signals.csv | date,asset_id,score_value,score_momentum,score_quality,score_lowvol | Dated signals known by the rebalance date. Any unique score_* columns are supported; configure factor weights to match. |
| risk_factors.csv | factor,variance_annual | Ordered factors market, sector_0, …, sector_(S-1) |
| risk_exposures.csv | asset_id,market,sector_0,… | Asset-level market beta followed by sector exposures in factor order |
| meta.json | JSON object | Include schema_version = 1. The generator also records n, S, T, seed and preset. |
| lots_init.csv (optional) | asset_id,shares,basis_price,acquire_date | Signed fractional shares and initial acquisition cost/date. Used for file start mode. |
| tax_schedule.csv (optional) | year,st_rate,lt_rate,div_rate | Annual tax rates. Select tax.schedule_file in the configuration to activate. |

### Validation and dated information

- Asset IDs are unique, and sector identifiers are contiguous within the risk-factor range starting at zero.
- Prices, shares outstanding, average daily dollar volume and specific volatilities must be positive. Dividend amounts, borrow fees, spreads and factor variances must be nonnegative. All numeric entries must be finite.
- Prices contain every asset once per date in the exact assets.csv order. Signals use the same panel order. Dates increase strictly, with actual market holidays supported as gaps in the common calendar. Synthetic dates include every Monday–Friday.
- The first signal date must be at or before the first price date. Each signal at a rebalance date must use only information available by that date. The caller is responsible for point-in-time signal construction.
- For real prices, use the raw closing price and separate cash distributions, with share counts in units of shares. The daily engine assumes that splits, mergers, delistings and other noncash corporate actions do not occur during the run.
- Risk estimates should be based on data available by the start date. The benchmark is based on static supplied shares and contemporaneous closes. This fits a fixed list of stocks. For a changing index use the monthly engine.
- For an initial lot file, assets must agree with the asset list, shares must be nonzero, and acquisition dates must be on or before the run start. Holdings of the same asset must have a consistent side.

### Example folder

    data/my_dataset/
      assets.csv
      prices.csv
      signals.csv
      risk_factors.csv
      risk_exposures.csv
      meta.json
      lots_init.csv           # optional
      tax_schedule.csv        # optional

The generator provides a working schema example.

    talsopt gen --preset tiny --seed 42 --out data/synthetic_tiny
    talsopt validate-data --data data/synthetic_tiny

(`talsopt` stands for the program as started in the README.)

For custom factors, update the JSON signal.factor_weights object; omitted named factors receive zero weight. Use the UI's factor sliders to configure weights for the currently loaded panel.

### Privacy and publication

The data and output directories are ignored by Git. Keep licensed or personal data in those local directories. The public repository builds its demonstration data from the deterministic generator. No external accounts or download services are needed to run the optimizer.
