#pragma once
#include "talsopt/model.hpp"
namespace talsopt {
// Which stocks may open long or short when the two books have a required size.
struct BookSides {
    std::vector<bool> block_long, block_short, exit_names;
};
// A flat stock may open on one side only, so the books cannot be filled with offsetting
// positions in the same stock. Held stocks keep their side during a rebalance. New shorts go
// to the lowest forecasts. If per-stock limits leave no room to fill a book, the least
// suitable holdings on the other side are marked to be sold, to be opened on the needed side
// at a later rebalance.
BookSides book_sides(const Vec& w0, const Vec& alpha, const Vec& Ul, const Vec& Us,
                     const Vec& cap, double long_size, double short_size,
                     const std::vector<bool>& block_long, const std::vector<bool>& block_short,
                     const std::vector<bool>& block_add);
} // namespace talsopt
