// What mergers, spin-offs and special payments do to tax lots and cash.
//
// Amounts are per split-adjusted share. A short position pays what a long position receives.
// These are research approximations of US federal rules, not tax advice.
#include "talsopt/monthly.hpp"
#include <algorithm>
namespace talsopt {
// A cash-and-stock merger counts as tax-free for the stock part when stock is at least this
// share of the price (the "continuity of interest" rule of thumb).
static constexpr double kMinStockShare = .4;

void reduce_basis(Ledger& ledger, int asset, double amount, int day) {
    // Return of capital lowers the cost basis. Anything beyond the basis is a gain.
    ledger.cash += ledger.book.position_shares(asset) * amount;
    for (auto& lot : ledger.book.lots(asset)) {
        if (lot.is_short) {
            lot.basis -= amount;
            continue;
        }
        double excess = std::max(0.0, amount - lot.basis);
        lot.basis = std::max(0.0, lot.basis - amount);
        if (excess > 0)
            ledger.realize(excess * lot.shares, is_long_term(lot, day), day, lot.is_short);
    }
}
void capital_gain_distribution(Ledger& ledger, int asset, double amount, int day) {
    // Taxed as a long-term gain. The short side's payment is a short-term loss.
    ledger.cash += ledger.book.position_shares(asset) * amount;
    for (auto& lot : ledger.book.lots(asset)) {
        double gain = (lot.is_short ? -amount : amount) * lot.shares;
        ledger.realize(gain, !lot.is_short, day, lot.is_short);
    }
}
void cash_with_stock_kept(Ledger& ledger, int asset, double amount, double price_after, int day) {
    // Cash paid while the stock continues: a gain up to the cash, the rest lowers the basis.
    ledger.cash += ledger.book.position_shares(asset) * amount;
    for (auto& lot : ledger.book.lots(asset)) {
        if (lot.is_short) {
            lot.basis -= amount;
            continue;
        }
        double gain = std::min(std::max(price_after + amount - lot.basis, 0.0), amount);
        lot.basis = lot.basis - amount + gain;
        if (gain > 0)
            ledger.realize(gain * lot.shares, is_long_term(lot, day), day, lot.is_short);
    }
}
static bool can_receive(const Ledger& ledger, int source, int target) {
    const auto &old = ledger.book.lots(source), &received = ledger.book.lots(target);
    return old.empty() || received.empty() || old.front().is_short == received.front().is_short;
}
void spin_off(Ledger& ledger, int asset, int child, double ratio, double cost_share, double value,
              int day) {
    // New shares handed to holders. Part of the old cost and the holding period move with
    // them. Without prices for the new security (child < 0), or when the account already holds
    // it on the other side, the holder is treated as selling it at once for its value.
    cost_share = std::clamp(cost_share, 0.0, 1.0);
    if (child >= 0 && ratio > 0 && can_receive(ledger, asset, child)) {
        std::vector<Lot*> parents;
        for (auto& lot : ledger.book.lots(asset))
            parents.push_back(&lot);
        for (auto* lot : parents) {
            double shares = lot->shares * ratio;
            double basis = lot->basis * lot->shares * cost_share / shares;
            ledger.book.add({child, shares, lot->is_short, basis, lot->acquire_day, day, 0});
            lot->basis *= 1 - cost_share;
        }
        return;
    }
    ledger.cash += ledger.book.position_shares(asset) * value;
    for (auto& lot : ledger.book.lots(asset)) {
        double gain = (value - lot.basis * cost_share) * lot.shares;
        ledger.realize(lot.is_short ? -gain : gain, is_long_term(lot, day), day, lot.is_short);
        lot.basis *= 1 - cost_share;
    }
}
// Old lots become lots of the new stock with the same total cost and holding period.
static void exchange(Ledger& ledger, int old, int received, double ratio) {
    std::vector<Lot> moved(ledger.book.lots(old).begin(), ledger.book.lots(old).end());
    for (auto& lot : moved)
        ledger.book.add({received, lot.shares * ratio, lot.is_short, lot.basis / ratio,
                         lot.acquire_day, lot.trade_day, 0});
    ledger.book.lots(old).clear();
}
std::string merger(Ledger& ledger, int asset, int new_asset, double ratio, double cash,
                   double stock_value, double price, int t, int day) {
    // `price` is the whole value per old share, `cash` and `stock_value` its two parts.
    double held = ledger.book.position_shares(asset);
    if (new_asset < 0 || ratio <= 0 || !can_receive(ledger, asset, new_asset)) {
        ledger.close_position(asset, std::abs(held), t, price, day);
        return "sold";
    }
    if (cash <= 1e-9) {
        exchange(ledger, asset, new_asset, ratio);
        return "tax_free_exchange";
    }
    if (stock_value / (cash + stock_value) >= kMinStockShare) {
        ledger.cash += held * cash;
        for (auto& lot : ledger.book.lots(asset)) {
            if (lot.is_short) {
                lot.basis -= cash;
                continue;
            }
            // A gain is taxed up to the cash received; a loss waits.
            double gain = std::min(std::max(price - lot.basis, 0.0), cash);
            lot.basis = lot.basis - cash + gain;
            if (gain > 0)
                ledger.realize(gain * lot.shares, is_long_term(lot, day), day, lot.is_short);
        }
        exchange(ledger, asset, new_asset, ratio);
        return "exchange_with_cash";
    }
    // Mostly cash: the old shares are sold and the new ones count as bought at their value.
    ledger.close_position(asset, std::abs(held), t, price, day);
    double shares = held * ratio, basis = stock_value / ratio;
    ledger.book.add({new_asset, std::abs(shares), shares < 0, basis, day, day, 0});
    ledger.cash -= shares * basis;
    return "sold_and_rebought";
}
} // namespace talsopt
