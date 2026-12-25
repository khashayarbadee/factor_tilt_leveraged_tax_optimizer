// Monthly factor risk model: market beta, 12 industries, the style scores, size and volatility.
//
// Size, size cubed and stock-specific volatility are used for risk only, never as a signal:
// without them an optimized long/short book looked much safer than it turned out to be.
//
// Factor returns come from one cross-sectional regression per month. The covariance used on a
// date only contains months that had ended before that date, so nothing looks ahead. Early
// months, with little history, lean on a fixed starting guess.
#include "talsopt/dense_linear_algebra.hpp"
#include "talsopt/monthly.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>
namespace talsopt {
static const std::vector<std::string> kStyleNames{"value", "momentum", "quality", "lowvol"};
static constexpr int kRiskOnly = 3; // size, size cubed, residual volatility
std::vector<std::string> FactorRiskModel::factor_names() const {
    std::vector<std::string> names = {"beta"};
    for (int k = 0; k < kIndustries; ++k)
        names.push_back("industry_" + std::to_string(k + 1));
    names.insert(names.end(), styles_.begin(), styles_.end());
    for (const char* name : {"size", "size_cubed", "residual_vol"})
        names.emplace_back(name);
    return names;
}
static constexpr int kWindow = 120; // months of factor returns kept
static constexpr double kHalfLife = 36;
static constexpr double kPriorMonths = 24; // weight of the starting guess, in months of data
static constexpr double kPriorMarketVol = .17, kPriorIndustryVol = .07, kPriorStyleVol = .03;
// Factor-model residual variance over market-model residual variance.
static constexpr double kPriorSpecificRatio = .9;
static constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// A sum in the order numpy adds: eight running sums in blocks of up to 128, then pairs of blocks.
static double sum_like_numpy(const double* x, std::size_t n) {
    if (n > 128) {
        std::size_t half = n / 2 - n / 2 % 8;
        return sum_like_numpy(x, half) + sum_like_numpy(x + half, n - half);
    }
    double total = 0;
    std::size_t i = 0;
    if (n >= 8) {
        std::array<double, 8> r;
        std::copy_n(x, 8, r.begin());
        for (i = 8; i + 8 <= n; i += 8)
            for (std::size_t j = 0; j < 8; ++j)
                r[j] += x[i + j];
        total = ((r[0] + r[1]) + (r[2] + r[3])) + ((r[4] + r[5]) + (r[6] + r[7]));
    }
    for (; i < n; ++i)
        total += x[i];
    return total;
}
std::pair<double, double> mean_sd(const Vec& values, const std::vector<char>& use) {
    Vec chosen;
    for (std::size_t i = 0; i < values.size(); ++i)
        if (use[i])
            chosen.push_back(values[i]);
    double mean = sum_like_numpy(chosen.data(), chosen.size()) / chosen.size();
    for (auto& x : chosen)
        x = (x - mean) * (x - mean);
    return {mean, std::sqrt(sum_like_numpy(chosen.data(), chosen.size()) / chosen.size())};
}
static std::vector<char> members_at(const MonthlyData& data, int t) {
    return {data.member.begin() + data.at(t, 0), data.member.begin() + data.at(t, 0) + data.n()};
}
static Vec over_members(const Vec& values, const std::vector<char>& members, double winsor = 3) {
    auto [mean, sd] = mean_sd(values, members);
    Vec out(values.size(), 0.0);
    if (!(sd <= 1e-12))
        for (std::size_t i = 0; i < values.size(); ++i)
            out[i] = std::clamp((values[i] - mean) / sd, -winsor, winsor);
    return out;
}
// Size, size cubed and specific volatility of all stocks on a date, against the members.
static std::array<Vec, kRiskOnly> risk_only_scores(const MonthlyData& data, int t) {
    auto members = members_at(data, t);
    int N = data.n();
    Vec size(N), volatility(N);
    for (int i = 0; i < N; ++i) {
        size[i] = std::log(data.market_cap[data.at(t, i)]);
        volatility[i] = std::log(data.idio_vol[data.at(t, i)]);
    }
    size = over_members(size, members);
    Vec cubed(N);
    for (int i = 0; i < N; ++i)
        cubed[i] = size[i] * size[i] * size[i];
    return {size, over_members(cubed, members), over_members(volatility, members)};
}
Vec style_scores(const MonthlyData& data, int t, const std::vector<std::string>& names,
                 double winsor) {
    int N = data.n(), K = static_cast<int>(names.size());
    Vec out(static_cast<std::size_t>(N) * K, 0.0);
    auto members = members_at(data, t);
    for (int k = 0; k < K; ++k) {
        auto found = std::find(data.signal_names.begin(), data.signal_names.end(), names[k]);
        if (found == data.signal_names.end())
            throw std::runtime_error("Unknown signal: " + names[k]);
        int f = static_cast<int>(found - data.signal_names.begin());
        Vec clipped(N);
        std::vector<char> known(N);
        int count = 0;
        for (int i = 0; i < N; ++i) {
            double raw = data.score(t, i, f);
            clipped[i] = std::isnan(raw) ? raw : std::clamp(raw, -winsor, winsor);
            known[i] = members[i] && std::isfinite(raw);
            count += known[i];
        }
        if (count < 2)
            continue;
        auto [mean, sd] = mean_sd(clipped, known);
        if (sd > 1e-12)
            for (int i = 0; i < N; ++i)
                if (std::isfinite(data.score(t, i, f)))
                    out[static_cast<std::size_t>(i) * K + k] = (clipped[i] - mean) / sd;
    }
    return out;
}
FactorRiskModel::FactorRiskModel(const MonthlyData& data) : data_(data) {
    for (auto& name : kStyleNames)
        if (std::find(data.signal_names.begin(), data.signal_names.end(), name) !=
            data.signal_names.end())
            styles_.push_back(name);
    k_ = 1 + kIndustries + static_cast<int>(styles_.size()) + kRiskOnly;
    for (int x : data.sector)
        if (x < 0 || x >= kIndustries)
            throw std::runtime_error("Sector codes must be 0 to 11");
    factor_returns.assign(static_cast<std::size_t>(data.T()) * k_, kNaN);
    residual_.assign(data.T(), 0.0);
    specific_.assign(data.T(), 0.0);
    for (int s = 0; s < data.T(); ++s)
        regress(s);
}
Vec FactorRiskModel::exposures(int t, const Ints& assets) const {
    const auto& d = data_;
    int S = static_cast<int>(styles_.size());
    auto styles = style_scores(d, t, styles_);
    auto risk = risk_only_scores(d, t);
    Vec X(assets.size() * k_, 0.0);
    for (std::size_t r = 0; r < assets.size(); ++r) {
        int i = assets[r];
        double* row = &X[r * k_];
        row[0] = d.beta[d.at(t, i)];
        row[1 + d.sector[d.at(t, i)]] = 1;
        for (int k = 0; k < S; ++k)
            row[1 + kIndustries + k] = styles[static_cast<std::size_t>(i) * S + k];
        for (int k = 0; k < kRiskOnly; ++k)
            row[1 + kIndustries + S + k] = risk[k][i];
    }
    return X;
}
void FactorRiskModel::regress(int s) {
    const auto& d = data_;
    Ints use;
    for (int i = 0; i < d.n(); ++i) {
        auto j = d.at(s, i);
        if (d.member[j] && d.tradeable[j] && d.has_return[j])
            use.push_back(i);
    }
    int m = static_cast<int>(use.size()), K = k_, free_k = kIndustries - 1, p = K - 1;
    if (m <= K)
        return;
    Vec raw(m), weight(m);
    for (int r = 0; r < m; ++r) {
        raw[r] = d.total_return[d.at(s, use[r])] - d.cash_return[s];
        weight[r] = std::sqrt(d.market_cap[d.at(s, use[r])]);
    }
    // Clipped returns for the factor returns only.
    double low = quantile(raw, .01), high = quantile(raw, .99);
    Vec returns(m);
    for (int r = 0; r < m; ++r)
        returns[r] = std::clamp(raw[r], low, high);
    double total = std::accumulate(weight.begin(), weight.end(), 0.0);
    for (auto& x : weight)
        x /= total;
    auto X = exposures(s, use);
    // The cap-weighted industry returns add to zero, so the market factor keeps the market.
    Vec cap(kIndustries, 0.0);
    for (int r = 0; r < m; ++r)
        for (int g = 0; g < kIndustries; ++g)
            cap[g] += d.market_cap[d.at(s, use[r])] * X[r * K + 1 + g];
    double cap_total = std::accumulate(cap.begin(), cap.end(), 0.0);
    for (auto& x : cap)
        x /= cap_total;
    auto free = orthogonal_complement(cap); // 12 x 11
    Vec design(static_cast<std::size_t>(m) * p), A(design.size()), b(m);
    for (int r = 0; r < m; ++r) {
        double* row = &design[static_cast<std::size_t>(r) * p];
        row[0] = X[r * K];
        for (int c = 0; c < free_k; ++c) {
            double x = 0;
            for (int g = 0; g < kIndustries; ++g)
                x += X[r * K + 1 + g] * free[g * free_k + c];
            row[1 + c] = x;
        }
        for (int c = 1 + kIndustries; c < K; ++c)
            row[c - 1] = X[r * K + c];
        double root = std::sqrt(weight[r]);
        for (int c = 0; c < p; ++c)
            A[static_cast<std::size_t>(r) * p + c] = row[c] * root;
        b[r] = returns[r] * root;
    }
    auto coef = least_squares(A, m, p, b);
    double* out = &factor_returns[static_cast<std::size_t>(s) * K];
    out[0] = coef[0];
    for (int g = 0; g < kIndustries; ++g) {
        double x = 0;
        for (int c = 0; c < free_k; ++c)
            x += free[g * free_k + c] * coef[1 + c];
        out[1 + g] = x;
    }
    for (int c = 1 + kIndustries; c < K; ++c)
        out[c] = coef[c - 1];
    // Specific risk keeps the extreme returns, and counts small and large companies alike.
    double squares = 0, specific = 0;
    for (int r = 0; r < m; ++r) {
        double fitted = 0;
        for (int c = 0; c < p; ++c)
            fitted += design[static_cast<std::size_t>(r) * p + c] * coef[c];
        squares += (raw[r] - fitted) * (raw[r] - fitted);
        double vol = d.idio_vol[d.at(s, use[r])];
        specific += vol * vol;
    }
    residual_[s] = 12 * squares / m;
    specific_[s] = specific / m;
}
std::pair<Vec, double> FactorRiskModel::covariance(int t) const {
    int K = k_;
    Vec prior(static_cast<std::size_t>(K) * K, 0.0);
    for (int c = 0; c < K; ++c) {
        double vol = c == 0             ? kPriorMarketVol
                     : c <= kIndustries ? kPriorIndustryVol
                                        : kPriorStyleVol;
        prior[c * K + c] = vol * vol;
    }
    // Month s ends at the close of date s + 1, so only months s <= t - 2 are used.
    int end = std::max(0, t - 1);
    Ints months;
    for (int s = std::max(0, end - kWindow); s < end; ++s) {
        bool finite = true;
        for (int c = 0; c < K; ++c)
            finite = finite && std::isfinite(factor_returns[static_cast<std::size_t>(s) * K + c]);
        if (finite)
            months.push_back(s);
    }
    if (months.empty())
        return {prior, kPriorSpecificRatio};
    std::size_t M = months.size();
    Vec weight(M);
    for (std::size_t j = 0; j < M; ++j)
        weight[j] = std::pow(.5, (months.back() - months[j]) / kHalfLife);
    double total = std::accumulate(weight.begin(), weight.end(), 0.0);
    for (auto& x : weight)
        x /= total;
    Vec mean(K, 0.0);
    for (std::size_t j = 0; j < M; ++j)
        for (int c = 0; c < K; ++c)
            mean[c] += weight[j] * factor_returns[static_cast<std::size_t>(months[j]) * K + c];
    Vec sample(static_cast<std::size_t>(K) * K, 0.0);
    for (std::size_t j = 0; j < M; ++j) {
        const double* f = &factor_returns[static_cast<std::size_t>(months[j]) * K];
        for (int a = 0; a < K; ++a)
            for (int b = 0; b < K; ++b)
                sample[a * K + b] += 12 * weight[j] * (f[a] - mean[a]) * (f[b] - mean[b]);
    }
    double trust = M / (M + kPriorMonths), residual = 0, specific = 0;
    for (std::size_t j = 0; j < M; ++j) {
        residual += weight[j] * residual_[months[j]];
        specific += weight[j] * specific_[months[j]];
    }
    double ratio =
        trust * (residual / std::max(specific, 1e-12)) + (1 - trust) * kPriorSpecificRatio;
    for (std::size_t j = 0; j < sample.size(); ++j)
        sample[j] = trust * sample[j] + (1 - trust) * prior[j];
    return {sample, std::clamp(ratio, .3, 1.5)};
}
FactorRiskModel::ForOptimizer FactorRiskModel::for_optimizer(int t, const Ints& assets) const {
    // The covariance is rotated so that its factors are independent. Column 0 is the market
    // beta with zero variance: the optimizer reads it for the beta limit only.
    auto [cov, ratio] = covariance(t);
    int K = k_;
    Vec values, vectors;
    symmetric_eigen(cov, K, values, vectors);
    auto B = exposures(t, assets);
    ForOptimizer out;
    std::size_t n = assets.size();
    out.X.assign(n * (K + 1), 0.0);
    for (std::size_t r = 0; r < n; ++r) {
        out.X[r * (K + 1)] = B[r * K];
        for (int c = 0; c < K; ++c) {
            double x = 0;
            for (int a = 0; a < K; ++a)
                x += B[r * K + a] * vectors[a * K + c];
            out.X[r * (K + 1) + 1 + c] = x;
        }
    }
    out.variances.push_back(0);
    for (double v : values)
        out.variances.push_back(std::max(v, 0.0));
    for (int i : assets)
        out.specific.push_back(data_.idio_vol[data_.at(t, i)] * std::sqrt(ratio));
    return out;
}
} // namespace talsopt
