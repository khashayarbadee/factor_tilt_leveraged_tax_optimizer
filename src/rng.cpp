#include "talsopt/rng.hpp"
#include <bit>
#include <cmath>
#include <numbers>
namespace talsopt {
Xoshiro256ss::Xoshiro256ss(std::uint64_t seed) {
    for (auto& s : s_) {
        seed += 0x9E3779B97F4A7C15ULL;
        auto z = seed;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        s = z ^ (z >> 31);
    }
}
std::uint64_t Xoshiro256ss::next_u64() {
    auto result = std::rotl(s_[1] * 5, 7) * 9;
    auto t = s_[1] << 17;
    s_[2] ^= s_[0];
    s_[3] ^= s_[1];
    s_[1] ^= s_[2];
    s_[0] ^= s_[3];
    s_[2] ^= t;
    s_[3] = std::rotl(s_[3], 45);
    return result;
}
double Xoshiro256ss::uniform() {
    return static_cast<double>(next_u64() >> 11) * 0x1p-53;
}
double Xoshiro256ss::normal() {
    if (cached_) {
        cached_ = false;
        return cache_;
    }
    const double radius = std::sqrt(-2 * std::log(1 - uniform()));
    const double angle = 2 * std::numbers::pi * uniform();
    cache_ = radius * std::sin(angle);
    cached_ = true;
    return radius * std::cos(angle);
}
} // namespace talsopt
