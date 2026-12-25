#pragma once
#include "talsopt/qp.hpp"
#include <memory>
namespace talsopt {
struct SolverResult {
    std::string status;
    Vec x;
    std::optional<double> objective;
    bool ok() const {
        return status == "optimal" || status == "optimal_inaccurate";
    }
};
// One problem that is solved again after its objective changes, starting from the last solution.
class OsqpProblem {
  public:
    OsqpProblem(QpData data, double eps, int max_iter);
    ~OsqpProblem();
    SolverResult solve();
    // New objective (same nonzero places in P); the constraints stay.
    void set_objective(const QpData& data);

  private:
    struct Work;
    SolverResult attempt();
    void setup(int pace, int iteration_limit);
    QpData data_;
    double eps_;
    int max_iter_;
    std::unique_ptr<Work> work_;
};
SolverResult solve_osqp(const QpData& data, double eps, int max_iter);
} // namespace talsopt
