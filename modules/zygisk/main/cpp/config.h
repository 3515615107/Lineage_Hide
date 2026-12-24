#pragma once

#include <string>
#include <unordered_set>

struct ModuleConfig {
    std::unordered_set<std::string> system_packages;
    std::unordered_set<std::string> exclude_packages;
};

// Parse config.json and populate the top-level arrays.  Other keys are ignored.
bool parse_module_config(const std::string &json, ModuleConfig &config);
