#include "talsopt/ledger.hpp"
#include "talsopt/dates.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace talsopt {
Ledger::Ledger(const Dataset& data, const Config& configuration, int first)
    : ds(data), cfg(configuration), cash(cfg["run"]["initial_nav"]), book(ds.n()),
      schedule(ds.tax_schedule), borrow_(borrow_vector(ds, cfg)) {
    const auto& mode = cfg["run"]["start_mode"];
    int day = ds.dates[first];
    first_year = last_year = calendar_year(day);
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
Ledger::Ledger(const Dataset& data, const Config& configuration, int first,
               std::map<int, std::array<double, 3>> given)
    : ds(data), cfg(configuration), cash(cfg["run"]["initial_nav"]), book(ds.n()),
      schedule(std::move(given)), borrow_(borrow_vector(ds, cfg)) {
    first_year = last_year = calendar_year(ds.dates[first]);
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
double Ledger::short_term_net(int day) const {
    auto it = st_net.find(calendar_year(day));
    return it == st_net.end() ? 0. : it->second;
}
double Ledger::capital_tax_on(double gain, bool long_term, int day) {
    if (cfg["tax"]["investor_type"] == "limited_gains")
        return limited_gains_tax(gain, long_term, day);
    auto r = rates_for(day, cfg, schedule);
    if (long_term)
        return r.lt * gain;
    if (cfg["tax"]["investor_type"] != "lt_only")
        return r.st * gain;
    // A net short-term gain is taxed at the short-term rate; a net loss offsets long-term gains.
    auto year_tax = [&r](double net) {
        return r.st * std::max(net, 0.) + r.lt * std::min(net, 0.);
    };
    double& net = st_net[calendar_year(day)];
    double before = net;
    net += gain;
    return year_tax(before + gain) - year_tax(before);
}
// Change in all years' tax from one item, for an investor with limited outside gains.
//
// Each tax year the investor has outside long-term gains of outside_gains_annual times the
// starting value. The year's items net short against short and long against long, then across;
// a net loss offsets the outside gains, and what is left is carried forward, keeping its
// character. The tax booked is the change in (tax with the portfolio - tax on the outside gains
// alone), summed over every year so far, so a carried loss counts in the years it is used.
double Ledger::limited_gains_tax(double gain, bool long_term, int day) {
    int year = calendar_year(day);
    double before = limited_gains_total();
    auto& items = year_net[year];
    items[long_term ? 1 : 0] += gain;
    if (!long_term)
        st_net[year] = items[0]; // the optimizer values losses as for an lt_only investor
    last_year = std::max(last_year, year);
    return limited_gains_total() - before;
}
double Ledger::limited_gains_total() const {
    double outside = cfg["tax"]["outside_gains_annual"].get<double>() *
                     cfg["run"]["initial_nav"].get<double>();
    double total = 0, carry_st = 0, carry_lt = 0;
    for (int year = first_year; year <= last_year; ++year) {
        auto r = rates_for(days_from_iso(std::to_string(year) + "-07-01"), cfg, schedule);
        auto found = year_net.find(year);
        double st = found == year_net.end() ? 0 : found->second[0];
        double lt = found == year_net.end() ? 0 : found->second[1];
        double s = st + carry_st, g = lt + carry_lt + outside, tax;
        if (s >= 0 && g >= 0) {
            tax = r.st * s + r.lt * g;
            carry_st = carry_lt = 0;
        } else if (s < 0 && g >= 0) { // a short-term loss nets against long-term gains
            tax = r.lt * std::max(s + g, 0.);
            carry_st = std::min(s + g, 0.);
            carry_lt = 0;
        } else if (s >= 0) { // a long-term loss nets against short-term gains
            tax = r.st * std::max(s + g, 0.);
            carry_st = 0;
            carry_lt = std::min(s + g, 0.);
        } else {
            tax = 0;
            carry_st = s;
            carry_lt = g;
        }
        total += tax - r.lt * outside;
    }
    return total;
}
void Ledger::realize(double gain, bool long_term, int day, bool is_short) {
    counters.book_side(is_short, long_term, std::abs(gain), gain < 0);
    if (gain >= 0)
        (long_term ? counters.lt_gain : counters.st_gain) += gain;
    else
        (long_term ? counters.lt_loss : counters.st_loss) -= gain;
    double tax = capital_tax_on(gain, long_term, day);
    tax_account -= tax;
    counters.book_capital_tax(tax, long_term);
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
    Vec paid(ds.n());
    for (int i = 0; i < ds.n(); ++i)
        paid[i] = book.position_shares(i) * ds.div(t, i);
    receive_dividends(paid, ds.dates[t]);
}
void Ledger::receive_dividends(const Vec& paid, int day) {
    auto r = rates_for(day, cfg, schedule);
    bool deduct = cfg["tax"]["deduct_short_dividends"].get<bool>();
    double tax = 0;
    for (double x : paid) {
        cash += x;
        if (x > 0)
            tax += x * r.div;
        else if (deduct)
            tax += x * r.st;
    }
    tax_account -= tax;
    counters.dividend_tax += tax;
}
void Ledger::close_position(int asset, double quantity, int t, double price, int day) {
    if (price < 0)
        price = ds.px(t, asset);
    if (day < 0)
        day = ds.dates[t];
    auto r = rates_for(day, cfg, schedule);
    auto policy = effective_policy(cfg), investor = cfg["tax"]["investor_type"].get<std::string>();
    double held = std::abs(book.position_shares(asset));
    double remaining = std::min(held, std::max(0., quantity));
    bool everything = remaining >= held; // close every lot in full, free of rounding residue
    // Allocate every disposal before applying the back-looking wash rule.
    // Keep pointers valid until all remaining replacement lots have been adjusted.
    std::vector<std::pair<Lot*, double>> disposals;
    for (auto* lot :
         order_lots(book.lots(asset), price, day, policy, r, investor, short_term_net(day))) {
        if (remaining <= 1e-10 && !everything)
            break;
        double closed = everything ? lot->shares : std::min(remaining, lot->shares);
        disposals.emplace_back(lot, closed);
        lot->shares -= closed;
        lot->capacity = std::min(lot->capacity, lot->shares);
        remaining -= closed;
    }
    for (auto [pointer, closed] : disposals) {
        auto& lot = *pointer;
        double gain = gain_per_share(lot, price);
        bool lt = is_long_term(lot, day);
        if (gain < 0) // only the part not caught by the wash-sale rule
            realize(gain * wash_on_close(*this, lot, closed, -gain, day, lt), lt, day,
                    lot.is_short);
        else
            realize(gain * closed, lt, day, lot.is_short);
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
