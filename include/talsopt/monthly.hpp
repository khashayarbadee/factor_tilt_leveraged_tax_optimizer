#pragma once
// Monthly engine: a changing stock list, corporate actions and a dated factor risk model.
// A port of the Python sister project's monthly engine (see docs/monthly_engine.md).
#include "talsopt/backtest.hpp"
#include <functional>
#include <map>
#include <optional>
#include <utility>
namespace talsopt {
inline constexpr const char* kMonthlyStocks = "stocks_known_at_each_rebalance.csv";
inline constexpr const char* kMonthlyReturns = "stock_returns_until_next_rebalance.csv";
inline constexpr const char* kMonthlyEvents = "dividends_splits_mergers_delistings.csv";
inline constexpr const char* kMonthlyMarket = "market_returns_rates_vix.csv";
inline constexpr int kIndustries = 12;
struct MonthlyEvent {
    int asset = -1, day = 0;
    std::string event, tax_code;
    double cash = 0, value = 0, ratio = 0;
    int new_asset = -1; // -1 when no security is received or it has no prices
    double cost_share = 0;
};
// Point-in-time monthly data. Panels are T x N, row-major (t * N + i).
struct MonthlyData {
    std::filesystem::path directory;
    Ints dates, end_dates; // rebalance dates and period ends, days since 1970-01-01
    std::vector<std::string> asset_ids, signal_names;
    std::vector<char> listed, member, tradeable, has_return;
    Vec close; // (T + 1) x N, never blank; the last row is the value at the final period end
    Vec weight, beta, idio_vol, market_cap, adv_usd, half_spread_bps, borrow_fee;
    Ints sector;   // 0 to 11
    Vec scores;    // T x N x F, NaN where not available
    Vec total_return, dividend, return_of_capital, distributed_value, end_value;
    std::map<std::pair<int, int>, std::string> exit_type; // (t, asset) -> text
    std::map<std::pair<int, int>, int> exit_day;
    // (t, asset) -> spin-offs, distributions and other cash, in file order
    std::map<std::pair<int, int>, std::vector<MonthlyEvent>> events;
    // (asset, day) -> what a leaving stock is exchanged for
    std::map<std::pair<int, int>, MonthlyEvent> merger_terms;
    Vec bench_total, bench_price, cash_return;
    Json meta = {{"preset", "monthly"}, {"seed", nullptr}};
    int T() const {
        return static_cast<int>(dates.size());
    }
    int n() const {
        return static_cast<int>(asset_ids.size());
    }
    int F() const {
        return static_cast<int>(signal_names.size());
    }
    std::size_t at(int t, int i) const {
        return static_cast<std::size_t>(t) * n() + i;
    }
    double score(int t, int i, int f) const {
        return scores[at(t, i) * F() + f];
    }
};
bool is_monthly_folder(const std::filesystem::path& dir);
MonthlyData load_monthly_data(const std::filesystem::path& dir);
// Made-up monthly data with index changes, mergers, spin-offs and special payments.
void write_monthly_data(const std::filesystem::path& dir, int stocks = 120, int months = 60,
                        std::uint64_t seed = 42);

// Market beta, 12 industries, the style scores, size, size cubed and specific volatility.
class FactorRiskModel {
  public:
    explicit FactorRiskModel(const MonthlyData& data);
    int k() const {
        return k_;
    }
    // Exposures of the given assets on date t, row-major assets x k.
    Vec exposures(int t, const Ints& assets) const;
    // Names of the k factors: beta, industry_1 to industry_12, the styles, then the risk-only
    // factors size, size_cubed and residual_vol.
    std::vector<std::string> factor_names() const;
    // Annual factor covariance (k x k) and specific-variance ratio known when trading on t.
    std::pair<Vec, double> covariance(int t) const;
    struct ForOptimizer {
        Vec X;         // assets x (1 + k): column 0 is market beta with zero variance
        Vec variances; // 1 + k
        Vec specific;  // annual specific volatility of each asset
    };
    ForOptimizer for_optimizer(int t, const Ints& assets) const;
    Vec factor_returns; // T x k, NaN for months without a regression

