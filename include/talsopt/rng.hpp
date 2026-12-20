#pragma once
#include <array>
#include <cstdint>
namespace talsopt {
class Xoshiro256ss {
  public:
    explicit Xoshiro256ss(std::uint64_t seed);
    std::uint64_t next_u64();
    double uniform();
    double normal();

  private:
    std::array<std::uint64_t, 4> s_{};
    bool cached_ = false;
    double cache_ = 0;
};
} // namespace talsopt
