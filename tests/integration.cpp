#include "talsopt/backtest.hpp"
#include "talsopt/dates.hpp"
#include <cmath>
#include <doctest/doctest.h>
#include <fstream>
#include <regex>
#include <set>
using namespace talsopt;
TEST_CASE("Every setting is in the guide, and only settings that exist") {
    std::set<std::string> settings, named;
    std::ifstream spec("config/spec.json"), guide("docs/settings.md");
    REQUIRE(spec);
    REQUIRE(guide);
    const Json rules = Json::parse(spec);
    for (auto& [key, rule] : rules.items())
        settings.insert(key);
    std::regex setting("`([a-z_]+\\.[a-z_]+)`");
    for (std::string line; std::getline(guide, line);) {
        if (line.rfind("| `", 0) != 0)
            continue;
        std::string cell = line.substr(1, line.find('|', 1) - 1);
        for (std::sregex_iterator m(cell.begin(), cell.end(), setting), end; m != end; ++m)
            named.insert((*m)[1]);
    }
    CHECK(named == settings);
}
TEST_CASE("Configuration validation") {
    CHECK(resolve_config(Json::object(), {"tax.st_rate=0.35"})["tax"]["st_rate"] == .35);
    CHECK_THROWS(resolve_config({{"tax", {{"foo", 0}}}}));
    CHECK_THROWS(resolve_config({{"exposure", {{"short_max", -1}}}}));
    CHECK_THROWS(resolve_config({{"tax", {{"lot_policy", "fifo"}}}}));
}
TEST_CASE("Backtest invariants and deterministic repeats") {
    auto ds = generate("tiny");
    auto cfg = resolve_config({{"run", {{"end_date", iso_from_days(ds.dates[125])}}}});
    auto a = run_backtest(ds, cfg), b = run_backtest(ds, cfg);
    REQUIRE(a.equity.size() == 126);
    CHECK(a.log.size() == 6);
    CHECK(a.weights.size() == b.weights.size());
    CHECK(a.summary["counts"]["failed_hold"] == 0);
    for (auto& r : a.log) {
        CHECK(r.violation < 1e-5);
        if (r.f1 && r.f2)
            CHECK(*r.f2 >= *r.f1 - 1e-9);
    }
    for (std::size_t t = 0; t < a.equity.size(); ++t) {
        CHECK(a.equity[t].nav_pre == b.equity[t].nav_pre);
        CHECK(a.equity[t].after_tax_value == b.equity[t].after_tax_value);
        CHECK(std::abs(a.equity[t].nav_pre + a.equity[t].tax_account -
                       a.equity[t].after_tax_value) < 1e-7);
    }
}
TEST_CASE("Benchmark replication and liquidation") {
    auto ds = generate("small");
    auto cfg = default_config();
    cfg["run"]["end_date"] = iso_from_days(ds.dates[251]);
    cfg["tilt"]["strength"] = 0;
    // A required short book cannot copy the benchmark, so this check holds a 100/0 book.
    cfg["exposure"]["long_max"] = 1.;
    cfg["exposure"]["short_max"] = 0.;
    // The required-book rows cost OSQP accuracy: at eps 1e-8 it stops at 2.5e-6 tracking error,
    // as does the Python sister project's OSQP backend. A tighter tolerance reaches 1.5e-8.
    cfg["solver"]["eps"] = 1e-10;
    cfg["tax"]["aversion"] = 0;
    cfg["tax"]["wash_sale"] = false;
    cfg["costs"]["spread_mult"] = 0;
    cfg["costs"]["impact_coeff"] = 0;
    cfg["costs"]["borrow_cost_annual"] = 0;
    cfg["costs"]["cash_rate_annual"] = 0;
    auto r = run_backtest(ds, cfg, {}, 0);
    auto m = r.summary["pre_liquidation"];
    CHECK(std::abs(m["cagr_pretax"].get<double>() - m["cagr_bench_pretax"].get<double>()) < .0005);
    for (auto& row : r.log)
        CHECK(row.te < 1e-6);
    cfg["run"]["liquidate_at_end"] = true;
    r = run_backtest(ds, cfg, {}, 0);
    CHECK(r.summary.contains("post_liquidation"));
    CHECK(std::abs(r.equity.back().long_weight) < 1e-10);
    CHECK(std::abs(r.equity.back().short_weight) < 1e-10);
}
TEST_CASE("Tracking error calibration") {
    auto ds = generate("small");
    auto cfg = default_config();
    cfg["tilt"]["mode"] = "te_target";
    cfg["tilt"]["te_target"] = .02;
    cfg["exposure"]["long_max"] = 1.;
    cfg["exposure"]["short_max"] = 0.;
    auto r = calibrate_tilt(ds, cfg, 0);
    CHECK(r.warning.empty());
    CHECK(std::abs(r.te - .02) <= 1e-4);
    CHECK(r.multiplier >= 0);
}
