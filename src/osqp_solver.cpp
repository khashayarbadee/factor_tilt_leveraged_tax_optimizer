#include "talsopt/osqp_solver.hpp"
#include <cmath>
#include <memory>
#include <osqp.h>
#include <type_traits>

namespace talsopt {
SolverResult solve_osqp(QpData& d, double eps, int max_iter) {
    static_assert(std::is_same_v<OSQPInt, int> && std::is_same_v<OSQPFloat, double>);
    for (auto& x : d.lower)
        if (!std::isfinite(x))
            x = -OSQP_INFTY;
    for (auto& x : d.upper)
        if (!std::isfinite(x))
            x = OSQP_INFTY;
    OSQPCscMatrix P{}, A{};
    OSQPCscMatrix_set_data(&P, d.P.rows, d.P.cols, static_cast<int>(d.P.data.size()),
                           d.P.data.data(), d.P.indices.data(), d.P.pointers.data());
    OSQPCscMatrix_set_data(&A, d.A.rows, d.A.cols, static_cast<int>(d.A.data.size()),
                           d.A.data.data(), d.A.indices.data(), d.A.pointers.data());
    OSQPSettings settings{};
    osqp_set_default_settings(&settings);
    settings.verbose = 0;
    settings.polishing = 1;
    settings.eps_abs = eps;
    settings.eps_rel = eps;
    settings.max_iter = max_iter;
    settings.adaptive_rho_interval = 25;
    OSQPSolver* ptr = nullptr;
    int code = osqp_setup(&ptr, &P, d.linear.data(), &A, d.lower.data(), d.upper.data(), d.A.rows,
                          d.A.cols, &settings);
    auto cleanup = [](OSQPSolver* p) {
        if (p)
            osqp_cleanup(p);
    };
    std::unique_ptr<OSQPSolver, decltype(cleanup)> solver(ptr, cleanup);
    if (code || !solver || osqp_solve(solver.get()))
        return {"other", {}, std::nullopt};
    auto status = solver->info->status_val;
    if (status != OSQP_SOLVED && status != OSQP_SOLVED_INACCURATE) {
        bool infeasible =
            status == OSQP_PRIMAL_INFEASIBLE || status == OSQP_PRIMAL_INFEASIBLE_INACCURATE;
        return {infeasible ? "infeasible" : "other", {}, std::nullopt};
    }
    auto* x = solver->solution->x;
    return {status == OSQP_SOLVED ? "optimal" : "optimal_inaccurate", Vec(x, x + d.A.cols),
            solver->info->obj_val + d.constant};
}
} // namespace talsopt
