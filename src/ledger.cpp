#include "talsopt/ledger.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace talsopt {
Ledger::Ledger(const Dataset& data, const Config& configuration, int first)
    : ds(data), cfg(configuration), cash(cfg["run"]["initial_nav"]), book(ds.n()),
      schedule(ds.tax_schedule), borrow_(borrow_vector(ds, cfg)) {
    const auto& mode = cfg["run"]["start_mode"];
    int day = ds.dates[first];
    if (!cfg["tax"]["schedule_file"].is_null()) {
        auto filename = cfg["tax"]["schedule_file"].get<std::string>();
        if (!ds.directory.empty())
            schedule = read_tax_schedule(ds.directory / filename);
        else if (filename != "tax_schedule.csv" || schedule.empty())
            throw std::runtime_error("Tax schedule requires a dataset folder");
    }
    if (mode == "appreciated") {
        auto wb = benchmark_weights(ds, first);
        double gain = cfg["run"]["embedded_gain"];
        for (int i = 0; i < ds.n(); ++i)
            book.add({i, cash * wb[i] / ds.px(first, i), false, ds.px(first, i) / (1 + gain),
                      day - 800, day - 800, 0});
        cash = 0;
    } else if (mode == "file") {
        if (ds.lots_init.empty())
            throw std::runtime_error("File start requires lots_init.csv");
        for (auto& l : ds.lots_init) {
            if (l.acquire_day > day)
                throw std::runtime_error("Initial lot acquisition is after start date");
            book.add({l.asset, std::abs(l.shares), l.shares < 0, l.basis, l.acquire_day,
                      l.acquire_day, 0});
        }
        for (int i = 0; i < ds.n(); ++i)
            cash -= book.position_shares(i) * ds.px(first, i);
    }
}
Vec Ledger::positions() const {
    Vec shares(ds.n());
    for (int i = 0; i < ds.n(); ++i)
        shares[i] = book.position_shares(i);
    return shares;
}
Rates Ledger::rates(int t) const {
    return rates_for(ds.dates[t], cfg, schedule);
}
double Ledger::nav(int t) const {
    double value = cash;
    for (int i = 0; i < ds.n(); ++i)
        value += book.position_shares(i) * ds.px(t, i);
    return value;
}
void Ledger::accrue_interest_and_borrow(int t) {
    const auto& c = cfg["costs"];
    double rate = c["cash_rate_annual"], spread = c["financing_spread_annual"];
    cash += cash * (rate + (cash < 0 ? spread : 0)) / 252;
    tax_account += tax_account * rate / 252;
    double fee = 0;
    for (int i = 0; i < ds.n(); ++i)
        fee += borrow_[i] * std::max(0., -book.position_shares(i)) * ds.px(t - 1, i) / 252;
    cash -= fee;
    counters.borrow_cost += fee;
}
void Ledger::apply_dividends(int t) {
    auto r = rates(t);
    double tax = 0;
    for (int i = 0; i < ds.n(); ++i) {
        double paid = book.position_shares(i) * ds.div(t, i);
        cash += paid;
        if (paid > 0)
            tax += paid * r.div;
        else if (cfg["tax"]["deduct_short_dividends"].get<bool>())
            tax += paid * r.st;
    }
    tax_account -= tax;
    counters.dividend_tax += tax;
}
void Ledger::close_position(int asset, double quantity, int t) {
    double price = ds.px(t, asset);
    int day = ds.dates[t];
    auto r = rates(t);
    auto policy = effective_policy(cfg), investor = cfg["tax"]["investor_type"].get<std::string>();
    double remaining = std::min(std::abs(book.position_shares(asset)), std::max(0., quantity));
    // Allocate every disposal before applying the back-looking wash rule.
    // Keep pointers valid until all remaining replacement lots have been adjusted.
    std::vector<std::pair<Lot*, double>> disposals;
    for (auto* lot : order_lots(book.lots(asset), price, day, policy, r, investor)) {
        if (remaining <= 1e-10)
            break;
        double closed = std::min(remaining, lot->shares);
        disposals.emplace_back(lot, closed);
        lot->shares -= closed;
        lot->capacity = std::min(lot->capacity, lot->shares);
        remaining -= closed;
    }
    for (auto [pointer, closed] : disposals) {
        auto& lot = *pointer;
        double gain = gain_per_share(lot, price);
        bool lt = is_long_term(lot, day);
        double tax = 0;
        if (gain < 0) {
            double rate = loss_rate(lot, day, r, investor);
            double recognized = wash_on_close(*this, lot, closed, -gain, day, rate, lt);
            double amount = -gain * recognized;
            if (lt)
                counters.lt_loss += amount;
            else
                counters.st_loss += amount;
            tax = -rate * amount;
        } else {
            double amount = gain * closed;
            if (lt)
                counters.lt_gain += amount;
            else
                counters.st_gain += amount;
            tax = (lt ? r.lt : r.st) * amount;
        }
        tax_account -= tax;
        counters.capital_tax += tax;
        cash += (lot.is_short ? -1 : 1) * price * closed;
    }
    book.remove_empty(asset);
}
void Ledger::open_position(int asset, double shares, int t) {
    if (std::abs(shares) <= 1e-10)
        return;
    int day = ds.dates[t];
    double p = ds.px(t, asset);
    book.add({asset, std::abs(shares), shares < 0, p, day, day, std::abs(shares)});
    cash -= shares * p;
    wash_on_open(*this, book.lots(asset).back(), day);
    book.remove_empty(asset);
}
} // namespace talsopt
