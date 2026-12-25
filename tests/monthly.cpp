// Monthly engine: corporate actions checked by hand, the risk model, and whole runs on made-up
// data. A port of the Python sister project's tests/test_monthly.py.
#include "talsopt/csv.hpp"
#include "talsopt/dates.hpp"
#include "talsopt/monthly.hpp"
#include <chrono>
#include <cmath>
#include <doctest/doctest.h>
#include <fstream>
#include <functional>
namespace fs = std::filesystem;
using namespace talsopt;
using doctest::Approx;
static constexpr int kToday = 20000;
// Index members at their weights: no tilt, shorts, trading costs or taxes.
static const Json kPassive = {
    {"tilt", {{"strength", 0}}},
    {"exposure",
     {{"long_max", 1.0},
      {"short_max", 0},
      {"net_min", 0.999999},
      {"net_max", 1.0},
      {"beta_tol", 5},
      {"sector_active_max", 1},
      {"turnover_max", 100},
      {"participation_max", 1000},
      {"max_pos_long", 1},
      {"book_rule", "ceiling"}}},
    {"costs", {{"spread_mult", 0}, {"impact_coeff", 0}}},
    {"tax",
     {{"st_rate", 0}, {"lt_rate", 0}, {"div_rate", 0}, {"aversion", 0}, {"wash_sale", false}}},
    {"risk", {{"aversion", 1000}}}};
