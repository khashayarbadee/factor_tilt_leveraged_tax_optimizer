#pragma once
#include "talsopt/dataset.hpp"
namespace talsopt {
Vec benchmark_weights(const Dataset& ds, int t);
Vec composite_score(const Dataset& ds, const Config& cfg, int t);
Vec alpha_vector(const Dataset& ds, const Config& cfg, int t, double multiplier);
Vec standardize(Vec values);
double dot(const Vec& a, const Vec& b);
double active_variance(const Dataset& ds, const Vec& wa);
double tracking_error(const Dataset& ds, const Vec& w, const Vec& wb);
Vec kappa_vector(const Dataset& ds, const Config& cfg);
Vec impact_q(const Dataset& ds, const Config& cfg, double nav, int t);
Vec borrow_vector(const Dataset& ds, const Config& cfg);
} // namespace talsopt
