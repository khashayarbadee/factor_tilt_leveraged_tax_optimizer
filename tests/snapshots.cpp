#include "talsopt/backtest.hpp"
#include "talsopt/dates.hpp"
#include <chrono>
#include <cmath>
#include <doctest/doctest.h>
#include <fstream>
#include <map>
using namespace talsopt;
namespace fs = std::filesystem;
namespace {
const std::vector<std::string> cases{"base", "long_only_100_0", "ls_130_30", "ls_250_150"};
// The small made-up data set, written to CSV and read back, in a temporary folder.
struct StoredCaseData {
    fs::path directory, parent;
    Dataset ds;
    StoredCaseData() {
        parent = fs::canonical(fs::temp_directory_path());
        const auto serial = std::chrono::steady_clock::now().time_since_epoch().count();
        directory = parent / ("talsopt-golden-" + std::to_string(serial));
        write_dataset(generate("small", 42), directory);
        ds = load_dataset(directory);
    }
    ~StoredCaseData() {
        std::error_code error;
        if (directory.parent_path() == parent &&
            directory.filename().string().starts_with("talsopt-golden-"))
            fs::remove_all(directory, error);
    }
    RunResult run(const std::string& name, int last_day) const {
        return run_backtest(ds, load_config(fs::path("examples") / (name + ".json"),
                                            {"run.end_date=" + iso_from_days(ds.dates[last_day])}));
    }
};
Json read_stored(const fs::path& path) {
    std::ifstream file(path);
    REQUIRE(file.good());
    Json stored;
    file >> stored;
    return stored;
}
bool close_to(double a, double b) {
    return std::abs(a - b) <= std::max(std::abs(b) * 1e-6, 1e-10);
}
} // namespace
// Must hold on every computer: rounding noise has not yet changed a trade.
TEST_CASE("Holdings after the first three rebalances match the stored ones") {
    const StoredCaseData data;
    for (const auto& name : cases) {
        const Json stored =
            read_stored(fs::path("tests/golden/first_three_rebalances") / (name + ".json"));
        const int last_day = stored["last_day"];
        std::map<std::string, std::map<std::string, double>> held;
        for (const auto& row : data.run(name, last_day).weights)
            held[iso_from_days(row.date)][row.asset_id] = row.after;
        REQUIRE(held.size() == 3);
        for (const auto& [date, expected] : stored["weights"].items()) {
            REQUIRE(held.count(date) == 1);
            CHECK(held[date].size() == expected.size());
            double largest_gap = 0;
            for (const auto& [asset, weight] : expected.items())
                largest_gap =
                    std::max(largest_gap, std::abs(held[date][asset] - weight.get<double>()));
            INFO(name << " " << date);
            CHECK(largest_gap <= 1e-8);
        }
    }
}
// The benchmark must match on every computer. The portfolio's own results after three years were
// stored on Windows and are checked there only: a difference in the last digit of one number can
// change a later trade, and another compiler rounds differently (docs/cross_check.md).
TEST_CASE("Synthetic scenario regression snapshots [slow]") {
    const StoredCaseData data;
    std::vector<std::string> keys{"cagr_bench_pretax", "cagr_bench_aftertax"};
#ifdef _MSC_VER
    for (const char* key : {"cagr_pretax", "cagr_aftertax", "tax_alpha", "turnover_annual_oneway",
                            "net_capital_loss_pct_final"})
        keys.push_back(key);
#endif
    for (const auto& name : cases) {
        const Json expected = read_stored(fs::path("tests/golden/snapshots") / (name + ".json"));
        const auto result = data.run(name, 755);
        for (const auto& key : keys) {
            INFO(name << " " << key);
            CHECK(close_to(result.summary["pre_liquidation"][key],
                           expected["pre_liquidation"][key]));
        }
        CHECK(result.summary["counts"]["rebalances"] == expected["counts"]["rebalances"]);
    }
}
