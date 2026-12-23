#include "talsopt/model.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>
namespace talsopt {
double dot(const Vec& a, const Vec& b) {
    return std::inner_product(a.begin(), a.end(), b.begin(), 0.0);
}
Vec standardize(Vec v) {
    double mean = std::accumulate(v.begin(), v.end(), 0.0) / v.size();
    for (auto& x : v)
        x -= mean;
    double sd = std::sqrt(dot(v, v) / v.size());
    for (auto& x : v)
        x = sd < 1e-12 ? 0 : x / sd;
    return v;
}
Vec benchmark_weights(const Dataset& ds, int t) {
    Vec w(ds.n());
    for (int i = 0; i < ds.n(); ++i)
        w[i] = ds.shares_out[i] * ds.px(t, i);
    double total = std::accumulate(w.begin(), w.end(), 0.0);
    for (auto& x : w)
        x /= total;
    return w;
}
Vec composite_score(const Dataset& ds, const Config& cfg, int t) {
    const auto& weights = cfg["signal"]["factor_weights"];
    for (auto& [key, value] : weights.items()) {
        if (std::find(ds.signal_names.begin(), ds.signal_names.end(), key) == ds.signal_names.end())
            throw std::runtime_error("Unknown signal: " + key);
    }
    auto row = std::upper_bound(ds.signal_dates.begin(), ds.signal_dates.end(), ds.dates[t]) -
               ds.signal_dates.begin() - 1;
    double winsor = cfg["signal"]["winsor"], total = 0;
    Vec score(ds.n());
    for (int f = 0; f < ds.F(); ++f) {
        double weight = weights.value(ds.signal_names[f], 0.0);
        total += weight;
        Vec z(ds.n());
        for (int i = 0; i < ds.n(); ++i)
            z[i] = std::clamp(ds.signals[(row * ds.n() + i) * ds.F() + f], -winsor, winsor);
        z = standardize(std::move(z));
        for (int i = 0; i < ds.n(); ++i)
            score[i] += weight * z[i];
    }
    if (total > 0)
        for (auto& x : score)
            x /= total;
    return standardize(score);
}
Vec alpha_vector(const Dataset& ds, const Config& cfg, int t, double m) {
    auto score = composite_score(ds, cfg, t);
    double ic = cfg["tilt"]["ic"];
    for (int i = 0; i < ds.n(); ++i)
        score[i] *= m * ic * ds.idio_vol[i];
    return score;
}
double active_variance(const Dataset& ds, const Vec& wa) {
    double result = 0;
    for (int r = 0; r < ds.k(); ++r) {
        double y = 0;
        for (int i = 0; i < ds.n(); ++i)
            y += wa[i] * ds.X[i * ds.k() + r];
        result += ds.factor_var[r] * y * y;
    }
    for (int i = 0; i < ds.n(); ++i)
        result += ds.idio_vol[i] * ds.idio_vol[i] * wa[i] * wa[i];
    return result;
}
double tracking_error(const Dataset& ds, const Vec& w, const Vec& wb) {
    Vec active(ds.n());
    for (int i = 0; i < ds.n(); ++i)
        active[i] = w[i] - wb[i];
    return std::sqrt(std::max(0., active_variance(ds, active)));
}
Vec kappa_vector(const Dataset& ds, const Config& cfg) {
    Vec v(ds.n());
    double spread = cfg["costs"]["spread_mult"], commission = cfg["costs"]["commission_bps"],
           lowest = cfg["costs"]["min_cost_bps"];
    for (int i = 0; i < ds.n(); ++i)
        v[i] = std::max(spread * ds.half_spread_bps[i] + commission, lowest) / 10000;
    return v;
}
Vec impact_q(const Dataset& ds, const Config& cfg, double nav, int t) {
    Vec q(ds.n());
    double b = cfg["costs"]["impact_coeff"];
    for (int i = 0; i < ds.n(); ++i) {
        double var = ds.idio_vol[i] * ds.idio_vol[i];
        for (int r = 0; r < ds.k(); ++r)
            var += ds.X[i * ds.k() + r] * ds.X[i * ds.k() + r] * ds.factor_var[r];
        q[i] = b * std::sqrt(var / 252) * nav / ds.adv(t, i);
    }
    return q;
}
Vec borrow_vector(const Dataset& ds, const Config& cfg) {
    return cfg["costs"]["borrow_source"] == "asset"
               ? ds.borrow_fee_annual
               : Vec(ds.n(), cfg["costs"]["borrow_cost_annual"].get<double>());
}
} // namespace talsopt
