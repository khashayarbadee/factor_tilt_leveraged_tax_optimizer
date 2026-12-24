#include "talsopt/backtest.hpp"
#include "talsopt/dates.hpp"
#include <doctest/doctest.h>
using namespace talsopt;
TEST_CASE("Tax-aware runs realize more net losses [slow]") {
    int passes = 0;
    for (int seed = 1; seed <= 6; ++seed) {
        auto ds = generate("small", seed);
        auto cfg = default_config();
        cfg["run"]["end_date"] = iso_from_days(ds.dates[755]);
        cfg["tax"]["aversion"] = 0;
        auto agnostic = run_backtest(ds, cfg);
        cfg["tax"]["aversion"] = 1;
        auto aware = run_backtest(ds, cfg);
        passes += aware.summary["pre_liquidation"]["net_capital_loss_pct_final"].get<double>() >=
                  agnostic.summary["pre_liquidation"]["net_capital_loss_pct_final"].get<double>();
    }
    CHECK(passes >= 5);
}
