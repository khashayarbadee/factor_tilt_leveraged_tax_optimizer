// One-sided Jacobi least squares, Jacobi eigenvalues and a Householder basis. The matrices
// here have at most a few hundred rows and about twenty columns.
#include "talsopt/dense_linear_algebra.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
namespace talsopt {
static constexpr double kEps = std::numeric_limits<double>::epsilon();
static double inner(const Vec& a, const Vec& b) {
    return std::inner_product(a.begin(), a.end(), b.begin(), 0.0);
}
static void rotate(Vec& x, Vec& y, double c, double s) {
    for (std::size_t r = 0; r < x.size(); ++r) {
        double a = x[r], b = y[r];
        x[r] = c * a - s * b;
        y[r] = s * a + c * b;
    }
}
Vec least_squares(const Vec& A, int m, int p, const Vec& b) {
    std::vector<Vec> W(p, Vec(m)), V(p, Vec(p, 0.0));
    for (int i = 0; i < m; ++i)
        for (int j = 0; j < p; ++j)
            W[j][i] = A[static_cast<std::size_t>(i) * p + j];
    for (int j = 0; j < p; ++j)
        V[j][j] = 1;
    // Rotate pairs of columns until all are orthogonal: A V = W, with W's columns U x sigma.
    for (int sweep = 0; sweep < 100; ++sweep) {
        bool rotated = false;
        for (int i = 0; i + 1 < p; ++i)
            for (int j = i + 1; j < p; ++j) {
                double alpha = inner(W[i], W[i]), beta = inner(W[j], W[j]),
                       gamma = inner(W[i], W[j]);
                if (gamma == 0 || std::abs(gamma) <= kEps * std::sqrt(alpha * beta))
                    continue;
                rotated = true;
                double zeta = (beta - alpha) / (2 * gamma);
                double t = std::copysign(1.0, zeta) / (std::abs(zeta) + std::hypot(1.0, zeta));
                double c = 1 / std::sqrt(1 + t * t), s = c * t;
                rotate(W[i], W[j], c, s);
                rotate(V[i], V[j], c, s);
            }
        if (!rotated)
            break;
    }
    Vec sigma(p);
    for (int j = 0; j < p; ++j)
        sigma[j] = std::sqrt(inner(W[j], W[j]));
    double cutoff = kEps * std::max(m, p) * *std::max_element(sigma.begin(), sigma.end());
    Vec x(p, 0.0);
    for (int j = 0; j < p; ++j) {
        if (sigma[j] <= cutoff)
            continue;
        double scale = inner(W[j], b) / (sigma[j] * sigma[j]);
        for (int r = 0; r < p; ++r)
            x[r] += V[j][r] * scale;
    }
    return x;
}
void symmetric_eigen(Vec a, int k, Vec& values, Vec& vectors) {
    Vec v(static_cast<std::size_t>(k) * k, 0.0);
    for (int i = 0; i < k; ++i)
        v[i * k + i] = 1;
    for (int sweep = 0; sweep < 100; ++sweep) {
        double off = 0, total = 0;
        for (int i = 0; i < k; ++i)
            for (int j = 0; j < k; ++j) {
                total += a[i * k + j] * a[i * k + j];
                if (i != j)
                    off += a[i * k + j] * a[i * k + j];
            }
        if (off <= kEps * kEps * total * 1e-4)
            break;
        for (int p = 0; p + 1 < k; ++p)
            for (int q = p + 1; q < k; ++q) {
                double apq = a[p * k + q];
                if (apq == 0)
                    continue;
                double theta = (a[q * k + q] - a[p * k + p]) / (2 * apq);
                double t = std::copysign(1.0, theta) / (std::abs(theta) + std::hypot(1.0, theta));
                double c = 1 / std::sqrt(1 + t * t), s = c * t;
                for (int r = 0; r < k; ++r) {
                    double x = a[r * k + p], y = a[r * k + q];
                    a[r * k + p] = c * x - s * y;
                    a[r * k + q] = s * x + c * y;
                }
                for (int r = 0; r < k; ++r) {
                    double x = a[p * k + r], y = a[q * k + r];
                    a[p * k + r] = c * x - s * y;
                    a[q * k + r] = s * x + c * y;
                }
                for (int r = 0; r < k; ++r) {
                    double x = v[r * k + p], y = v[r * k + q];
                    v[r * k + p] = c * x - s * y;
                    v[r * k + q] = s * x + c * y;
                }
            }
    }
    std::vector<int> order(k);
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(),
                     [&](int x, int y) { return a[x * k + x] < a[y * k + y]; });
    values.assign(k, 0);
    vectors.assign(static_cast<std::size_t>(k) * k, 0);
    for (int j = 0; j < k; ++j) {
        values[j] = a[order[j] * k + order[j]];
        for (int r = 0; r < k; ++r)
            vectors[r * k + j] = v[r * k + order[j]];
    }
}
Vec orthogonal_complement(const Vec& v) {
    int k = static_cast<int>(v.size());
    double norm = std::sqrt(inner(v, v));
    // Householder reflection sending v to a multiple of the first axis: its other columns are
    // orthonormal and orthogonal to v.
    Vec u(k);
    for (int i = 0; i < k; ++i)
        u[i] = v[i] / norm;
    u[0] += std::copysign(1.0, u[0]);
    double scale = 2 / inner(u, u);
    Vec basis(static_cast<std::size_t>(k) * (k - 1));
    for (int r = 0; r < k; ++r)
        for (int c = 1; c < k; ++c)
            basis[r * (k - 1) + c - 1] = (r == c ? 1.0 : 0.0) - scale * u[r] * u[c];
    return basis;
}
double quantile(Vec values, double q) {
    std::sort(values.begin(), values.end());
    double n = static_cast<double>(values.size());
    double index = n * q + (1 + q * (1 - 1 - 1)) - 1; // numpy's formula for its default method
    double below = std::floor(index), t = index - below;
    auto clip = [&](double i) {
        return values[static_cast<std::size_t>(std::clamp(i, 0.0, n - 1))];
    };
    double a = clip(below), b = clip(below + 1), diff = b - a;
    return t >= .5 ? b - diff * (1 - t) : a + diff * t;
}
} // namespace talsopt
