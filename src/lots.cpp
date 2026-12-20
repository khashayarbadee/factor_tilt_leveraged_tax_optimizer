#include "talsopt/ledger.hpp"
#include <algorithm>
#include <stdexcept>
namespace talsopt {
void LotBook::add(const Lot& lot) {
    if (lot.shares <= 0)
        return;
    auto& items = lots(lot.asset);
    if (!items.empty() && items.front().is_short != lot.is_short)
        throw std::runtime_error("Mixed long and short lots");
    items.push_back(lot);
}
double LotBook::position_shares(int i) const {
    double result = 0;
    for (auto& l : lots(i))
        result += l.signed_shares();
    return result;
}
int LotBook::n_lots() const {
    int count = 0;
    for (auto& l : by_asset_)
        count += static_cast<int>(l.size());
    return count;
}
void LotBook::split_replacement(Lot& lot, double matched, double loss, int hold_days) {
    matched = std::min({matched, lot.capacity, lot.shares});
    auto part = lot;
    part.shares = matched;
    part.basis += lot.is_short ? -loss : loss;
    part.acquire_day -= hold_days;
    part.capacity = 0;
    lot.shares -= matched;
    lot.capacity = std::max(0., lot.capacity - matched);
    add(part);
}
void LotBook::remove_empty(int i) {
    lots(i).remove_if([](const Lot& l) { return l.shares <= 1e-10; });
}
} // namespace talsopt