static Json tilted(Json extra = Json::object()) {
    Json cfg = {{"exposure", {{"max_pos_long", 0.08}}}};
    cfg.merge_patch(extra);
    return cfg;
}
// A folder of this test process only, so parts of the suite can run at the same time.
static fs::path test_folder(const std::string& name) {
    static const struct Root {
        fs::path path = fs::temp_directory_path() /
                        ("talsopt-monthly-" +
                         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        ~Root() {
            std::error_code error;
            fs::remove_all(path, error);
        }
    } root;
    auto dir = root.path / name;
    fs::create_directories(dir);
    return dir;
}
static const MonthlyData& data() {
    static const MonthlyData d = [] {
        auto dir = test_folder("stocks60_months30_seed7");
        write_monthly_data(dir, 60, 30, 7);
        return load_monthly_data(dir);
    }();
    return d;
}
static const MonthlyResult& tilted_run() {
    static const MonthlyResult r = run_monthly_backtest(data(), tilted());
    return r;
}
// A three-stock account holding the given (asset, shares, basis, days held) lots.
struct Account {
    Dataset ds;
    Config cfg = resolve_config({{"tax", {{"wash_sale", false}}}});
    Ledger ledger;
    struct Holding {
        int asset;
        double shares, basis;
        int held;
    };
    explicit Account(std::vector<Holding> lots, double cash = 0, double price = 50)
        : ds(prices(price)), ledger(ds, cfg, 0, std::map<int, std::array<double, 3>>{}) {
        ledger.cash = cash;
        for (auto& x : lots)
            ledger.book.add({x.asset, std::abs(x.shares), x.shares < 0, x.basis, kToday - x.held,
                             kToday - x.held, 0});
    }
    static Dataset prices(double price) {
        Dataset d;
        d.asset_ids = {"a", "b", "c"};
        d.dates = {kToday, kToday + 30};
        d.close.assign(6, price);
        d.borrow_fee_annual.assign(3, 0);
        return d;
    }
};
TEST_CASE("Stock merger moves cost and holding period") {
    Account a({{0, 100, 30, 500}});
    CHECK(merger(a.ledger, 0, 1, .5, 0, 50, 50, 0, kToday) == "tax_free_exchange");
    auto& lots = a.ledger.book.lots(1);
    REQUIRE(lots.size() == 1);
    CHECK(lots.front().shares == 50);
    CHECK(lots.front().basis == 60);
    CHECK(lots.front().acquire_day == kToday - 500);
    CHECK(a.ledger.book.position_shares(0) == 0);
    CHECK(a.ledger.counters.lt_gain == 0);
}
TEST_CASE("Cash-and-stock merger taxes the gain up to the cash") {
    Account a({{0, 100, 30, 500}});
    CHECK(merger(a.ledger, 0, 1, .5, 20, 30, 50, 0, kToday) == "exchange_with_cash");
    auto& lot = a.ledger.book.lots(1).front();
    // Gain of 20 per share, all of it covered by the 20 of cash: the cost does not change.
    CHECK(a.ledger.counters.lt_gain == Approx(2000));
    CHECK(lot.shares * lot.basis == Approx(3000));
    CHECK(a.ledger.cash == Approx(2000));
}
TEST_CASE("Cash-and-stock merger does not allow a loss") {
    Account a({{0, 100, 90, 10}});
    merger(a.ledger, 0, 1, 1, 20, 30, 50, 0, kToday);
    CHECK(a.ledger.counters.st_loss == 0);
    CHECK(a.ledger.counters.st_gain == 0);
    CHECK(a.ledger.book.lots(1).front().basis == Approx(70));
}
TEST_CASE("Mostly cash merger is a sale") {
    Account a({{0, 100, 30, 500}});
    CHECK(merger(a.ledger, 0, 1, .1, 45, 5, 50, 0, kToday) == "sold_and_rebought");
    auto& lot = a.ledger.book.lots(1).front();
    CHECK(a.ledger.counters.lt_gain == Approx(2000));
    CHECK(lot.shares == Approx(10));
    CHECK(lot.basis == 50);
    CHECK(lot.acquire_day == kToday);
    CHECK(a.ledger.cash + lot.shares * lot.basis == Approx(5000));
}
TEST_CASE("Merger without prices for the new stock is a sale") {
    Account a({{0, -100, 80, 40}}, 8000);
    CHECK(merger(a.ledger, 0, -1, 0, 0, 0, 50, 0, kToday) == "sold");
    CHECK(a.ledger.cash == Approx(3000));
    CHECK(a.ledger.counters.st_gain == Approx(3000));
}
TEST_CASE("Spin-off splits cost and keeps the holding period") {
    Account a({{0, 100, 40, 400}});
    spin_off(a.ledger, 0, 1, .5, .25, 12, kToday);
    auto &parent = a.ledger.book.lots(0).front(), &child = a.ledger.book.lots(1).front();
    CHECK(parent.basis == Approx(30));
    CHECK(child.shares == 50);
    CHECK(child.basis == 20);
    CHECK(child.acquire_day == kToday - 400);
    CHECK(parent.shares * parent.basis + child.shares * child.basis == Approx(4000));
    CHECK(a.ledger.counters.lt_gain == 0);
}
TEST_CASE("Spin-off without prices is taken in cash") {
    Account a({{0, -100, 40, 40}}, 8000);
    spin_off(a.ledger, 0, -1, .5, .25, 12, kToday);
    // A short pays the value away: 12 paid against a quarter of the 40 sale price.
    CHECK(a.ledger.cash == Approx(6800));
    CHECK(a.ledger.counters.st_loss == Approx(200));
    CHECK(a.ledger.book.lots(0).front().basis == Approx(30));
}
TEST_CASE("Special payments") {
    Account a({{0, 100, 2, 500}});
    reduce_basis(a.ledger, 0, 3, kToday);
    CHECK(a.ledger.book.lots(0).front().basis == 0);
    CHECK(a.ledger.counters.lt_gain == Approx(100));
    capital_gain_distribution(a.ledger, 0, 1, kToday);
    CHECK(a.ledger.counters.lt_gain == Approx(200));
    CHECK(a.ledger.cash == Approx(400));
    Account s({{0, -100, 40, 40}}, 8000);
    capital_gain_distribution(s.ledger, 0, 1, kToday);
    CHECK(s.ledger.counters.st_loss == Approx(100));
    CHECK(s.ledger.cash == Approx(7900));
    Account kept({{0, 100, 45, 500}});
    cash_with_stock_kept(kept.ledger, 0, 10, 50, kToday);
    CHECK(kept.ledger.counters.lt_gain == Approx(1000));
    CHECK(kept.ledger.book.lots(0).front().basis == Approx(45));
}
TEST_CASE("Risk model uses only finished months") {
    FactorRiskModel model(data());
    auto before = model.covariance(12).first;
    int k = model.k();
    std::fill(model.factor_returns.begin() + 11 * k, model.factor_returns.end(), 1.0);
    CHECK(model.covariance(12).first == before);
    Ints assets(20);
    for (int i = 0; i < 20; ++i)
        assets[i] = i;
    auto risk = model.for_optimizer(12, assets);
    auto E = model.exposures(12, assets);
    CHECK(risk.variances[0] == 0);
    for (int r = 0; r < 20; ++r) {
        double rotated = 0, direct = 0;
        for (int c = 0; c <= k; ++c)
            rotated += risk.X[r * (k + 1) + c] * risk.X[r * (k + 1) + c] * risk.variances[c];
        for (int a = 0; a < k; ++a)
            for (int b = 0; b < k; ++b)
                direct += E[r * k + a] * before[a * k + b] * E[r * k + b];
        CHECK(rotated == Approx(direct).epsilon(1e-7));
        CHECK(risk.specific[r] > 0);
    }
}
TEST_CASE("Mean and standard deviation equal numpy's to the last digit") {
    // Answers of numpy for the values below; the others must be left out.
    struct Answer {
        int n;
        double mean, sd;
    };
    for (auto [n, mean, sd] : {Answer{5, 0x1.92e6e1cec76bep-3, 0x1.29faaf2599bedp-2},
                               Answer{100, 0x1.a1e6cf9f0f5aep-3, 0x1.2a94090a4882fp-2},
                               Answer{507, 0x1.95ed4704ff04bp-3, 0x1.2781e9e48ed11p-2},
                               Answer{1500, 0x1.9847da3f39e5ep-3, 0x1.27ca49491636ep-2}}) {
        CAPTURE(n);
        Vec values;
        std::vector<char> use;
        for (int i = 0; i < n; ++i) {
            values.push_back((i * 7919) % 1009 / 1009.0 - .3);
            use.push_back(1);
            if (i % 2) { // not chosen
                values.push_back(1e6);
                use.push_back(0);
            }
        }
        auto [got_mean, got_sd] = mean_sd(values, use);
        CHECK(got_mean == mean);
        CHECK(got_sd == sd);
    }
}
TEST_CASE("Passive monthly run reproduces the benchmark") {
    auto result = run_monthly_backtest(data(), kPassive);
    for (auto& row : result.run.equity)
        CHECK(row.nav_pre == Approx(row.bench_pre).epsilon(2e-5));
    auto& actions = result.run.summary["corporate_actions"];
    CHECK(actions.contains("sold"));
    CHECK(actions.contains("tax_free_exchange"));
    CHECK(result.run.summary["counts"]["failed_hold"] == 0);
}
TEST_CASE("Tilted monthly run keeps the book sizes [slow]") {
    const auto& result = tilted_run();
    const auto& summary = result.run.summary;
    CHECK(summary["counts"]["book_short"] == 0);
    CHECK(summary["counts"]["failed_hold"] == 0);
    for (auto& row : result.run.log) {
        CHECK(std::abs(row.longw - 1.3) <= .002);
        CHECK(std::abs(row.shortw - .3) <= .002);
        CHECK(row.violation < 1e-5);
    }
    double bias = summary["risk_model_check"]["bias_statistic"];
    CHECK(bias > .5);
    CHECK(bias < 2);
    CHECK_NOTHROW(summary.dump());
}
TEST_CASE("Beta band and industry limit hold every month [slow]") {
    auto result = run_monthly_backtest(
        data(), tilted({{"exposure", {{"beta_tol", .03}, {"sector_active_max", .04}}}}));
    auto& check = result.run.summary["limits_check"];
    CHECK(check["beta_band_allowed"] == .03);
    CHECK(check["industry_limit_allowed"] == .04);
    CHECK(check["months_beta_outside"] == 0);
    CHECK(check["months_industry_outside"] == 0);
    CHECK(check["beta_gap_largest"].get<double>() <= .03 + 1e-5);
    CHECK(check["industry_gap_largest"].get<double>() <= .04 + 1e-5);
    REQUIRE(result.run.limits.size() == result.run.log.size());
    for (auto& row : result.run.limits)
        CHECK(std::abs(row.portfolio_beta - row.index_beta - row.beta_gap) <= 1e-9);
}
TEST_CASE("Stocks outside the index are never increased [slow]") {
    int outside = 0;
    for (auto& row : tilted_run().run.weights)
        if (row.benchmark == 0) {
            ++outside;
            CHECK(std::abs(row.after) <= std::abs(row.before) + 1e-6);
        }
    CHECK(outside > 0);
}
TEST_CASE("Later data does not change earlier trades [slow]") {
    // The same change as the Python test, made in memory: later scores, betas and returns.
    auto changed = data();
    int cut_index = 18, N = changed.n();
    int cut = changed.dates[cut_index];
    int f = static_cast<int>(std::find(changed.signal_names.begin(), changed.signal_names.end(),
                                       "value") -
                             changed.signal_names.begin());
    for (int t = 0; t < changed.T(); ++t)
        for (int i = 0; i < N; ++i) {
            auto j = changed.at(t, i);
            if (changed.dates[t] > cut && changed.listed[j]) {
                changed.scores[j * changed.F() + f] *= -1;
                changed.beta[j] *= 1.5;
            }
            if (changed.dates[t] >= cut && changed.has_return[j])
                changed.total_return[j] *= 3;
        }
    auto later = run_monthly_backtest(changed, tilted());
    std::vector<const WeightRow*> old, now;
    for (auto& row : tilted_run().run.weights)
        if (row.date <= cut)
            old.push_back(&row);
    for (auto& row : later.run.weights)
        if (row.date <= cut)
            now.push_back(&row);
    REQUIRE(old.size() == now.size());
    for (std::size_t j = 0; j < old.size(); ++j) {
        CHECK(old[j]->asset_id == now[j]->asset_id);
        CHECK(std::abs(old[j]->after - now[j]->after) <= 1e-7);
    }
}
static Json target_run(double target) {
    return run_monthly_backtest(data(),
                                tilted({{"tilt", {{"mode", "te_target"}, {"te_target", target}}}}))
        .run.summary;
}
static bool warned(const Json& summary, const std::string& text) {
    for (auto& w : summary["warnings"])
        if (w.get<std::string>().find(text) != std::string::npos)
            return true;
    return false;
}
TEST_CASE("Monthly tracking-error target [slow]") {
    CHECK(std::abs(target_run(.07)["calibrated_te"].get<double>() - .07) <= .002);
    // A 130/30 book on few stocks cannot get this close to the index, and the run says so.
    auto floor = target_run(.01);
    CHECK(floor["calibrated_te"].get<double>() > .02);
    CHECK(warned(floor, "minimum feasible"));
}
TEST_CASE("Held portfolio stays within the target tracking error [slow]") {
    auto run = [](double target) {
        return run_monthly_backtest(data(), tilted({{"tilt",
                                                     {{"mode", "te_target"},
                                                      {"te_target", target},
                                                      {"limit_te_at_target", true}}},
                                                    {"risk", {{"horizon_years", 1}}}}))
            .run.summary;
    };
    auto summary = run(.07);
    auto& check = summary["risk_model_check"];
    CHECK(check["te_limit"] == .07);
    CHECK(check["months_predicted_te_above_limit"] == 0);
    CHECK(check["predicted_te_max"].get<double>() <= .07 + 1e-6);
    CHECK(summary["counts"]["failed_hold"] == 0);
    CHECK(summary["counts"]["book_short"] == 0);
    // Below the lowest risk a 130/30 book can reach, the limit gives way and the run counts it.
    auto low = run(.01);
    CHECK(low["risk_model_check"]["months_predicted_te_above_limit"].get<int>() > 0);
    CHECK(low["counts"]["failed_hold"] == 0);
    CHECK(low["counts"]["book_short"] == 0);
}
static const Json kLongOnly = {{"long_max", 1.0}, {"short_max", 0.0}, {"max_pos_long", .08}};
static Json exposure_run(double level, const Json& books = Json::object(),
                         const std::string& bound = "equal") {
    return run_monthly_backtest(
               data(),
               tilted({{"tilt",
                        {{"mode", "exposure"}, {"exposure", level}, {"exposure_bound", bound}}},
                       {"exposure", books}}))
        .run.summary;
}
TEST_CASE("Pinned signal exposure is held every month [slow]") {
    for (const Json& books : {Json::object(), kLongOnly}) {
        auto summary = exposure_run(.3, books);
        CHECK(summary["counts"]["exposure_target_missed"] == 0);
        CHECK(summary["counts"]["failed_hold"] == 0);
        CHECK(summary["signal_exposure_min"].get<double>() >= .3 * .99 - 1e-4);
        CHECK(std::abs(summary["signal_exposure_mean"].get<double>() - .3) <= .003);
        CHECK(summary["calibrated_tilt"] == 0);
    }
}
TEST_CASE("Pinned exposure: more risk only for more exposure, out of reach is reported [slow]") {
    auto risk = [](double level) {
        return exposure_run(level, kLongOnly)["risk_model_check"]["predicted_te_mean"]
            .get<double>();
    };
    CHECK(risk(.15) < risk(.45));
    auto far = exposure_run(8, kLongOnly);
    CHECK(far["counts"]["exposure_target_missed"].get<int>() > 0);
    CHECK(far["signal_exposure_mean"].get<double>() < 8);
    CHECK(warned(far, "Pinned signal exposure not reached"));
}
TEST_CASE("Exposure floor is never crossed and never tighter than pinning [slow]") {
    auto floor = exposure_run(.05, Json::object(), "at_least"), pinned = exposure_run(.05);
    CHECK(floor["counts"]["exposure_target_missed"] == 0);
    CHECK(floor["signal_exposure_min"].get<double>() >= .05 * .99 - 1e-4);
    CHECK(floor["signal_exposure_mean"].get<double>() >=
          pinned["signal_exposure_mean"].get<double>() - 1e-4);
}
TEST_CASE("Unreachable tracking-error target is reported, not raised [slow]") {
    // A long-only book capped at 8% per stock cannot run 20% active risk, however strong the
    // tilt.
    auto summary = run_monthly_backtest(
                       data(), {{"tilt", {{"mode", "te_target"}, {"te_target", .2}}},
                                {"exposure",
                                 {{"long_max", 1.0}, {"short_max", 0}, {"max_pos_long", .08}}}})
                       .run.summary;
    CHECK(warned(summary, "unreachable"));
    CHECK(summary["calibrated_te"].get<double>() < .2);
    // The tilt stops where more of it adds no risk; it does not grow year after year.
    CHECK(summary["calibrated_tilt"].get<double>() < 1000);
    CHECK(summary["counts"]["failed_hold"] == 0);
}
TEST_CASE("Monthly turnover limit is lifted only when nothing else works [slow]") {
    auto result = run_monthly_backtest(data(), tilted({{"exposure", {{"turnover_max", .0001}}}}));
    auto& summary = result.run.summary;
    CHECK(summary["counts"]["turnover_limit_lifted"].get<int>() > 0);
    CHECK(summary["counts"]["failed_hold"] == 0);
    CHECK_FALSE(warned(summary, "constraint violation"));
    for (auto& row : result.run.log)
        CHECK(row.longw <= 1.3 + 1e-5);
}
TEST_CASE("Monthly appreciated start and liquidation [slow]") {
    auto result = run_monthly_backtest(
        data(), tilted({{"run",
                         {{"start_mode", "appreciated"},
                          {"liquidate_at_end", true},
                          {"start_date", "2000-03-01"},
                          {"end_date", "2001-03-01"}}}}));
    auto& equity = result.run.equity;
    REQUIRE(equity.size() == 13);
    CHECK(equity.front().date >= days_from_iso("2000-03-01"));
    CHECK(equity.back().long_weight == 0);
    CHECK(result.run.summary.contains("post_liquidation"));
}
TEST_CASE("Monthly run files and a missing column") {
    auto out = test_folder("run_files");
    auto result = run_monthly_backtest(data(), tilted({{"run", {{"end_date", "2000-06-01"}}}}));
    write_monthly_run(result, out);
    for (auto name : {"corporate_actions.csv", "risk_check.csv", "limits_check.csv",
                      "monthly_path.csv", "summary.json"})
        CHECK(fs::is_regular_file(out / name));
    auto dir = test_folder("missing_beta");
    write_monthly_data(dir, 40, 4);
    CHECK(is_monthly_folder(dir));
    auto stocks = read_csv(dir / kMonthlyStocks);
    auto column = std::find(stocks.header.begin(), stocks.header.end(), "beta") -
                  stocks.header.begin();
    stocks.header.erase(stocks.header.begin() + column);
    for (auto& row : stocks.rows)
        row.erase(row.begin() + column);
    write_csv(dir / kMonthlyStocks, stocks);
    std::string message;
    try {
        load_monthly_data(dir);
    } catch (const std::exception& e) {
        message = e.what();
    }
    CHECK(message.find("missing columns beta") != std::string::npos);
}

static void same_weights(const RunResult& a, const RunResult& b) {
    REQUIRE(a.weights.size() == b.weights.size());
    for (std::size_t j = 0; j < a.weights.size(); ++j)
        CHECK(a.weights[j].after == Approx(b.weights[j].after).epsilon(1e-7));
}
static double number(const Json& summary, const std::string& stage, const std::string& key) {
    return summary[stage][key].get<double>();
}
TEST_CASE("Reinvested tax savings change after-tax results only [slow]") {
    const auto& cash = tilted_run().run;
    auto reinvested =
        run_monthly_backtest(data(), tilted({{"tax", {{"savings_growth", "strategy"}}}})).run;
    same_weights(cash, reinvested);
    CHECK(number(cash.summary, "pre_liquidation", "excess_pretax") ==
          Approx(number(reinvested.summary, "pre_liquidation", "excess_pretax")));
    CHECK(std::abs(number(cash.summary, "pre_liquidation", "excess_aftertax") -
                   number(reinvested.summary, "pre_liquidation", "excess_aftertax")) > 1e-9);
}
TEST_CASE("A lowest cost per trade raises trading cost [slow]") {
    auto key = "trading_cost_bps_per_year";
    auto floor = run_monthly_backtest(data(), tilted({{"costs", {{"min_cost_bps", 30}}}})).run;
    CHECK(number(floor.summary, "pre_liquidation", key) >
          number(tilted_run().run.summary, "pre_liquidation", key));
    for (auto& trade : floor.trades)
        CHECK(trade.cost >= .003 * trade.dollars * (1 - 1e-9));
}
// A path of three months with every money column zero except those given.
static std::vector<PathRow> hand_path(const std::map<std::string, Vec>& columns) {
    std::vector<PathRow> path(3);
    for (int k = 0; k < 3; ++k) {
        path[k].date = kToday + 30 * k;
        path[k].values.assign(kPathColumns.size() - 1, 0.0);
        for (std::size_t c = 1; c < kPathColumns.size(); ++c)
            if (auto found = columns.find(kPathColumns[c]); found != columns.end())
                path[k].values[c - 1] = found->second[k];
    }
    return path;
}
TEST_CASE("Compounded after-tax basis by hand") {
    auto path = hand_path({{"nav", {100, 110, 99}},
                           {"cash_return", {0, .01, .01}},
                           {"capital_tax_st", {0, 2, -1}}, // 2 paid in month 1, 3 saved in month 2
                           {"dividend_tax", {0, 0, .5}},
                           {"trading_cost", {.1, .1, .2}},
                           {"borrow_cost", {0, .05, .1}},
                           {"bench_value", {100, 105, 103}},
                           {"bench_dividend_tax", {0, .3, .6}}});
    Json sale = {{"nav_before", 99.0}, {"nav_after", 98.9}, {"capital_tax", 5.0},
                 {"bench_tax", 1.0}};
    auto out = after_tax_results(path, sale, 100);
    auto cagr = [](double value) { return std::pow(value / 100, 6) - 1; }; // two months
    double wealth = 100 * (110 - 2) / 100. * (99 + 2.5) / 110;
    double bench = 100 * (105 - .3) / 100. * (103 - .3) / 105;
    auto at = [&](const char* stage, const char* key) { return out[stage][key].get<double>(); };
    CHECK(at("pre", "cagr_aftertax_compounded") == Approx(cagr(wealth)));
    CHECK(at("pre", "cagr_bench_aftertax_compounded") == Approx(cagr(bench)));
    CHECK(at("pre", "tax_alpha_compounded") ==
          Approx(cagr(wealth) - cagr(bench) - (cagr(99) - cagr(103))));
    CHECK(at("post", "cagr_aftertax_compounded") == Approx(cagr(wealth * (98.9 - 5) / 99)));
    CHECK(at("post", "cagr_bench_aftertax_compounded") == Approx(cagr(bench * (1 - 1 / 103.))));
    // Side account at the T-bill rate: -2 after month 1, then -2 * 1.01 + 2.5 = 0.48.
    CHECK(at("pre", "cagr_aftertax_side_account_at_tbill") == Approx(cagr(99.48)));
    CHECK(at("pre", "cagr_bench_aftertax_side_account_at_tbill") == Approx(cagr(103 - .603)));
    CHECK(at("post", "cagr_aftertax_side_account_at_tbill") == Approx(cagr(98.9 + .48 - 5)));
    double gross = 100 * 100.1 / 100 * 110.05 / 100 * 99.15 / 110;
    CHECK(at("pre", "cagr_pretax_gross_of_costs") == Approx(cagr(gross)));
}
TEST_CASE("The monthly path scores the T-bill basis exactly [slow]") {
    Json book = {{"exposure", {{"max_pos_long", .08}, {"long_max", 1.3}, {"short_max", .3}}},
                 {"run", {{"liquidate_at_end", true}}}};
    auto with = [&](const char* growth) {
        Json cfg = book;
        cfg["tax"] = {{"savings_growth", growth}};
        return run_monthly_backtest(data(), cfg);
    };
    auto tbill = with("cash"), reinvested = with("strategy");
    same_weights(tbill.run, reinvested.run);
    const auto& scored = reinvested.run.summary["after_tax_bases"];
    for (auto [stage, name] : {std::pair{"pre", "pre_liquidation"},
                               std::pair{"post", "post_liquidation"}}) {
        const auto& engine = tbill.run.summary[name];
        CHECK(std::abs(scored[stage]["cagr_aftertax_side_account_at_tbill"].get<double>() -
                       engine["cagr_aftertax"].get<double>()) <= 1e-12);
        CHECK(std::abs(scored[stage]["cagr_bench_aftertax_side_account_at_tbill"].get<double>() -
                       engine["cagr_bench_aftertax"].get<double>()) <= 1e-12);
    }
    // The path and the final sale hold every tax and every realized gain and loss.
    const auto& sale = reinvested.run.summary["liquidation"];
    const auto& post = reinvested.run.summary["post_liquidation"];
    const auto& last = reinvested.path.back().values;
    auto column = [](const std::string& name) {
        return std::find(kPathColumns.begin(), kPathColumns.end(), name) - kPathColumns.begin() -
               1;
    };
    double taxes = last[column("capital_tax_st")] + last[column("capital_tax_lt")] +
                   last[column("dividend_tax")] + sale["capital_tax"].get<double>();
    CHECK(taxes == Approx(post["tax_paid_total"].get<double>()));
    for (std::string term : {"st", "lt"})
        for (std::string kind : {"gain", "loss"}) {
            double total = 0;
            for (auto& side : kSides)
                if (side.ends_with("_" + term + "_" + kind))
                    total += last[column(side)] + sale[side].get<double>();
            CHECK(total == Approx(post["cum_" + term + "_" + kind].get<double>()));
        }
    CHECK(std::abs(reinvested.run.summary["active_exposures_mean"]["beta"].get<double>()) <= .06);
}
TEST_CASE("Limited outside gains carry a loss forward") {
    auto ds = Account::prices(50);
    auto cfg = resolve_config({{"tax",
                                {{"investor_type", "limited_gains"},
                                 {"outside_gains_annual", .1}, // 100 a year on a start of 1000
                                 {"st_rate", .4},
                                 {"lt_rate", .2},
                                 {"wash_sale", false}}},
                               {"run", {{"initial_nav", 1000}}}});
    Ledger ledger(ds, cfg, 0, std::map<int, std::array<double, 3>>{});
    int first = days_from_iso("2024-12-01"), second = days_from_iso("2025-03-01");
    // A 150 short-term loss uses all 100 of this year's outside gains and carries 50 forward.
    CHECK(ledger.capital_tax_on(-150, false, first) == Approx(-.2 * 100));
    // Next year: a 30 short-term gain plus the carried 50 loss leaves a 20 loss against 100.
    CHECK(ledger.capital_tax_on(30, false, second) == Approx(.2 * 80 - .2 * 100));
    // Taking back 10 of the first year's loss (a wash sale) shrinks the carry: 2 more tax.
    CHECK(ledger.capital_tax_on(10, false, first) == Approx(.2 * 10));
}
TEST_CASE("Ample outside gains tax like a long-term-only investor [slow]") {
    auto run_as = [](Json tax) {
        return run_monthly_backtest(data(),
                                    tilted({{"run", {{"liquidate_at_end", true}}}, {"tax", tax}}));
    };
    auto only = run_as({{"investor_type", "lt_only"}});
    auto ample = run_as({{"investor_type", "limited_gains"}, {"outside_gains_annual", 100}});
    same_weights(only.run, ample.run);
    CHECK(std::abs(number(only.run.summary, "post_liquidation", "tax_paid_total") -
                   number(ample.run.summary, "post_liquidation", "tax_paid_total")) <= 1e-6);
    // With no outside gains a loss can only offset the portfolio's own gains, now or later, so
    // the capital tax paid so far is never below zero.
    auto none = run_as({{"investor_type", "limited_gains"}, {"outside_gains_annual", 0}});
    for (auto& row : none.path)
        CHECK(row.values[2] + row.values[3] >= -1e-6);
}
TEST_CASE("An aged start continues from an earlier run's book [slow]") {
    auto switch_day = data().dates[12];
    auto switch_date = iso_from_days(switch_day);
    Json zero_tilt = {{"tilt", {{"strength", 0}}}, {"exposure", {{"max_pos_long", .08}}}};
    Json aging_cfg = zero_tilt;
    aging_cfg["run"] = {{"end_date", switch_date}};
    auto aging = run_monthly_backtest(data(), aging_cfg);
    const auto& book = aging.final_book;
    CHECK(book.date == switch_day);
    REQUIRE_FALSE(book.lots.empty());
    auto aged = tilted(
        {{"run",
          {{"start_mode", "aged"}, {"start_date", switch_date}, {"liquidate_at_end", true}}}});
    auto result = run_monthly_backtest(data(), aged, {}, 1e-6, &book);
    double before = 0;
    for (auto& row : result.run.weights)
        if (row.date == switch_day)
            before += row.before;
    CHECK(before == Approx(1 - book.cash / book.nav));
    CHECK_FALSE(result.run.summary["post_liquidation"]["cagr_pretax"].is_null());
    std::string message;
    try {
        run_monthly_backtest(data(), aged);
    } catch (const std::exception& e) {
        message = e.what();
    }
    CHECK(message.find("aged start needs start_book") != std::string::npos);
    aged["run"]["start_date"] = iso_from_days(data().dates[13]);
    message.clear();
    try {
        run_monthly_backtest(data(), aged, {}, 1e-6, &book);
    } catch (const std::exception& e) {
        message = e.what();
    }
    CHECK(message.find("ended on this start date") != std::string::npos);
}
TEST_CASE("The tilt search near the lowest risk is not taken for the top") {
    // A leveraged book has a floor of risk; a weak tilt adds little to it, so one doubling adds
    // almost nothing. That must not be read as the most risk: each doubling adds more.
    auto evaluate = [](double m) -> std::optional<double> { return std::hypot(.05, .01 * m); };
    auto c = search_tilt_multiplier(evaluate, .06, .05);
    CHECK(c.warning.empty());
    CHECK(std::abs(c.te - .06) <= 1e-3); // the calibration tolerance
    CHECK(c.multiplier == Approx(std::sqrt(.06 * .06 - .05 * .05) / .01).epsilon(.05));
}
TEST_CASE("The tilt search stops at the most risk the book allows") {
    // Rises from 1% and levels off at 4%.
    auto evaluate = [](double m) -> std::optional<double> { return .01 + .03 * m / (m + .5); };
    auto c = search_tilt_multiplier(evaluate, .06, 1.0);
    CHECK(c.warning.find("unreachable") != std::string::npos);
    CHECK(c.te >= kMostRiskShare * .04 - 2e-3);
    CHECK(c.multiplier < 64); // the tilt does not grow without end
    // From a much weaker tilt carried from the year before, eight doublings may not reach the
    // top; the year after starts from where this one stopped.
    auto weak = search_tilt_multiplier(evaluate, .06, .01);
    CHECK(weak.warning.find("unreachable") != std::string::npos);
    CHECK(weak.multiplier <= .01 * 256);
    CHECK(search_tilt_multiplier(evaluate, .06, weak.multiplier).te >=
          kMostRiskShare * .04 - 2e-3);
}
TEST_CASE("A zero tilt opens new shorts by the signal, not the data order [slow]") {
    // With the tilt off, the side rule still follows the signal, so the book leans to it like the
    // least-risk pinned book.
    Json zero = {{"tilt", {{"mode", "scale"}, {"strength", 0.0}}},
                 {"exposure", {{"max_pos_long", .08}, {"long_max", 1.3}, {"short_max", .3}}}};
    auto off = run_monthly_backtest(data(), zero).run.summary;
    CHECK(off["calibrated_tilt"].get<double>() == 0);
    double lean = off["signal_exposure_mean"];
    CHECK(lean > 0);
    auto floor = exposure_run(0, zero["exposure"], "at_least");
    CHECK(std::abs(lean - floor["signal_exposure_mean"].get<double>()) <= .05);
}
