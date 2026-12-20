#pragma once
#include "talsopt/backtest.hpp"
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>
namespace talsopt::ui {
struct Job {
    std::mutex mutex;
    std::string state = "queued", message = "Waiting", error;
    double progress = 0;
    Json result;
    std::filesystem::path path, agnostic_path;
};
class Jobs {
  public:
    Jobs(std::filesystem::path data_root, std::filesystem::path out_root);
    Json dataset(const Json& request);
    std::string start(const Json& request);
    std::shared_ptr<Job> job(const std::string& id);
    Json status(const std::string& id);
    Json result(const std::string& id);

  private:
    void run_job(std::shared_ptr<Job> job, std::shared_ptr<const Dataset> ds, Config cfg,
                 bool also);
    std::filesystem::path data_root_, out_root_;
    std::mutex mutex_, solve_mutex_;
    std::map<std::string, std::shared_ptr<const Dataset>> datasets_;
    std::map<std::string, std::shared_ptr<Job>> jobs_;
    std::vector<std::jthread> workers_;
    unsigned serial_ = 0;
};
} // namespace talsopt::ui
