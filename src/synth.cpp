#include "talsopt/dataset.hpp"
#include "talsopt/dates.hpp"
#include "talsopt/rng.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace talsopt {
static std::array<int, 3> preset_dimensions(const std::string& name) {
    if (name == "tiny")
        return {8, 2, 252};
    if (name == "small")
        return {50, 5, 1260};
    if (name == "medium")
        return {200, 10, 2520};
    if (name == "large")
        return {500, 11, 2520};
    throw std::runtime_error("Unknown synthetic preset");
}
static Vec draw(int n, const auto& get) {
    Vec result(n);
    for (double& x : result)
        x = get();
    return result;
}
static void synthetic_days(Dataset& ds, Xoshiro256ss& rng, Vec previous, const Vec& yield,
                           const Vec& turnover, double ic) {
    const int n = ds.n(), S = ds.k() - 1;
    const std::array<double, 4> phi{.97, .80, .97, .95};
    const double root = std::sqrt(252.0);
    Vec z(static_cast<std::size_t>(n) * 4);
    for (int t = 0; t < ds.T(); ++t) {
        if (t % 21 == 0) {
            for (int f = 0; f < 4; ++f)
                for (int i = 0; i < n; ++i) {
                    double e = rng.normal();
                    auto& score = z[i * 4 + f];
                    score = t == 0 ? e : phi[f] * score + std::sqrt(1 - phi[f] * phi[f]) * e;
                }
            ds.signal_dates.push_back(ds.dates[t]);
            ds.signals.insert(ds.signals.end(), z.begin(), z.end());
        }
        double market = .07 / 252 + .16 / root * rng.normal();
        auto sectors = draw(S, [&] { return .08 / root * rng.normal(); });
        auto e = draw(n, [&] { return rng.normal(); });
        for (int i = 0; i < n; ++i) {
            double mu =
                ic * ds.idio_vol[i] *
                (.3 * z[i * 4] + .3 * z[i * 4 + 1] + .2 * z[i * 4 + 2] + .2 * z[i * 4 + 3]) / 252;
            double r = ds.X[i * ds.k()] * market + sectors[ds.sector[i]] +
                       ds.idio_vol[i] / root * e[i] + mu;
            double div = t % 63 == 62 ? yield[i] / 4 * previous[i] : 0;
            ds.adv_usd.push_back(turnover[i] * ds.shares_out[i] * previous[i]);
            ds.dividend.push_back(div);
            previous[i] = std::max(previous[i] * (1 + r) - div, .01);
            ds.close.push_back(previous[i]);
        }
    }
}
Dataset generate(const std::string& preset, std::uint64_t seed, double ic_true) {
    if (!std::isfinite(ic_true))
        throw std::runtime_error("Invalid IC");
    auto [n, S, T] = preset_dimensions(preset);
    Xoshiro256ss rng(seed);
    Dataset ds;
    for (int i = 0; i < n; ++i) {
        char id[32]{};
        std::snprintf(id, sizeof(id), "A%04d", i);
        ds.asset_ids.emplace_back(id);
        ds.sector.push_back(i % S);
    }
    auto beta = draw(n, [&] { return std::clamp(1 + .2 * rng.normal(), .5, 1.5); });
    ds.idio_vol = draw(n, [&] { return .25 * std::exp(.3 * rng.normal()); });
    auto p0 = draw(n, [&] { return 100 * std::exp(.3 * rng.normal()); });
    ds.shares_out = draw(n, [&] { return 1e7 * std::exp(.4 * rng.normal()); });
    auto yield = draw(n, [&] { return std::clamp(.02 + .01 * rng.normal(), 0.0, .06); });
    ds.half_spread_bps = draw(n, [&] { return 2 + 8 * rng.uniform(); });
    ds.borrow_fee_annual = draw(n, [&] { return .003 + .027 * rng.uniform(); });
    auto turnover = draw(n, [&] { return .004 * std::exp(.5 * rng.normal()); });
    ds.factor_names = {"market"};
    ds.factor_var = {.16 * .16};
    for (int s = 0; s < S; ++s) {
        ds.factor_names.push_back("sector_" + std::to_string(s));
        ds.factor_var.push_back(.08 * .08);
    }
    for (int i = 0; i < n; ++i) {
        ds.X.push_back(beta[i]);
        for (int s = 0; s < S; ++s)
            ds.X.push_back(ds.sector[i] == s ? 1. : 0.);
    }
    ds.dates = weekday_dates(days_from_iso("2015-01-05"), T);
    ds.signal_names = {"value", "momentum", "quality", "lowvol"};
    ds.meta = {{"schema_version", 1},
               {"n", n},
               {"S", S},
               {"T", T},
               {"seed", seed},
               {"preset", preset},
               {"generator", "synthetic-v1"},
               {"ic_true", ic_true}};
    synthetic_days(ds, rng, p0, yield, turnover, ic_true);
    validate_dataset(ds);
    return ds;
}
} // namespace talsopt
