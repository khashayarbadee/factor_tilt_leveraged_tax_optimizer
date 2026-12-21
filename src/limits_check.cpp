// Did the beta band and the industry limit hold at every rebalance?
#include "talsopt/backtest.hpp"
#include <algorithm>
#include <cmath>
#include <map>
namespace talsopt {
// A gap this far past its limit counts as outside it (solver rounding).
static constexpr double kLimitSlack = 1e-5;
LimitRow limit_row(int day, const QpInputs& q, const Vec& w) {
    double index_beta = 0, portfolio_beta = 0;
    std::map<int, double> industry;
    for (int i = 0; i < q.n; ++i) {
        index_beta += q.X[i * q.k] * q.wb[i];
        portfolio_beta += q.X[i * q.k] * w[i];
        industry[q.sector[i]] += w[i] - q.wb[i];
    }
    double largest = 0;
    for (auto [sector, gap] : industry)
        largest = std::max(largest, std::abs(gap));
    return {day, index_beta, portfolio_beta, portfolio_beta - index_beta, largest};
}
Json limit_summary(const std::vector<LimitRow>& rows, const Config& cfg) {
    if (rows.empty())
        return Json::object();
    double beta_band = cfg["exposure"]["beta_tol"],
           industry_limit = cfg["exposure"]["sector_active_max"];
    double beta_largest = 0, industry_largest = 0;
    int beta_outside = 0, industry_outside = 0;
    for (const auto& r : rows) {
        double gap = std::abs(r.beta_gap);
        beta_largest = std::max(beta_largest, gap);
        industry_largest = std::max(industry_largest, r.largest_industry_gap);
        beta_outside += gap > beta_band + kLimitSlack;
        industry_outside += r.largest_industry_gap > industry_limit + kLimitSlack;
    }
    // Beta must stay within beta_band of the index's own beta (0.05 = 0.95 to 1.05 times).
    // Each industry's weight may differ from the index's by industry_limit of the portfolio.
    return {{"beta_band_allowed", beta_band},
            {"beta_gap_largest", beta_largest},
            {"months_beta_outside", beta_outside},
            {"industry_limit_allowed", industry_limit},
            {"industry_gap_largest", industry_largest},
            {"months_industry_outside", industry_outside}};
}
} // namespace talsopt
