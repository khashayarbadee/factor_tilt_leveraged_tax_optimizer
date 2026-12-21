#pragma once
#include "talsopt/model.hpp"
#include <optional>
namespace talsopt {
struct QpInputs {
    int n = 0, k = 0;
    Vec X, sigma, D, wb, w0, sig, alpha;
    double delta = 0, gamma = 0, gamma_tax = 0, eps = 1e-6;
    Vec kappa, q, f;
    Ints lot_asset;
    Vec lot_v, lot_T, Ul, Us, cap;
    double long_max = 1.3, short_max = .3, net_min = .99, net_max = 1.01;
    double beta_tol = .05, sector_active_max = .05, fin_spread = 0;
    std::optional<double> turnover_max;
    Ints sector;
    std::vector<bool> block_add, block_open_long, block_open_short;
    // Required book sizes; 0 leaves long_max and short_max as ceilings only.
    double long_min = 0, short_min = 0;
    // Holdings to sell to make room for the other book; empty means none.
    std::vector<bool> exit_names;
    bool required() const {
        return long_min > 0 || short_min > 0;
    }
};
// Cost per unit of NAV for missing a required book size. It is far above any trading cost,
// tax or risk trade-off, so the books are met whenever the other limits allow it.
inline constexpr double kBookPenalty = 10.0;
// Cost per unit of NAV of a holding marked to be sold to free room for the other book.
inline constexpr double kExitPenalty = 5.0;
// Said when the other limits could only be met by trading more than the turnover limit.
inline constexpr const char* kTurnoverLifted =
    "turnover limit lifted to bring the portfolio back inside its limits";
struct CscMatrix {
    int rows = 0, cols = 0;
    Vec data;
    Ints indices, pointers;
};
struct QpData {
    CscMatrix P, A;
    Vec linear, lower, upper;
    double constant = 0;
};
struct VarMap {
    int w, g, y, a, p, m, s, z, u, total; // u: shortfalls of the long and short books
};
struct QpResult {
    std::string status = "other";
    std::optional<double> objective;
    Vec w, g, a, p, m, s, y;
    double solve_ms = 0, max_violation = 0;
    int n_vars = 0, n_rows = 0;
    bool ok() const {
        return status == "optimal" || status == "optimal_inaccurate";
    }
};
VarMap make_varmap(const QpInputs& in);
QpData build_qp_data(const QpInputs& in, const Ints& signs);
QpResult solve_qp(const QpInputs& in, const Ints& signs, double eps, int max_iter);
double violation(const QpInputs& in, const Vec& w, const Vec* gross = nullptr);
double tracking_error(const QpInputs& in, const Vec& w);
struct RebalanceResult {
    std::string status;
    Vec w;
    std::optional<double> f1, f2;
    Ints signs;
    QpResult qp;
    double gamma_used = 0, ms1 = 0, ms2 = 0;
    std::string warning;
};
RebalanceResult optimize_rebalance(const QpInputs& in, const Config& cfg);
// Stage 2 restricts stage 1, so a lower stage-2 objective beyond solver rounding means failure.
bool breaks_bound(double second, double first);
} // namespace talsopt
