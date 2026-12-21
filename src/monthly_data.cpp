// Point-in-time monthly data with a changing stock list.
//
// A folder holds four files. All amounts are per split-adjusted share, so splits need no action.
//   stocks_known_at_each_rebalance.csv      one row per rebalance date and stock
//   stock_returns_until_next_rebalance.csv  what then happened until the next rebalance date
//   dividends_splits_mergers_delistings.csv the events behind those returns
//   market_returns_rates_vix.csv            benchmark return and cash return of each period
#include "talsopt/dates.hpp"
#include "talsopt/monthly.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <functional>
#include <limits>
#include <set>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
namespace talsopt {
static constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
static const std::vector<std::string> kStockNumbers{
    "index_weight", "close",   "sector",          "beta",           "idio_vol_annual",
    "market_cap_usd", "adv_usd", "half_spread_bps", "borrow_fee_annual"};
static const std::vector<std::string> kReturnNumbers{
    "end_value",  "return_total", "dividend",
    "return_of_capital", "other_cash", "distributed_value"};
static const std::vector<std::string> kEventNumbers{"cash_per_share", "value_per_share",
                                                    "shares_ratio", "child_cost_share",
                                                    "exit_value"};
// Events that move money or shares. Dividends and return of capital come from the returns
// file, and merger cash is already part of a leaving stock's end value.
static const std::set<std::string> kKeptEvents{"spin_off", "securities_distribution",
                                               "other_cash", "delisting"};

// Text that pandas reads as blank, so both engines agree on what is missing.
static bool is_blank(std::string_view s) {
    static const std::set<std::string_view> blank{
        "",     "#N/A", "#N/A N/A", "#NA", "-1.#IND", "-1.#QNAN", "-NaN", "-nan", "1.#IND",
        "1.#QNAN", "<NA>", "N/A",   "NA",  "NULL",    "NaN",      "None", "n/a",  "nan", "null"};
    return blank.contains(s);
}
static double number(std::string_view s, const char* file) {
    if (is_blank(s))
        return kNaN;
    double value = 0;
    auto [end, error] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (error != std::errc() || end != s.data() + s.size()) {
        if (s == "True" || s == "true")
            return 1;
        if (s == "False" || s == "false")
            return 0;
        throw std::runtime_error(std::string(file) + ": invalid number " + std::string(s));
    }
    return value;
}
static bool flag(std::string_view s, const char* file, const char* column) {
    double value = number(s, file);
    if (std::isnan(value))
        throw std::runtime_error(std::string(file) + ": blank " + column);
    return value != 0;
}
// Read the wanted columns (and any starting with `prefix`) row by row.
using RowFn = std::function<void(const std::vector<std::string_view>&)>;
static std::vector<std::string> read_columns(const std::filesystem::path& path,
                                             const std::vector<std::string>& required,
                                             const std::string& prefix, const RowFn& each) {
    auto name = path.filename().string();
    std::ifstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("Missing file: " + name);
    std::string line;
    std::getline(file, line);
    if (!line.empty() && line.back() == '\r')
        line.pop_back();
    if (line.starts_with("\xef\xbb\xbf"))
        line.erase(0, 3);
    std::vector<std::string> header;
    for (std::size_t begin = 0;;) {
        auto end = line.find(',', begin);
        header.push_back(line.substr(begin, end - begin));
        if (end == std::string::npos)
            break;
        begin = end + 1;
    }
    std::vector<std::string> wanted = required, missing;
    for (auto& column : header)
        if (!prefix.empty() && column.starts_with(prefix))
            wanted.push_back(column);
    std::vector<int> index;
    for (auto& column : wanted) {
        auto it = std::find(header.begin(), header.end(), column);
        if (it == header.end())
            missing.push_back(column);
        index.push_back(static_cast<int>(it - header.begin()));
    }
    if (!missing.empty()) {
        std::string text = name + ": missing columns ";
        for (std::size_t j = 0; j < missing.size(); ++j)
            text += (j ? ", " : "") + missing[j];
        throw std::runtime_error(text);
    }
    std::vector<std::string_view> fields, row(wanted.size());
    int lineno = 1;
    while (std::getline(file, line)) {
        ++lineno;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            continue;
        if (line.find('"') != std::string::npos)
            throw std::runtime_error(name + ": quoted fields are not supported, line " +
                                     std::to_string(lineno));
        fields.clear();
        std::string_view view(line);
        for (std::size_t begin = 0;;) {
            auto end = view.find(',', begin);
            fields.push_back(view.substr(begin, end - begin));
            if (end == std::string_view::npos)
                break;
            begin = end + 1;
        }
        if (fields.size() != header.size())
            throw std::runtime_error(name + ": ragged row " + std::to_string(lineno));
        for (std::size_t j = 0; j < index.size(); ++j)
            row[j] = fields[index[j]];
        each(row);
    }
    return std::vector<std::string>(wanted.begin() + required.size(), wanted.end());
}
static int median_fill(Vec& values, const std::vector<char>& wanted, int T, int N,
                       double fallback) {
    int filled = 0;
    for (int t = 0; t < T; ++t) {
        Vec known;
        bool need = false;
        for (int i = 0; i < N; ++i) {
            double x = values[static_cast<std::size_t>(t) * N + i];
            if (!wanted[static_cast<std::size_t>(t) * N + i])
                continue;
            if (std::isfinite(x))
                known.push_back(x);
            else
                need = true;
        }
        if (!need)
            continue;
        double median = fallback;
        if (!known.empty()) {
            std::sort(known.begin(), known.end());
            std::size_t m = known.size();
            median = m % 2 ? known[m / 2] : (known[m / 2 - 1] + known[m / 2]) / 2;
        }
        for (int i = 0; i < N; ++i) {
            auto j = static_cast<std::size_t>(t) * N + i;
            if (wanted[j] && !std::isfinite(values[j])) {
                values[j] = median;
                ++filled;
            }
        }
    }
    for (auto& x : values)
        if (!std::isfinite(x))
            x = fallback;
    return filled;
}
bool is_monthly_folder(const std::filesystem::path& dir) {
    return std::filesystem::is_regular_file(dir / kMonthlyStocks);
}
struct StockRow {
    int day;
    std::string id;
    bool member, tradeable;
    Vec numbers, scores;
};
struct ReturnRow {
    int day;
    std::string id, exit_type, exit_date;
    Vec numbers;
};
struct EventRow {
    int day;
    std::string id, event, tax_code, new_id;
    Vec numbers;
};
static std::string text(std::string_view s) {
    return is_blank(s) ? std::string() : std::string(s);
}
MonthlyData load_monthly_data(const std::filesystem::path& dir) {
    MonthlyData d;
    d.directory = dir;
    std::vector<StockRow> stocks;
    std::vector<std::string> stock_columns{"date", "asset_id", "in_index", "tradeable"};
    stock_columns.insert(stock_columns.end(), kStockNumbers.begin(), kStockNumbers.end());
    const std::size_t S = kStockNumbers.size();
    auto score_columns = read_columns(dir / kMonthlyStocks, stock_columns, "score_", [&](auto& r) {
        StockRow row{days_from_iso(std::string(r[0])), text(r[1]),
                     flag(r[2], kMonthlyStocks, "in_index"),
                     flag(r[3], kMonthlyStocks, "tradeable"),
                     {}, {}};
        for (std::size_t j = 0; j < S; ++j)
            row.numbers.push_back(number(r[4 + j], kMonthlyStocks));
        for (std::size_t j = 4 + S; j < r.size(); ++j)
            row.scores.push_back(number(r[j], kMonthlyStocks));
        stocks.push_back(std::move(row));
    });
    if (score_columns.empty())
        throw std::runtime_error(std::string(kMonthlyStocks) + ": no score_ columns");
    for (auto& c : score_columns)
        d.signal_names.push_back(c.substr(6));
    std::vector<ReturnRow> returns;
    std::vector<std::string> return_columns{"date", "period_end", "asset_id", "exit_date",
                                            "exit_type"};
    return_columns.insert(return_columns.end(), kReturnNumbers.begin(), kReturnNumbers.end());
    read_columns(dir / kMonthlyReturns, return_columns, "", [&](auto& r) {
        ReturnRow row{days_from_iso(std::string(r[0])), text(r[2]), text(r[4]), text(r[3]), {}};
        for (std::size_t j = 0; j < kReturnNumbers.size(); ++j)
            row.numbers.push_back(number(r[5 + j], kMonthlyReturns));
        if (row.id.empty())
            throw std::runtime_error(std::string(kMonthlyReturns) + ": a row has no asset_id");
        returns.push_back(std::move(row));
    });
    std::vector<EventRow> events;
    std::vector<std::string> event_columns{"date", "asset_id", "event", "tax_code", "new_asset_id"};
    event_columns.insert(event_columns.end(), kEventNumbers.begin(), kEventNumbers.end());
    bool numeric_new_ids = true; // as pandas: a column of numbers is read as numbers
    read_columns(dir / kMonthlyEvents, event_columns, "", [&](auto& r) {
        EventRow row{days_from_iso(std::string(r[0])), text(r[1]), text(r[2]), text(r[3]),
                     text(r[4]), {}};
        for (std::size_t j = 0; j < kEventNumbers.size(); ++j)
            row.numbers.push_back(number(r[5 + j], kMonthlyEvents));
        if (!row.new_id.empty()) {
            double x = 0;
            auto [end, error] =
                std::from_chars(row.new_id.data(), row.new_id.data() + row.new_id.size(), x);
            numeric_new_ids &= error == std::errc() && end == row.new_id.data() + row.new_id.size();
        }
        events.push_back(std::move(row));
    });
    std::vector<std::pair<int, int>> market_days; // date, period end
    std::vector<std::array<double, 3>> market;
    read_columns(dir / kMonthlyMarket,
                 {"date", "period_end", "sp500_total_return", "sp500_price_return", "cash_return"},
                 "", [&](auto& r) {
                     market_days.emplace_back(days_from_iso(std::string(r[0])),
                                              days_from_iso(std::string(r[1])));
                     market.push_back({number(r[2], kMonthlyMarket), number(r[3], kMonthlyMarket),
                                       number(r[4], kMonthlyMarket)});
                 });
    // A listed name with no security behind it cannot be traded or held.
    std::erase_if(stocks, [](const StockRow& row) {
        if (!row.id.empty())
            return false;
        if (row.numbers[0] > 0)
            throw std::runtime_error(std::string(kMonthlyStocks) +
                                     ": a stock with benchmark weight has no asset_id");
        return true;
    });
    // Dates: one per rebalance, from the stock file; the market file must match them.
    std::set<int> date_set;
    for (auto& row : stocks)
        date_set.insert(row.day);
    d.dates.assign(date_set.begin(), date_set.end());
    std::vector<std::size_t> order(market.size());
    for (std::size_t j = 0; j < order.size(); ++j)
        order[j] = j;
    std::stable_sort(order.begin(), order.end(), [&](auto a, auto b) {
        return market_days[a].first < market_days[b].first;
    });
    const int T = d.T();
    bool same = order.size() == d.dates.size();
    for (std::size_t j = 0; same && j < order.size(); ++j)
        same = market_days[order[j]].first == d.dates[j];
    if (T < 2 || !same)
        throw std::runtime_error("The market file needs exactly one row per rebalance date");
    for (auto j : order) {
        d.end_dates.push_back(market_days[j].second);
        d.bench_total.push_back(market[j][0]);
        d.bench_price.push_back(market[j][1]);
        d.cash_return.push_back(market[j][2]);
    }
    std::set<std::string> ids;
    for (auto& row : stocks)
        ids.insert(row.id);
    for (auto& row : returns)
        ids.insert(row.id);
    d.asset_ids.assign(ids.begin(), ids.end());
    const int N = d.n();
    std::unordered_map<std::string, int> column;
    for (int i = 0; i < N; ++i)
        column[d.asset_ids[i]] = i;
    auto period = [&](int day) {
        auto it = std::lower_bound(d.dates.begin(), d.dates.end(), day);
        if (it == d.dates.end() || *it != day)
            throw std::runtime_error("A file has a date that is not a rebalance date");
        return static_cast<int>(it - d.dates.begin());
    };
    const std::size_t cells = static_cast<std::size_t>(T) * N;
    d.listed.assign(cells, 0);
    d.member.assign(cells, 0);
    d.tradeable.assign(cells, 0);
    std::vector<Vec> numbers(S, Vec(cells, kNaN));
    const int F = d.F();
    d.scores.assign(cells * F, kNaN);
    for (auto& row : stocks) {
        auto j = d.at(period(row.day), column[row.id]);
        if (d.listed[j])
            throw std::runtime_error(std::string(kMonthlyStocks) +
                                     ": more than one row for a date and stock");
        d.listed[j] = 1;
        d.member[j] = row.member;
        d.tradeable[j] = row.tradeable;
        for (std::size_t c = 0; c < S; ++c)
            numbers[c][j] = row.numbers[c];
        for (int f = 0; f < F; ++f)
            d.scores[j * F + f] = row.scores[f];
    }
    stocks.clear();
    stocks.shrink_to_fit();
    d.has_return.assign(cells, 0);
    std::vector<Vec> result(kReturnNumbers.size(), Vec(cells, 0));
    result[0].assign(cells, kNaN); // end_value stays blank where there is no row
    for (auto& row : returns) {
        int t = period(row.day), i = column[row.id];
        auto j = d.at(t, i);
        if (d.has_return[j])
            throw std::runtime_error(std::string(kMonthlyReturns) +
                                     ": more than one row for a date and stock");
        d.has_return[j] = 1;
        for (std::size_t c = 0; c < kReturnNumbers.size(); ++c) {
            double x = row.numbers[c];
            // Blank returns and payments are zero; a blank distributed value stays blank.
            result[c][j] = std::isnan(x) && c >= 1 && c <= 4 ? 0 : x;
        }
        if (!row.exit_type.empty()) {
            d.exit_type[{t, i}] = row.exit_type;
            d.exit_day[{t, i}] =
                row.exit_date.empty() ? d.end_dates[t] : days_from_iso(row.exit_date);
        }
    }
    d.end_value = std::move(result[0]);
    d.total_return = std::move(result[1]);
    d.dividend = std::move(result[2]);
    d.return_of_capital = std::move(result[3]);
    d.distributed_value = std::move(result[5]);
    for (auto& row : events) {
        auto found = column.find(row.id);
        if (!kKeptEvents.contains(row.event) || row.id.empty() || found == column.end())
            continue;
        // An event on a rebalance date is already in that day's price: it closes the period
        // before.
        int p = static_cast<int>(std::lower_bound(d.dates.begin(), d.dates.end(), row.day) -
                                 d.dates.begin()) -
                1;
        bool delisting = row.event == "delisting";
        if (!delisting && (p < 0 || row.day > d.end_dates[p]))
            continue;
        std::string new_id = row.new_id;
        if (numeric_new_ids && !new_id.empty())
            new_id = std::to_string(static_cast<long long>(std::stod(new_id)));
        auto child = column.find(new_id);
        auto zero = [](double x) { return std::isnan(x) ? 0. : x; };
        MonthlyEvent item{found->second,
                          row.day,
                          row.event,
                          row.tax_code,
                          zero(row.numbers[0]),
                          zero(row.numbers[1]),
                          zero(row.numbers[2]),
                          new_id.empty() || child == column.end() ? -1 : child->second,
                          zero(row.numbers[3])};
        if (delisting)
            d.merger_terms[{item.asset, item.day}] = item;
        else
            d.events[{p, item.asset}].push_back(item);
    }
    // Fill the blanks that the trading rules need, using only that date or earlier ones.
    Vec spread = numbers[7];
    for (int t = 1; t < T; ++t)
        for (int i = 0; i < N; ++i)
            if (std::isnan(spread[d.at(t, i)]))
                spread[d.at(t, i)] = spread[d.at(t - 1, i)];
    for (std::size_t j = 0; j < cells; ++j)
        if (!d.listed[j])
            spread[j] = kNaN;
    median_fill(spread, d.listed, T, N, 10.);
    median_fill(numbers[4], d.listed, T, N, .35);
    median_fill(numbers[6], d.listed, T, N, 1e7);
    median_fill(numbers[5], d.listed, T, N, 1e9);
    d.half_spread_bps = std::move(spread);
    d.idio_vol = numbers[4];
    d.adv_usd = numbers[6];
    d.market_cap = numbers[5];
    d.beta = numbers[3];
    for (auto& x : d.beta)
        if (!std::isfinite(x))
            x = 1;
    d.sector.resize(cells);
    for (std::size_t j = 0; j < cells; ++j)
        d.sector[j] = std::isnan(numbers[2][j]) ? 11 : static_cast<int>(numbers[2][j]);
    d.borrow_fee = numbers[8];
    for (auto& x : d.borrow_fee)
        if (std::isnan(x))
            x = 0;
    // A price for every date and stock: the day's close, else the last value seen.
    d.close.assign(static_cast<std::size_t>(T + 1) * N, kNaN);
    Vec last(N, kNaN);
    for (int step = 0; step <= T; ++step) {
        for (int i = 0; i < N; ++i) {
            if (step) {
                auto j = d.at(step - 1, i);
                double ended = d.has_return[j] ? d.end_value[j] : kNaN;
                if (std::isfinite(ended))
                    last[i] = ended;
            }
            if (step < T) {
                auto j = d.at(step, i);
                double today = d.listed[j] ? numbers[1][j] : kNaN;
                if (std::isfinite(today))
                    last[i] = today;
            }
            double x = last[i];
            d.close[static_cast<std::size_t>(step) * N + i] = std::isfinite(x) && x > 0 ? x : 1.;
        }
    }
    d.weight.assign(cells, 0);
    for (int t = 0; t < T; ++t) {
        double total = 0;
        for (int i = 0; i < N; ++i) {
            auto j = d.at(t, i);
            double x = numbers[0][j];
            d.weight[j] = d.member[j] && d.tradeable[j] && !std::isnan(x) ? x : 0;
            total += d.weight[j];
        }
        if (total <= 0)
            throw std::runtime_error("A rebalance date has no benchmark members");
        for (int i = 0; i < N; ++i)
            d.weight[d.at(t, i)] /= total;
    }
    for (std::size_t j = 0; j < cells; ++j)
        d.tradeable[j] = d.tradeable[j] && std::isfinite(numbers[1][j]);
    return d;
}
} // namespace talsopt
