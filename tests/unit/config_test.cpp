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
  "susfs_hide_paths": ["/x", {"y": [1.5e3, -0, 10, true, null]}]
})";
    ModuleConfig config;
    CHECK(parse_module_config(text, config));
    CHECK(config.system_packages.size() == 2 && config.system_packages.count("com.b"));
    CHECK(config.exclude_packages.count("com.caf\xc3\xa9"));

    // Numbers that JSON does not allow.
    for (const char *number : {"01", "1.", ".5", "1e", "--1", "+1"}) {
        CHECK(!parse_module_config(std::string(R"({"x": )") + number + "}", config));
    }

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
