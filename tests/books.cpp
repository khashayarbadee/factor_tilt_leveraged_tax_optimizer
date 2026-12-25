// Full sales, required book sizes, netting for lt_only investors and solver rounding.
// Expected tax amounts are hand calculations shown in the comments.
#include "talsopt/backtest.hpp"
#include "talsopt/book.hpp"
#include "talsopt/dates.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <doctest/doctest.h>
#include <filesystem>
#include <functional>
using namespace talsopt;
using doctest::Approx;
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
TEST_CASE("A wider short zone lets more stocks open short") {
    const int n = 40;
    std::vector<bool> none(n, false);
    Vec alpha(n);
    for (int i = 0; i < n; ++i)
        alpha[i] = i;
    auto short_only = [&](std::optional<double> share) {
        auto s = book_sides(Vec(n, 0), alpha, Vec(n, .1), Vec(n, .05), Vec(n, 1.), 1.3, .3, none,
                            none, none, share);
        Ints out;
        for (int i = 0; i < n; ++i)
            if (s.block_long[i] && !s.block_short[i])
                out.push_back(i);
        return out;
    };
    auto plain = short_only(std::nullopt), wide = short_only(.5);
    CHECK(wide.size() > plain.size());
    for (int i : plain)
        CHECK(std::find(wide.begin(), wide.end(), i) != wide.end());
    CHECK(wide.back() < n / 2 + 1); // still the lowest forecasts only
}
TEST_CASE("A tax-blind optimizer can ignore wash sales") {
    auto ds = priced_days({0, 40, 69, 71}, {100, 80, 80, 80});
    auto cfg = default_config();
    cfg["tax"]["aversion"] = 0;
    Ledger ledger(ds, cfg);
    ledger.open_position(0, 100, 0);
    ledger.close_position(0, 100, 1);
    cfg["tax"]["wash_sale_avoidance"] = "when_tax_aware";
    auto f = optimizer_flags(ledger, 0, 69);
    CHECK_FALSE((f.block_add || f.block_open_long || f.block_open_short || f.lookback));
    cfg["tax"]["aversion"] = 1;
    f = optimizer_flags(ledger, 0, 69);
    CHECK((!f.block_add && f.block_open_long && !f.block_open_short && !f.lookback));
}
TEST_CASE("Holding horizon and tracking-error limit reach the optimizer") {
    auto ds = generate("small");
    auto plain = resolve_config(Json::object());
    auto yearly = resolve_config(
        {{"risk", {{"horizon_years", 1}}}, {"tilt", {{"limit_te_at_target", true}}}});
    Ledger ledger(ds, plain);
    auto alpha = alpha_vector(ds, plain, 0, 1);
    auto q = build_qp_inputs(ds, plain, ledger, 0, ledger.nav(0), alpha, true);
    CHECK(q.delta == Approx(plain["run"]["rebalance_days"].get<double>() / 252));
    CHECK_FALSE(q.te_limit);
    Ledger other(ds, yearly);
    q = build_qp_inputs(ds, yearly, other, 0, ledger.nav(0), alpha, true);
    CHECK(q.delta == 1);
    REQUIRE(q.te_limit);
    CHECK(*q.te_limit == yearly["tilt"]["te_target"].get<double>());
}
static std::string message_of(const std::function<void()>& action) {
    try {
        action();
    } catch (const std::exception& e) {
        return e.what();
    }
    return {};
}
TEST_CASE("Lowest cost per trade, and settings the daily engine refuses") {
    auto ds = generate("small");
    auto kappa = kappa_vector(ds, resolve_config({{"costs", {{"min_cost_bps", 4}}}}));
    CHECK(*std::min_element(kappa.begin(), kappa.end()) >= 4e-4 - 1e-12);
    for (Json bad : {Json{{"tax", {{"savings_growth", "strategy"}}}},
                     Json{{"tilt", {{"mode", "exposure"}, {"exposure", .3}}}},
                     Json{{"run", {{"start_mode", "aged"}}}}})
        CHECK(message_of([&] { run_backtest(ds, bad); }).find("monthly engine only") !=
              std::string::npos);
}
// The daily problem of the limit and exposure tests below, on made-up data: strong tilt, little
// risk aversion, no trading cost or tax. The expected answers come from the Python sister project's
// Clarabel solver at a tolerance of 1e-11.
static QpInputs strong_tilt() {
    auto ds = generate("small");
    auto cfg = resolve_config({{"tilt", {{"strength", 3}}},
                               {"risk", {{"aversion", 1}}},
                               {"tax", {{"aversion", 0}}},
                               {"costs", {{"spread_mult", 0}, {"impact_coeff", 0}}}});
    Ledger ledger(ds, cfg);
    auto q = build_qp_inputs(ds, cfg, ledger, 0, ledger.nav(0), alpha_vector(ds, cfg, 0, 3), true);
    for (int i = 0; i < q.n; ++i)
        q.exposure_signal.push_back((i % 2 ? -1 : 1) * (1 + i % 5) / 3.);
    return q;
}
static double exposure_of(const QpInputs& q, const Vec& w) {
    double sum = 0;
    for (int i = 0; i < q.n; ++i)
        sum += q.exposure_signal[i] * (w[i] - q.wb[i]);
    return sum;
}
TEST_CASE("Hard tracking-error limit gives the answer of Python's solver") {
    auto q = strong_tilt();
    Ints signs(q.n, 0);
    auto solve = [&](std::optional<double> limit) {
        q.te_limit = limit;
        auto r = solve_qp(q, signs, 1e-8, 200000);
        REQUIRE(r.ok());
        CHECK(r.max_violation < 1e-6);
        return r;
    };
    auto free = solve({});
    CHECK(std::abs(tracking_error(q, free.w) - .0701873771) < 1e-6);
    CHECK(free.n_rows == 375);
    // A limit that does not bind changes nothing.
    CHECK(solve(.08).w == free.w);
    // A limit that binds is met exactly, at the least cost.
    auto held = solve(.06);
    CHECK(std::abs(tracking_error(q, held.w) - .06) < 1e-7);
    CHECK(std::abs(*held.objective + .003913247726) < 1e-7);
    const std::pair<int, double> expected[] = {
        {0, .01765797990}, {1, -.02773358727}, {2, .05}, {7, .004200322515}, {20, 0}, {33, .05}};
    for (auto [i, w] : expected)
        CHECK(std::abs(held.w[i] - w) < 1e-5);
    CHECK(held.n_vars == 259);
    CHECK(held.n_rows == 377);
    // Limits that no portfolio can meet are passed by as little as possible, not failed.
    for (double limit : {.05, 1e-6}) {
        auto floor = solve(limit);
        CHECK(std::abs(tracking_error(q, floor.w) - .0515263437) < 1e-6);
        CHECK(std::abs(*floor.objective - (.0515263437 * .0515263437 - limit * limit) * 1000) <
              .005);
    }
}
TEST_CASE("Pinned signal exposure gives the answer of Python's solver") {
    auto q = strong_tilt();
    Ints signs(q.n, 0);
    struct Case {
        double target;
        bool at_least;
        double exposure, te, objective;
    };
    for (auto [target, at_least, exposure, te, objective] :
         {Case{.3, false, .3, .0675659137, -.003982957347},
          Case{.3, true, .3, .0675659137, -.003982957347},
          // A floor below the exposure that is best anyway does not bind; a pinned level does.
          Case{-.2, true, -.0050972767, .0701873770, -.004087797426},
          Case{-.2, false, -.2, .0694110287, -.004011519488},
          // Out of reach: as close as the other limits allow.
          Case{50, false, .5948298258, .0673077735, 494.148442694137}}) {
        q.exposure_target = target;
        q.exposure_at_least = at_least;
        auto r = solve_qp(q, signs, 1e-8, 200000);
        CAPTURE(target);
        CAPTURE(at_least);
        REQUIRE(r.ok());
        // Looser than the limits themselves: near the best answer this objective is almost flat.
        CHECK(std::abs(exposure_of(q, r.w) - exposure) < 5e-5);
        CHECK(std::abs(tracking_error(q, r.w) - te) < 5e-6);
        CHECK(*r.objective == Approx(objective).epsilon(1e-4));
        CHECK(r.max_violation < 1e-6);
        CHECK(r.n_vars == 260);
        CHECK(r.n_rows == 378);
    }
    // Both at once.
    q.exposure_target = .3;
    q.te_limit = .06;
    auto r = solve_qp(q, signs, 1e-8, 200000);
    REQUIRE(r.ok());
    CHECK(std::abs(exposure_of(q, r.w) - .3) < 1e-6);
    CHECK(std::abs(tracking_error(q, r.w) - .06) < 1e-7);
    CHECK(std::abs(*r.objective + .003835104299) < 1e-7);
}
TEST_CASE("A solve that runs out of iterations is reported, not raised") {
    auto q = strong_tilt();
    for (std::optional<double> limit : {std::optional<double>(), std::optional<double>(.06)}) {
        q.te_limit = limit;
        auto r = solve_qp(q, Ints(q.n, 0), 1e-10, 10);
        CHECK_FALSE(r.ok());
        CHECK(r.w.empty());
    }
}
TEST_CASE("A month that OSQP does not settle at its usual pace is solved at a slower one") {
    // The fourth rebalance of this run, with the data written to files and read back. Unsolved, it
    // was taken for a month that breaks the turnover limit, and the limit was lifted; Python's
    // default solver solves it inside the limit.
    auto folder = std::filesystem::temp_directory_path() /
                  ("talsopt-slower-pace-" +
                   std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    write_dataset(generate("small"), folder);
    auto ds = load_dataset(folder);
    std::error_code error;
    std::filesystem::remove_all(folder, error);
    auto cfg = load_config("examples/long_only_100_0.json", {"run.end_date=2015-04-02"});
    auto result = run_backtest(ds, cfg);
    CHECK(result.summary["counts"]["rebalances"] == 4);
    CHECK(result.summary["warnings"].empty());
    CHECK(result.log.back().turnover <= cfg["exposure"]["turnover_max"].get<double>() + 1e-6);
}
