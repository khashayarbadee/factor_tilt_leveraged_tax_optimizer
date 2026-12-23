#pragma once
#include "talsopt/model.hpp"
#include <list>
namespace talsopt {
struct Lot {
    int asset;
    double shares;
    bool is_short;
    double basis;
    int acquire_day, trade_day;
    double capacity;
    double signed_shares() const {
        return is_short ? -shares : shares;
    }
};
class LotBook {
  public:
    explicit LotBook(int n) : by_asset_(n) {}
    std::list<Lot>& lots(int i) {
        return by_asset_.at(i);
    }
    const std::list<Lot>& lots(int i) const {
        return by_asset_.at(i);
    }
    void add(const Lot& lot);
    double position_shares(int i) const;
    int n_lots() const;
    void split_replacement(Lot& lot, double matched, double loss, int hold_days);
    void remove_empty(int asset);

  private:
    std::vector<std::list<Lot>> by_asset_;
};
struct Rates {
    double st, lt, div;
};
Rates rates_for(int day, const Config& cfg, const std::map<int, std::array<double, 3>>& schedule);
bool is_long_term(const Lot& l, int day);
// Tax rate on closing this lot; st_net is this calendar year's net short-term gain so far.
double capital_rate(const Lot& l, int day, Rates rates, const std::string& investor, double gain,
                    double st_net = 0);
double gain_per_share(const Lot& l, double price);
double lot_tax_rate(const Lot& l, double price, int day, Rates rates, const std::string& investor,
                    bool lookback = false, double st_net = 0);
std::string effective_policy(const Config& cfg);
std::vector<Lot*> order_lots(std::list<Lot>& lots, double price, int day, const std::string& policy,
                             Rates rates, const std::string& investor, double st_net = 0);
int calendar_year(int day);
// Realized gains and losses by side and holding period, in this order.
inline const std::array<std::string, 8> kSides = {
    "long_st_gain",  "long_st_loss",  "long_lt_gain",  "long_lt_loss",
    "short_st_gain", "short_st_loss", "short_lt_gain", "short_lt_loss"};
struct Counters {
    double st_gain = 0, lt_gain = 0, st_loss = 0, lt_loss = 0, wash = 0, capital_tax = 0,
           dividend_tax = 0, trading_cost = 0, borrow_cost = 0;
    double capital_tax_st = 0, capital_tax_lt = 0; // capital_tax from short- and long-term items
    std::array<double, 8> by_side{}; // realized gains and losses (both positive), as kSides
    void book_side(bool is_short, bool long_term, double amount, bool loss) {
        by_side[(is_short ? 4 : 0) + (long_term ? 2 : 0) + (loss ? 1 : 0)] += amount;
    }
    void book_capital_tax(double tax, bool long_term) {
        capital_tax += tax;
        (long_term ? capital_tax_lt : capital_tax_st) += tax;
    }
    std::array<double, 7> values() const {
        return {st_gain, lt_gain, st_loss, lt_loss, wash, capital_tax, dividend_tax};
    }
    double net_loss() const {
        return st_loss + lt_loss - st_gain - lt_gain;
    }
};
struct LossRecord {
    int asset;
    bool is_short;
    int sale_day;
    double shares_unmatched, loss_per_share;
    int hold_days;
    bool was_lt;
};
struct OptFlags {
    bool block_add = false, block_open_long = false, block_open_short = false, lookback = false;
};
class Ledger {
  public:
    Ledger(const Dataset& ds, const Config& cfg, int first = 0);
    // A ledger that starts with cash only on date `first` and uses the given tax schedule
    // (monthly engine).
    Ledger(const Dataset& ds, const Config& cfg, int first,
           std::map<int, std::array<double, 3>> schedule);
    const Dataset& ds;
    const Config& cfg;
    double cash = 0, tax_account = 0;
    LotBook book;
    Counters counters;
    std::vector<LossRecord> loss_records;
    std::map<int, std::array<double, 3>> schedule;
    std::map<int, double> st_net; // calendar year -> net short-term gain, for lt_only investors
    // limited_gains investor: calendar year -> net short-term and long-term realized in it
    std::map<int, std::array<double, 2>> year_net;
    int first_year = 0, last_year = 0;
    Vec positions() const;
    Rates rates(int t) const;
    double nav(int t) const;
    double short_term_net(int day) const;
    // Tax change from a gain realized on `day` (negative for a loss). For lt_only investors
    // short-term items net within the calendar year, so this is the change in that year's tax.
    double capital_tax_on(double gain, bool long_term, int day);
    // Book a realized gain (negative for a loss) in the counters and its tax; is_short names the
    // side it came from.
    void realize(double gain, bool long_term, int day, bool is_short = false);
    void accrue_interest_and_borrow(int t);
    void apply_dividends(int t);
    void receive_dividends(const Vec& paid, int day);
    // Close up to `quantity` shares at date t's close, or at `price` on `day` when given.
    void close_position(int asset, double quantity, int t, double price = -1, int day = -1);
    void open_position(int asset, double signed_shares, int t);

  private:
    double limited_gains_tax(double gain, bool long_term, int day);
    double limited_gains_total() const;
    Vec borrow_;
};
OptFlags optimizer_flags(const Ledger& ledger, int asset, int day);
double wash_on_close(Ledger& ledger, Lot& lot, double quantity, double loss, int day, bool was_lt);
void wash_on_open(Ledger& ledger, Lot& lot, int day);
} // namespace talsopt
