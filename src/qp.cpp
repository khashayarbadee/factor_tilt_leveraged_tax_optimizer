#include "talsopt/qp.hpp"
#include "talsopt/osqp_solver.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <numeric>
#include <set>
#include <stdexcept>

namespace talsopt {
static constexpr double inf = std::numeric_limits<double>::infinity();
class SparseBuilder {
  public:
    explicit SparseBuilder(int cols) : cols_(cols) {}
    void add(int row, int col, double value) {
        if (value != 0)
            cols_[col].emplace_back(row, value);
    }
    CscMatrix finish(int rows) {
        CscMatrix m;
        m.rows = rows;
        m.cols = static_cast<int>(cols_.size());
        m.pointers.push_back(0);
        for (auto& column : cols_) {
            std::sort(column.begin(), column.end());
            int previous = -1;
            for (auto [row, value] : column) {
                if (row == previous)
                    m.data.back() += value;
                else {
                    m.indices.push_back(row);
                    m.data.push_back(value);
                    previous = row;
                }
            }
            m.pointers.push_back(static_cast<int>(m.data.size()));
        }
        return m;
    }

  private:
    std::vector<std::vector<std::pair<int, double>>> cols_;
};
VarMap make_varmap(const QpInputs& q) {
    int n = q.n, k = q.k, L = static_cast<int>(q.lot_v.size());
    int u = 5 * n + k + L + (q.fin_spread > 0 ? 1 : 0), e = u + (q.required() ? 2 : 0);
    return {0, n, 2 * n, 2 * n + k, 3 * n + k, 4 * n + k, 5 * n + k, 5 * n + k + L, u, e,
            e + (q.exposure_target ? 2 : 0)};
}
using Terms = std::vector<std::pair<int, double>>;
struct MatrixBuilder {
    SparseBuilder A;
    Vec lower, upper;
    explicit MatrixBuilder(int n) : A(n) {}
    void row(double lo, double hi, const Terms& entries) {
        int i = static_cast<int>(lower.size());
        lower.push_back(lo);
        upper.push_back(hi);
        for (auto [col, v] : entries)
            A.add(i, col, v);
    }
};
static void equalities(const QpInputs& q, const VarMap& v, MatrixBuilder& b) {
    std::vector<Ints> lots(q.n);
    for (int j = 0; j < static_cast<int>(q.lot_asset.size()); ++j)
        lots[q.lot_asset[j]].push_back(j);
    for (int r = 0; r < q.k; ++r) {
        Terms terms{{v.y + r, 1}};
        double rhs = 0;
        for (int i = 0; i < q.n; ++i) {
            terms.emplace_back(v.w + i, -q.X[i * q.k + r]);
            rhs -= q.X[i * q.k + r] * q.wb[i];
        }
        b.row(rhs, rhs, terms);
    }
    for (int i = 0; i < q.n; ++i) {
        Terms terms{{v.w + i, 1}, {v.a + i, -q.sig[i]}, {v.p + i, -1}, {v.m + i, 1}};
        for (int j : lots[i])
            terms.emplace_back(v.s + j, q.sig[i]);
        b.row(q.w0[i], q.w0[i], terms);
    }
    for (int i = 0; i < q.n; ++i) {
        Terms terms{{v.g + i, 1}, {v.a + i, -1}, {v.p + i, -1}, {v.m + i, -1}};
        for (int j : lots[i])
            terms.emplace_back(v.s + j, -1);
        b.row(0, 0, terms);
    }
}
static void inequalities(const QpInputs& q, const VarMap& v, MatrixBuilder& b) {
    Terms longs, shorts, net, turn, beta;
    double wb_beta = 0;
    for (int i = 0; i < q.n; ++i) {
        if (q.sig[i] > 0)
            longs.emplace_back(v.w + i, 1);
        if (q.sig[i] < 0)
            shorts.emplace_back(v.w + i, -1);
        longs.emplace_back(v.p + i, 1);
        shorts.emplace_back(v.m + i, 1);
        net.emplace_back(v.w + i, 1);
        turn.emplace_back(v.g + i, .5);
        beta.emplace_back(v.w + i, q.X[i * q.k]);
        wb_beta += q.X[i * q.k] * q.wb[i];
    }
    b.row(-inf, q.long_max, longs);
    b.row(-inf, q.short_max, shorts);
    b.row(q.net_min, q.net_max, net);
    b.row(wb_beta - q.beta_tol, wb_beta + q.beta_tol, beta);
    std::set<int> sectors(q.sector.begin(), q.sector.end());
    for (int sector : sectors) {
        Terms terms;
        double wb = 0;
        for (int i = 0; i < q.n; ++i)
            if (q.sector[i] == sector) {
                terms.emplace_back(v.w + i, 1);
                wb += q.wb[i];
            }
        b.row(wb - q.sector_active_max, wb + q.sector_active_max, terms);
    }
    if (q.turnover_max)
        b.row(-inf, *q.turnover_max, turn);
    if (q.fin_spread > 0) {
        net.emplace_back(v.z, -1);
        b.row(-inf, 1, net);
    }
    if (q.required()) {
        longs.emplace_back(v.u, 1);
        shorts.emplace_back(v.u + 1, 1);
        b.row(q.long_min, inf, longs);
        b.row(q.short_min, inf, shorts);
    }
    if (q.exposure_target) {
        // Held at the target unless the other limits (for example the turnover limit) prevent it;
        // then missed by as little as possible.
        Terms held;
        double level = *q.exposure_target;
        for (int i = 0; i < q.n; ++i) {
            held.emplace_back(v.w + i, q.exposure_signal[i]);
            level += q.exposure_signal[i] * q.wb[i];
        }
        held.emplace_back(v.e, 1);
        if (!q.exposure_at_least)
            held.emplace_back(v.e + 1, -1);
        b.row(level, q.exposure_at_least ? inf : level, held);
    }
}
static void bounds(const QpInputs& q, const VarMap& v, const Ints& signs, MatrixBuilder& b) {
    Vec lo(v.total, 0), hi(v.total, inf);
    for (int i = 0; i < q.n; ++i) {
        bool flat = q.sig[i] == 0;
        lo[v.w + i] = q.sig[i] > 0 ? 0 : -q.Us[i];
        hi[v.w + i] = q.sig[i] < 0 ? 0 : q.Ul[i];
        hi[v.g + i] = q.cap[i];
        hi[v.a + i] = !flat && !q.block_add[i] && signs[i] != 1 ? q.cap[i] : 0;
        hi[v.p + i] = flat && !q.block_open_long[i] ? std::min(q.Ul[i], q.cap[i]) : 0;
        hi[v.m + i] = flat && !q.block_open_short[i] ? std::min(q.Us[i], q.cap[i]) : 0;
    }
    for (int r = 0; r < q.k; ++r)
        lo[v.y + r] = -inf;
    for (int j = 0; j < static_cast<int>(q.lot_v.size()); ++j)
        hi[v.s + j] = signs[q.lot_asset[j]] == -1 ? 0 : q.lot_v[j];
    if (q.exposure_target && q.exposure_at_least)
        hi[v.e + 1] = 0;
    for (int i = 0; i < v.total; ++i)
        b.row(lo[i], hi[i], {{i, 1}});
}
QpData build_qp_data(const QpInputs& q, const Ints& signs) {
    auto v = make_varmap(q);
    QpData d;
    SparseBuilder P(v.total);
    MatrixBuilder A(v.total);
    d.linear.assign(v.total, 0);
    for (int i = 0; i < q.n; ++i) {
        P.add(v.w + i, v.w + i, q.delta * q.gamma * q.D[i]);
        P.add(v.g + i, v.g + i, q.q[i]);
        d.linear[v.w + i] =
            -q.delta * q.alpha[i] - q.delta * q.gamma * q.D[i] * q.wb[i] +
            (q.sig[i] > 0 ? q.eps : (q.sig[i] < 0 ? -(q.delta * q.f[i] + q.eps) : 0));
        d.linear[v.g + i] = q.kappa[i];
        d.linear[v.p + i] = q.eps;
        d.linear[v.m + i] = q.delta * q.f[i] + q.eps;
        d.constant +=
            q.delta * q.alpha[i] * q.wb[i] + .5 * q.delta * q.gamma * q.D[i] * q.wb[i] * q.wb[i];
    }
    for (int r = 0; r < q.k; ++r)
        P.add(v.y + r, v.y + r, q.delta * q.gamma * q.sigma[r]);
    for (int j = 0; j < static_cast<int>(q.lot_v.size()); ++j)
        d.linear[v.s + j] = q.gamma_tax * q.lot_T[j];
    if (!q.exit_names.empty())
        for (int i = 0; i < q.n; ++i)
            if (q.exit_names[i])
                d.linear[v.w + i] += kExitPenalty * q.sig[i];
    if (q.required())
        d.linear[v.u] = d.linear[v.u + 1] = kBookPenalty;
    if (q.exposure_target)
        d.linear[v.e] = d.linear[v.e + 1] = kExposurePenalty;
    if (q.fin_spread > 0)
        d.linear[v.z] = q.delta * q.fin_spread;
    equalities(q, v, A);
    inequalities(q, v, A);
    bounds(q, v, signs, A);
    d.P = P.finish(v.total);
    d.A = A.A.finish(static_cast<int>(A.lower.size()));
    d.lower = std::move(A.lower);
    d.upper = std::move(A.upper);
    return d;
}
static int row_count(const QpInputs& q) {
    std::set<int> sectors(q.sector.begin(), q.sector.end());
    return q.k + 2 * q.n + 4 + static_cast<int>(sectors.size()) + (q.turnover_max ? 1 : 0) +
           (q.fin_spread > 0 ? 1 : 0) + (q.required() ? 2 : 0) + (q.exposure_target ? 1 : 0) +
           make_varmap(q).total;
}
// The problem with a hard limit L on tracking error, solved with OSQP, which has no quadratic
// constraints.
//
// The Python sister project gives its solver "variance <= L^2 + over" and pays kTeLimitPenalty per
// unit of over. That problem has the same answer as the one without the limit in which variance
// costs an extra price per unit, when the price is right: 0 if the limit does not bind,
// kTeLimitPenalty if no allowed portfolio is inside the limit, and otherwise the price at which the
// tracking error is exactly L. A price on variance is a higher risk aversion, so each try is an
// ordinary problem. Tracking error only falls as the price rises, which makes the right price easy
// to find.
static SolverResult solve_within_te_limit(const QpInputs& q, const Ints& signs, double eps,
                                          int max_iter) {
    const double limit = *q.te_limit, tolerance = 1e-7 * limit;
    const auto v = make_varmap(q);
    OsqpProblem problem(build_qp_data(q, signs), eps, max_iter);
    auto te_of = [&](const SolverResult& r) {
        return tracking_error(q, Vec(r.x.begin() + v.w, r.x.begin() + v.w + q.n));
    };
    auto best = problem.solve();
    if (best.status == "infeasible")
        return best;
    double te = best.ok() ? te_of(best) : inf;
    if (te <= limit)
        return best;
    auto solve_at = [&](double price) {
        auto priced = q;
        priced.gamma += 2 * price / q.delta;
        problem.set_objective(build_qp_data(priced, signs));
        auto r = problem.solve();
        if (r.ok())
            *r.objective -= price * limit * limit;
        return r;
    };
    // 1 / tracking error is close to a straight line in the price, so step to where that line meets
    // the limit. low and high are the closest prices known to be too small and too large.
    double low = 0, high = kTeLimitPenalty, price = 0, gap = std::abs(te - limit);
    double slope = std::isfinite(te) ? 2 / (q.delta * q.gamma * te) : 0;
    bool capped = false;
    for (int step = 0; step < 40 && gap > tolerance && high - low > 1e-12 * high; ++step) {
        double next = slope > 0 ? price + (1 / limit - 1 / te) / slope : inf;
        if (!(next > low))
            next = low + (high - low) / 2;
        if (!(next < high)) {
            if (high < kTeLimitPenalty)
                next = low + (high - low) / 2;
            else if (capped)
                break;
            else {
                next = kTeLimitPenalty;
                capped = true;
            }
        }
        auto r = solve_at(next);
        if (!r.ok()) {
            if (!best.ok() && step == 0)
                return r;
            break;
        }
        double now = te_of(r);
        if (std::isfinite(te) && now != te)
            slope = (1 / now - 1 / te) / (next - price);
        price = next;
        te = now;
        if (std::abs(te - limit) <= gap || !best.ok()) {
            gap = std::abs(te - limit);
            best = std::move(r);
        }
        if (te > limit) {
            low = price;
            if (price >= kTeLimitPenalty)
                break; // no allowed portfolio is inside the limit: over it by as little as possible
        } else
            high = price;
    }
    return best;
}
QpResult solve_qp(const QpInputs& q, const Ints& signs, double eps, int max_iter) {
    auto start = std::chrono::steady_clock::now();
    auto v = make_varmap(q);
    auto solution = q.te_limit ? solve_within_te_limit(q, signs, eps, max_iter)
                               : solve_osqp(build_qp_data(q, signs), eps, max_iter);
    QpResult r;
    r.status = solution.status;
    r.objective = solution.objective;
    r.solve_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    // Counted as in the Python sister project: the limit is one more variable and two more rows.
    r.n_vars = v.total + (q.te_limit ? 1 : 0);
    r.n_rows = row_count(q) + (q.te_limit ? 2 : 0);
    if (!r.ok())
        return r;
    const auto& x = solution.x;
    auto block = [&x](int begin, int n) { return Vec(x.begin() + begin, x.begin() + begin + n); };
    r.w = block(v.w, q.n);
    r.g = block(v.g, q.n);
    r.y = block(v.y, q.k);
    r.a = block(v.a, q.n);
    r.p = block(v.p, q.n);
    r.m = block(v.m, q.n);
    r.s = block(v.s, static_cast<int>(q.lot_v.size()));
    r.max_violation = violation(q, r.w, &r.g);
    return r;
}
double violation(const QpInputs& q, const Vec& w, const Vec* gross) {
    double longw = 0, shortw = 0, beta = 0, sum = 0, turn = 0, viol = 0;
    std::map<int, double> sector;
    for (int i = 0; i < q.n; ++i) {
        longw += std::max(0., w[i]);
        shortw += std::max(0., -w[i]);
        sum += w[i];
        beta += q.X[i * q.k] * (w[i] - q.wb[i]);
        sector[q.sector[i]] += w[i] - q.wb[i];
        double g = gross ? (*gross)[i] : std::abs(w[i] - q.w0[i]);
        turn += .5 * g;
        double side = q.sig[i] > 0 ? -w[i] : (q.sig[i] < 0 ? w[i] : 0);
        viol = std::max({viol, w[i] - q.Ul[i], -q.Us[i] - w[i], side, g - q.cap[i]});
    }
    for (auto [s, x] : sector)
        viol = std::max(viol, std::abs(x) - q.sector_active_max);
    if (q.turnover_max)
        viol = std::max(viol, turn - *q.turnover_max);
    return std::max({viol, longw - q.long_max, shortw - q.short_max, sum - q.net_max,
                     q.net_min - sum, std::abs(beta) - q.beta_tol});
}
double tracking_error(const QpInputs& q, const Vec& w) {
    double var = 0;
    for (int r = 0; r < q.k; ++r) {
        double y = 0;
        for (int i = 0; i < q.n; ++i)
            y += q.X[i * q.k + r] * (w[i] - q.wb[i]);
        var += q.sigma[r] * y * y;
    }
    for (int i = 0; i < q.n; ++i)
        var += q.D[i] * (w[i] - q.wb[i]) * (w[i] - q.wb[i]);
    return std::sqrt(std::max(0., var));
}
} // namespace talsopt
