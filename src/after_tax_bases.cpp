// After-tax results on three bases, scored from the monthly path of one run.
//
// The engine keeps tax saved or paid in a side account (ledger.tax_account) that grows at the
// rate the config names (tax.savings_growth). Published studies of tax-aware long/short
// investing instead count the tax saved or paid in a month as part of that month's return on
// the portfolio and compound it. This file scores a run both ways, plus a cautious side account
// that earns only the T-bill rate, so one run reports all three:
//
//   compounded             return of a month = (value at month end - tax paid + tax saved) /
//                          value at month start - 1, compounded; liquidation is one more return
//                          (minus its tax over the value before the sale). The benchmark pays its
//                          dividend tax the same way.
//   side_account_at_tbill  pre-tax value plus every tax saved or paid, carried at the T-bill
//                          rate.
//   (the engine's own)     pre-tax value plus the side account at the config's rate (the
//                          summary's metrics).
//
// The compounded result after the final sale is kept for comparison only. It scales the book's own
// final tax up to the after-tax account, as if the reinvested tax savings carried the book's
// built-in gain. They were bought later, at market prices, so it overstates the final tax, most at
// high leverage.
//
// The trades never depend on any of this.
#include "talsopt/monthly.hpp"
#include <cmath>
namespace talsopt {
namespace {
enum Column {
    kNav,
    kCashReturn,
    kCapitalTaxSt,
    kCapitalTaxLt,
    kDividendTax,
    kTradingCost,
    kBorrowCost,
    kTaxAccount,
    kBenchValue,
    kBenchDividendTax,
    kBenchTaxAccount,
    kFirstSide
};
const char* const kBases[] = {"compounded", "side_account_at_tbill"};
Json minus(const Json& a, const Json& b) {
    return a.is_null() || b.is_null() ? Json(nullptr) : Json(a.get<double>() - b.get<double>());
}
} // namespace

PathRow path_row(const Ledger& ledger, const BenchmarkValue& bench, int day, double nav,
                 double cash_return) {
    const auto& c = ledger.counters;
    Vec values = {nav,
                  cash_return,
                  c.capital_tax_st,
                  c.capital_tax_lt,
                  c.dividend_tax,
                  c.trading_cost,
                  c.borrow_cost,
                  ledger.tax_account,
                  bench.value,
                  bench.dividend_tax,
                  bench.tax};
    values.insert(values.end(), c.by_side.begin(), c.by_side.end());
    return {day, std::move(values)};
}
Json liquidation_record(const PathRow& before, const PathRow& after, double nav_before,
                        double nav_after, const BenchmarkValue& bench, double bench_tax) {
    auto change = [&](int column) { return after.values[column] - before.values[column]; };
    Json out = {{"nav_before", nav_before},
                {"nav_after", nav_after},
                {"capital_tax_st", change(kCapitalTaxSt)},
                {"capital_tax_lt", change(kCapitalTaxLt)},
                {"trading_cost", change(kTradingCost)},
                {"bench_value", bench.value},
                {"bench_tax", bench_tax}};
    out["capital_tax"] = out["capital_tax_st"].get<double>() + out["capital_tax_lt"].get<double>();
    for (std::size_t k = 0; k < kSides.size(); ++k)
        out[kSides[k]] = change(kFirstSide + static_cast<int>(k));
    return out;
}
Json after_tax_results(const std::vector<PathRow>& path, const Json& liquidation, double initial,
                       double periods_per_year) {
    const int n = static_cast<int>(path.size());
    const double years = (n - 1) / periods_per_year;
    auto cagr = [&](double x) {
        return years != 0 && x > 0 ? Json(std::pow(x / initial, 1 / years) - 1) : Json(nullptr);
    };
    auto value = [&](int k, int column) { return path[k].values[column]; };
    // This month's change in a running total.
    auto monthly = [&](int k, int column) {
        return value(k, column) - (k > 0 ? value(k - 1, column) : 0.0);
    };
    double compounded = 1, bench_compounded = 1, gross = 1; // products of monthly growth
    double side = 0, bench_side = 0;
    for (int k = 0; k < n; ++k) {
        double tax = monthly(k, kCapitalTaxSt) + monthly(k, kCapitalTaxLt) +
                     monthly(k, kDividendTax);
        double bench_tax = monthly(k, kBenchDividendTax);
        double nav = value(k, kNav), bench = value(k, kBenchValue);
        double start = k > 0 ? value(k - 1, kNav) : initial;
        double bench_start = k > 0 ? value(k - 1, kBenchValue) : initial;
        double costs = monthly(k, kTradingCost) + monthly(k, kBorrowCost);
        compounded *= (nav - tax) / start;
        bench_compounded *= (bench - bench_tax) / bench_start;
        gross *= (nav + costs) / start;
        side = side * (1 + value(k, kCashReturn)) - tax;
        bench_side = bench_side * (1 + value(k, kCashReturn)) - bench_tax;
    }
    compounded *= initial;
    bench_compounded *= initial;
    gross *= initial;
    double nav = value(n - 1, kNav), bench = value(n - 1, kBenchValue);
    // (pre-tax value, the benchmark's, then each basis: the run's and the benchmark's value)
    std::vector<std::pair<std::string, std::array<double, 6>>> stages = {
        {"pre", {nav, bench, compounded, bench_compounded, nav + side, bench + bench_side}}};
    if (!liquidation.is_null()) {
        double sold = liquidation["nav_after"], owed = liquidation["capital_tax"],
               bench_owed = liquidation["bench_tax"], before = liquidation["nav_before"];
        stages.push_back({"post",
                          {sold, bench, compounded * (sold - owed) / before,
                           bench_compounded * (1 - bench_owed / bench), sold + side - owed,
                           bench + bench_side - bench_owed}});
    }
    Json out = Json::object();
    for (auto& [stage, v] : stages) {
        Json excess_pretax = minus(cagr(v[0]), cagr(v[1]));
        Json row = Json::object();
        for (int k = 0; k < 2; ++k) {
            std::string basis = kBases[k];
            Json mine = cagr(v[2 + 2 * k]), theirs = cagr(v[3 + 2 * k]);
            row["cagr_aftertax_" + basis] = mine;
            row["cagr_bench_aftertax_" + basis] = theirs;
            row["excess_aftertax_" + basis] = minus(mine, theirs);
            row["tax_alpha_" + basis] = minus(minus(mine, theirs), excess_pretax);
        }
        out[stage] = row;
    }
    out["pre"]["cagr_pretax_gross_of_costs"] = cagr(gross);
    out["pre"]["excess_pretax_gross_of_costs"] = minus(cagr(gross), cagr(bench));
    return out;
}
} // namespace talsopt
