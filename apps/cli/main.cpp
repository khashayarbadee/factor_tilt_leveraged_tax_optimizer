#include "talsopt/backtest.hpp"
#include "talsopt/csv.hpp"
#include "talsopt/dates.hpp"
#include "talsopt/monthly.hpp"
#include "talsopt/version.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <map>
#include <stdexcept>
using namespace talsopt;
struct Arguments {
    std::map<std::string, std::string> values;
    std::vector<std::string> overrides;
    std::string get(const std::string& key, const std::string& fallback = "") const {
        auto it = values.find(key);
        return it == values.end() ? fallback : it->second;
    }
    std::string required(const std::string& key) const {
        auto value = get(key);
        if (value.empty())
            throw std::runtime_error("Missing " + key);
        return value;
    }
};
static Arguments parse(int argc, char** argv) {
    Arguments a;
    for (int i = 2; i < argc; ++i) {
        std::string key = argv[i];
        if (!key.starts_with("--") || i + 1 == argc)
            throw std::runtime_error("Expected --key value");
        if (key == "--set")
            a.overrides.push_back(argv[++i]);
        else
            a.values[key] = argv[++i];
    }
    return a;
}
static void help() {
    std::cout
        << "talsopt " << kVersion
        << "\n"
           "  gen --preset tiny|small|medium|large --seed 42 --out data/demo [--ic-true 0.05]\n"
           "  gen-monthly --stocks 120 --months 60 --seed 42 --out data/monthly_demo\n"
           "  validate-data --data data/demo\n"
           "  run --data data/demo --config examples/base.json --out out/demo [--set key=value]\n"
           "      (a folder of monthly data runs the monthly engine)\n"
           "  bench [--preset small|medium|large|all] [--out bench/results_cpp.csv] [--data "
           "data/folder] [--repeats "
           "3]\n";
}
static void bench(const Arguments& a) {
    CsvTable table{{"lang", "preset", "n", "mode", "days", "rebalances", "total_s", "solve_s_total",
                    "solve_ms_median", "solve_ms_p90", "n_vars_median", "n_rows_median",
                    "relaxed_fallback", "failed_hold", "cagr_pretax", "cagr_aftertax"},
                   {}};
    std::vector<std::string> presets{"small", "medium", "large"};
    if (a.get("--preset", "all") != "all")
        presets = {a.get("--preset")};
    if (!a.get("--data").empty() && presets.size() != 1)
        throw std::runtime_error("Choose a single preset for shared CSV data");
    int repeats = std::stoi(a.get("--repeats", "3"));
    if (repeats < 1)
        throw std::runtime_error("Invalid repeats");
    for (auto& preset : presets) {
        auto begin = std::chrono::steady_clock::now();
        auto ds = a.get("--data").empty() ? generate(preset) : load_dataset(a.get("--data"));
        std::cout << preset << " data preparation seconds: "
                  << std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count()
                  << '\n';
        if (ds.T() < 504)
            throw std::runtime_error("Benchmark needs 504 trading days");
        for (std::string mode : {"agnostic", "aware"}) {
            auto cfg = default_config();
            cfg["run"]["end_date"] = iso_from_days(ds.dates[503]);
            cfg["run"]["start_mode"] = "appreciated";
            cfg["tax"]["aversion"] = mode == "aware" ? 1. : 0.;
            RunResult best;
            for (int j = 0; j < repeats; ++j) {
                auto r = run_backtest(ds, cfg);
                if (best.summary.is_null() ||
                    r.summary["timing"]["total_s"] < best.summary["timing"]["total_s"])
                    best = std::move(r);
                if (best.summary["timing"]["total_s"].get<double>() > 1800)
                    break;
            }
            auto& time = best.summary["timing"];
            auto& count = best.summary["counts"];
            auto& met = best.summary["pre_liquidation"];
            Vec ms, vars, rows;
            for (auto& r : best.log) {
                ms.push_back(r.ms1 + r.ms2);
                vars.push_back(r.n_vars);
                rows.push_back(r.n_rows);
            }
            auto quantile = [](Vec v, double p) {
                std::sort(v.begin(), v.end());
                double at = p * (v.size() - 1);
                auto i = static_cast<std::size_t>(at);
                return v[i] + (v[std::min(i + 1, v.size() - 1)] - v[i]) * (at - i);
            };
            table.rows.push_back(
                {"cpp", preset, std::to_string(ds.n()), mode, "504", count["rebalances"].dump(),
                 time["total_s"].dump(), time["solve_s_total"].dump(), num(quantile(ms, .5)),
                 num(quantile(ms, .9)), num(quantile(vars, .5)), num(quantile(rows, .5)),
                 count["relaxed_fallback"].dump(), count["failed_hold"].dump(),
                 met["cagr_pretax"].dump(), met["cagr_aftertax"].dump()});
            std::cout << preset << " " << mode << " " << time["total_s"] << " s" << std::endl;
        }
    }
    std::filesystem::path path = a.get("--out", "bench/results_cpp.csv");
    if (path.has_parent_path())
        std::filesystem::create_directories(path.parent_path());
    write_csv(path, table);
}
int main(int argc, char** argv) {
    try {
        if (argc < 2 || std::string(argv[1]) == "--help" || std::string(argv[1]) == "--version") {
            help();
            return 0;
        }
        std::string command = argv[1];
        auto a = parse(argc, argv);
        if (command == "gen") {
            auto ds = generate(a.get("--preset", "small"), std::stoull(a.get("--seed", "42")),
                               std::stod(a.get("--ic-true", "0.05")));
            write_dataset(ds, a.required("--out"));
            std::cout << "Generated " << ds.n() << " assets, " << ds.T() << " dates\n";
        } else if (command == "gen-monthly") {
            auto months = std::stoi(a.get("--months", "60"));
            write_monthly_data(a.required("--out"), std::stoi(a.get("--stocks", "120")), months,
                               std::stoull(a.get("--seed", "42")));
            std::cout << "Generated " << months << " months in " << a.get("--out") << '\n';
        } else if (command == "validate-data") {
            if (is_monthly_folder(a.required("--data"))) {
                auto data = load_monthly_data(a.get("--data"));
                std::cout << "Valid: " << data.n() << " assets, " << data.T() << " months\n";
            } else {
                auto ds = load_dataset(a.required("--data"));
                std::cout << "Valid: " << ds.n() << " assets, " << ds.T() << " dates\n";
            }
        } else if (command == "run") {
            auto cfg = load_config(a.get("--config"), a.overrides);
            Json summary;
            if (is_monthly_folder(a.required("--data"))) {
                auto result = run_monthly_backtest(load_monthly_data(a.get("--data")), cfg);
                write_monthly_run(result, a.required("--out"));
                summary = result.run.summary;
            } else {
                auto res = run_backtest(load_dataset(a.get("--data")), cfg);
                write_run(res, a.required("--out"));
                summary = res.summary;
            }
            std::cout << summary["pre_liquidation"].dump(2) << '\n';
        } else if (command == "bench")
            bench(a);
        else
            throw std::runtime_error("Unknown command: " + command);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << '\n';
        return 1;
    }
}
