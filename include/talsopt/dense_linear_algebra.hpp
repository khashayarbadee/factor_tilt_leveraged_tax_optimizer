#pragma once
// Small dense linear algebra for the monthly risk model. Matrices are row-major.
#include "talsopt/dataset.hpp"
namespace talsopt {
// Minimum-norm least-squares solution of A x = b (A is m x p). Singular values up to
// machine epsilon x max(m, p) x the largest one count as zero, as in numpy's lstsq.
Vec least_squares(const Vec& A, int m, int p, const Vec& b);
// Eigenvalues of a symmetric k x k matrix in ascending order, and the eigenvectors as the
// columns of a k x k matrix.
void symmetric_eigen(Vec a, int k, Vec& values, Vec& vectors);
// An orthonormal basis of the vectors orthogonal to v: a v.size() x (v.size() - 1) matrix.
Vec orthogonal_complement(const Vec& v);
// The q-quantile with linear interpolation (numpy's default).
double quantile(Vec values, double q);
} // namespace talsopt
