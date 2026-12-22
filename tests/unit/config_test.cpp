// Host unit test for config.  Run through tests/run.sh.
#include "config.h"

#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #condition); \
            std::exit(1);                                                       \
        }                                                                       \
    } while (0)

int main() {
    const std::string text = R"({
  "system_packages": ["com.a", "com.b"],
  "exclude_packages": ["com.caf\u00e9"],
  "build_hardware": "qcom",
  "susfs_hide_paths": ["/x", {"y": [1.5e3, true, null]}]
})";
    ModuleConfig config;
    CHECK(parse_module_config(text, config));
    CHECK(config.system_packages.size() == 2 && config.system_packages.count("com.b"));
    CHECK(config.exclude_packages.count("com.caf\xc3\xa9"));
    CHECK(config.build_hardware == "qcom");

    // Files that end early or were damaged; the sanitizers find bad accesses.
    for (std::size_t length = 0; length < text.size(); ++length) {
        CHECK(!parse_module_config(text.substr(0, length), config));
    }
    std::mt19937 random(1);
    for (int round = 0; round < 20000; ++round) {
        std::string damaged = text;
        for (int i = 0; i < 3; ++i) damaged[random() % damaged.size()] = static_cast<char>(random());
        (void) parse_module_config(damaged, config);
    }
    std::puts("config: ok");
}
