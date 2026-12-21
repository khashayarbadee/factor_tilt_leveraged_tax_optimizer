// Rows, warnings and the summary of a run: shared by the daily and monthly engines.
#include "talsopt/backtest.hpp"
#include "talsopt/csv.hpp"
#include "talsopt/dates.hpp"
#include "talsopt/version.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <stdexcept>
namespace talsopt {
std::string percent(double value, int decimals) {
    char text[64];
    std::snprintf(text, sizeof text, "%.*f%%", decimals, value * 100);
    return text;
}
EquityRow equity_row(const Ledger& ledger, const BenchmarkValue& bench, int t, bool rebalance) {
    double nav = ledger.nav(t), l = 0, s = 0;
    if (nav <= 0 || !std::isfinite(nav))
        throw std::runtime_error("NAV became nonpositive or nonfinite");
    for (int i = 0; i < ledger.ds.n(); ++i) {
        double w = ledger.book.position_shares(i) * ledger.ds.px(t, i) / nav;
        l += std::max(0., w);
        s += std::max(0., -w);
    }
    return {ledger.ds.dates[t],
            nav,
            ledger.tax_account,
            nav + ledger.tax_account,
            bench.value,
            bench.value + bench.tax,
            ledger.cash,
            l,
            s,
            l - s,
            rebalance};
}
TaxRow tax_row(const Ledger& ledger, int t, std::array<double, 7>& previous, double initial) {
    auto current = ledger.counters.values();
    auto flow = current;
    for (int i = 0; i < 7; ++i)
        flow[i] -= previous[i];
    previous = current;
    return {ledger.ds.dates[t], flow, ledger.counters.net_loss() / initial, ledger.book.n_lots()};
}
void log_rebalance(RunResult& res, std::vector<std::string>& warnings, int day, QpInputs q,
                   const RebalanceResult& r, const Vec& w, double cost, double te_exante) {
    if (r.warning.find(kTurnoverLifted) != std::string::npos)
        q.turnover_max.reset(); // not a limit that month
    double l = 0, s = 0, beta = 0, turn = 0;
    for (int i = 0; i < q.n; ++i) {
        l += std::max(0., w[i]);
        s += std::max(0., -w[i]);
        beta += q.X[i * q.k] * w[i];
        turn += std::abs(w[i] - q.w0[i]) * .5;
    }
    auto date = iso_from_days(day);
    if (l < q.long_min - kBookTol || s < q.short_min - kBookTol)
        warnings.push_back(date + ": " + kBookWarning + " " + percent(q.long_min, 0) + "/" +
                           percent(q.short_min, 0) + " (held " + percent(l, 1) + "/" +
                           percent(s, 1) + ")");
    double viol = std::max(violation(q, w), r.qp.max_violation);
    if (viol > 1e-5)
        warnings.push_back(date + ": largest constraint violation " + num(viol, 6));
    res.log.push_back({day, r.status, r.f1, r.f2, te_exante, beta, l, s,
                       static_cast<int>(std::count(r.signs.begin(), r.signs.end(), 1)),
                       static_cast<int>(std::count(r.signs.begin(), r.signs.end(), -1)), turn,
                       cost, r.ms1, r.ms2, r.qp.n_vars, r.qp.n_rows, viol, r.gamma_used});
    res.limits.push_back(limit_row(day, q, w));
}
std::string limit_warning(const Vec& wb, const Config& cfg) {
    const auto& e = cfg["exposure"];
    if (e["book_rule"] != "required")
        return {};
    double long_max = e["long_max"], short_max = e["short_max"], pos_long = e["max_pos_long"],
           pos_short = e["max_pos_short"];
    std::size_t shorts = 0;
    if (short_max > 0)
        shorts = static_cast<std::size_t>(std::ceil(short_max / std::max(pos_short, 1e-12) - 1e-9));
    // Give the short book the stocks with the least room on the long side.
    Vec long_room(wb.size());
    for (std::size_t i = 0; i < wb.size(); ++i)
        long_room[i] = std::max(pos_long, 1.5 * wb[i]);
    std::sort(long_room.begin(), long_room.end());
    if (shorts < wb.size() &&
        std::accumulate(long_room.begin() + shorts, long_room.end(), 0.) >= long_max - 1e-9)
        return {};
    return "Position limits (" + percent(pos_long, 0) + " long, " + percent(pos_short, 0) +
           " short) are too small for a " + percent(long_max, 0) + "/" + percent(short_max, 0) +
           " book on " + std::to_string(wb.size()) + " stocks; raise them";
}
Json run_summary(int n, const Json& meta, const Config& cfg, const RunResult& res, const Json& pre,
                 const Json& post, double multiplier, const Json& te,
                 const std::vector<std::string>& warnings, double elapsed) {
    Vec times;
    int fallback = 0, failed = 0, book_short = 0;
    for (auto& r : res.log) {
        times.push_back(r.ms1 + r.ms2);
        fallback += r.status == "relaxed_fallback";
        failed += r.status == "failed_hold";
    }
    for (auto& w : warnings)
        book_short += w.find(kBookWarning) != std::string::npos;
    double sum = std::accumulate(times.begin(), times.end(), 0.), median = 0;
    if (!times.empty()) {
        std::sort(times.begin(), times.end());
        median = (times[(times.size() - 1) / 2] + times[times.size() / 2]) / 2;
    }
    Json result = {{"config_echo", cfg},
                   {"data",
                    {{"n", n},
                     {"T", res.equity.size()},
                     {"preset", meta.value("preset", Json(nullptr))},
                     {"seed", meta.value("seed", Json(nullptr))}}},
                   {"calibrated_tilt", multiplier},
                   {"calibrated_te", te},
                   {"pre_liquidation", pre},
                   {"counts",
                    {{"rebalances", res.log.size()},
                     {"trades", res.trades.size()},
                     {"relaxed_fallback", fallback},
                     {"failed_hold", failed},
                     {"book_short", book_short}}},
                   {"timing",
                    {{"total_s", elapsed},
                     {"solve_s_total", sum / 1000},
                     {"solve_ms_median_per_rebalance", median}}},
                   {"warnings", warnings},
                   {"version", kVersion},
                   {"limits_check", limit_summary(res.limits, cfg)}};
    if (!post.is_null())
        result["post_liquidation"] = post;
    return result;
}
} // namespace talsopt
