#include "talsopt/dates.hpp"
#include "talsopt/ledger.hpp"
#include <algorithm>
#include <stdexcept>
#include <tuple>
namespace talsopt {
Rates rates_for(int day, const Config& cfg, const std::map<int, std::array<double, 3>>& schedule) {
    const auto& tax = cfg["tax"];
    if (!tax["schedule_file"].is_null()) {
        int year = calendar_year(day);
        auto it = schedule.find(year);
        if (it == schedule.end())
            throw std::runtime_error("Tax schedule has no row for " + std::to_string(year));
        auto r = it->second;
        return {r[0], r[1], r[2]};
    }
    return {tax["st_rate"], tax["lt_rate"], tax["div_rate"]};
}
bool is_long_term(const Lot& l, int day) {
    return !l.is_short && day - l.acquire_day > 365;
}
int calendar_year(int day) {
    return std::stoi(iso_from_days(day).substr(0, 4));
}
double capital_rate(const Lot& l, int day, Rates r, const std::string& investor, double gain,
                    double st_net) {
    if (is_long_term(l, day))
        return r.lt;
    if (investor != "lt_only" && investor != "limited_gains")
        return r.st;
    // For this investor short-term items net against each other at the short-term rate,
    // and only a net short-term loss is left to offset long-term gains.
    bool net_loss_side = gain >= 0 ? st_net < 0 : st_net <= 0;
    return net_loss_side ? r.lt : r.st;
}
double gain_per_share(const Lot& l, double p) {
    return l.is_short ? l.basis - p : p - l.basis;
}
double lot_tax_rate(const Lot& l, double p, int day, Rates r, const std::string& investor,
                    bool lookback, double st_net) {
    double gain = gain_per_share(l, p);
    double value = capital_rate(l, day, r, investor, gain, st_net) * gain / p;
    return lookback ? std::max(0., value) : value;
}
std::string effective_policy(const Config& cfg) {
    const auto& tax = cfg["tax"];
    return tax["lot_policy"] == "auto" ? (tax["aversion"].get<double>() > 0 ? "ltfo" : "hifo")
                                       : tax["lot_policy"].get<std::string>();
}
std::vector<Lot*> order_lots(std::list<Lot>& lots, double p, int day, const std::string& policy,
                             Rates r, const std::string& investor, double st_net) {
    auto rank = [&](const Lot& l) {
        double primary = policy == "ltfo" ? lot_tax_rate(l, p, day, r, investor, false, st_net)
                                          : (policy == "hifo" ? (l.is_short ? l.basis : -l.basis)
                                                              : l.acquire_day);
        return std::tuple{primary, l.acquire_day, l.trade_day};
    };
    std::vector<Lot*> ordered;
    for (auto& lot : lots)
        ordered.push_back(&lot);
    std::stable_sort(ordered.begin(), ordered.end(),
                     [&](const Lot* a, const Lot* b) { return rank(*a) < rank(*b); });
    return ordered;
}
} // namespace talsopt
