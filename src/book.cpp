#include "talsopt/book.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
namespace talsopt {
BookSides book_sides(const Vec& w0, const Vec& alpha, const Vec& Ul, const Vec& Us,
                     const Vec& cap, double long_size, double short_size,
                     const std::vector<bool>& block_long, const std::vector<bool>& block_short,
                     const std::vector<bool>& block_add, std::optional<double> zone_share) {
    const int n = static_cast<int>(w0.size());
    std::vector<bool> flat(n), held_long(n), held_short(n);
    Vec most_long(n, 0), most_short(n, 0);
    for (int i = 0; i < n; ++i) {
        flat[i] = w0[i] == 0;
        held_long[i] = w0[i] > 0;
        held_short[i] = w0[i] < 0;
        double grow = block_add[i] ? 0 : cap[i];
        // The most each stock could be worth on either side after this rebalance.
        if (held_long[i])
            most_long[i] = std::min(Ul[i], w0[i] + grow);
        if (flat[i] && !block_long[i])
            most_long[i] = std::min(Ul[i], cap[i]);
        if (held_short[i])
            most_short[i] = std::min(Us[i], -w0[i] + grow);
        if (flat[i] && !block_short[i])
            most_short[i] = std::min(Us[i], cap[i]);
    }
    Ints short_first(n); // lowest forecast first
    std::iota(short_first.begin(), short_first.end(), 0);
    std::stable_sort(short_first.begin(), short_first.end(),
                     [&](int a, int b) { return alpha[a] < alpha[b]; });
    std::vector<bool> new_short(n, false), exit_names(n, false);
    if (short_size > 0) {
        // Start with the short book's share of gross exposure, taken from the bottom.
        // nearbyint rounds half to even, like the Python round().
        double share = zone_share ? *zone_share : short_size / (long_size + short_size);
        int zone = static_cast<int>(std::nearbyint(n * share));
        double room = 0, long_room = 0;
        for (int i = 0; i < n; ++i) {
            if (held_short[i])
                room += most_short[i];
            if (held_long[i] || flat[i])
                long_room += most_long[i];
        }
        for (int rank = 0; rank < n; ++rank) {
            int i = short_first[rank];
            // Past that share, stop at twice the room the short book needs, or at the median
            // stock if the book already fits.
            if (rank >= zone &&
                (room >= 2 * short_size || (rank >= n / 2 && room >= short_size)))
                break;
            if (!flat[i] || block_short[i])
                continue;
            double spare = long_room - most_long[i];
            // When stocks are scarce, share the room between the books in proportion to their
            // size, and never leave the long book unable to carry the net exposure.
            double net_need = long_size - short_size + std::min(short_size, room + most_short[i]);
            if (room / short_size >= spare / long_size || spare < net_need)
                continue;
            new_short[i] = true;
            room += most_short[i];
            long_room = spare;
        }
        // Still short of room: sell the weakest long holdings, to be shorted next time.
        if (room < short_size)
            for (int i : short_first) {
                if (room >= 1.25 * short_size)
                    break;
                if (held_long[i] && !block_short[i]) {
                    exit_names[i] = true;
                    room += std::min(Us[i], cap[i]);
                }
            }
    }
    // The same rule for the long book, which is rarely short of room.
    double room = 0;
    for (int i = 0; i < n; ++i)
        if (held_long[i] || (flat[i] && !new_short[i]))
            room += most_long[i];
    if (room < long_size)
        for (auto it = short_first.rbegin(); it != short_first.rend(); ++it) {
            int i = *it;
            if (room >= 1.25 * long_size)
                break;
            if (held_short[i] && !block_long[i]) {
                exit_names[i] = true;
                room += std::min(Ul[i], cap[i]);
            }
        }
    BookSides out{block_long, block_short, exit_names};
    for (int i = 0; i < n; ++i) {
        out.block_long[i] = block_long[i] || new_short[i];
        out.block_short[i] = block_short[i] || (flat[i] && !new_short[i]);
    }
    return out;
}
} // namespace talsopt
