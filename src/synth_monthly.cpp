// Made-up monthly data with index changes, mergers, spin-offs and special payments.
// Same recipe as the Python sister project; the random numbers differ (see docs/cross_check.md).
#include "talsopt/dates.hpp"
#include "talsopt/monthly.hpp"
#include "talsopt/rng.hpp"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <stdexcept>
namespace talsopt {
namespace {
constexpr int kScores = 4;
const char* const kActions[] = {"cash_takeover", "stock_merger", "cash_and_stock",
                                "failure",       "spin_off",     "index_change"};
struct Firm {
    std::string id, status;
    double price, shares;
    int sector;
    double beta, idio;
    std::array<double, kScores> scores;
    double spread;
    bool gone = false;
};
// A CSV cell: numbers as "%.12g", blank for missing.
std::string cell(double x) {
    if (std::isnan(x))
        return "";
    char text[40];
    std::snprintf(text, sizeof text, "%.12g", x);
    return text;
}
struct Table {
    std::ofstream file;
    Table(const std::filesystem::path& path, const std::string& header)
        : file(path, std::ios::binary) {
        if (!file)
            throw std::runtime_error("Cannot write " + path.string());
        file << header << '\n';
    }
    void row(const std::vector<std::string>& cells) {
        for (std::size_t j = 0; j < cells.size(); ++j)
            file << (j ? "," : "") << cells[j];
        file << '\n';
    }
};
int next_weekday(int day) {
    while (weekday(day) >= 5)
        ++day;
    return day;
}
int month_start(int index) {
    return next_weekday(days_from_civil(2000 + index / 12, index % 12 + 1, 1));
}
} // namespace
void write_monthly_data(const std::filesystem::path& dir, int stocks, int months,
                        std::uint64_t seed) {
    if (stocks < 30 || months < 3)
        throw std::runtime_error("Need at least 30 stocks and 3 months");
    std::filesystem::create_directories(dir);
    Xoshiro256ss rng(seed);
    auto uniform = [&](double a, double b) { return a + (b - a) * rng.uniform(); };
    std::vector<Firm> firms;
    firms.reserve(stocks + 4 * months);
    auto new_firm = [&](double price, const std::string& status, int sector) -> Firm& {
        Firm f;
        f.id = std::to_string(10001 + firms.size());
        f.status = status;
        f.price = price > 0 ? price : uniform(15, 150);
        f.shares = std::exp(19 + .8 * rng.normal());
        f.sector = sector >= 0 ? sector : std::min(11, static_cast<int>(rng.uniform() * 12));
        f.beta = uniform(.6, 1.4);
        f.idio = uniform(.18, .4);
        for (auto& s : f.scores)
            s = rng.normal();
        f.spread = uniform(1, 8);
        firms.push_back(f);
        return firms.back();
    };
    for (int k = 0; k < stocks; ++k)
        new_firm(-1, "member", k % 12);

    Table stock_file(dir / kMonthlyStocks,
                     "date,signal_date,asset_id,ticker,status,in_index,index_weight,tradeable,"
                     "close,sector,beta,idio_vol_annual,market_cap_usd,adv_usd,half_spread_bps,"
                     "borrow_fee_annual,score_value,score_momentum,score_quality,score_lowvol");
    Table return_file(dir / kMonthlyReturns,
                      "date,period_end,asset_id,close,dividend,return_of_capital,other_cash,"
                      "distributed_value,exit,exit_date,exit_type,end_value,return_total");
    Table event_file(dir / kMonthlyEvents,
                     "date,asset_id,event,tax_code,cash_per_share,value_per_share,shares_ratio,"
                     "new_asset_id,child_cost_share,exit_value");
    Table market_file(dir / kMonthlyMarket,
                      "date,period_end,sp500_total_return,sp500_price_return,cash_return");
    const double nan = std::nan("");
    int joiners = 0;
    for (int t = 0; t < months; ++t) {
        int start = month_start(t), end = month_start(t + 1);
        auto date = iso_from_days(start), period_end = iso_from_days(end),
             middle = iso_from_days(next_weekday(start + 14));
        for (; joiners > 0; --joiners)
            new_firm(-1, "member", -1);
        std::vector<std::size_t> listed, members;
        for (std::size_t j = 0; j < firms.size(); ++j)
            if (!firms[j].gone) {
                listed.push_back(j);
                if (firms[j].status == "member")
                    members.push_back(j);
            }
        double total_cap = 0;
        for (auto j : members)
            total_cap += firms[j].price * firms[j].shares;
        for (auto j : listed) {
            const auto& f = firms[j];
            bool member = f.status == "member";
            double cap = f.price * f.shares;
            std::vector<std::string> row{date,
                                         iso_from_days(start - 1),
                                         f.id,
                                         "S" + f.id,
                                         f.status,
                                         member ? "1" : "0",
                                         cell(member ? cap / total_cap : 0.0),
                                         "1",
                                         cell(f.price),
                                         std::to_string(f.sector),
                                         cell(f.beta),
                                         cell(f.idio),
                                         cell(cap),
                                         cell(cap * .004),
                                         cell(f.spread),
                                         cell(.01)};
            for (double s : f.scores)
                row.push_back(cell(member ? s : nan));
            stock_file.row(row);
        }
        double cash_return = .02 * (end - start) / 365;
        double market = .006 + .04 * rng.normal();
        std::array<double, 12> industry;
        for (auto& x : industry)
            x = .02 * rng.normal();
        std::array<double, kScores> premium;
        for (auto& x : premium)
            x = .001 + .006 * rng.normal();
        std::map<std::size_t, double> monthly, start_price, weights;
        for (auto j : listed) {
            const auto& f = firms[j];
            double tilt = 0;
            for (int k = 0; k < kScores; ++k)
                tilt += premium[k] * f.scores[k];
            double x = cash_return + f.beta * market + industry[f.sector] + tilt +
                       f.idio / std::sqrt(12.0) * rng.normal();
            monthly[j] = std::clamp(x, -.6, 1.0);
            start_price[j] = f.price;
        }
        for (auto j : members)
            weights[j] = firms[j].price * firms[j].shares / total_cap;
        std::string action = t % 2 == 1 ? kActions[(t / 2) % 6] : "";
        std::size_t chosen = SIZE_MAX, partner = SIZE_MAX;
        if (!action.empty()) {
            std::size_t a = static_cast<std::size_t>(rng.uniform() * members.size());
            std::size_t b = static_cast<std::size_t>(rng.uniform() * (members.size() - 1));
            chosen = members[std::min(a, members.size() - 1)];
            partner = members[std::min(b + (b >= a), members.size() - 1)];
        }
        double official = 0, dividends_paid = 0;
        for (auto j : listed) {
            double price = firms[j].price, total = monthly[j];
            double dividend = 0, capital = 0, other = 0, distributed = 0;
            std::string exit = "False", exit_date, exit_type;
            int number = std::stoi(firms[j].id);
            const auto id = firms[j].id;
            // No payments for the two merger parties, so the share ratio can be set exactly.
            bool quiet = j != chosen && j != partner;
            auto event = [&](const std::string& kind, const std::string& tax, double cash,
                             double value, double ratio, const std::string& received,
                             double cost_share, double exit_value) {
                event_file.row({middle, id, kind, tax, cell(cash), cell(value), cell(ratio),
                                received, cell(cost_share), cell(exit_value)});
            };
            if (quiet && t % 3 == number % 3) {
                dividend = .005 * price;
                event("dividend", "D", dividend, nan, nan, "", nan, nan);
            }
            if (quiet && number % 41 == 7 && t % 12 == 4) {
                capital = .01 * price;
                event("return_of_capital", "R", capital, nan, nan, "", nan, nan);
            }
            if (quiet && number % 37 == 5 && t % 12 == 9) {
                other = .02 * price;
                event("other_cash", "C", other, nan, nan, "", nan, nan);
            }
            double end_value = price * (1 + total) - (dividend + capital + other);
            if (j == chosen && action == "spin_off") {
                double value = .2 * price, ratio = .5;
                auto child = new_firm(value / ratio, "received", firms[j].sector).id;
                distributed = value;
                end_value -= value;
                event("spin_off", "", nan, value, ratio, child, .2, nan);
            } else if (j == chosen && (action == "cash_takeover" || action == "stock_merger" ||
                                       action == "cash_and_stock")) {
                end_value = price * (1 + std::abs(total) + .1);
                exit = "True";
                exit_date = middle;
                double cash = action == "cash_takeover" ? 1.0 : action == "stock_merger" ? 0.0 : .3;
                double stock = nan, ratio = nan;
                std::string received;
                if (cash < 1) {
                    stock = end_value - cash * end_value;
                    double next_price = start_price[partner] * (1 + monthly[partner]);
                    ratio = stock / next_price;
                    received = firms[partner].id;
                }
                exit_type = action == "stock_merger" ? "stock_for_stock" : action;
                event("delisting", "", cash * end_value, stock, ratio, received, nan, end_value);
                firms[j].gone = true;
                ++joiners;
            } else if (j == chosen && action == "failure") {
                end_value = price * .3;
                exit = "True";
                exit_date = middle;
                exit_type = "dropped_for_cause";
                event("delisting", "", nan, nan, nan, "", nan, end_value);
                firms[j].gone = true;
                ++joiners;
            }
            double return_total =
                (end_value + dividend + capital + other + distributed) / price - 1;
            double weight = weights.contains(j) ? weights[j] : 0.0;
            official += weight * return_total;
            dividends_paid += weight * dividend / price;
            return_file.row({date, period_end, id, cell(price), cell(dividend), cell(capital),
                             cell(other), cell(distributed), exit, exit_date, exit_type,
                             cell(end_value), cell(return_total)});
            auto& f = firms[j];
            f.price = std::max(end_value, .5);
            for (auto& s : f.scores)
                s = .9 * s + std::sqrt(1 - .81) * rng.normal();
        }
        if (action == "index_change" && !firms[chosen].gone) {
            firms[chosen].status = "former_member";
            ++joiners;
        }
        market_file.row({date, period_end, cell(official), cell(official - dividends_paid),
                         cell(cash_return)});
    }
}
} // namespace talsopt
