#include "talsopt/backtest.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
namespace talsopt {
static double mean(const Vec& v) {
    return v.empty() ? 0 : std::accumulate(v.begin(), v.end(), 0.) / v.size();
}
static double annual_vol(const Vec& returns, double periods_per_year) {
    if (returns.size() < 2)
        return 0;
    double avg = mean(returns), sum = 0;
    for (double r : returns)
        sum += (r - avg) * (r - avg);
    return std::sqrt(periods_per_year * sum / (returns.size() - 1));
}
static Json cagr(double end, double initial, double years) {
    return end > 0 && years > 0 ? Json(std::pow(end / initial, 1 / years) - 1) : Json(nullptr);
}
static Json diff(const Json& a, const Json& b) {
    return a.is_null() || b.is_null() ? Json(nullptr) : Json(a.get<double>() - b.get<double>());
}
Json compute_metrics(const RunResult& res, const Counters& c, double initial, double max_loss,
                     double periods_per_year) {
    const auto& e = res.equity;
    double years = (e.size() - 1) / periods_per_year;
    Vec returns, active, nav, longw, shortw, net;
    double peak = initial, drawdown = 0, gross = 0;
    for (std::size_t i = 0; i < e.size(); ++i) {
        const auto& row = e[i];
        nav.push_back(row.nav_pre);
        longw.push_back(row.long_weight);
        shortw.push_back(row.short_weight);
        net.push_back(row.net_weight);
        peak = std::max(peak, row.nav_pre);
        drawdown = std::min(drawdown, row.nav_pre / peak - 1);
        if (i) {
            double r = row.nav_pre / e[i - 1].nav_pre - 1,
                   b = row.bench_pre / e[i - 1].bench_pre - 1;
            returns.push_back(r);
            active.push_back(r - b);
        }
    }
    for (auto& t : res.trades)
        gross += std::abs(t.dollars);
    const auto& end = e.back();
    auto pre = cagr(end.nav_pre, initial, years), post = cagr(end.after_tax_value, initial, years);
    auto bp = cagr(end.bench_pre, initial, years), ba = cagr(end.bench_after, initial, years);
    auto excess = diff(pre, bp), excess_after = diff(post, ba);
    double te = annual_vol(active, periods_per_year), denom = mean(nav) * years;
    return {{"cagr_pretax", pre},
            {"cagr_aftertax", post},
            {"cagr_bench_pretax", bp},
            {"cagr_bench_aftertax", ba},
            {"excess_pretax", excess},
            {"excess_aftertax", excess_after},
            {"tax_alpha", diff(excess_after, excess)},
            {"vol_pretax", annual_vol(returns, periods_per_year)},
            {"tracking_error_realized", te},
            {"info_ratio_pretax",
             te > 0 && !excess.is_null() ? Json(excess.get<double>() / te) : Json(nullptr)},
            {"max_drawdown_pretax", drawdown},
            {"turnover_annual_oneway", denom ? .5 * gross / denom : 0},
            {"trading_cost_bps_per_year", denom ? c.trading_cost / denom * 10000 : 0},
            {"borrow_cost_bps_per_year", denom ? c.borrow_cost / denom * 10000 : 0},
            {"avg_gross_long", mean(longw)},
            {"avg_gross_short", mean(shortw)},
            {"avg_net", mean(net)},
            {"cum_st_gain", c.st_gain},
            {"cum_lt_gain", c.lt_gain},
            {"cum_st_loss", c.st_loss},
            {"cum_lt_loss", c.lt_loss},
            {"wash_disallowed_total", c.wash},
            {"net_capital_loss_pct_final", c.net_loss() / initial},
            {"net_capital_loss_pct_max", max_loss / initial},
            {"tax_paid_total", c.capital_tax + c.dividend_tax},
            {"dividend_tax_total", c.dividend_tax},
            {"n_rebalances", res.log.size()}};
}
} // namespace talsopt
