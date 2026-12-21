// Monthly simulation on a changing stock list, with the same optimizer and tax-lot accounting.
//
// Each step: trade at the close of a rebalance date using only what was known then, then apply
// what happened until the next date (interest, borrow fees, dividends, spin-offs, mergers,
// delistings).
#include "talsopt/dates.hpp"
#include "talsopt/monthly.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <numeric>
#include <optional>
#include <stdexcept>
namespace talsopt {
static constexpr double kPeriodsPerYear = 12;
static constexpr int kRecalibrateMonths = 12; // how often the tilt is reset to the target
// A share ratio is used only if ratio x new price is within this range of the stated value.
static constexpr double kRatioLow = .5, kRatioHigh = 2;

struct PeriodItem {
    int day, order, asset;
    const MonthlyEvent* event; // null when the stock leaves
};
using PeriodEvents = std::vector<std::vector<PeriodItem>>;
// What happens in each period, in date order: other cash, then distributions, then exits.
static PeriodEvents period_events(const MonthlyData& data) {
    PeriodEvents out(data.T());
    for (auto& [key, items] : data.events)
        for (auto& item : items)
            out[key.first].push_back(
                {item.day, item.event == "other_cash" ? 0 : 1, key.second, &item});
    for (auto& [key, type] : data.exit_type)
        out[key.first].push_back({data.exit_day.at(key), 2, key.second, nullptr});
    for (auto& items : out)
        std::stable_sort(items.begin(), items.end(), [](const PeriodItem& a, const PeriodItem& b) {
            return std::tie(a.day, a.order, a.asset) < std::tie(b.day, b.order, b.asset);
        });
    return out;
}
// The received security, if it has a price and the share ratio agrees with the value.
static int receivable(const MonthlyData& data, int p, int received, double ratio, double value) {
    if (received < 0 || ratio <= 0 || value <= 0)
        return -1;
    int t = p + 1;
    if (!((t < data.T() && data.listed[data.at(t, received)]) ||
          data.has_return[data.at(p, received)]))
        return -1;
    double check = ratio * data.close[static_cast<std::size_t>(t) * data.n() + received] / value;
    return kRatioLow <= check && check <= kRatioHigh ? received : -1;
}
// Apply everything between rebalance date p and the next one.
static void advance(const MonthlyData& data, const Config& cfg, Ledger& ledger, int p,
                    const PeriodEvents& events, std::vector<ActionRow>& actions) {
    const auto& view = ledger.ds;
    int N = data.n(), t = p + 1, end_day = view.dates[t];
    double years = (end_day - view.dates[p]) / 365.0;
    const auto& costs = cfg["costs"];
    double rate = data.cash_return[p];
    double spread = ledger.cash < 0 ? costs["financing_spread_annual"].get<double>() * years : 0.0;
    ledger.cash += ledger.cash * (rate + spread);
    ledger.tax_account *= 1 + rate;

    auto positions = ledger.positions();
    bool asset_fee = costs["borrow_source"] == "asset";
    double flat_fee = costs["borrow_cost_annual"], borrow = 0;
    auto close = [&](int row, int i) { return data.close[static_cast<std::size_t>(row) * N + i]; };
    for (int i = 0; i < N; ++i)
        borrow += (asset_fee ? data.borrow_fee[data.at(p, i)] : flat_fee) *
                  std::max(-positions[i], 0.0) * close(p, i);
    borrow *= years;
    ledger.cash -= borrow;
    ledger.counters.borrow_cost += borrow;
    // Dividends and returns of capital go to whoever held the stock when the period began.
    Vec paid(N);
    for (int i = 0; i < N; ++i)
        paid[i] = positions[i] * data.dividend[data.at(p, i)];
    ledger.receive_dividends(paid, end_day);
    for (int i = 0; i < N; ++i)
        if (positions[i] != 0 && data.return_of_capital[data.at(p, i)] > 0)
            reduce_basis(ledger, i, data.return_of_capital[data.at(p, i)], end_day);

    auto note = [&](int day, int asset, const std::string& event, const std::string& treatment,
                    double shares, double value) {
        actions.push_back({day, data.asset_ids[asset], event, treatment, shares, value});
    };
    Vec distributed(N, 0.0);
    for (auto& [day, order, asset, item] : events[p]) {
        double held = ledger.book.position_shares(asset);
        if (std::abs(held) <= 1e-10)
            continue;
        if (!item) { // the stock leaves: merger, delisting or end of its prices
            double price = data.end_value[data.at(p, asset)];
            int received = -1;
            double ratio = 0, cash = 0, stock = 0;
            auto terms = data.merger_terms.find({asset, day});
            if (terms != data.merger_terms.end()) {
                const auto& x = terms->second;
                received = receivable(data, p, x.new_asset, x.ratio, x.value);
                ratio = x.ratio;
                cash = x.cash;
                stock = x.value;
            }
            auto treatment = merger(ledger, asset, received, ratio, cash, stock, price, t, day);
            note(day, asset, data.exit_type.at({p, asset}), treatment, held, price);
        } else if (item->event == "other_cash") {
            std::string treatment;
            if (item->tax_code == "N" || item->tax_code == "R") {
                reduce_basis(ledger, asset, item->cash, day);
                treatment = "lowers_basis";
            } else if (item->tax_code == "C") {
                capital_gain_distribution(ledger, asset, item->cash, day);
                treatment = "capital_gain";
            } else {
                cash_with_stock_kept(ledger, asset, item->cash, close(t, asset), day);
                treatment = "gain_up_to_cash";
            }
            note(day, asset, item->event, treatment, held, item->cash);
        } else {
            // No distributed value in the returns file: an exchange offer the holder did not
            // take.
            if (!data.exit_type.contains({p, asset}) &&
                !(data.distributed_value[data.at(p, asset)] > 0))
                continue;
            int child = receivable(data, p, item->new_asset, item->ratio, item->value);
            spin_off(ledger, asset, child, item->ratio, item->cost_share, item->value, day);
            distributed[asset] += item->value;
            note(day, asset, item->event, child >= 0 ? "shares" : "cash", held, item->value);
        }
    }
    // Value the returns file shows as received but that has no event line: take it as cash.
    for (int i = 0; i < N; ++i) {
        double value = data.distributed_value[data.at(p, i)];
        if (positions[i] == 0 || !(value > 0))
            continue;
        double missing = value - distributed[i], held = ledger.book.position_shares(i);
        if (missing > 1e-6 && std::abs(held) > 1e-10) {
            cash_with_stock_kept(ledger, i, missing, close(t, i), end_day);
            note(end_day, i, "other_distribution", "gain_up_to_cash", held, missing);
        }
    }
    if (t < data.T()) { // a holding with no price row on the next date is sold at its last value
        auto now = ledger.positions();
        for (int i = 0; i < N; ++i)
            if (now[i] != 0 && !data.listed[data.at(t, i)]) {
                double held = ledger.book.position_shares(i);
                ledger.close_position(i, std::abs(held), t);
                note(end_day, i, "no_price", "sold", held, close(t, i));
            }
    }
}
// Index members at their weights: same prices and dividend tax as the portfolio.
static void benchmark_step(const MonthlyData& data, const Ledger& ledger, BenchmarkValue& bench,
                           int p) {
    double yield = 0, total = 0;
    for (int i = 0; i < data.n(); ++i) {
        auto j = data.at(p, i);
        yield += data.weight[j] * (data.dividend[j] / data.close[j]);
        total += data.weight[j] * data.total_return[j];
    }
    double dividends = bench.value * yield;
    bench.tax += bench.tax * data.cash_return[p] - dividends * ledger.rates(p).div;
    bench.basis += dividends;
    bench.value *= 1 + total;
}
static double sample_sd(const Vec& x) {
    double mean = std::accumulate(x.begin(), x.end(), 0.0) / x.size(), squares = 0;
    for (double v : x)
        squares += (v - mean) * (v - mean);
    return std::sqrt(squares / (x.size() - 1));
}
static Json risk_summary(const std::vector<RiskRow>& rows, const Vec& official,
                         const Vec& constituent) {
    Json out = Json::object();
    if (rows.size() > 1) {
        Vec predicted, active, z;
        for (auto& r : rows) {
            predicted.push_back(r.predicted_te);
            active.push_back(r.active_return);
            z.push_back(r.standardized);
        }
        out["months"] = rows.size();
        out["predicted_te_mean"] =
            std::accumulate(predicted.begin(), predicted.end(), 0.0) / predicted.size();
        out["realized_te_of_holdings"] = sample_sd(active) * std::sqrt(kPeriodsPerYear);
        // 1 means the risk model's size is right; above 1 it promised too little risk.
        out["bias_statistic"] = sample_sd(z);
    }
    if (official.size() > 1) {
        Vec gap(official.size());
        for (std::size_t j = 0; j < gap.size(); ++j)
            gap[j] = constituent[j] - official[j];
        out["benchmark_minus_official_index_te"] = sample_sd(gap) * std::sqrt(kPeriodsPerYear);
    }
    return out;
}
static std::pair<int, int> date_range(const MonthlyData& data, const Config& cfg) {
    const auto& run = cfg["run"];
    int first = 0, stop = data.T(); // by default up to the end of the last period
    if (!run["start_date"].is_null())
        first = static_cast<int>(std::lower_bound(data.dates.begin(), data.dates.end(),
                                                  days_from_iso(run["start_date"])) -
                                 data.dates.begin());
    if (!run["end_date"].is_null())
        stop = static_cast<int>(std::upper_bound(data.dates.begin(), data.dates.end(),
                                                 days_from_iso(run["end_date"])) -
                                data.dates.begin()) -
               1;
    if (stop <= first)
        throw std::runtime_error(
            "Backtest needs at least one month between start_date and end_date");
    return {first, stop};
}
MonthlyResult run_monthly_backtest(const MonthlyData& data, const Config& partial,
                                   ProgressFn progress, double tie_breaker) {
    auto clock = std::chrono::steady_clock::now();
    const auto cfg = resolve_config(partial);
    const auto& run = cfg["run"];
    std::string mode = run["start_mode"];
    if (mode == "file")
        throw std::runtime_error("Monthly data supports the cash and appreciated starts only");
    auto [first, stop] = date_range(data, cfg);
    int N = data.n();
    double initial = run["initial_nav"], gain = run["embedded_gain"];
    std::map<int, std::array<double, 3>> schedule;
    if (!cfg["tax"]["schedule_file"].is_null()) {
        if (data.directory.empty())
            throw std::runtime_error("Tax schedule requires a dataset folder");
        schedule = read_tax_schedule(data.directory /
                                     cfg["tax"]["schedule_file"].get<std::string>());
    }
    // The part of a dataset that the ledger and the trade code read.
    Dataset view;
    view.asset_ids = data.asset_ids;
    view.dates = data.dates;
    view.dates.push_back(data.end_dates.back()); // every rebalance date plus the final period end
    view.close = data.close;
    view.borrow_fee_annual.assign(N, 0.0);
    view.tax_schedule = schedule;
    view.meta = data.meta;
    Ledger ledger(view, cfg, schedule);
    if (mode == "appreciated") {
        int day = view.dates[first] - 800;
        for (int i = 0; i < N; ++i) {
            double w = data.weight[data.at(first, i)];
            if (w <= 0)
                continue;
            double price = view.px(first, i);
            ledger.book.add({i, initial * w / price, false, price / (1 + gain), day, day, 0});
        }
        ledger.cash = 0;
    }
    BenchmarkValue bench{initial, mode == "appreciated" ? initial / (1 + gain) : initial};
    FactorRiskModel model(data);
    auto events = period_events(data);
    int every = months_between_rebalances(cfg);

    double multiplier = cfg["tilt"]["strength"];
    Vec te_values, multipliers;
    std::vector<std::string> warnings;
    Vec held_weights;
    for (int i = 0; i < N; ++i)
        if (data.weight[data.at(first, i)] > 0)
            held_weights.push_back(data.weight[data.at(first, i)]);
    if (auto text = limit_warning(held_weights, cfg); !text.empty())
        warnings.push_back(text);
    MonthlyResult result;
    auto& res = result.run;
    Vec official, constituent;
    std::array<double, 7> previous{};
    Json pre = nullptr, post = nullptr;
    double max_loss = 0;
    std::optional<int> calibrated_on;
    std::optional<TradeCosts> costs;
    bool targeted = cfg["tilt"]["mode"] == "te_target";
    if (targeted)
        multiplier = 1.0;

    for (int t = first; t <= stop; ++t) {
        if (t > first) {
            advance(data, cfg, ledger, t - 1, events, result.actions);
            benchmark_step(data, ledger, bench, t - 1);
        }
        bool final = t == stop, liquidate = final && run["liquidate_at_end"].get<bool>();
        bool rebalance = !final && (t - first) % every == 0;
        if (rebalance) {
            int day = view.dates[t];
            auto date = iso_from_days(day);
            if (targeted && (!calibrated_on || t - *calibrated_on >= kRecalibrateMonths)) {
                auto c = calibrate_monthly(data, model, cfg, view, schedule, t, multiplier);
                multiplier = c.multiplier;
                calibrated_on = t;
                multipliers.push_back(c.multiplier);
                te_values.push_back(c.te);
                if (!c.warning.empty())
                    warnings.push_back(date + ": " + c.warning);
            }
            double nav = ledger.nav(t);
            if (nav <= 0)
                throw std::runtime_error("NAV is nonpositive");
            bool from_cash = t == first && mode == "cash";
            auto inputs = build_monthly_inputs(data, model, cfg, ledger, t, nav, multiplier,
                                               from_cash, tie_breaker);
            const auto& q = inputs.q;
            const auto& universe = inputs.universe;
            auto r = optimize_rebalance(q, cfg);
            if (!r.warning.empty())
                warnings.push_back(date + ": " + r.warning);
            for (double x : r.w)
                if (!std::isfinite(x))
                    throw std::runtime_error("Optimizer returned invalid weights");
            Vec target(N, 0.0);
            costs = TradeCosts{Vec(N, 0.0), Vec(N, 0.0)};
            for (int j = 0; j < q.n; ++j) {
                target[universe[j]] = r.w[j];
                costs->linear[universe[j]] = inputs.kappa[j];
                costs->impact[universe[j]] = inputs.impact[j];
            }
            auto executed = execute(ledger, t, nav, target, false, &*costs);
            res.trades.insert(res.trades.end(), executed.trades.begin(), executed.trades.end());
            const auto& w_all = executed.weights;
            Vec w(q.n);
            for (int j = 0; j < q.n; ++j) {
                w[j] = w_all[universe[j]];
                if (std::abs(q.w0[j]) > 1e-9 || std::abs(w[j]) > 1e-9)
                    res.weights.push_back(
                        {day, data.asset_ids[universe[j]], q.w0[j], w[j], q.wb[j]});
            }
            double te = tracking_error(q, w);
            log_rebalance(res, warnings, day, q, r, w, executed.cost, te);
            // Risk check: what these holdings then did against the index over the next month.
            double index_return = 0, held = 0, invested = 0;
            for (int i = 0; i < N; ++i) {
                double x = data.total_return[data.at(t, i)];
                index_return += data.weight[data.at(t, i)] * x;
                held += w_all[i] * x;
                invested += w_all[i];
            }
            double active = held + (1 - invested) * data.cash_return[t] - index_return;
            if (te > 0)
                result.risk.push_back(
                    {day, te, active, active / (te / std::sqrt(kPeriodsPerYear))});
            official.push_back(data.bench_total[t]);
            constituent.push_back(index_return);
        }
        max_loss = std::max(max_loss, ledger.counters.net_loss());
        if (liquidate) {
            res.equity.push_back(equity_row(ledger, bench, t, false));
            pre = compute_metrics(res, ledger.counters, initial, max_loss, kPeriodsPerYear);
            res.equity.pop_back();
            TradeCosts zero{Vec(N, 0.0), Vec(N, 0.0)};
            auto sold = execute(ledger, t, ledger.nav(t), Vec(N, 0.0), true,
                                costs ? &*costs : &zero);
            res.trades.insert(res.trades.end(), sold.trades.begin(), sold.trades.end());
            bench.liquidate(ledger, t);
            max_loss = std::max(max_loss, ledger.counters.net_loss());
        }
        if (rebalance || final)
            res.tax.push_back(tax_row(ledger, t, previous, initial));
        res.equity.push_back(equity_row(ledger, bench, t, rebalance));
        if (progress)
            progress(double(t - first + 1) / (stop - first + 1),
                     "Month " + std::to_string(t - first + 1) + "/" +
                         std::to_string(stop - first + 1));
    }
    auto last = compute_metrics(res, ledger.counters, initial, max_loss, kPeriodsPerYear);
    if (pre.is_null())
        pre = last;
    else
        post = last;
    auto mean = [](const Vec& v) { return std::accumulate(v.begin(), v.end(), 0.0) / v.size(); };
    double elapsed =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - clock).count();
    res.summary = run_summary(N, data.meta, cfg, res, pre, post,
                              multipliers.empty() ? multiplier : mean(multipliers),
                              te_values.empty() ? Json(nullptr) : Json(mean(te_values)), warnings,
                              elapsed);
    auto& summary = res.summary;
    summary["solver_backend"] = "osqp-native";
    summary["counts"]["turnover_limit_lifted"] =
        std::count_if(warnings.begin(), warnings.end(), [](const std::string& w) {
            return w.find(kTurnoverLifted) != std::string::npos;
        });
    summary["risk_model_check"] = risk_summary(result.risk, official, constituent);
    Json actions = Json::object();
    for (auto& a : result.actions)
        actions[a.treatment] = actions.value(a.treatment, 0) + 1;
    summary["corporate_actions"] = actions;
    return result;
}
void write_monthly_run(const MonthlyResult& result, const std::filesystem::path& out) {
    write_run(result.run, out);
    Json actions = Json::array(), risk = Json::array();
    for (auto& a : result.actions)
        actions.push_back(Json::array({iso_from_days(a.date), a.asset_id, a.event, a.treatment,
                                       a.shares, a.value_per_share}));
    for (auto& r : result.risk)
        risk.push_back(
            Json::array({iso_from_days(r.date), r.predicted_te, r.active_return, r.standardized}));
    write_table(out / "corporate_actions.csv",
                {"date", "asset_id", "event", "treatment", "shares", "value_per_share"}, actions);
    write_table(out / "risk_check.csv", {"date", "predicted_te", "active_return", "standardized"},
                risk);
}
} // namespace talsopt
