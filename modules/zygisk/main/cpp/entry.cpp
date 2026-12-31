#include "environment.h"
#include "zygisk.hpp"

#include <jni.h>

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {
// Only normal app IDs 10000..19999 are targeted; system apps from
// packages.list (marked @system or named lineage*) are left untouched.
constexpr uint32_t kAppUidStart = 10000;
constexpr uint32_t kAppUidEnd = 19999;
constexpr uint32_t kPerUserRange = 100000;

bool ascii_contains_lineage(const char *name) {
    static constexpr char kNeedle[] = "lineage";
    if (!name) return false;
    for (std::size_t i = 0; name[i]; ++i) {
        std::size_t j = 0;
        for (; j < sizeof(kNeedle) - 1; ++j) {
            if (!name[i + j]) return false;
            const unsigned char c = static_cast<unsigned char>(name[i + j]);
            if (std::tolower(c) != kNeedle[j]) break;
        }
        if (j == sizeof(kNeedle) - 1) return true;
    }
    return false;
}

bool is_system_package_line(const char *line) {
    const char *last = std::strrchr(line, ' ');
    return last && std::strncmp(last + 1, "@system", 7) == 0 &&
           (last[8] == '\0' || last[8] == '\n' || last[8] == '\r');
}

// Returns true when the app should be skipped. If packages.list cannot be
// read or the uid is unknown, fail safe and skip scrubbing to protect system
// apps.
bool is_protected_system_app(uint32_t appid) {
    std::FILE *file = std::fopen("/data/system/packages.list", "re");
    if (!file) return true;
    char line[1024];
    bool found = false;
    bool protected_app = false;
    while (std::fgets(line, sizeof(line), file)) {
        char name[256];
        unsigned int uid = 0;
        if (std::sscanf(line, "%255s %u", name, &uid) != 2) continue;
        if ((static_cast<uint32_t>(uid) % kPerUserRange) != appid) continue;
        found = true;
        if (ascii_contains_lineage(name) || is_system_package_line(line)) {
            protected_app = true;
            break;
        }
    }
    std::fclose(file);
    return !found || protected_app;
}

class lineage_hide_module : public zygisk::ModuleBase {
public:
    void onLoad(zygisk::Api *api, JNIEnv *) override {
        api_ = api;
    }

    void preAppSpecialize(zygisk::AppSpecializeArgs *args) override {
        if (!args) return;
        const uint32_t appid = static_cast<uint32_t>(args->uid) % kPerUserRange;
        if (appid < kAppUidStart || appid > kAppUidEnd ||
            is_protected_system_app(appid)) {
            if (api_) api_->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
            return;
        }
        try {
            scrub_environment();
        } catch (...) {
        }
        // The scrubber has no runtime hooks to keep alive.  Unload the module
        // library after specialization so nothing remains mapped in the app.
        if (api_) api_->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
    }

    void preServerSpecialize(zygisk::ServerSpecializeArgs *) override {
        if (api_) api_->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
    }

private:
    zygisk::Api *api_ = nullptr;
};
} // namespace

REGISTER_ZYGISK_MODULE(lineage_hide_module)
