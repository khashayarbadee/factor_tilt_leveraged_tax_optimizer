#include "talsopt/backtest.hpp"
#include "talsopt/book.hpp"
#include <algorithm>
#include <cmath>
namespace talsopt {
QpInputs build_qp_inputs(const Dataset& ds, const Config& cfg, const Ledger& ledger, int t,
                         double nav, const Vec& alpha, bool first, double tie_breaker) {
    QpInputs q;
    q.n = ds.n();
    q.k = ds.k();
    q.X = ds.X;
    q.sigma = ds.factor_var;
    q.wb = benchmark_weights(ds, t);
    q.w0 = ledger.positions();
    q.alpha = alpha;
    q.sector = ds.sector;
    q.delta = holding_horizon(cfg, cfg["run"]["rebalance_days"].get<double>() / 252);
    q.gamma = cfg["risk"]["aversion"];
    q.gamma_tax = cfg["tax"]["aversion"];
    q.eps = tie_breaker;
    q.kappa = kappa_vector(ds, cfg);
    q.q = impact_q(ds, cfg, nav, t);
    q.f = borrow_vector(ds, cfg);
    const auto& e = cfg["exposure"];
    const auto& c = cfg["costs"];
    q.long_max = e["long_max"];
    q.short_max = e["short_max"];
    q.net_min = e["net_min"];
    q.net_max = e["net_max"];
    q.beta_tol = e["beta_tol"];
    q.sector_active_max = e["sector_active_max"];
    q.fin_spread = c["financing_spread_annual"];
    if (!first || cfg["run"]["start_mode"] != "cash")
        q.turnover_max = e["turnover_max"].get<double>();
    double max_long = e["max_pos_long"], max_short = e["max_pos_short"],
           part = e["participation_max"];
    auto investor = cfg["tax"]["investor_type"].get<std::string>();
    int day = ds.dates[t];
    auto rates = ledger.rates(t);
    double st_net = ledger.short_term_net(day);
    for (int i = 0; i < q.n; ++i) {
        q.w0[i] *= ds.px(t, i) / nav;
        q.sig.push_back(q.w0[i] > 0 ? 1 : (q.w0[i] < 0 ? -1 : 0));
        q.D.push_back(ds.idio_vol[i] * ds.idio_vol[i]);
        q.Ul.push_back(std::max({max_long, 1.5 * q.wb[i], q.w0[i]}));
        q.Us.push_back(std::max(max_short, -q.w0[i]));
        q.cap.push_back(part * ds.adv(t, i) / nav);
        auto flags = optimizer_flags(ledger, i, day);
        q.block_add.push_back(flags.block_add);
        q.block_open_long.push_back(flags.block_open_long);
        q.block_open_short.push_back(flags.block_open_short);
        for (auto& lot : ledger.book.lots(i)) {
            q.lot_asset.push_back(i);
            q.lot_v.push_back(lot.shares * ds.px(t, i) / nav);
            q.lot_T.push_back(
                lot_tax_rate(lot, ds.px(t, i), day, rates, investor, flags.lookback, st_net));
        }
    }
    if (e["book_rule"] == "required") {
        const auto& zone = e["short_zone_share"];
        auto sides = book_sides(q.w0, q.alpha, q.Ul, q.Us, q.cap, q.long_max, q.short_max,
                                q.block_open_long, q.block_open_short, q.block_add,
                                zone.is_null() ? std::nullopt
                                               : std::optional<double>(zone.get<double>()));
        q.block_open_long = std::move(sides.block_long);
        q.block_open_short = std::move(sides.block_short);
        q.exit_names = std::move(sides.exit_names);
        q.long_min = q.long_max;
        q.short_min = q.short_max;
    }
    q.te_limit = te_limit(cfg);
    return q;
}
} // namespace talsopt
