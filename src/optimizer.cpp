#include "talsopt/qp.hpp"
#include <algorithm>
#include <cmath>
namespace talsopt {
// Stage 2 restricts stage 1, so its objective cannot truly be lower. Allow for solver rounding.
static constexpr double kBoundTol = 1e-7;
bool breaks_bound(double second, double first) {
    return second < first - kBoundTol * std::max(1., std::abs(first));
}
// Join warnings with "; " like the Python sister project.
static void add_warning(std::string& warning, const std::string& text) {
    warning = warning.empty() ? text : warning + "; " + text;
}
static Ints guess(const QpInputs& q, const QpResult& first) {
    Vec closed(q.n, 0);
    Ints signs(q.n, 0);
    for (int j = 0; j < static_cast<int>(q.lot_asset.size()); ++j) {
        int i = q.lot_asset[j];
        closed[i] += first.s[j];
        if (q.lot_T[j] < 0)
            signs[i] = 1;
    }
    for (int i = 0; i < q.n; ++i)
        if (signs[i])
            signs[i] = closed[i] > first.a[i] ? 1 : -1;
    return signs;
}
static RebalanceResult one_solve(const QpInputs& q, const Config& cfg) {
    double eps = cfg["solver"]["eps"];
    int max_iter = cfg["solver"]["max_iter"];
    auto solve = [&](const QpInputs& in, const Ints& signs) {
        return solve_qp(in, signs, eps, max_iter);
    };
    Ints signs(q.n, 0);
    if (q.gamma_tax == 0) {
        QpInputs compact = q;
        compact.lot_asset.clear();
        compact.lot_v.clear();
        compact.lot_T.clear();
        for (int i = 0; i < q.n; ++i)
            if (q.sig[i] != 0) {
                compact.lot_asset.push_back(i);
                compact.lot_v.push_back(std::abs(q.w0[i]));
                compact.lot_T.push_back(0);
            }
        auto r = solve(compact, signs);
        return {r.ok() ? "optimal" : "failed_hold",
                r.ok() ? r.w : q.w0,
                r.objective,
                std::nullopt,
                signs,
                r,
                q.gamma,
                r.solve_ms,
                0,
                {}};
    }
    if (!cfg["solver"]["two_stage"].get<bool>()) {
        for (int j = 0; j < static_cast<int>(q.lot_asset.size()); ++j)
            if (q.lot_T[j] < 0)
                signs[q.lot_asset[j]] = 1;
        auto r = solve(q, signs);
        return {r.ok() ? "optimal" : "failed_hold",
                r.ok() ? r.w : q.w0,
                std::nullopt,
                r.objective,
                signs,
                r,
                q.gamma,
                0,
                r.solve_ms,
                {}};
    }
    auto first = solve(q, signs);
    if (!first.ok())
        return {"failed_hold",
                q.w0,
                std::nullopt,
                std::nullopt,
                signs,
                first,
                q.gamma,
                first.solve_ms,
                0,
                {}};
    signs = guess(q, first);
    auto second = solve(q, signs);
    double ms2 = second.solve_ms;
    auto failed = [&] { return !second.ok() || breaks_bound(*second.objective, *first.objective); };
    if (failed()) {
        Vec closed(q.n, 0);
        for (int j = 0; j < static_cast<int>(q.lot_asset.size()); ++j)
            closed[q.lot_asset[j]] += first.s[j];
        for (int i = 0; i < q.n; ++i)
            if (std::abs(closed[i] - first.a[i]) <= 1e-4)
                signs[i] = 0;
        second = solve(q, signs);
        ms2 += second.solve_ms;
    }
    if (failed())
        return {"relaxed_fallback",
                first.w,
                first.objective,
                std::nullopt,
                signs,
                first,
                q.gamma,
                first.solve_ms,
                ms2,
                "Stage 2 failed or violated relaxation bound"};
    return {"optimal", second.w, first.objective, second.objective,
            signs,     second,   q.gamma,         first.solve_ms,
            ms2,       {}};
}
double holding_horizon(const Config& cfg, double period_years) {
    const auto& years = cfg["risk"]["horizon_years"];
    return years.is_null() ? period_years : years.get<double>();
}
std::optional<double> te_limit(const Config& cfg) {
    if (cfg["tilt"]["limit_te_at_target"].get<bool>())
        return cfg["tilt"]["te_target"].get<double>();
    const auto& limit = cfg["risk"]["te_limit"];
    return limit.is_null() ? std::nullopt : std::optional<double>(limit.get<double>());
}
RebalanceResult optimize_rebalance(const QpInputs& in, const Config& cfg) {
    auto q = in;
    auto r = one_solve(q, cfg);
    bool lifted = false;
    if (r.status == "failed_hold" && q.turnover_max) {
        // Holding would let a large book drift further every month until it could not return.
        auto free = q;
        free.turnover_max.reset();
        auto retry = one_solve(free, cfg);
        if (retry.status != "failed_hold") {
            retry.ms1 += r.ms1;
            retry.ms2 += r.ms2;
            q = std::move(free);
            r = std::move(retry);
            lifted = true;
        }
    }
    const auto& cap = cfg["risk"]["te_max"];
    if (!cap.is_null()) {
        double target = cap.get<double>() * (1 + 1e-6);
        for (int step = 0;
             step < 6 && tracking_error(q, r.w) > target && r.status != "failed_hold"; ++step) {
            q.gamma *= 1.5;
            auto next = one_solve(q, cfg);
            next.ms1 += r.ms1;
            next.ms2 += r.ms2;
            r = std::move(next);
        }
        if (tracking_error(q, r.w) > target)
            add_warning(r.warning, "tracking-error cap not reached");
    }
    if (lifted) // said on every path, so the lifted month is never silent
        add_warning(r.warning, kTurnoverLifted);
    return r;
}
} // namespace talsopt
