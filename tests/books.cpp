// Full sales, required book sizes, netting for lt_only investors and solver rounding.
// Expected tax amounts are hand calculations shown in the comments.
#include "talsopt/backtest.hpp"
#include "talsopt/book.hpp"
#include "talsopt/dates.hpp"
#include <cmath>
#include <doctest/doctest.h>
using namespace talsopt;
static Dataset priced_days(Ints days, Vec prices) {
    auto d = generate("tiny");
    d.dates = days;
    d.close.clear();
    for (double p : prices)
        for (int i = 0; i < d.n(); ++i)
            d.close.push_back(p);
    d.dividend = Vec(d.close.size(), 0);
    return d;
}
static Config lt_only(bool wash) {
    auto cfg = default_config();
    cfg["tax"]["wash_sale"] = wash;
    cfg["tax"]["aversion"] = 0;
    cfg["tax"]["investor_type"] = "lt_only";
    return cfg;
}
TEST_CASE("A full sale leaves nothing behind") {
    auto ds = generate("tiny");
    auto cfg = resolve_config();
    for (double side : {1., -1.}) {
        Ledger ledger(ds, cfg);
        for (double shares : {33.3333333, .1, 7.7777777}) // several lots with awkward sizes
            ledger.open_position(0, side * shares, 0);
        Vec target(ds.n(), 0);
        target[0] = side * 1e-9; // what a solver returns for "nothing"
        execute(ledger, 0, ledger.nav(0), target);
        CHECK(ledger.book.lots(0).empty());
        CHECK(ledger.positions()[0] == 0);
    }
}
static RunResult small_run(int days, Json run = Json::object(), Json exposure = Json::object()) {
    auto ds = generate("small");
    run["end_date"] = iso_from_days(ds.dates[days - 1]);
    return run_backtest(ds, resolve_config({{"run", run}, {"exposure", exposure}}));
}
TEST_CASE("Required books are held") {
    for (auto [l, s] : std::vector<std::pair<double, double>>{{1., 0.}, {1.3, .3}, {1.5, .5}}) {
        auto r = small_run(252, Json::object(), {{"long_max", l}, {"short_max", s}});
        INFO(l << "/" << s);
        for (auto& row : r.log) {
            CHECK(std::abs(row.longw - l) <= 1e-4);
            CHECK(std::abs(row.shortw - s) <= 1e-4);
            CHECK(row.status == "optimal");
        }
        CHECK(r.summary["counts"]["book_short"] == 0);
    }
}
TEST_CASE("An appreciated start sells holdings to build the short book") {
    auto r = small_run(126, {{"start_mode", "appreciated"}});
    // Every stock starts long, and a holding cannot turn short within one rebalance.
    CHECK(std::abs(r.log[0].shortw) <= 1e-6);
    for (std::size_t j = 2; j < r.log.size(); ++j)
        CHECK(std::abs(r.log[j].shortw - .3) <= 1e-4);
    CHECK(r.summary["counts"]["book_short"].get<int>() >= 1);
}
TEST_CASE("Required books must fit the net limits") {
    CHECK_THROWS(resolve_config({{"exposure", {{"long_max", 1.3}, {"short_max", .2}}}}));
    CHECK_NOTHROW(resolve_config(
        {{"exposure", {{"long_max", 1.3}, {"short_max", .2}, {"book_rule", "ceiling"}}}}));
}
TEST_CASE("Flat stocks open on one side only") {
    int n = 10;
    std::vector<bool> none(n, false);
    Vec alpha(n);
    for (int i = 0; i < n; ++i)
        alpha[i] = i;
    auto s = book_sides(Vec(n, 0), alpha, Vec(n, .5), Vec(n, .2), Vec(n, 1.), 1.3, .3, none, none,
                        none);
    for (int i = 0; i < n; ++i) {
        CHECK(s.block_long[i] != s.block_short[i]);
        CHECK_FALSE(s.exit_names[i]);
    }
    CHECK((s.block_long[0] && !s.block_short[0])); // lowest forecast: short only
    CHECK((s.block_short[n - 1] && !s.block_long[n - 1]));
}
TEST_CASE("lt_only nets short-term items within a year") {
    // $3,000 short-term gain and $3,000 short-term loss in one year: no tax.
    auto d = priced_days({0, 40}, {100, 130});
    auto cfg = lt_only(false);
    for (bool gain_first : {true, false}) {
        Ledger l(d, cfg);
        l.open_position(0, 100, 0);  // long: gains 3,000
        l.open_position(1, -100, 0); // short: loses 3,000
        for (int asset : gain_first ? Ints{0, 1} : Ints{1, 0})
            l.close_position(asset, 100, 1);
        CHECK(std::abs(l.counters.capital_tax) < 1e-9);
        CHECK(std::abs(l.tax_account) < 1e-9);
    }
}
TEST_CASE("lt_only does not net across years") {
    // Gain of 3,000 taxed at 40.8% in 1970; loss of 3,000 worth 23.8% in 1971.
    auto d = priced_days({0, 40, 400}, {100, 130, 100});
    auto cfg = lt_only(false);
    Ledger l(d, cfg);
    l.open_position(0, 100, 0);
    l.close_position(0, 100, 1);
    l.open_position(1, 100, 1);
    l.close_position(1, 100, 2);
    CHECK(l.counters.capital_tax == doctest::Approx(3000 * .408 - 3000 * .238));
}
TEST_CASE("lt_only wash sale restores the netting") {
    auto d = priced_days({0, 40, 45}, {100, 80, 85});
    auto cfg = lt_only(true);
    Ledger l(d, cfg);
    l.open_position(0, 100, 0);  // loses 2,000
    l.open_position(1, -150, 0); // gains 3,000
    l.close_position(1, 150, 1);
    l.close_position(0, 100, 1);
    CHECK(l.counters.capital_tax == doctest::Approx(1000 * .408));
    l.open_position(0, 100, 2); // wash sale: the loss is disallowed again
    CHECK(l.counters.capital_tax == doctest::Approx(3000 * .408));
}
TEST_CASE("lt_only optimizer rate follows the year-to-date net") {
    Lot lot{0, 100, false, 100, 0, 0, 0};
    Rates r{.408, .238, .238};
    CHECK(lot_tax_rate(lot, 80, 40, r, "lt_only", false, 0) == doctest::Approx(.238 * -.25));
    CHECK(lot_tax_rate(lot, 80, 40, r, "lt_only", false, 500) == doctest::Approx(.408 * -.25));
    CHECK(lot_tax_rate(lot, 125, 40, r, "lt_only", false, 0) == doctest::Approx(.408 * .2));
    CHECK(lot_tax_rate(lot, 125, 40, r, "lt_only", false, -500) == doctest::Approx(.238 * .2));
}
TEST_CASE("Solver rounding does not trigger the fallback") {
    // A stage-2 objective a hair below stage 1 is rounding; a clear drop is a failure.
    CHECK_FALSE(breaks_bound(-3e-3 - 1.5e-9, -3e-3));
    CHECK_FALSE(breaks_bound(-250 - 1e-5, -250)); // relative to the objective's size
    CHECK(breaks_bound(-3e-3 - 1e-6, -3e-3));
    CHECK(breaks_bound(-250 - 1e-3, -250));
}
