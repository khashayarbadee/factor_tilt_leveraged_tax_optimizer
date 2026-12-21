#include "talsopt/backtest.hpp"
#include "talsopt/csv.hpp"
#include "talsopt/dates.hpp"
#include "talsopt/version.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <numeric>
#include <stdexcept>
namespace talsopt {
struct Benchmark {
    double value, basis, tax = 0;
    void step(const Dataset& ds, const Ledger& ledger, int t) {
        auto wb = benchmark_weights(ds, t - 1);
        double d = 0, ratio = 0;
        for (int i = 0; i < ds.n(); ++i) {
            d += wb[i] * ds.div(t, i) / ds.px(t - 1, i);
            ratio += wb[i] * (ds.px(t, i) + ds.div(t, i)) / ds.px(t - 1, i);
        }
        double dividends = value * d, rate = ledger.cfg["costs"]["cash_rate_annual"];
        tax += tax * rate / 252 - dividends * ledger.rates(t).div;
        basis += dividends;
        value *= ratio;
    }
    void liquidate(const Ledger& ledger, int t) {
        tax -= (value - basis) * ledger.rates(t).lt;
    }
};
static int date_index(const Dataset& ds, const Json& value, int def) {
    if (value.is_null())
        return def;
    int d = days_from_iso(value.get<std::string>());
    auto it = std::find(ds.dates.begin(), ds.dates.end(), d);
    if (it == ds.dates.end())
        throw std::runtime_error("Run date does not occur in dataset");
    return static_cast<int>(it - ds.dates.begin());
}
static EquityRow equity(const Ledger& ledger, const Benchmark& bench, int t, bool rebalance) {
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
static TaxRow tax_row(const Ledger& ledger, int t, std::array<double, 7>& previous,
                      double initial) {
    auto current = ledger.counters.values();
    auto flow = current;
    for (int i = 0; i < 7; ++i)
        flow[i] -= previous[i];
    previous = current;
    return {ledger.ds.dates[t], flow, ledger.counters.net_loss() / initial, ledger.book.n_lots()};
}
static void rebalance(const Dataset& ds, const Config& cfg, Ledger& ledger, RunResult& res, int t,
                      bool first, double m, double tie, std::vector<std::string>& warnings) {
    double nav = ledger.nav(t);
    if (nav <= 0)
        throw std::runtime_error("NAV nonpositive");
    auto q = build_qp_inputs(ds, cfg, ledger, t, nav, alpha_vector(ds, cfg, t, m), first, tie);
    auto r = optimize_rebalance(q, cfg);
    int day = ds.dates[t];
    if (!r.warning.empty())
        warnings.push_back(iso_from_days(day) + ": " + r.warning);
    for (double x : r.w)
        if (!std::isfinite(x))
            throw std::runtime_error("Nonfinite optimizer weight");
    auto executed = execute(ledger, t, nav, r.w);
    res.trades.insert(res.trades.end(), executed.trades.begin(), executed.trades.end());
    const auto& w = executed.weights;
    double l = 0, s = 0, beta = 0, turn = 0;
    for (int i = 0; i < ds.n(); ++i) {
        if (std::abs(q.w0[i]) > 1e-9 || std::abs(w[i]) > 1e-9)
            res.weights.push_back({day, ds.asset_ids[i], q.w0[i], w[i], q.wb[i]});
        l += std::max(0., w[i]);
        s += std::max(0., -w[i]);
        beta += ds.X[i * ds.k()] * w[i];
        turn += std::abs(w[i] - q.w0[i]) * .5;
    }
    double viol = std::max(violation(q, w), r.qp.max_violation);
    if (viol > 1e-5)
        warnings.push_back(iso_from_days(day) + ": largest constraint violation " + num(viol));
    res.log.push_back({day, r.status, r.f1, r.f2, tracking_error(ds, w, q.wb), beta, l, s,
                       static_cast<int>(std::count(r.signs.begin(), r.signs.end(), 1)),
                       static_cast<int>(std::count(r.signs.begin(), r.signs.end(), -1)), turn,
                       executed.cost, r.ms1, r.ms2, r.qp.n_vars, r.qp.n_rows, viol, r.gamma_used});
    res.limits.push_back(limit_row(day, q, w));
}
static Json summarize(const Dataset& ds, const Config& cfg, const RunResult& res, const Json& pre,
                      const Json& post, double multiplier, const Json& te,
                      const std::vector<std::string>& warnings, double elapsed) {
    Vec times;
    int fallback = 0, failed = 0;
    for (auto& r : res.log) {
        times.push_back(r.ms1 + r.ms2);
        fallback += r.status == "relaxed_fallback";
        failed += r.status == "failed_hold";
    }
    double sum = std::accumulate(times.begin(), times.end(), 0.), median = 0;
    if (!times.empty()) {
        std::sort(times.begin(), times.end());
        median = (times[(times.size() - 1) / 2] + times[times.size() / 2]) / 2;
    }
    Json result = {{"config_echo", cfg},
                   {"data",
                    {{"n", ds.n()},
                     {"T", res.equity.size()},
                     {"preset", ds.meta.value("preset", Json(nullptr))},
                     {"seed", ds.meta.value("seed", Json(nullptr))}}},
                   {"calibrated_tilt", multiplier},
                   {"calibrated_te", te},
                   {"pre_liquidation", pre},
                   {"counts",
                    {{"rebalances", res.log.size()},
                     {"trades", res.trades.size()},
                     {"relaxed_fallback", fallback},
                     {"failed_hold", failed}}},
                   {"timing",
                    {{"total_s", elapsed},
                     {"solve_s_total", sum / 1000},
                     {"solve_ms_median_per_rebalance", median}}},
                   {"warnings", warnings},
                   {"version", kVersion}};
    if (!post.is_null())
        result["post_liquidation"] = post;
    return result;
}
RunResult run_backtest(const Dataset& ds, const Config& partial, ProgressFn progress,
                       double tie_breaker) {
    auto start = std::chrono::steady_clock::now();
    validate_dataset(ds);
    auto cfg = resolve_config(partial);
    const auto& run = cfg["run"];
    int first = date_index(ds, run["start_date"], 0),
        last = date_index(ds, run["end_date"], ds.T() - 1);
    if (last <= first)
        throw std::runtime_error("Backtest needs at least two trading dates");
    double initial = run["initial_nav"], gain = run["embedded_gain"], m = cfg["tilt"]["strength"];
    Ledger ledger(ds, cfg, first);
    Benchmark bench{initial, run["start_mode"] == "appreciated" ? initial / (1 + gain) : initial};
    Json te = nullptr, pre = nullptr, post = nullptr;
    std::vector<std::string> warnings;
    if (cfg["tilt"]["mode"] == "te_target") {
        auto calibration = calibrate_tilt(ds, cfg, first);
        m = calibration.multiplier;
        te = calibration.te;
        if (!calibration.warning.empty())
            warnings.push_back(calibration.warning);
    }
    RunResult res;
    double max_loss = 0;
    std::array<double, 7> previous{};
    int frequency = run["rebalance_days"];
    for (int t = first; t <= last; ++t) {
        if (t > first) {
            ledger.accrue_interest_and_borrow(t);
            ledger.apply_dividends(t);
            bench.step(ds, ledger, t);
        }
        bool liquidate = t == last && run["liquidate_at_end"].get<bool>();
        bool rebal = (t - first) % frequency == 0 && !liquidate;
        if (rebal)
            rebalance(ds, cfg, ledger, res, t, t == first, m, tie_breaker, warnings);
        max_loss = std::max(max_loss, ledger.counters.net_loss());
        if (liquidate) {
            res.equity.push_back(equity(ledger, bench, t, false));
            pre = compute_metrics(res, ledger.counters, initial, max_loss);
            res.equity.pop_back();
            auto tr = execute(ledger, t, ledger.nav(t), Vec(ds.n(), 0), true);
            res.trades.insert(res.trades.end(), tr.trades.begin(), tr.trades.end());
            bench.liquidate(ledger, t);
            max_loss = std::max(max_loss, ledger.counters.net_loss());
        }
        if (rebal || liquidate)
            res.tax.push_back(tax_row(ledger, t, previous, initial));
        res.equity.push_back(equity(ledger, bench, t, rebal));
        if (progress && (rebal || t == last))
            progress(double(t - first + 1) / (last - first + 1),
                     "Trading day " + std::to_string(t - first + 1) + "/" +
                         std::to_string(last - first + 1));
    }
    auto final = compute_metrics(res, ledger.counters, initial, max_loss);
    if (pre.is_null())
        pre = final;
    else
        post = final;
    double elapsed =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    res.summary = summarize(ds, cfg, res, pre, post, m, te, warnings, elapsed);
    res.summary["limits_check"] = limit_summary(res.limits, cfg);
    res.summary["solver_backend"] = "osqp-native";
    return res;
}
} // namespace talsopt
