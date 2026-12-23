#pragma once
#include "talsopt/ledger.hpp"
#include "talsopt/qp.hpp"
#include <functional>
namespace talsopt {
struct EquityRow {
    int date;
    double nav_pre, tax_account, after_tax_value, bench_pre, bench_after, cash, long_weight,
        short_weight, net_weight;
    bool is_rebalance;
};
struct WeightRow {
    int date;
    std::string asset_id;
    double before, after, benchmark;
};
struct TradeRow {
    int date;
    std::string asset_id, side;
    double dollars, shares, price, cost;
    std::array<double, 5> realized;
};
struct TaxRow {
    int date;
    std::array<double, 7> flows;
    double cum_loss;
    int lots;
};
struct LogRow {
    int date;
    std::string status;
    std::optional<double> f1, f2;
    double te, beta, longw, shortw;
    int n_reduce, n_add;
    double turnover, cost, ms1, ms2;
    int n_vars, n_rows;
    double violation, gamma;
};
// Beta against the index's own beta, and the largest industry gap, after one rebalance.
struct LimitRow {
    int date;
    double index_beta, portfolio_beta, beta_gap, largest_industry_gap;
};
struct RunResult {
    std::vector<EquityRow> equity;
    std::vector<WeightRow> weights;
    std::vector<TradeRow> trades;
    std::vector<TaxRow> tax;
    std::vector<LogRow> log;
    std::vector<LimitRow> limits;
    Json summary;
};
using ProgressFn = std::function<void(double, const std::string&)>;
QpInputs build_qp_inputs(const Dataset&, const Config&, const Ledger&, int t, double nav,
                         const Vec& alpha, bool first, double tie_breaker = 1e-6);
struct Calibration {
    double multiplier, te;
    std::string warning;
};
Calibration calibrate_tilt(const Dataset&, const Config&, int t);
struct Execution {
    std::vector<TradeRow> trades;
    Vec weights;
    double cost = 0;
};
// Linear and impact cost per asset, when the data has its own (monthly engine).
struct TradeCosts {
    Vec linear, impact;
};
Execution execute(Ledger&, int t, double nav, const Vec& target, bool liquidate = false,
                  const TradeCosts* costs = nullptr);
Json compute_metrics(const RunResult&, const Counters&, double initial, double max_loss,
                     double periods_per_year = 252);
RunResult run_backtest(const Dataset&, const Config&, ProgressFn progress = {},
                       double tie_breaker = 1e-6);
// Shared by the daily and monthly engines (run_records.cpp).
struct BenchmarkValue {
    double value, basis, tax = 0;
    double dividend_tax = 0; // running total of the dividend tax it paid
    void liquidate(const Ledger& ledger, int t) {
        tax -= (value - basis) * ledger.rates(t).lt;
    }
};
inline constexpr double kBookTol = .005; // a book this far below its required size is reported
inline constexpr const char* kBookWarning = "book is short of the required";
EquityRow equity_row(const Ledger& ledger, const BenchmarkValue& bench, int t, bool rebalance);
TaxRow tax_row(const Ledger& ledger, int t, std::array<double, 7>& previous, double initial);
void log_rebalance(RunResult& res, std::vector<std::string>& warnings, int day, QpInputs q,
                   const RebalanceResult& r, const Vec& w, double cost, double te_exante);
// Said up front when position limits cannot hold the required books; empty when they can.
std::string limit_warning(const Vec& wb, const Config& cfg);
Json run_summary(int n, const Json& meta, const Config& cfg, const RunResult& res, const Json& pre,
                 const Json& post, double multiplier, const Json& te,
                 const std::vector<std::string>& warnings, double elapsed);
std::string percent(double value, int decimals);
LimitRow limit_row(int day, const QpInputs& q, const Vec& w);
Json limit_summary(const std::vector<LimitRow>& rows, const Config& cfg);
void write_run(const RunResult&, const std::filesystem::path&);
// One more CSV in a run folder: rows of strings and numbers, written like the other tables.
void write_table(const std::filesystem::path& path, const std::vector<std::string>& header,
                 const Json& rows);
Json result_json(const RunResult&);
} // namespace talsopt
