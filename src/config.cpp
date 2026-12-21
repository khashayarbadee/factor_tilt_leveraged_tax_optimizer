#include "talsopt/config.hpp"
#include "config_spec.hpp"
#include "talsopt/dates.hpp"
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace talsopt {
const Json& config_spec() {
    static const Json spec = Json::parse(config_spec_text);
    return spec;
}
static std::pair<std::string, std::string> parts(const std::string& key) {
    auto split = key.find('.');
    return {key.substr(0, split), key.substr(split + 1)};
}
Config default_config() {
    Config result = Json::object();
    for (auto& [key, rule] : config_spec().items()) {
        auto [group, name] = parts(key);
        result[group][name] = rule["default"];
    }
    return result;
}
static bool valid(const Json& v, const Json& rule) {
    if (v.is_null())
        return rule.value("nullable", false);
    auto kind = rule.at("type").get<std::string>();
    if (kind == "boolean")
        return v.is_boolean();
    if (kind == "weights") {
        if (!v.is_object())
            return false;
        for (const auto& [k, x] : v.items())
            if (k.empty() || !x.is_number() || !std::isfinite(x.get<double>()) ||
                x.get<double>() < 0)
                return false;
        return true;
    }
    if (kind == "number" || kind == "integer") {
        if (!v.is_number() || (kind == "integer" && !v.is_number_integer()))
            return false;
        double x = v.get<double>();
        if (!std::isfinite(x))
            return false;
        if (rule.contains("min") &&
            (rule.value("exclusive_min", false) ? x <= rule["min"].get<double>()
                                                : x < rule["min"].get<double>()))
            return false;
        return !rule.contains("max") || x <= rule["max"].get<double>();
    }
    if (!v.is_string())
        return false;
    auto s = v.get<std::string>();
    if (kind == "date") {
        try {
            return iso_from_days(days_from_iso(s)) == s;
        } catch (...) {
            return false;
        }
    }
    if (kind == "filename")
        return !s.empty() && s != "." && s != ".." && s.find_first_of("/\\:") == std::string::npos;
    if (rule.value("nonempty", false) && s.find_first_not_of(" \t\r\n") == std::string::npos)
        return false;
    if (rule.contains("choices")) {
        for (auto& choice : rule["choices"])
            if (choice == v)
                return true;
        return false;
    }
    return true;
}
Config resolve_config(const Json& partial, const std::vector<std::string>& overrides) {
    Config result = default_config();
    if (!partial.is_object())
        throw std::runtime_error("Configuration must be an object");
    for (auto& [group, entries] : partial.items()) {
        if (!result.contains(group) || !entries.is_object())
            throw std::runtime_error("Unknown or invalid group: " + group);
        for (auto& [name, value] : entries.items()) {
            if (!config_spec().contains(group + "." + name))
                throw std::runtime_error("Unknown key: " + group + "." + name);
            result[group][name] = value;
        }
    }
    for (auto& override : overrides) {
        auto split = override.find('=');
        auto key = override.substr(0, split);
        if (split == std::string::npos || !config_spec().contains(key))
            throw std::runtime_error("Invalid override: " + key);
        auto text = override.substr(split + 1);
        auto value = Json::parse(text, nullptr, false);
        auto [group, name] = parts(key);
        result[group][name] = value.is_discarded() ? Json(text) : value;
    }
    std::string errors;
    for (auto& [key, rule] : config_spec().items()) {
        auto [group, name] = parts(key);
        if (!valid(result[group][name], rule))
            errors += "\n" + key;
    }
    if (!errors.empty())
        throw std::runtime_error("Invalid configuration:" + errors);
    if (result["exposure"]["net_min"] > result["exposure"]["net_max"])
        throw std::runtime_error("net_min must be <= net_max");
    const auto& e = result["exposure"];
    double net = e["long_max"].get<double>() - e["short_max"].get<double>();
    if (e["book_rule"] == "required" &&
        !(e["net_min"].get<double>() - 1e-9 <= net && net <= e["net_max"].get<double>() + 1e-9))
        throw std::runtime_error(
            "A required book needs long_max - short_max between net_min and net_max");
    auto& run = result["run"];
    if (!run["start_date"].is_null() && !run["end_date"].is_null() &&
        run["start_date"] > run["end_date"])
        throw std::runtime_error("start_date must be <= end_date");
    auto& tax = result["tax"];
    if (tax["aversion"].get<double>() > 0 && tax["lot_policy"] != "auto" &&
        tax["lot_policy"] != "ltfo")
        throw std::runtime_error("Tax-aware optimization requires auto or ltfo lot disposal");
    return result;
}
Config load_config(const std::filesystem::path& path, const std::vector<std::string>& overrides) {
    Json partial = Json::object();
    if (!path.empty()) {
        std::ifstream file(path);
        if (!file)
            throw std::runtime_error("Cannot open config");
        file >> partial;
    }
    return resolve_config(partial, overrides);
}
} // namespace talsopt
