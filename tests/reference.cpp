#include "talsopt/backtest.hpp"
#include "talsopt/dates.hpp"
#include "talsopt/rng.hpp"
#include <cmath>
#include <doctest/doctest.h>
#include <numeric>
using namespace talsopt;
static void close_to(double x, double y, double tolerance) {
    CHECK(std::abs(x - y) <= tolerance);
}
static void relative(double x, double y) {
    CHECK(std::abs(x - y) <= std::abs(y) * 1e-9);
}
TEST_CASE("Random numbers, dates and made-up data") {
    Xoshiro256ss r(42);
    for (double x : {.08386297105988216, .3789802506626686, .6800434110281394})
        close_to(r.uniform(), x, std::abs(x) * 1e-12);
    r = Xoshiro256ss(42);
    for (double x : {-.303263064678738, .28846173882942383, 1.3438117634372806})
        close_to(r.normal(), x, std::abs(x) * 1e-12);
    auto days = weekday_dates(days_from_iso("2015-01-05"), 1260);
    CHECK(iso_from_days(days[5]) == "2015-01-12");
    CHECK(iso_from_days(days[21]) == "2015-02-03");
    CHECK(iso_from_days(days[62]) == "2015-04-01");
    CHECK(iso_from_days(days[251]) == "2015-12-22");
    CHECK(iso_from_days(days[1259]) == "2019-11-01");
    auto d = generate("tiny");
    relative(d.X[0], .9393473870642524);
    relative(d.X[3], 1.0576923477658848);
    relative(d.X[6], 1.268762352687456);
    relative(d.idio_vol[0], .16104322238583627);
    relative(d.shares_out[0], 7071811.565875493);
    relative(d.half_spread_bps[0], 6.294441644022711);
    relative(d.borrow_fee_annual[0], .02614535618268739);
    relative(d.px(0, 0), 129.04261744716047);
    relative(d.px(251, 0), 130.86849351687985);
    relative(d.px(0, 1), 72.05528699662696);
    relative(d.px(251, 7), 81.41726552673128);
    relative(std::accumulate(d.close.end() - 8, d.close.end(), 0.), 603.3570704373551);
    relative(d.div(62, 0), 1.4322792714971408);
    relative(d.adv(0, 0), 4017105.6075665895);
    relative(d.signals[0], .181817596772398);
    relative(d.signals[(3 * 8 + 1) * 4 + 1], -.8284272993748836);
}
static QpInputs inputs(Vec X, Vec D, Vec wb, Vec alpha, Vec w0 = {}, Ints lot_asset = {},
                       Vec lot_v = {}, Vec lot_T = {}, double tax = 0) {
    QpInputs q;
    q.n = static_cast<int>(wb.size());
    q.k = 3;
    q.X = X;
    q.D = D;
    q.wb = wb;
    q.alpha = alpha;
    q.sigma = {.0256, .04, .04};
    q.w0 = w0.empty() ? Vec(q.n, 0) : w0;
    q.delta = 1. / 12;
    q.gamma = 10;
    q.gamma_tax = tax;
    q.eps = tax ? 1e-6 : 0;
    q.kappa = Vec(q.n, tax ? .0005 : 0);
    q.q = Vec(q.n, 0);
    q.f = Vec(q.n, tax ? .01 : 0);
    q.lot_asset = lot_asset;
    q.lot_v = lot_v;
    q.lot_T = lot_T;
    q.Ul = q.Us = Vec(q.n, 5);
    q.cap = Vec(q.n, 50);
    q.long_max = q.short_max = 50;
    q.net_min = tax ? .99 : 1;
    q.net_max = tax ? 1.01 : 1;
    q.beta_tol = q.sector_active_max = 10;
    q.block_add = q.block_open_long = q.block_open_short = std::vector<bool>(q.n, false);
    for (int i = 0; i < q.n; ++i) {
        q.sig.push_back(q.w0[i] > 0 ? 1 : q.w0[i] < 0 ? -1 : 0);
        q.sector.push_back(X[i * 3 + 1] > 0 ? 0 : 1);
    }
    return q;
}
TEST_CASE("Optimal weights in closed form") {
    auto q = inputs({1, 1, 0, 1, 0, 1, 1, 0, 1}, {.02, .03, .04}, Vec(3, 1. / 3), {.02, 0, -.02});
    auto r = solve_qp(q, Ints(3, 0), 1e-8, 200000);
    REQUIRE(r.ok());
    REQUIRE(r.objective);
    close_to(r.w[0], .35772358, 1e-6);
    close_to(r.w[1], .34796748, 1e-6);
    close_to(r.w[2], .29430894, 1e-6);
    close_to(*r.objective, -5.2845531e-05, 1e-9);
    CHECK(r.max_violation < 1e-6);
}
TEST_CASE("Tax-aware swap and short cover in the optimizer") {
    auto q = inputs({1, 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1}, Vec(4, .01), Vec(4, .25), Vec(4, 0),
                    {.30, .20, .25, .25}, {0, 1, 2, 3}, {.3, .2, .25, .25},
                    {-.102, .0476, .0238, .0238}, 1);
    q.Ul = Vec(4, .5);
    q.long_max = 1;
    q.short_max = 0;
    q.beta_tol = .05;
    auto cfg = default_config();
    auto r = optimize_rebalance(q, cfg);
    REQUIRE(r.status == "optimal");
    REQUIRE(r.f1);
    REQUIRE(r.f2);
    close_to(*r.f1, -.0303011321, 1e-6);
    close_to(*r.f2, -.0298184036, 1e-6);
    CHECK(r.signs == Ints{1, 0, 0, 0});
    Vec expected{0, .46894681, .26052661, .26052661};
    for (int i = 0; i < 4; ++i)
        close_to(r.w[i], expected[i], 1e-4);
    close_to(dot(q.lot_T, r.qp.s), -.0306, 1e-6);
    auto add = solve_qp(q, Ints{-1, 0, 0, 0}, 1e-8, 200000);
    REQUIRE(add.objective);
    close_to(*add.objective, 2.18e-05, 1e-6);
    q = inputs({1, 1, 0, 1, 1, 0, 1, 0, 1}, Vec(3, .01), Vec(3, 1. / 3), Vec(3, 0), {-.15, 0, 1},
               {0, 2}, {.15, 1}, {-.0816, .0238}, 1);
    q.Ul = Vec(3, 1.2);
    q.Us = Vec(3, .3);
    q.long_max = 1.3;
    q.short_max = .3;
    q.beta_tol = .5;
    r = optimize_rebalance(q, cfg);
    REQUIRE(r.f1);
    REQUIRE(r.f2);
    close_to(*r.f1, .0006290636, 1e-6);
    close_to(*r.f2, .0006290656, 1e-6);
    expected = {0, .340733, .669267};
    for (int i = 0; i < 3; ++i)
        close_to(r.w[i], expected[i], 1e-4);
    close_to(dot(q.lot_T, r.qp.s), -.0043685, 1e-6);
}
static Dataset test_days(Ints days, Vec prices) {
    auto d = generate("tiny");
    d.dates = days;
    d.close.clear();
    for (double p : prices)
        for (int i = 0; i < d.n(); ++i)
            d.close.push_back(p);
    d.dividend = Vec(d.close.size(), 0);
    return d;
}
TEST_CASE("Tax of a partial sale by lot policy") {
    auto d = test_days({1000}, {100});
    for (auto [policy, investor, expected] :
         std::vector<std::tuple<std::string, std::string, double>>{{"ltfo", "full", -1173},
                                                                   {"hifo", "full", -1122},
                                                                   {"fifo", "full", -119},
                                                                   {"ltfo", "lt_only", -952}}) {
        auto cfg = default_config();
        cfg["tax"]["wash_sale"] = false;
        cfg["tax"]["aversion"] = 0;
        cfg["tax"]["lot_policy"] = policy;
        cfg["tax"]["investor_type"] = investor;
        Ledger l(d, cfg);
        l.book.add({0, 100, false, 130, 600, 600, 0});
        l.book.add({0, 100, false, 90, 500, 500, 0});
        l.book.add({0, 100, false, 120, 900, 900, 0});
        l.close_position(0, 150, 0);
        close_to(l.counters.capital_tax, expected, 1e-9);
        close_to(l.book.position_shares(0), 150, 1e-9);
    }
}
TEST_CASE("Holding term, short cover and dividend tax") {
    int day = days_from_iso("2024-03-01");
    Lot lot{0, 100, false, 100, day, day, 0};
    CHECK_FALSE(is_long_term(lot, days_from_iso("2025-03-01")));
    CHECK(is_long_term(lot, days_from_iso("2025-03-02")));
    auto cfg = default_config();
    cfg["tax"]["wash_sale"] = false;
    auto d = test_days({0, 400}, {100, 125});
    Ledger l(d, cfg);
    l.open_position(0, -100, 0);
    l.close_position(0, 100, 1);
    close_to(l.counters.capital_tax, -1020, 1e-9);
    auto d2 = test_days({0, 400}, {100, 80});
    Ledger l2(d2, cfg);
    l2.open_position(0, -100, 0);
    l2.close_position(0, 100, 1);
    close_to(l2.counters.capital_tax, 816, 1e-9);
    for (auto [shares, deduct, cash, tax] : std::vector<std::tuple<double, bool, double, double>>{
             {100, false, 50, -11.9}, {-100, false, -50, 0}, {-100, true, -50, 20.4}}) {
        auto dx = test_days({0, 1}, {100, 100});
        dx.dividend[dx.n()] = .5;
        cfg["tax"]["deduct_short_dividends"] = deduct;
        Ledger a(dx, cfg);
        a.open_position(0, shares, 0);
        double old = a.cash;
        a.apply_dividends(1);
        close_to(a.cash - old, cash, 1e-9);
        close_to(a.tax_account, tax, 1e-9);
    }
}
TEST_CASE("Wash sale when bought back after the loss") {
    auto d = test_days({0, 40, 50, 60}, {100, 80, 85, 90});
    auto cfg = default_config();
    Ledger l(d, cfg);
    l.open_position(0, 100, 0);
    l.close_position(0, 100, 1);
    close_to(l.tax_account, 816, 1e-9);
    l.open_position(0, 100, 2);
    const auto& lot = l.book.lots(0).front();
    CHECK(lot.basis == 105);
    CHECK(lot.acquire_day == 10);
    close_to(l.tax_account, 0, 1e-9);
    close_to(l.counters.st_loss, 0, 1e-9);
    close_to(l.counters.wash, 2000, 1e-9);
    l.close_position(0, 100, 3);
    close_to(l.counters.st_loss, 1500, 1e-9);
    close_to(l.tax_account, 612, 1e-9);
}
TEST_CASE("Wash sale from a purchase before the loss, and a partial one") {
    auto cfg = default_config();
    cfg["tax"]["lot_policy"] = "fifo";
    cfg["tax"]["aversion"] = 0;
    auto d = test_days({0, 40, 45}, {100, 90, 80});
    Ledger l(d, cfg);
    l.open_position(0, 100, 0);
    l.open_position(0, 100, 1);
    l.close_position(0, 100, 2);
    CHECK(l.book.lots(0).front().basis == 110);
    CHECK(l.book.lots(0).front().acquire_day == -5);
    close_to(l.counters.st_loss, 0, 1e-9);
    close_to(l.tax_account, 0, 1e-9);
    close_to(l.counters.wash, 2000, 1e-9);
    auto d2 = test_days({0, 40, 50, 72}, {100, 80, 85, 82});
    Ledger p(d2, cfg);
    p.open_position(0, 100, 0);
    p.close_position(0, 100, 1);
    p.open_position(0, 40, 2);
    CHECK(p.book.lots(0).front().basis == 105);
    CHECK(p.book.lots(0).front().acquire_day == 10);
    close_to(p.counters.st_loss, 1200, 1e-9);
    close_to(p.tax_account, 489.6, 1e-9);
    close_to(p.counters.wash, 800, 1e-9);
    REQUIRE(p.loss_records.size() == 1);
    CHECK(p.loss_records[0].shares_unmatched == 60);
    p.open_position(0, 60, 3);
    close_to(p.counters.st_loss, 1200, 1e-9);
}
TEST_CASE("Short side after the loss, and the edge of the wash window") {
    auto cfg = default_config();
    auto d = test_days({0, 40, 50}, {100, 120, 115});
    Ledger l(d, cfg);
    l.open_position(0, -100, 0);
    l.close_position(0, 100, 1);
    l.open_position(0, -100, 2);
    CHECK(l.book.lots(0).front().basis == 95);
    close_to(l.tax_account, 0, 1e-9);
    close_to(l.counters.st_loss, 0, 1e-9);
    close_to(l.counters.wash, 2000, 1e-9);
    for (int day : {70, 71}) {
        auto dx = test_days({0, 40, day}, {100, 80, 85});
        Ledger p(dx, cfg);
        p.open_position(0, 100, 0);
        p.close_position(0, 100, 1);
        p.open_position(0, 100, 2);
        close_to(p.counters.st_loss, day == 70 ? 0 : 2000, 1e-9);
    }
}
TEST_CASE("Wash sale from a short opened before the loss") {
    // Short 100 at $100, then 100 more at $110. Buying back the first 100 at $120 loses $2,000, but
    // the short of five days earlier replaces it: no loss is allowed, and $20 a share comes off that
    // short's proceeds.
    auto cfg = default_config();
    cfg["tax"]["lot_policy"] = "fifo";
    cfg["tax"]["aversion"] = 0;
    auto d = test_days({0, 40, 45, 60}, {100, 110, 120, 100});
    Ledger l(d, cfg);
    l.open_position(0, -100, 0);
    l.open_position(0, -100, 1);
    l.close_position(0, 100, 2);
    CHECK(l.book.lots(0).front().basis == 90);
    CHECK(l.book.lots(0).front().acquire_day == -5);
    close_to(l.counters.st_loss, 0, 1e-9);
    close_to(l.tax_account, 0, 1e-9);
    close_to(l.counters.wash, 2000, 1e-9);
    // Covering the rest at $100 books the whole economic loss: 2,000 lost on the first short, 1,000
    // made on the second.
    l.close_position(0, 100, 3);
    close_to(l.counters.st_loss, 1000, 1e-9);
    close_to(l.tax_account, 408, 1e-9);
}
TEST_CASE("Part of a lot sold at a loss within 30 days of its own purchase") {
    // 100 shares bought at $100; 40 of them sold at $80 after 20 days. The 60 shares left were bought
    // in the same trade and do not replace the 40, so the $800 loss counts in full.
    auto cfg = default_config();
    auto d = test_days({0, 20, 30}, {100, 80, 85});
    Ledger l(d, cfg);
    l.open_position(0, 100, 0);
    l.close_position(0, 40, 1);
    REQUIRE(l.book.lots(0).size() == 1);
    CHECK(l.book.lots(0).front().shares == 60);
    CHECK(l.book.lots(0).front().basis == 100);
    close_to(l.counters.st_loss, 800, 1e-9);
    close_to(l.tax_account, 326.4, 1e-9);
    close_to(l.counters.wash, 0, 1e-9);
    // Ten shares bought ten days later do replace ten of the 40: $200 of the loss moves into their
    // cost.
    l.open_position(0, 10, 2);
    close_to(l.counters.st_loss, 600, 1e-9);
    close_to(l.tax_account, 244.8, 1e-9);
    close_to(l.counters.wash, 200, 1e-9);
    CHECK(l.book.lots(0).back().basis == 105);
}
TEST_CASE("Disposal batch excludes shares sold in the same trade from wash replacements") {
    auto ds = test_days({0, 40, 45}, {100, 90, 80});
    auto cfg = default_config();
    Ledger ledger(ds, cfg);
    ledger.open_position(0, 100, 0);
    ledger.open_position(0, 100, 1);
    ledger.close_position(0, 200, 2);
    close_to(ledger.book.position_shares(0), 0, 1e-9);
    close_to(ledger.counters.st_loss, 3000, 1e-9);
    close_to(ledger.counters.wash, 0, 1e-9);
    close_to(ledger.tax_account, 1224, 1e-9);
}
