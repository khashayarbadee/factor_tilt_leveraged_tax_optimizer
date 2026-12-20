#pragma once
#include <filesystem>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>
namespace talsopt {
using Json = nlohmann::json;
using Config = Json;
const Json& config_spec();
Config default_config();
Config resolve_config(const Json& partial = Json::object(),
                      const std::vector<std::string>& overrides = {});
Config load_config(const std::filesystem::path& path = {},
                   const std::vector<std::string>& overrides = {});
} // namespace talsopt
