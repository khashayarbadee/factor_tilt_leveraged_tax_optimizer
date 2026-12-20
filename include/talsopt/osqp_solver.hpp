#pragma once
#include "talsopt/qp.hpp"
namespace talsopt {
struct SolverResult {
    std::string status;
    Vec x;
    std::optional<double> objective;
};
SolverResult solve_osqp(QpData& data, double eps, int max_iter);
} // namespace talsopt
