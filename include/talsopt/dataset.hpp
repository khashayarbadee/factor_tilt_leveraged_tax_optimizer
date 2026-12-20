#pragma once
#include "talsopt/config.hpp"
#include <array>
#include <map>
#include <vector>
namespace talsopt {
using Vec = std::vector<double>;
using Ints = std::vector<int>;
struct LotInit {
    int asset;
    double shares, basis;
    int acquire_day;
};
struct Dataset {
    std::vector<std::string> asset_ids, signal_names, factor_names;
    Ints sector, dates, signal_dates;
    Vec shares_out, half_spread_bps, borrow_fee_annual, idio_vol;
    Vec close, dividend, adv_usd, signals, factor_var, X;
    std::vector<LotInit> lots_init;
    std::map<int, std::array<double, 3>> tax_schedule;
    Json meta;
    std::filesystem::path directory;
    int n() const {
        return static_cast<int>(asset_ids.size());
    }
    int T() const {
        return static_cast<int>(dates.size());
    }
    int k() const {
        return static_cast<int>(factor_names.size());
    }
    int F() const {
        return static_cast<int>(signal_names.size());
    }
    double px(int t, int i) const {
        return close[t * n() + i];
    }
    double div(int t, int i) const {
        return dividend[t * n() + i];
    }
    double adv(int t, int i) const {
        return adv_usd[t * n() + i];
    }
};
void validate_dataset(const Dataset& ds);
Dataset load_dataset(const std::filesystem::path& dir);
void write_dataset(const Dataset& ds, const std::filesystem::path& dir);
std::map<int, std::array<double, 3>> read_tax_schedule(const std::filesystem::path& path);
Dataset generate(const std::string& preset = "small", std::uint64_t seed = 42,
                 double ic_true = .05);
} // namespace talsopt
