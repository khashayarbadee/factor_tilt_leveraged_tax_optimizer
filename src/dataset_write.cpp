#include "talsopt/csv.hpp"
#include "talsopt/dataset.hpp"
#include "talsopt/dates.hpp"
#include <fstream>
#include <stdexcept>

namespace talsopt {
void write_dataset(const Dataset& ds, const std::filesystem::path& dir) {
    validate_dataset(ds);
    std::filesystem::create_directories(dir);
    CsvTable assets{{"asset_id", "sector", "shares_out", "half_spread_bps", "borrow_fee_annual",
                     "idio_vol_annual"},
                    {}};
    CsvTable prices{{"date", "asset_id", "close", "dividend", "adv_usd"}, {}};
    CsvTable signals{{"date", "asset_id"}, {}};
    CsvTable factors{{"factor", "variance_annual"}, {}};
    CsvTable exposure{{"asset_id"}, {}};
    for (auto& s : ds.signal_names)
        signals.header.push_back("score_" + s);
    for (auto& f : ds.factor_names)
        exposure.header.push_back(f);
    for (int i = 0; i < ds.n(); ++i) {
        assets.rows.push_back({ds.asset_ids[i], std::to_string(ds.sector[i]), num(ds.shares_out[i]),
                               num(ds.half_spread_bps[i]), num(ds.borrow_fee_annual[i]),
                               num(ds.idio_vol[i])});
        Row x{ds.asset_ids[i]};
        for (int r = 0; r < ds.k(); ++r)
            x.push_back(num(ds.X[i * ds.k() + r]));
        exposure.rows.push_back(std::move(x));
    }
    for (int r = 0; r < ds.k(); ++r)
        factors.rows.push_back({ds.factor_names[r], num(ds.factor_var[r])});
    for (int t = 0; t < ds.T(); ++t)
        for (int i = 0; i < ds.n(); ++i)
            prices.rows.push_back({iso_from_days(ds.dates[t]), ds.asset_ids[i], num(ds.px(t, i)),
                                   num(ds.div(t, i)), num(ds.adv(t, i))});
    for (std::size_t t = 0; t < ds.signal_dates.size(); ++t)
        for (int i = 0; i < ds.n(); ++i) {
            Row row{iso_from_days(ds.signal_dates[t]), ds.asset_ids[i]};
            for (int f = 0; f < ds.F(); ++f)
                row.push_back(num(ds.signals[(t * ds.n() + i) * ds.F() + f]));
            signals.rows.push_back(std::move(row));
        }
    write_csv(dir / "assets.csv", assets);
    write_csv(dir / "prices.csv", prices);
    write_csv(dir / "signals.csv", signals);
    write_csv(dir / "risk_factors.csv", factors);
    write_csv(dir / "risk_exposures.csv", exposure);
    if (!ds.lots_init.empty()) {
        CsvTable lots{{"asset_id", "shares", "basis_price", "acquire_date"}, {}};
        for (auto& l : ds.lots_init)
            lots.rows.push_back(
                {ds.asset_ids[l.asset], num(l.shares), num(l.basis), iso_from_days(l.acquire_day)});
        write_csv(dir / "lots_init.csv", lots);
    }
    if (!ds.tax_schedule.empty()) {
        CsvTable tax{{"year", "st_rate", "lt_rate", "div_rate"}, {}};
        for (auto& [year, rates] : ds.tax_schedule)
            tax.rows.push_back({std::to_string(year), num(rates[0]), num(rates[1]), num(rates[2])});
        write_csv(dir / "tax_schedule.csv", tax);
    }
    std::ofstream meta(dir / "meta.json", std::ios::binary);
    if (!meta)
        throw std::runtime_error("Cannot create meta.json");
    meta << ds.meta.dump(2) << '\n';
}
} // namespace talsopt
