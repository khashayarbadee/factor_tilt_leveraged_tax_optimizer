#include "talsopt/backtest.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace talsopt {
Execution execute(Ledger& ledger, int t, double nav, const Vec& target, bool liquidate,
                  const TradeCosts* costs) {
    const auto& ds = ledger.ds;
    Vec old = ledger.positions(), delta(ds.n());
    Vec kappa = costs ? costs->linear : kappa_vector(ds, ledger.cfg),
        q = costs ? costs->impact : impact_q(ds, ledger.cfg, nav, t);
    std::vector<bool> reducing(ds.n(), false);
    // A solver returns tiny numbers where it means zero. Under a dollar (or a millionth of NAV)
    // is no position.
    double dust = std::max(1., 1e-6 * nav);
    for (int i = 0; i < ds.n(); ++i) {
        double w = target[i];
        if ((old[i] > 0 && w < 0) || (old[i] < 0 && w > 0))
            w = 0;
        if (std::abs(w) * nav < dust)
            w = 0;
        delta[i] = (w - old[i] * ds.px(t, i) / nav) * nav / ds.px(t, i);
        if (!liquidate && std::abs(delta[i] * ds.px(t, i)) < 1)
            delta[i] = 0;
        // Sell out exactly: leftover cents would keep the stock on its old side for good.
        if (w == 0 && old[i] != 0)
            delta[i] = -old[i];
        reducing[i] = old[i] * delta[i] < 0;
    }
    Execution result;
    for (bool reduce : {true, false})
        for (int i = 0; i < ds.n(); ++i) {
            if (reducing[i] != reduce || delta[i] == 0)
                continue;
            auto before = ledger.counters.values();
            double signed_shares = delta[i];
            std::string side;
            if (reduce) {
                double shares = std::min(std::abs(delta[i]), std::abs(old[i]));
                signed_shares = old[i] < 0 ? shares : -shares;
                ledger.close_position(i, shares, t);
                side = old[i] < 0 ? "cover" : "sell";
            } else {
                ledger.open_position(i, signed_shares, t);
                side = signed_shares > 0 ? "buy" : "short";
            }
            double dollars = std::abs(signed_shares * ds.px(t, i)),
                   cost = kappa[i] * dollars + .5 * q[i] * dollars * dollars / nav;
            ledger.cash -= cost;
            ledger.counters.trading_cost += cost;
            result.cost += cost;
            auto after = ledger.counters.values();
            std::array<double, 5> realized{};
            for (int j = 0; j < 5; ++j)
                realized[j] = std::max(0., after[j] - before[j]);
            result.trades.push_back({ds.dates[t], ds.asset_ids[i], side, dollars,
                                     std::abs(signed_shares), ds.px(t, i), cost, realized});
        }
    if (std::abs(ledger.nav(t) - (nav - result.cost)) > 1e-6 * std::max(nav, 1.))
        throw std::runtime_error("Post-trade NAV identity failed");
    result.weights = ledger.positions();
    for (int i = 0; i < ds.n(); ++i)
        result.weights[i] *= ds.px(t, i) / nav;
    return result;
}
} // namespace talsopt
