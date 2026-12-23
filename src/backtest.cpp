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
// The benchmark held at its weights, with the same dividend tax as the portfolio.
static void benchmark_step(BenchmarkValue& bench, const Dataset& ds, const Ledger& ledger, int t) {
    auto wb = benchmark_weights(ds, t - 1);
    double d = 0, ratio = 0;
    for (int i = 0; i < ds.n(); ++i) {
        d += wb[i] * ds.div(t, i) / ds.px(t - 1, i);
        ratio += wb[i] * (ds.px(t, i) + ds.div(t, i)) / ds.px(t - 1, i);
    }
    double dividends = bench.value * d, rate = ledger.cfg["costs"]["cash_rate_annual"];
    bench.tax += bench.tax * rate / 252 - dividends * ledger.rates(t).div;
    bench.dividend_tax += dividends * ledger.rates(t).div;
    bench.basis += dividends;
    bench.value *= ratio;
}
static int date_index(const Dataset& ds, const Json& value, int def) {
    if (value.is_null())
        return def;
    int d = days_from_iso(value.get<std::string>());
    auto it = std::find(ds.dates.begin(), ds.dates.end(), d);
    if (it == ds.dates.end())
        throw std::runtime_error("Run date does not occur in dataset");
    return static_cast<int>(it - ds.dates.begin());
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
    for (int i = 0; i < ds.n(); ++i)
        if (std::abs(q.w0[i]) > 1e-9 || std::abs(w[i]) > 1e-9)
            res.weights.push_back({day, ds.asset_ids[i], q.w0[i], w[i], q.wb[i]});
    log_rebalance(res, warnings, day, q, r, w, executed.cost, tracking_error(ds, w, q.wb));
}
RunResult run_backtest(const Dataset& ds, const Config& partial, ProgressFn progress,
                       double tie_breaker) {
    auto start = std::chrono::steady_clock::now();
    validate_dataset(ds);
    auto cfg = resolve_config(partial);
    const auto& run = cfg["run"];
    if (cfg["tax"]["savings_growth"] != "cash")
        throw std::runtime_error(
            "tax.savings_growth 'strategy' is offered by the monthly engine only");
    if (run["start_mode"] == "aged")
        throw std::runtime_error("run.start_mode 'aged' is offered by the monthly engine only");
    if (cfg["tilt"]["mode"] == "exposure")
        throw std::runtime_error("tilt.mode 'exposure' is offered by the monthly engine only");
    int first = date_index(ds, run["start_date"], 0),
        last = date_index(ds, run["end_date"], ds.T() - 1);
    if (last <= first)
        throw std::runtime_error("Backtest needs at least two trading dates");
    double initial = run["initial_nav"], gain = run["embedded_gain"], m = cfg["tilt"]["strength"];
    Ledger ledger(ds, cfg, first);
    BenchmarkValue bench{initial,
                         run["start_mode"] == "appreciated" ? initial / (1 + gain) : initial};
    Json te = nullptr, pre = nullptr, post = nullptr;
    std::vector<std::string> warnings;
    if (auto text = limit_warning(benchmark_weights(ds, first), cfg); !text.empty())
        warnings.push_back(text);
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
            benchmark_step(bench, ds, ledger, t);
        }
        bool liquidate = t == last && run["liquidate_at_end"].get<bool>();
        bool rebal = (t - first) % frequency == 0 && !liquidate;
        if (rebal)
            rebalance(ds, cfg, ledger, res, t, t == first, m, tie_breaker, warnings);
        max_loss = std::max(max_loss, ledger.counters.net_loss());
        if (liquidate) {
            res.equity.push_back(equity_row(ledger, bench, t, false));
            pre = compute_metrics(res, ledger.counters, initial, max_loss);
            res.equity.pop_back();
            auto tr = execute(ledger, t, ledger.nav(t), Vec(ds.n(), 0), true);
            res.trades.insert(res.trades.end(), tr.trades.begin(), tr.trades.end());
            bench.liquidate(ledger, t);
            max_loss = std::max(max_loss, ledger.counters.net_loss());
        }
        if (rebal || liquidate)
            res.tax.push_back(tax_row(ledger, t, previous, initial));
        res.equity.push_back(equity_row(ledger, bench, t, rebal));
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
    res.summary = run_summary(ds.n(), ds.meta, cfg, res, pre, post, m, te, warnings, elapsed);
    res.summary["solver_backend"] = "osqp-native";
    return res;
}
} // namespace talsopt
