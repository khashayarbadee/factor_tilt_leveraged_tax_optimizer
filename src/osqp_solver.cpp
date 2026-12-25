#include "talsopt/osqp_solver.hpp"
#include <algorithm>
#include <cmath>
#include <osqp.h>
#include <type_traits>

namespace talsopt {
// OSQP adjusts its step size every so many iterations; a fixed count gives the same numbers on any
// machine. This first pace is that of the Python sister project's OSQP option.
static constexpr int kPace = 25;
// About one problem in 400 never settles at that pace, because the step size keeps moving; Python's
// default solver has no trouble with them. Nearly all others need far fewer iterations than this,
// so a problem that has not settled by then starts again at a slower pace.
static constexpr int kFirstTry = 25000;
static constexpr int kSlowerPaces[] = {500, 1000};

struct OsqpProblem::Work {
    OSQPSolver* solver = nullptr;
    ~Work() {
        if (solver)
            osqp_cleanup(solver);
    }
};
OsqpProblem::OsqpProblem(QpData data, double eps, int max_iter)
    : data_(std::move(data)), eps_(eps), max_iter_(max_iter) {
    static_assert(std::is_same_v<OSQPInt, int> && std::is_same_v<OSQPFloat, double>);
    for (auto& x : data_.lower)
        if (!std::isfinite(x))
            x = -OSQP_INFTY;
    for (auto& x : data_.upper)
        if (!std::isfinite(x))
            x = OSQP_INFTY;
    setup(kPace, std::min(kFirstTry, max_iter));
}
OsqpProblem::~OsqpProblem() = default;
void OsqpProblem::setup(int pace, int iteration_limit) {
    auto& d = data_;
    OSQPCscMatrix P{}, A{};
    OSQPCscMatrix_set_data(&P, d.P.rows, d.P.cols, static_cast<int>(d.P.data.size()),
                           d.P.data.data(), d.P.indices.data(), d.P.pointers.data());
    OSQPCscMatrix_set_data(&A, d.A.rows, d.A.cols, static_cast<int>(d.A.data.size()),
                           d.A.data.data(), d.A.indices.data(), d.A.pointers.data());
    OSQPSettings settings{};
    osqp_set_default_settings(&settings);
    settings.verbose = 0;
    settings.polishing = 1;
    settings.eps_abs = eps_;
    settings.eps_rel = eps_;
    settings.max_iter = iteration_limit;
    settings.adaptive_rho_interval = pace;
    work_ = std::make_unique<Work>();
    if (osqp_setup(&work_->solver, &P, d.linear.data(), &A, d.lower.data(), d.upper.data(),
                   d.A.rows, d.A.cols, &settings))
        work_ = std::make_unique<Work>();
}
SolverResult OsqpProblem::attempt() {
    auto* solver = work_->solver;
    if (!solver || osqp_solve(solver))
        return {"other", {}, std::nullopt};
    auto status = solver->info->status_val;
    if (status != OSQP_SOLVED && status != OSQP_SOLVED_INACCURATE) {
        bool infeasible =
            status == OSQP_PRIMAL_INFEASIBLE || status == OSQP_PRIMAL_INFEASIBLE_INACCURATE;
        return {infeasible ? "infeasible" : "other", {}, std::nullopt};
    }
    auto* x = solver->solution->x;
    return {status == OSQP_SOLVED ? "optimal" : "optimal_inaccurate", Vec(x, x + data_.A.cols),
            solver->info->obj_val + data_.constant};
}
SolverResult OsqpProblem::solve() {
    auto result = attempt();
    for (int pace : kSlowerPaces) {
        if (result.status != "other")
            break;
        setup(pace, max_iter_);
        result = attempt();
    }
    return result;
}
void OsqpProblem::set_objective(const QpData& data) {
    data_.P.data = data.P.data;
    data_.linear = data.linear;
    data_.constant = data.constant;
    auto* solver = work_->solver;
    if (!solver ||
        osqp_update_data_mat(solver, data_.P.data.data(), nullptr,
                             static_cast<int>(data_.P.data.size()), nullptr, nullptr, 0) ||
        osqp_update_data_vec(solver, data_.linear.data(), nullptr, nullptr))
        setup(kPace, std::min(kFirstTry, max_iter_));
}
SolverResult solve_osqp(const QpData& data, double eps, int max_iter) {
    return OsqpProblem(data, eps, max_iter).solve();
}
} // namespace talsopt
