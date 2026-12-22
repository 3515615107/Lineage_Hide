#pragma once

#include <string>
#include <unordered_set>

struct ModuleConfig {
    std::unordered_set<std::string> system_packages;
    std::unordered_set<std::string> exclude_packages;
    std::string build_hardware;
};

// Parse config.json and populate the top-level arrays and build_hardware
// string override.  Other keys are ignored.
bool parse_module_config(const std::string &json, ModuleConfig &config);