  private:
    void regress(int s);
    const MonthlyData& data_;
    std::vector<std::string> styles_;
    int k_;
    Vec residual_, specific_;
};
// Mean and population standard deviation of the chosen values, to the last digit as numpy has them.
// A stock without a score has a signal of zero but for that last digit, which decides whether it
// may open long or short.
std::pair<double, double> mean_sd(const Vec& values, const std::vector<char>& use);
// Scores of all stocks on date t, standardized over the members; blank means 0. N x names.
Vec style_scores(const MonthlyData& data, int t, const std::vector<std::string>& names,
                 double winsor = 3);

// What mergers, spin-offs and special payments do to tax lots and cash.
void reduce_basis(Ledger& ledger, int asset, double amount, int day);
void capital_gain_distribution(Ledger& ledger, int asset, double amount, int day);
void cash_with_stock_kept(Ledger& ledger, int asset, double amount, double price_after, int day);
void spin_off(Ledger& ledger, int asset, int child, double ratio, double cost_share, double value,
              int day);
std::string merger(Ledger& ledger, int asset, int new_asset, double ratio, double cash,
                   double stock_value, double price, int t, int day);

struct ActionRow {
    int date;
    std::string asset_id, event, treatment;
    double shares, value_per_share;
};
struct RiskRow {
    int date;
    double predicted_te, active_return, standardized;
};
// One row of the monthly path, after that month's trades (the last row is before any
// liquidation). Money columns from capital_tax_st on are running totals from the start of the
// run; cash_return is the T-bill return of the month that ends on the row's date (0 on the
// first row).
inline const std::vector<std::string> kPathColumns = {
    "date",          "nav",           "cash_return",   "capital_tax_st", "capital_tax_lt",
    "dividend_tax",  "trading_cost",  "borrow_cost",   "tax_account",    "bench_value",
    "bench_dividend_tax", "bench_tax_account", "long_st_gain", "long_st_loss", "long_lt_gain",
    "long_lt_loss",  "short_st_gain", "short_st_loss", "short_lt_gain",  "short_lt_loss"};
struct PathRow {
    int date;
    Vec values; // the columns after date, in kPathColumns order
};
PathRow path_row(const Ledger& ledger, const BenchmarkValue& bench, int day, double nav,
                 double cash_return);
// What the final sale did: `before` and `after` are path rows taken around it.
Json liquidation_record(const PathRow& before, const PathRow& after, double nav_before,
                        double nav_after, const BenchmarkValue& bench, double bench_tax);
// After-tax results scored from the monthly path on two bases: "compounded" (the tax saved or
// paid in a month is part of that month's return, as in published studies) and
// "side_account_at_tbill" (pre-tax value plus every tax saved or paid, carried at the T-bill
// rate). {"pre": {...}, "post": {...}}; "post" only with a liquidation (null for none).
Json after_tax_results(const std::vector<PathRow>& path, const Json& liquidation, double initial,
                       double periods_per_year = 12);
// The book a run ends with: what an aged start of a later run begins from.
struct FinalBook {
    int date = 0;
    double nav = 0, cash = 0;
    std::vector<Lot> lots;
};
struct MonthlyResult {
    RunResult run;
    std::vector<ActionRow> actions;
    std::vector<RiskRow> risk;
    std::vector<PathRow> path;
    FinalBook final_book; // meaningful when the run does not liquidate
};
// The optimizer inputs for date t: today's members plus everything still held.
struct MonthlyInputs {
    QpInputs q;
    Ints universe;
    Vec kappa, impact;
};
int months_between_rebalances(const Config& cfg);
Vec composite_signal(const MonthlyData& data, const Config& cfg, int t);
MonthlyInputs build_monthly_inputs(const MonthlyData& data, const FactorRiskModel& model,
                                   const Config& cfg, const Ledger& ledger, int t, double nav,
                                   double multiplier, bool from_cash, double tie_breaker);
struct MonthlyCalibration {
    double multiplier, te;
    std::string warning;
};
MonthlyCalibration calibrate_monthly(const MonthlyData& data, const FactorRiskModel& model,
                                     const Config& cfg, const Dataset& view,
                                     const std::map<int, std::array<double, 3>>& schedule, int t,
                                     double start);
// Share of the most risk the limits allow that an out-of-reach target is run at.
inline constexpr double kMostRiskShare = .95;
// Search for the tilt multiplier m whose risk evaluate(m) equals the target. evaluate gives the
// tracking error of the ideal portfolio, or nothing when it cannot be solved. The warning is
// empty when the target was met.
MonthlyCalibration
search_tilt_multiplier(const std::function<std::optional<double>(double)>& evaluate,
                       double target, double start);
// Simulate one path. An "aged" start begins from start_book, the final_book of an earlier run
// that ended on this run's start date: its lots are scaled to run.initial_nav, and the
// benchmark starts with the same ratio of cost to value as the book's long lots.
MonthlyResult run_monthly_backtest(const MonthlyData& data, const Config& cfg,
                                   ProgressFn progress = {}, double tie_breaker = 1e-6,
                                   const FinalBook* start_book = nullptr);
void write_monthly_run(const MonthlyResult& result, const std::filesystem::path& out);
} // namespace talsopt
