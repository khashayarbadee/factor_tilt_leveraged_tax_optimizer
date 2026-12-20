#include "talsopt/dataset.hpp"
#include "talsopt/csv.hpp"
#include "talsopt/dates.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <set>
#include <stdexcept>

namespace talsopt {
static const Row ASSET{"asset_id",          "sector",         "shares_out", "half_spread_bps",
                       "borrow_fee_annual", "idio_vol_annual"};
static const Row PRICE{"date", "asset_id", "close", "dividend", "adv_usd"};
static const Row RISK{"factor", "variance_annual"};
static const Row LOT{"asset_id", "shares", "basis_price", "acquire_date"};
static const Row TAX{"year", "st_rate", "lt_rate", "div_rate"};

static CsvTable read(const std::filesystem::path& path, const Row& expected) {
    auto table = read_csv(path);
    if (table.header != expected)
        throw std::runtime_error("Wrong header: " + path.filename().string());
    return table;
}
static void check_dates(const Ints& dates, const std::string& name, std::string& errors) {
    for (std::size_t i = 0; i < dates.size(); ++i)
        if (weekday(dates[i]) >= 5 || (i && dates[i] <= dates[i - 1])) {
            errors += "\nInvalid dates: " + name;
            break;
        }
}
void validate_dataset(const Dataset& ds) {
    int n = ds.n(), T = ds.T(), k = ds.k(), F = ds.F();
    std::string e;
    if (!n || !T || k < 2 || !F || ds.signal_dates.empty())
        e += "\nEmpty panel or risk factors";
    if (std::set<std::string>(ds.asset_ids.begin(), ds.asset_ids.end()).size() !=
        ds.asset_ids.size())
        e += "\nDuplicate asset IDs";
    for (auto& id : ds.asset_ids)
        if (id.empty() || id.find_first_of(",\"\r\n") != std::string::npos)
            e += "\nInvalid asset ID";
    if (std::set<std::string>(ds.signal_names.begin(), ds.signal_names.end()).size() !=
        ds.signal_names.size())
        e += "\nDuplicate signal name";
    for (int i = 0; i < k; ++i)
        if (ds.factor_names[i] != (i == 0 ? "market" : "sector_" + std::to_string(i - 1)))
            e += "\nIncorrect risk factors";
    if (static_cast<int>(ds.sector.size()) != n)
        e += "\nSector dimensions";
    for (int s : ds.sector)
        if (s < 0 || s >= k - 1) {
            e += "\nInvalid sector";
            break;
        }
    auto vector_check = [&e](const Vec& v, std::size_t length, int rule, const char* name) {
        if (v.size() != length || std::any_of(v.begin(), v.end(), [rule](double x) {
                return !std::isfinite(x) || (rule == 1 && x <= 0) || (rule == 2 && x < 0);
            }))
            e += "\nInvalid " + std::string(name);
    };
    vector_check(ds.shares_out, n, 1, "shares_out");
    vector_check(ds.half_spread_bps, n, 2, "spread");
    vector_check(ds.borrow_fee_annual, n, 2, "borrow");
    vector_check(ds.idio_vol, n, 1, "specific vol");
    vector_check(ds.close, static_cast<std::size_t>(T) * n, 1, "close");
    vector_check(ds.dividend, static_cast<std::size_t>(T) * n, 2, "dividend");
    vector_check(ds.adv_usd, static_cast<std::size_t>(T) * n, 1, "adv");
    vector_check(ds.signals, ds.signal_dates.size() * n * F, 0, "signals");
    vector_check(ds.factor_var, k, 2, "factor variance");
    vector_check(ds.X, static_cast<std::size_t>(n) * k, 0, "exposures");
    check_dates(ds.dates, "prices", e);
    check_dates(ds.signal_dates, "signals", e);
    if (!ds.dates.empty() && !ds.signal_dates.empty() && ds.signal_dates.front() > ds.dates.front())
        e += "\nFirst signal missing";
    for (auto& l : ds.lots_init)
        if (l.asset < 0 || l.asset >= n || l.shares == 0 || l.basis <= 0 ||
            !std::isfinite(l.shares) || !std::isfinite(l.basis))
            e += "\nInvalid initial lot";
    if (!ds.meta.is_object() || ds.meta.value("schema_version", 0) != 1)
        e += "\nExpected schema_version 1";
    if (!e.empty())
        throw std::runtime_error(e);
}
static void read_assets(Dataset& ds, const std::filesystem::path& dir) {
    for (auto& row : read(dir / "assets.csv", ASSET).rows) {
        ds.asset_ids.push_back(row[0]);
        ds.sector.push_back(parse_int(row[1]));
        ds.shares_out.push_back(parse_double(row[2]));
        ds.half_spread_bps.push_back(parse_double(row[3]));
        ds.borrow_fee_annual.push_back(parse_double(row[4]));
        ds.idio_vol.push_back(parse_double(row[5]));
    }
    if (!ds.n())
        throw std::runtime_error("Empty assets.csv");
}
static void read_panel(Dataset& ds, const std::filesystem::path& dir) {
    auto price = read(dir / "prices.csv", PRICE);
    auto signal = read_csv(dir / "signals.csv");
    if (signal.header.size() < 3 || signal.header[0] != "date" || signal.header[1] != "asset_id")
        throw std::runtime_error("Invalid signal header");
    for (std::size_t i = 2; i < signal.header.size(); ++i) {
        if (!signal.header[i].starts_with("score_") || signal.header[i].size() == 6)
            throw std::runtime_error("Invalid score name");
        ds.signal_names.push_back(signal.header[i].substr(6));
    }
    auto panel = [&ds](const CsvTable& table, Ints& dates, const auto& values) {
        if (table.rows.size() % ds.n())
            throw std::runtime_error("Incomplete panel");
        for (std::size_t r = 0; r < table.rows.size(); ++r) {
            const Row& row = table.rows[r];
            int i = static_cast<int>(r % ds.n());
            int day = days_from_iso(row[0]);
            if (!i)
                dates.push_back(day);
            if (row[1] != ds.asset_ids[i] || dates.back() != day)
                throw std::runtime_error("Panel rows out of order or duplicated");
            values(row);
        }
    };
    panel(price, ds.dates, [&ds](const Row& row) {
        ds.close.push_back(parse_double(row[2]));
        ds.dividend.push_back(parse_double(row[3]));
        ds.adv_usd.push_back(parse_double(row[4]));
    });
    panel(signal, ds.signal_dates, [&ds](const Row& row) {
        for (std::size_t i = 2; i < row.size(); ++i)
            ds.signals.push_back(parse_double(row[i]));
    });
}
std::map<int, std::array<double, 3>> read_tax_schedule(const std::filesystem::path& path) {
    std::map<int, std::array<double, 3>> result;
    for (auto& r : read(path, TAX).rows) {
        auto year = parse_int(r[0]);
        std::array<double, 3> rates{parse_double(r[1]), parse_double(r[2]), parse_double(r[3])};
        if (result.contains(year) ||
            std::any_of(rates.begin(), rates.end(), [](double x) { return x < 0 || x > .9; }))
            throw std::runtime_error("Invalid tax schedule");
        result[year] = rates;
    }
    return result;
}
Dataset load_dataset(const std::filesystem::path& dir) {
    Dataset ds;
    ds.directory = dir;
    read_assets(ds, dir);
    read_panel(ds, dir);
    Row h{"asset_id"};
    for (auto& row : read(dir / "risk_factors.csv", RISK).rows) {
        ds.factor_names.push_back(row[0]);
        h.push_back(row[0]);
        ds.factor_var.push_back(parse_double(row[1]));
    }
    auto exposure = read(dir / "risk_exposures.csv", h);
    if (exposure.rows.size() != ds.asset_ids.size())
        throw std::runtime_error("Missing risk exposures");
    for (int i = 0; i < ds.n(); ++i) {
        auto& r = exposure.rows[i];
        if (r[0] != ds.asset_ids[i])
            throw std::runtime_error("Risk exposure asset mismatch");
        for (std::size_t j = 1; j < r.size(); ++j)
            ds.X.push_back(parse_double(r[j]));
    }
    if (std::filesystem::exists(dir / "lots_init.csv"))
        for (auto& r : read(dir / "lots_init.csv", LOT).rows) {
            auto it = std::find(ds.asset_ids.begin(), ds.asset_ids.end(), r[0]);
            if (it == ds.asset_ids.end())
                throw std::runtime_error("Unknown initial lot asset");
            ds.lots_init.push_back({static_cast<int>(it - ds.asset_ids.begin()), parse_double(r[1]),
                                    parse_double(r[2]), days_from_iso(r[3])});
        }
    if (std::filesystem::exists(dir / "tax_schedule.csv"))
        ds.tax_schedule = read_tax_schedule(dir / "tax_schedule.csv");
    std::ifstream meta(dir / "meta.json");
    if (!meta)
        throw std::runtime_error("Missing meta.json");
    meta >> ds.meta;
    validate_dataset(ds);
    return ds;
}
} // namespace talsopt
