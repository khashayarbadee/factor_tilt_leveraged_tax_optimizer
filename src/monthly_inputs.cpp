// Optimizer inputs for a monthly rebalance, and the tilt that reaches a tracking-error target.
#include "talsopt/book.hpp"
#include "talsopt/monthly.hpp"
#include <algorithm>
#include <cmath>
#include <optional>
#include <set>
#include <stdexcept>
namespace talsopt {
static constexpr double kPeriodsPerYear = 12;
static constexpr double kCalibrationTol = .001; // tracking error, in decimals

int months_between_rebalances(const Config& cfg) {
    double months = cfg["run"]["rebalance_days"].get<double>() / 21;
    return std::max(1, static_cast<int>(std::nearbyint(months)));
}
Vec composite_signal(const MonthlyData& data, const Config& cfg, int t) {
    // Weighted factor score, standardized over the members. Zero for everyone else.
    const auto& weights = cfg["signal"]["factor_weights"];
    std::set<std::string> unknown;
    for (auto& [name, value] : weights.items())
        if (std::find(data.signal_names.begin(), data.signal_names.end(), name) ==
            data.signal_names.end())
            unknown.insert(name);
    if (!unknown.empty()) {
        std::string text = "Unknown signals: [";
        for (auto& name : unknown)
            text += (text.back() == '[' ? "'" : ", '") + name + "'";
        throw std::runtime_error(text + "]");
    }
    std::vector<std::string> names;
    Vec vector;
    double total = 0;
    for (auto& [name, value] : weights.items())
        if (value.get<double>() > 0) {
            names.push_back(name);
            vector.push_back(value.get<double>());
            total += value.get<double>();
        }
    int N = data.n(), K = static_cast<int>(names.size());
    Vec out(N, 0.0);
    if (names.empty())
        return out;
    auto scores = style_scores(data, t, names, cfg["signal"]["winsor"].get<double>());
    Vec combined(N, 0.0);
    double sum = 0, count = 0;
    for (int i = 0; i < N; ++i) {
        for (int k = 0; k < K; ++k)
            combined[i] += scores[static_cast<std::size_t>(i) * K + k] * vector[k];
        combined[i] /= total;
        if (data.member[data.at(t, i)]) {
            sum += combined[i];
            ++count;
        }
    }
    double mean = sum / count, squares = 0;
    for (int i = 0; i < N; ++i)
        if (data.member[data.at(t, i)])
            squares += (combined[i] - mean) * (combined[i] - mean);
    double sd = std::sqrt(squares / count);
    if (sd > 1e-12)
        for (int i = 0; i < N; ++i)
            if (data.member[data.at(t, i)])
                out[i] = (combined[i] - mean) / sd;
    return out;
}
MonthlyInputs build_monthly_inputs(const MonthlyData& data, const FactorRiskModel& model,
                                   const Config& cfg, const Ledger& ledger, int t, double nav,
                                   double multiplier, bool from_cash, double tie_breaker) {
    const auto &e = cfg["exposure"], &tax = cfg["tax"], &cost = cfg["costs"];
    auto positions = ledger.positions();
    MonthlyInputs out;
    for (int i = 0; i < data.n(); ++i) {
        auto j = data.at(t, i);
        if ((data.member[j] && data.tradeable[j]) || positions[i] != 0)
            out.universe.push_back(i);
    }
    const auto& universe = out.universe;
    int n = static_cast<int>(universe.size());
    int day = ledger.ds.dates[t];
    auto risk = model.for_optimizer(t, universe);
    auto signal = composite_signal(data, cfg, t);
    auto& q = out.q;
    q.n = n;
    q.k = 1 + model.k();
    q.X = std::move(risk.X);
    q.sigma = std::move(risk.variances);
    q.delta = months_between_rebalances(cfg) / kPeriodsPerYear;
    q.gamma = cfg["risk"]["aversion"];
    q.gamma_tax = tax["aversion"];
    q.eps = tie_breaker;
    q.long_max = e["long_max"];
    q.short_max = e["short_max"];
    q.net_min = e["net_min"];
    q.net_max = e["net_max"];
    q.beta_tol = e["beta_tol"];
    q.sector_active_max = e["sector_active_max"];
    q.fin_spread = cost["financing_spread_annual"];
    if (!from_cash)
        q.turnover_max = e["turnover_max"].get<double>();
    double ic = cfg["tilt"]["ic"], spread_mult = cost["spread_mult"],
           commission = cost["commission_bps"], impact = cost["impact_coeff"],
           max_long = e["max_pos_long"], max_short = e["max_pos_short"],
           participation = e["participation_max"];
    bool asset_borrow = cost["borrow_source"] == "asset";
    double flat_borrow = cost["borrow_cost_annual"];
    auto investor = tax["investor_type"].get<std::string>();
    auto rates = ledger.rates(t);
    double st_net = ledger.short_term_net(day);
    int K = q.k;
    for (int j = 0; j < n; ++j) {
        int i = universe[j];
        auto at = data.at(t, i);
        double price = data.close[static_cast<std::size_t>(t) * data.n() + i];
        double w0 = positions[i] * price / nav, wb = data.weight[at], adv = data.adv_usd[at];
        double specific = risk.specific[j];
        q.wb.push_back(wb);
        q.w0.push_back(w0);
        q.sig.push_back(w0 > 0 ? 1 : (w0 < 0 ? -1 : 0));
        q.D.push_back(specific * specific);
        q.alpha.push_back(multiplier * ic * specific * signal[i]);
        out.kappa.push_back((spread_mult * data.half_spread_bps[at] + commission) / 10000);
        double total = 0;
        for (int c = 0; c < K; ++c)
            total += q.X[static_cast<std::size_t>(j) * K + c] *
                     q.X[static_cast<std::size_t>(j) * K + c] * q.sigma[c];
        total += specific * specific;
        out.impact.push_back(impact * std::sqrt(total) / std::sqrt(252.0) * nav / adv);
        q.f.push_back(asset_borrow ? data.borrow_fee[at] : flat_borrow);
        auto flags = optimizer_flags(ledger, i, day);
        // Stocks that left the index, or were received in a merger, may be kept but not
        // increased.
        q.block_add.push_back(flags.block_add || !data.member[at] || !data.tradeable[at]);
        q.block_open_long.push_back(flags.block_open_long);
        q.block_open_short.push_back(flags.block_open_short);
        for (auto& lot : ledger.book.lots(i)) {
            q.lot_asset.push_back(j);
            q.lot_v.push_back(lot.shares * price / nav);
            q.lot_T.push_back(
                lot_tax_rate(lot, price, day, rates, investor, flags.lookback, st_net));
        }
        q.Ul.push_back(std::max(std::max(max_long, 1.5 * wb), w0));
        q.Us.push_back(std::max(max_short, -w0));
        q.cap.push_back(data.tradeable[at] ? participation * adv / nav : 0.0);
        q.sector.push_back(data.sector[at]);
    }
    q.kappa = out.kappa;
    q.q = out.impact;
    if (e["book_rule"] == "required") {
        auto sides = book_sides(q.w0, q.alpha, q.Ul, q.Us, q.cap, q.long_max, q.short_max,
                                q.block_open_long, q.block_open_short, q.block_add);
        q.block_open_long = std::move(sides.block_long);
        q.block_open_short = std::move(sides.block_short);
        q.exit_names = std::move(sides.exit_names);
        q.long_min = q.long_max;
        q.short_min = q.short_max;
    }
    return out;
}
MonthlyCalibration calibrate_monthly(const MonthlyData& data, const FactorRiskModel& model,
                                     const Config& cfg, const Dataset& view,
                                     const std::map<int, std::array<double, 3>>& schedule, int t,
                                     double start) {
    // Tilt multiplier whose cost-free, tax-free portfolio on date t has the target risk.
    Config flat = cfg;
    flat["run"]["start_mode"] = "cash";
    Ledger empty(view, flat, schedule);
    double nav = flat["run"]["initial_nav"];
    auto q = build_monthly_inputs(data, model, flat, empty, t, nav, 1.0, true, 0.0).q;
    q.gamma_tax = 0;
    q.kappa = q.q = q.f = Vec(q.n, 0.0);
    q.fin_spread = 0;
    const Vec base = q.alpha;
    const Ints signs(q.n, 0);
    double target = cfg["tilt"]["te_target"], eps = cfg["solver"]["eps"];
    int max_iter = cfg["solver"]["max_iter"];
    auto evaluate = [&](double m) -> std::optional<double> {
        for (int i = 0; i < q.n; ++i)
            q.alpha[i] = base[i] * m;
        auto r = solve_qp(q, signs, eps, max_iter);
        if (!r.ok())
            return std::nullopt;
        return tracking_error(q, r.w);
    };
    const std::string infeasible = "Tilt calibration is infeasible under current constraints",
                      unreachable = "Target tracking error is unreachable under exposure limits";
    double hi = start > 0 ? start : 1.0;
    auto te_hi = evaluate(hi);
    for (int step = 0; step < 12 && !te_hi; ++step) {
        hi /= 2; // the carried-over multiplier may be too strong for the solver on this date
        te_hi = evaluate(hi);
    }
    if (!te_hi)
        throw std::runtime_error(infeasible);
    double lo = 0;
    std::optional<double> te_lo;
    for (int step = 0; step < 8; ++step) {
        if (*te_hi >= target - kCalibrationTol)
            break;
        lo = hi;
        te_lo = te_hi;
        hi *= 2;
        te_hi = evaluate(hi);
        if (!te_hi) // a much stronger tilt cannot be solved either: this risk is out of reach
            return {lo, *te_lo, unreachable};
    }
    if (*te_hi < target - kCalibrationTol)
        return {hi, *te_hi, unreachable};
    if (std::abs(*te_hi - target) <= kCalibrationTol)
        return {hi, *te_hi, {}};
    if (!te_lo) {
        te_lo = evaluate(0.0);
        if (!te_lo)
            throw std::runtime_error(infeasible);
        if (target <= *te_lo + kCalibrationTol)
            return {0.0, *te_lo,
                    target < *te_lo - kCalibrationTol
                        ? "Target is below minimum feasible tracking error"
                        : ""};
    }
    // Regula falsi; halving the stale end (Illinois rule) stops it from sticking.
    double gap_lo = *te_lo - target, gap_hi = *te_hi - target, m = hi, te = *te_hi;
    int side = 0;
    for (int step = 0; step < 25; ++step) {
        m = lo - gap_lo * (hi - lo) / (gap_hi - gap_lo);
        auto value = evaluate(m);
        if (!value)
            throw std::runtime_error(infeasible);
        te = *value;
        if (std::abs(te - target) <= kCalibrationTol)
            break;
        if (te < target) {
            lo = m;
            gap_lo = te - target;
            if (side == -1)
                gap_hi /= 2;
            side = -1;
        } else {
            hi = m;
            gap_hi = te - target;
            if (side == 1)
                gap_lo /= 2;
            side = 1;
        }
    }
    return {m, te, {}};
}
} // namespace talsopt
