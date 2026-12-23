#include "talsopt/ledger.hpp"
#include <algorithm>
namespace talsopt {
// Whether the optimizer steers around wash sales. The ledger applies the rule to every trade.
static bool avoids_wash_sales(const Config& cfg) {
    const auto& tax = cfg["tax"];
    if (!tax["wash_sale"].get<bool>())
        return false;
    return tax["wash_sale_avoidance"] == "always" || tax["aversion"].get<double>() > 0;
}
OptFlags optimizer_flags(const Ledger& ledger, int i, int day) {
    OptFlags f;
    if (!avoids_wash_sales(ledger.cfg))
        return f;
    int W = ledger.cfg["tax"]["wash_window_days"];
    for (auto& r : ledger.loss_records)
        if (r.asset == i && day - r.sale_day <= W && r.shares_unmatched > 1e-10) {
            if (r.is_short)
                f.block_open_short = true;
            else
                f.block_open_long = true;
        }
    const auto& lots = ledger.book.lots(i);
    if (!lots.empty())
        f.block_add = lots.front().is_short ? f.block_open_short : f.block_open_long;
    for (auto& lot : lots)
        if (lot.capacity > 1e-10 && day - lot.trade_day <= W)
            f.lookback = true;
    return f;
}
double wash_on_close(Ledger& ledger, Lot& lot, double quantity, double loss, int day, bool was_lt) {
    if (!ledger.cfg["tax"]["wash_sale"].get<bool>())
        return quantity;
    int W = ledger.cfg["tax"]["wash_window_days"], hold = day - lot.acquire_day;
    double remaining = quantity;
    std::vector<Lot*> candidates;
    for (auto& other : ledger.book.lots(lot.asset))
        if (&other != &lot && other.is_short == lot.is_short && other.capacity > 0 &&
            day > other.trade_day && day - other.trade_day <= W)
            candidates.push_back(&other);
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const Lot* a, const Lot* b) { return a->trade_day < b->trade_day; });
    for (auto* other : candidates) {
        double matched = std::min({remaining, other->capacity, other->shares});
        if (matched <= 1e-10)
            continue;
        ledger.book.split_replacement(*other, matched, loss, hold);
        ledger.counters.wash += matched * loss;
        remaining -= matched;
    }
    if (remaining > 1e-10)
        ledger.loss_records.push_back(
            {lot.asset, lot.is_short, day, remaining, loss, hold, was_lt});
    return remaining;
}
void wash_on_open(Ledger& ledger, Lot& lot, int day) {
    if (!ledger.cfg["tax"]["wash_sale"].get<bool>())
        return;
    int W = ledger.cfg["tax"]["wash_window_days"];
    auto& records = ledger.loss_records;
    std::erase_if(records, [&](const LossRecord& r) {
        return day - r.sale_day > W || r.shares_unmatched <= 1e-10;
    });
    for (auto& r : records) {
        if (r.asset != lot.asset || r.is_short != lot.is_short)
            continue;
        double matched = std::min(lot.capacity, r.shares_unmatched);
        if (matched <= 1e-10)
            continue;
        ledger.book.split_replacement(lot, matched, r.loss_per_share, r.hold_days);
        r.shares_unmatched -= matched;
        double loss = matched * r.loss_per_share;
        if (r.was_lt)
            ledger.counters.lt_loss -= loss;
        else
            ledger.counters.st_loss -= loss;
        ledger.counters.book_side(r.is_short, r.was_lt, -loss, true);
        // The disallowed loss comes back as a gain dated at the sale that realized it.
        double tax = ledger.capital_tax_on(loss, r.was_lt, r.sale_day);
        ledger.tax_account -= tax;
        ledger.counters.book_capital_tax(tax, r.was_lt);
        ledger.counters.wash += loss;
    }
    std::erase_if(records, [](const LossRecord& r) { return r.shares_unmatched <= 1e-10; });
}
} // namespace talsopt
