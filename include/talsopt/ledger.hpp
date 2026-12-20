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
double loss_rate(const Lot& l, int day, Rates rates, const std::string& investor);
double gain_per_share(const Lot& l, double price);
double lot_tax_rate(const Lot& l, double price, int day, Rates rates, const std::string& investor,
                    bool lookback = false);
std::string effective_policy(const Config& cfg);
std::vector<Lot*> order_lots(std::list<Lot>& lots, double price, int day, const std::string& policy,
                             Rates rates, const std::string& investor);
struct Counters {
    double st_gain = 0, lt_gain = 0, st_loss = 0, lt_loss = 0, wash = 0, capital_tax = 0,
           dividend_tax = 0, trading_cost = 0, borrow_cost = 0;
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
    double rate_used;
};
struct OptFlags {
    bool block_add = false, block_open_long = false, block_open_short = false, lookback = false;
};
class Ledger {
  public:
    Ledger(const Dataset& ds, const Config& cfg, int first = 0);
    const Dataset& ds;
    const Config& cfg;
    double cash = 0, tax_account = 0;
    LotBook book;
    Counters counters;
    std::vector<LossRecord> loss_records;
    std::map<int, std::array<double, 3>> schedule;
    Vec positions() const;
    Rates rates(int t) const;
    double nav(int t) const;
    void accrue_interest_and_borrow(int t);
    void apply_dividends(int t);
    void close_position(int asset, double quantity, int t);
    void open_position(int asset, double signed_shares, int t);

  private:
    Vec borrow_;
};
OptFlags optimizer_flags(const Ledger& ledger, int asset, int day);
double wash_on_close(Ledger& ledger, Lot& lot, double quantity, double loss, int day, double rate,
                     bool was_lt);
void wash_on_open(Ledger& ledger, Lot& lot, int day);
} // namespace talsopt
