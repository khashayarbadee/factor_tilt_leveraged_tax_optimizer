#include "talsopt/backtest.hpp"
#include "talsopt/dates.hpp"
#include <chrono>
#include <cmath>
#include <doctest/doctest.h>
#include <fstream>
using namespace talsopt;
TEST_CASE("Synthetic scenario regression snapshots [slow]") {
    namespace fs = std::filesystem;
    const auto base = fs::canonical(fs::temp_directory_path());
    const auto serial = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = base / ("talsopt-golden-" + std::to_string(serial));
    struct TempFolder {
        fs::path directory, parent;
        ~TempFolder() {
            std::error_code error;
            if (directory.parent_path() == parent &&
                directory.filename().string().starts_with("talsopt-golden-"))
                fs::remove_all(directory, error);
        }
    } cleanup{path, base};
    write_dataset(generate("small", 42), path);
    auto ds = load_dataset(path);
    for (std::string name : {"base", "long_only_100_0", "ls_130_30", "ls_250_150"}) {
        auto cfg = load_config(fs::path("examples") / (name + ".json"),
                               {"run.end_date=" + iso_from_days(ds.dates[755])});
        std::ifstream file(fs::path("tests/golden/snapshots") / (name + ".json"));
        REQUIRE(file.good());
        Json expected;
        file >> expected;
        auto result = run_backtest(ds, cfg);
        for (std::string key : {"cagr_pretax", "cagr_aftertax", "tax_alpha",
                                "turnover_annual_oneway", "net_capital_loss_pct_final"}) {
            double a = result.summary["pre_liquidation"][key], b = expected["pre_liquidation"][key];
            INFO(name << " " << key);
            CHECK(std::abs(a - b) <= std::max(std::abs(b) * 1e-6, 1e-10));
        }
    }
}
