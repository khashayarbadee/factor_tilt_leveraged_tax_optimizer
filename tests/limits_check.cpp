// The beta band and the industry limit, and the report that shows they held.
#include "talsopt/backtest.hpp"
#include "talsopt/dates.hpp"
#include <cmath>
#include <doctest/doctest.h>
using namespace talsopt;
TEST_CASE("Beta band and industry limit default to five percent") {
    auto exposure = default_config()["exposure"];
    CHECK(exposure["beta_tol"] == .05);          // beta 0.95 to 1.05 times the index's beta
    CHECK(exposure["sector_active_max"] == .05); // each industry within 5% of the index weight
}
TEST_CASE("Limit row by hand") {
    // Two industries. Betas 1.2, 0.8, 1.0; index 50/30/20, portfolio 60/20/20.
    QpInputs q;
    q.n = 3;
    q.k = 1;
    q.X = {1.2, .8, 1.};
    q.wb = {.5, .3, .2};
    q.sector = {0, 1, 1};
    auto row = limit_row(7, q, {.6, .2, .2});
    CHECK(row.index_beta == doctest::Approx(.6 + .24 + .2));  // 1.04
    CHECK(row.portfolio_beta == doctest::Approx(.72 + .16 + .2)); // 1.08
    CHECK(row.beta_gap == doctest::Approx(.04));
    CHECK(row.largest_industry_gap == doctest::Approx(.1)); // +10% and -10%
    auto summary = limit_summary({row}, resolve_config({{"exposure", {{"beta_tol", .03}}}}));
    CHECK(summary["months_beta_outside"] == 1);
    CHECK(summary["months_industry_outside"] == 1);
    CHECK(summary["beta_band_allowed"] == .03);
}
TEST_CASE("Beta band and industry limit hold at every rebalance") {
    auto ds = generate("small");
    auto cfg = resolve_config({{"run", {{"end_date", iso_from_days(ds.dates[251])}}},
                               {"exposure", {{"beta_tol", .03}, {"sector_active_max", .04}}}});
    auto r = run_backtest(ds, cfg);
    const auto& check = r.summary["limits_check"];
    CHECK(check["beta_band_allowed"] == .03);
    CHECK(check["industry_limit_allowed"] == .04);
    CHECK(check["months_beta_outside"] == 0);
    CHECK(check["months_industry_outside"] == 0);
    CHECK(check["beta_gap_largest"].get<double>() <= .03 + 1e-5);
    CHECK(check["industry_gap_largest"].get<double>() <= .04 + 1e-5);
    REQUIRE(r.limits.size() == r.log.size());
    for (std::size_t j = 0; j < r.limits.size(); ++j) {
        const auto& x = r.limits[j];
        CHECK(std::abs(x.portfolio_beta - x.index_beta - x.beta_gap) < 1e-12);
        CHECK(x.date == r.log[j].date);
    }
}
