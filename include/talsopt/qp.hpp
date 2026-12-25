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
    // Hard limit on the predicted tracking error; unset means no limit.
    std::optional<double> te_limit;
    // Standardized signal of each asset (zero off the index), and the active exposure to it to
    // hold (net weight times standard deviations of the signal); unset means not pinned.
    Vec exposure_signal;
    std::optional<double> exposure_target;
    bool exposure_at_least = false; // true: the target is a floor, as in a factor-exposure range
    bool required() const {
        return long_min > 0 || short_min > 0;
    }
};
// Cost per unit of NAV for missing a required book size. It is far above any trading cost,
// tax or risk trade-off, so the books are met whenever the other limits allow it.
inline constexpr double kBookPenalty = 10.0;
// Cost per unit of NAV of a holding marked to be sold to free room for the other book.
inline constexpr double kExitPenalty = 5.0;
// Cost per unit of tracking-error variance above the limit. Going from 6% to 6.5% costs 0.6 NAV,
// far above any tax or alpha trade-off, so the limit binds whenever the other limits allow it.
inline constexpr double kTeLimitPenalty = 1000.0;
// Cost per unit of signal exposure (net weight times standard deviations of the signal) away
// from a pinned exposure. Missing by 0.01 costs 0.1 NAV, far above any other trade-off.
inline constexpr double kExposurePenalty = 10.0;
// Predicted tracking error this far above the limit counts as a month over the limit.
inline constexpr double kTeLimitSlack = 1e-4;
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
    int w, g, y, a, p, m, s, z;
    int u; // shortfalls of the long and short books
    int e; // signal exposure below and above a pinned exposure
    int total;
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
// Years of alpha, risk and borrow cost weighed against one-time trading cost and tax. Unset:
// one rebalance period. A year puts risk on the same footing as a tax paid or saved once.
double holding_horizon(const Config& cfg, double period_years);
// Hard limit on the predicted tracking error of the held portfolio, or none.
std::optional<double> te_limit(const Config& cfg);
// Stage 2 restricts stage 1, so a lower stage-2 objective beyond solver rounding means failure.
bool breaks_bound(double second, double first);
} // namespace talsopt
