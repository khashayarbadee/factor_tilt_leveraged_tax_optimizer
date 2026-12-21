#include "jobs.hpp"
#include <fstream>
#include <httplib.h>
#include <iostream>
#include <set>
#include <sstream>
using namespace talsopt;
struct Asset {
    const char* path;
    const char* mime;
    const unsigned char* data;
    std::size_t size;
};
extern const Asset kAssets[];
extern const std::size_t kAssetCount;

static void reply(httplib::Response& res, const Json& value, int code = 200) {
    res.status = code;
    res.set_content(value.dump(), "application/json; charset=utf-8");
}
static auto handle(const auto& fn) {
    return [fn](const httplib::Request& req, httplib::Response& res) {
        try {
            fn(req, res);
        } catch (const std::exception& e) {
            reply(res, {{"error", e.what()}}, 400);
        }
    };
}
int main(int argc, char** argv) {
    try {
        int port = 8765;
        std::filesystem::path data = "data", out = "out/ui";
        for (int i = 1; i < argc; ++i) {
            std::string key = argv[i];
            if (key == "--help") {
                std::cout << "talsopt_ui --port 8765 --data-root data --out-root out/ui\n";
                return 0;
            }
            if (i + 1 == argc)
                throw std::runtime_error("Missing argument");
            if (key == "--port")
                port = std::stoi(argv[++i]);
            else if (key == "--data-root")
                data = argv[++i];
            else if (key == "--out-root")
                out = argv[++i];
            else
                throw std::runtime_error("Unknown option " + key);
        }
        ui::Jobs jobs(data, out);
        httplib::Server server;
        server.set_payload_max_length(1024 * 1024);
        server.Get("/api/defaults", handle([](const auto&, auto& res) {
                       reply(res, {{"config", default_config()},
                                   {"presets", {"tiny", "small", "medium", "large"}},
                                   {"controls", config_spec()}});
                   }));
        server.Post("/api/dataset", handle([&](const auto& req, auto& res) {
                        reply(res, jobs.dataset(Json::parse(req.body)));
                    }));
        server.Post("/api/run", handle([&](const auto& req, auto& res) {
                        reply(res, {{"job_id", jobs.start(Json::parse(req.body))}});
                    }));
        server.Get("/api/status", handle([&](const auto& req, auto& res) {
                       reply(res, jobs.status(req.get_param_value("job")));
                   }));
        server.Get("/api/result", handle([&](const auto& req, auto& res) {
                       reply(res, jobs.result(req.get_param_value("job")));
                   }));
        server.Get(
            "/api/file", handle([&](const auto& req, auto& res) {
                static const std::set<std::string> allowed{"summary.json",   "equity_curve.csv",
                                                           "weights.csv",    "trades.csv",
                                                           "tax_ledger.csv", "rebalance_log.csv",
                                                           "limits_check.csv"};
                std::string name = req.get_param_value("name");
                if (!allowed.contains(name))
                    throw std::runtime_error("Unknown report file");
                auto job = jobs.job(req.get_param_value("job"));
                std::lock_guard lock(job->mutex);
                if (job->state != "done")
                    throw std::runtime_error("Job is not complete");
                auto root = req.get_param_value("agnostic") == "1" ? job->agnostic_path : job->path;
                std::ifstream file(root / name, std::ios::binary);
                if (!file)
                    throw std::runtime_error("Report file not found");
                std::ostringstream s;
                s << file.rdbuf();
                res.set_header("Content-Disposition", "attachment; filename=\"" + name + "\"");
                res.set_content(s.str(), name.ends_with(".json") ? "application/json" : "text/csv");
            }));
        for (std::size_t i = 0; i < kAssetCount; ++i) {
            const auto* asset = &kAssets[i];
            auto serve = [asset](const auto&, auto& res) {
                res.set_content(reinterpret_cast<const char*>(asset->data), asset->size,
                                asset->mime);
            };
            server.Get(asset->path, serve);
            if (std::string(asset->path) == "/index.html")
                server.Get("/", serve);
        }
        std::cout << "Portfolio optimizer: http://127.0.0.1:" << port << std::endl;
        if (!server.listen("127.0.0.1", port))
            throw std::runtime_error("Could not listen on requested port");
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
