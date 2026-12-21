// Monthly engine: corporate actions checked by hand, the risk model, and whole runs on made-up
// data. A port of the Python sister project's tests/test_monthly.py.
#include "talsopt/csv.hpp"
#include "talsopt/dates.hpp"
#include "talsopt/monthly.hpp"
#include <cmath>
#include <doctest/doctest.h>
#include <fstream>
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
static fs::path test_folder(const std::string& name) {
    auto dir = fs::temp_directory_path() / "talsopt_monthly_tests" / name;
    fs::remove_all(dir);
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
        : ds(prices(price)), ledger(ds, cfg, std::map<int, std::array<double, 3>>{}) {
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
                      "summary.json"})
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
