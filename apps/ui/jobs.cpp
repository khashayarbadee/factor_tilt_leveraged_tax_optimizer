#include "jobs.hpp"
#include "talsopt/dates.hpp"
#include <algorithm>
#include <stdexcept>
namespace talsopt::ui {
Jobs::Jobs(std::filesystem::path data_root, std::filesystem::path out_root)
    : data_root_(std::move(data_root)), out_root_(std::move(out_root)) {}
Json Jobs::dataset(const Json& req) {
    std::string id;
    std::shared_ptr<const Dataset> ds;
    if (req.contains("folder")) {
        auto folder = req.at("folder").get<std::string>();
        if (folder.empty() || folder.find("..") != std::string::npos ||
            folder.find_first_of("/\\:") != std::string::npos)
            throw std::runtime_error(
                "Input folder must be a single dataset name inside the data root");
        auto root = std::filesystem::canonical(data_root_);
        auto path = std::filesystem::canonical(root / folder);
        if (path.parent_path() != root)
            throw std::runtime_error("Dataset folder is outside data root");
        ds = std::make_shared<Dataset>(load_dataset(path));
        id = "local_" + folder;
    } else {
        auto preset = req.value("preset", std::string("small"));
        auto seed = req.value("seed", 42LL);
        if (seed < 0)
            throw std::runtime_error("Seed must be nonnegative");
        id = preset + "_" + std::to_string(seed);
        {
            std::lock_guard lock(mutex_);
            if (datasets_.contains(id))
                ds = datasets_.at(id);
        }
        if (!ds)
            ds = std::make_shared<Dataset>(generate(preset, static_cast<std::uint64_t>(seed)));
    }
    {
        std::lock_guard lock(mutex_);
        datasets_[id] = ds;
        while (datasets_.size() > 5) {
            auto it = datasets_.begin();
            if (it->first == id)
                ++it;
            datasets_.erase(it);
        }
    }
    Json dates = Json::array();
    for (int d : ds->dates)
        dates.push_back(iso_from_days(d));
    return {{"dataset_id", id},
            {"n", ds->n()},
            {"T", ds->T()},
            {"dates", dates},
            {"signal_names", ds->signal_names}};
}
std::string Jobs::start(const Json& req) {
    auto cfg = resolve_config(req.value("config", Json::object()));
    std::lock_guard lock(mutex_);
    auto id = req.at("dataset_id").get<std::string>();
    if (!datasets_.contains(id))
        throw std::runtime_error("Dataset not loaded");
    auto ds = datasets_.at(id);
    auto job = std::make_shared<Job>();
    auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::system_clock::now().time_since_epoch())
                   .count();
    auto key = "j" + std::to_string(now) + "_" + std::to_string(++serial_);
    job->path = out_root_ / key;
    job->agnostic_path = out_root_ / (key + "_agnostic");
    jobs_[key] = job;
    bool also = req.value("also_agnostic", false);
    workers_.emplace_back([this, job, ds, cfg, also] { run_job(job, ds, cfg, also); });
    return key;
}
void Jobs::run_job(std::shared_ptr<Job> job, std::shared_ptr<const Dataset> ds, Config cfg,
                   bool also) {
    std::lock_guard compute_lock(solve_mutex_);
    auto update = [&](double f, const std::string& msg) {
        std::lock_guard lock(job->mutex);
        job->progress = f;
        job->message = msg;
        job->state = "running";
    };
    try {
        update(0, "Starting optimization");
        auto res = run_backtest(
            *ds, cfg, [&](double f, const std::string& msg) { update(f * (also ? .5 : 1), msg); });
        write_run(res, job->path);
        auto result = result_json(res);
        result["agnostic"] = nullptr;
        if (also) {
            cfg["tax"]["aversion"] = 0;
            auto other = run_backtest(*ds, cfg, [&](double f, const std::string& msg) {
                update(.5 + .5 * f, "Tax-agnostic " + msg);
            });
            write_run(other, job->agnostic_path);
            result["agnostic"] = result_json(other);
        }
        std::lock_guard lock(job->mutex);
        job->result = std::move(result);
        job->state = "done";
        job->progress = 1;
        job->message = "Complete";
    } catch (const std::exception& e) {
        std::lock_guard lock(job->mutex);
        job->state = "error";
        job->error = e.what();
    }
}
std::shared_ptr<Job> Jobs::job(const std::string& id) {
    std::lock_guard lock(mutex_);
    if (!jobs_.contains(id))
        throw std::runtime_error("Unknown job");
    return jobs_.at(id);
}
Json Jobs::status(const std::string& id) {
    auto j = job(id);
    std::lock_guard lock(j->mutex);
    return {{"state", j->state},
            {"progress", j->progress},
            {"message", j->message},
            {"error", j->error}};
}
Json Jobs::result(const std::string& id) {
    auto j = job(id);
    std::lock_guard lock(j->mutex);
    if (j->state != "done")
        throw std::runtime_error("Job result is not ready");
    return j->result;
}
} // namespace talsopt::ui
