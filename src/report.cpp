#include "talsopt/backtest.hpp"
#include "talsopt/csv.hpp"
#include "talsopt/dates.hpp"
#include <algorithm>
#include <fstream>
#include <stdexcept>
namespace talsopt {
using Table = std::pair<Row, Json>;
static Table equity_table(const RunResult& r) {
    Table t{{"date", "nav_pre", "tax_account", "after_tax_value", "bench_pre", "bench_after",
             "cash", "long_weight", "short_weight", "net_weight", "is_rebalance"},
            Json::array()};
    for (auto& x : r.equity)
        t.second.push_back(
            Json::array({iso_from_days(x.date), x.nav_pre, x.tax_account, x.after_tax_value,
                         x.bench_pre, x.bench_after, x.cash, x.long_weight, x.short_weight,
                         x.net_weight, x.is_rebalance ? 1 : 0}));
    return t;
}
static Table weights_table(const RunResult& r) {
    Table t{{"date", "asset_id", "weight_before", "weight_after", "benchmark_weight"},
            Json::array()};
    for (auto& x : r.weights)
        t.second.push_back(
            Json::array({iso_from_days(x.date), x.asset_id, x.before, x.after, x.benchmark}));
    return t;
}
static Table trades_table(const RunResult& r) {
    Table t{{"date", "asset_id", "side", "dollars", "shares", "price", "cost_dollars",
             "realized_gain_st", "realized_gain_lt", "realized_loss_st", "realized_loss_lt",
             "wash_disallowed"},
            Json::array()};
    for (auto& x : r.trades) {
        Json row = Json::array(
            {iso_from_days(x.date), x.asset_id, x.side, x.dollars, x.shares, x.price, x.cost});
        for (double v : x.realized)
            row.push_back(v);
        t.second.push_back(std::move(row));
    }
    return t;
}
static Table tax_table(const RunResult& r) {
    Table t{{"date", "st_gain", "lt_gain", "st_loss", "lt_loss", "wash_disallowed", "tax_flow",
             "dividend_tax", "cum_net_capital_loss_pct", "n_lots"},
            Json::array()};
    for (auto& x : r.tax) {
        Json row = Json::array({iso_from_days(x.date)});
        for (double v : x.flows)
            row.push_back(v);
        row.push_back(x.cum_loss);
        row.push_back(x.lots);
        t.second.push_back(std::move(row));
    }
    return t;
}
static Table log_table(const RunResult& r) {
    Table t{{"date", "status", "stage1_obj", "stage2_obj", "te_exante", "beta", "gross_long",
             "gross_short", "n_reduce", "n_add", "turnover_oneway", "trade_cost_dollars",
             "solve_ms_stage1", "solve_ms_stage2", "n_vars", "n_rows", "max_violation",
             "gamma_used"},
            Json::array()};
    for (auto& x : r.log)
        t.second.push_back(Json::array(
            {iso_from_days(x.date), x.status, x.f1 ? Json(*x.f1) : Json(nullptr),
             x.f2 ? Json(*x.f2) : Json(nullptr), x.te, x.beta, x.longw, x.shortw, x.n_reduce,
             x.n_add, x.turnover, x.cost, x.ms1, x.ms2, x.n_vars, x.n_rows, x.violation, x.gamma}));
    return t;
}
static Table limits_table(const RunResult& r) {
    Table t{{"date", "index_beta", "portfolio_beta", "beta_gap", "largest_industry_gap"},
            Json::array()};
    for (auto& x : r.limits)
        t.second.push_back(Json::array({iso_from_days(x.date), x.index_beta, x.portfolio_beta,
                                        x.beta_gap, x.largest_industry_gap}));
    return t;
}
static void save_table(const std::filesystem::path& path, const Table& t) {
    CsvTable result{t.first, {}};
    for (auto& x : t.second) {
        Row row;
        for (auto& v : x) {
            if (v.is_null())
                row.emplace_back();
            else if (v.is_string())
                row.push_back(v.get<std::string>());
            else if (v.is_number_float())
                row.push_back(num(v.get<double>(), 10));
            else
                row.push_back(v.dump());
        }
        result.rows.push_back(std::move(row));
    }
    write_csv(path, result);
}
void write_table(const std::filesystem::path& path, const std::vector<std::string>& header,
                 const Json& rows) {
    save_table(path, {header, rows});
}
void write_run(const RunResult& r, const std::filesystem::path& out) {
    std::filesystem::create_directories(out);
    save_table(out / "equity_curve.csv", equity_table(r));
    save_table(out / "weights.csv", weights_table(r));
    save_table(out / "trades.csv", trades_table(r));
    save_table(out / "tax_ledger.csv", tax_table(r));
    save_table(out / "rebalance_log.csv", log_table(r));
    save_table(out / "limits_check.csv", limits_table(r));
    std::ofstream file(out / "summary.json", std::ios::binary);
    if (!file)
        throw std::runtime_error("Cannot create summary.json");
    file << r.summary.dump(2) << '\n';
}
static Json columns(const Table& t, bool thin = false) {
    Json result = Json::object();
    for (auto& key : t.first)
        result[key] = Json::array();
    std::size_t n = t.second.size(),
                stride = thin ? std::max<std::size_t>(1, (n + 1498) / 1499) : 1;
    for (std::size_t i = 0; i < n; ++i)
        if (i % stride == 0 || i == n - 1)
            for (std::size_t j = 0; j < t.first.size(); ++j)
                result[t.first[j]].push_back(t.second[i][j]);
    return result;
}
Json result_json(const RunResult& r) {
    Json last = Json::array();
    if (!r.weights.empty()) {
        int day = r.weights.back().date;
        for (auto& w : r.weights)
            if (w.date == day)
                last.push_back({{"asset_id", w.asset_id},
                                {"weight", w.after},
                                {"benchmark_weight", w.benchmark}});
    }
    return {{"summary", r.summary},
            {"equity", columns(equity_table(r), true)},
            {"tax_ledger", columns(tax_table(r))},
            {"weights_last", last},
            {"rebalance_log", columns(log_table(r))},
            {"limits_check", columns(limits_table(r))}};
}
} // namespace talsopt
