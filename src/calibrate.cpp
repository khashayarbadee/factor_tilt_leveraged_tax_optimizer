#include "talsopt/backtest.hpp"
#include <cmath>
#include <stdexcept>
namespace talsopt {
Calibration calibrate_tilt(const Dataset& ds, const Config& cfg, int t) {
    Config flat = cfg;
    flat["run"]["start_mode"] = "cash";
    Ledger ledger(ds, flat, t);
    double nav = cfg["run"]["initial_nav"];
    auto q = build_qp_inputs(ds, flat, ledger, t, nav, alpha_vector(ds, cfg, t, 1), true, 0);
    q.gamma_tax = 0;
    q.kappa = q.q = q.f = Vec(ds.n(), 0);
    q.fin_spread = 0;
    q.te_limit.reset(); // the ideal portfolio has no risk limit: it would hide the tilt's strength
    Vec base = q.alpha;
    Ints signs(ds.n(), 0);
    double target = cfg["tilt"]["te_target"];
    auto evaluate = [&](double m) {
        for (int i = 0; i < q.n; ++i)
            q.alpha[i] = base[i] * m;
        auto r = solve_qp(q, signs, cfg["solver"]["eps"], cfg["solver"]["max_iter"]);
        if (!r.ok())
            throw std::runtime_error("Tilt calibration is infeasible under current constraints");
        return tracking_error(q, r.w);
    };
    double lo = 0, hi = 1, te_lo = evaluate(lo), te_hi = evaluate(hi);
    if (target <= te_lo + 1e-4)
        return {lo, te_lo,
                target < te_lo - 1e-4 ? "Target is below minimum feasible tracking error" : ""};
    for (int step = 0; step < 8 && te_hi < target; ++step) {
        hi *= 2;
        te_hi = evaluate(hi);
    }
    if (te_hi < target)
        return {hi, te_hi, "Target tracking error is unreachable under exposure limits"};
    double m = 0, te = 0;
    for (int step = 0; step < 30; ++step) {
        m = (lo + hi) / 2;
        te = evaluate(m);
        if (std::abs(te - target) <= 1e-4)
            break;
        if (te < target)
            lo = m;
        else
            hi = m;
    }
    return {m, te, {}};
}
} // namespace talsopt
