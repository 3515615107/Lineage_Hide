#include "binder_hook.h"
#include "build_hook.h"
#include "config.h"
#include "log.h"
#include "reflection_filter.h"
#include "resource_hook.h"
#include "service_cache.h"
#include "zygisk.hpp"

#include <jni.h>
#include <array>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <unistd.h>

namespace {
// Android assigns application processes uids starting at 10000; system
// components live below that.  Injection is controlled by config.json
// (system_packages / exclude_packages) and the fallback protection below.
constexpr jint kAppUidStart = 10000;

// System packages and user exclusions live in config.json in the module root.
// Prefer the module-directory fd supplied by Zygisk; keep a path fallback for
// unusual Zygisk implementations where getModuleDir() is unavailable.
constexpr const char *kConfigFileName = "config.json";
constexpr const char *kFallbackModuleDir = "/data/adb/modules/lineage_hide";

std::array<char, 256> g_process_name{};
bool g_enabled_for_process = false;

std::string jstr_to_str(JNIEnv *env, jstring value) {
    if (!env || !value) return {};
    const char *raw = env->GetStringUTFChars(value, nullptr);
    if (!raw) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        return {};
    }
    try {
        std::string out = raw;
        env->ReleaseStringUTFChars(value, raw);
        return out;
    } catch (...) {
        env->ReleaseStringUTFChars(value, raw);
        return {};
    }
}

std::string package_from_process_name(const std::string &name) {
    const std::size_t colon = name.find(':');
    return colon == std::string::npos ? name : name.substr(0, colon);
}

// Safety boundary for the boot window before boot-completed.sh has written
// the package list: never inject the ROM's own critical components.
bool is_fallback_system_component(const std::string &package) {
    constexpr const char *kExcludedPrefixes[] = {
        "android.process.",
        "com.android.systemui",
        "com.android.settings",
        "com.android.permissioncontroller",
        "com.android.providers.",
        "com.android.externalstorage",
        "com.android.documentsui",
        "com.android.phone",
        "com.android.server.telecom",
        "com.android.bluetooth",
        "com.android.nfc",
        "com.android.inputmethod.",
        "org.lineageos.",
    };
    for (const char *prefix : kExcludedPrefixes) {
        if (package.rfind(prefix, 0) == 0) return true;
    }
    return false;
}

bool read_module_config(zygisk::Api *api, ModuleConfig &config) {
    int fd = -1;
    const int dir_fd = api ? api->getModuleDir() : -1;
    if (dir_fd >= 0) {
        fd = openat(dir_fd, kConfigFileName, O_RDONLY | O_CLOEXEC);
        close(dir_fd);
    }
    if (fd < 0) {
        const int fallback_dir = open(kFallbackModuleDir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fallback_dir >= 0) {
            fd = openat(fallback_dir, kConfigFileName, O_RDONLY | O_CLOEXEC);
            close(fallback_dir);
        }
    }
    if (fd < 0) return false;

    std::string json;
    char buffer[4096];
    bool ok = true;
    for (;;) {
        const ssize_t count = read(fd, buffer, sizeof(buffer));
        if (count < 0) {
            if (errno == EINTR) continue;
            ok = false;
            break;
        }
        if (count == 0) break;
        if (json.size() + static_cast<std::size_t>(count) > 1024 * 1024) {
            ok = false;
            break;
        }
        json.append(buffer, static_cast<std::size_t>(count));
    }
    close(fd);
    if (!ok || json.empty()) return false;
    return parse_module_config(json, config);
}

bool should_skip_injection(const ModuleConfig &config, const std::string &package) {
    if (package.empty()) return true;
    if (config.exclude_packages.count(package)) return true;
    if (!config.system_packages.empty()) return config.system_packages.count(package) != 0;
    return is_fallback_system_component(package);
}
} // namespace

class lineage_hide_module : public zygisk::ModuleBase {
public:
    void onLoad(zygisk::Api *api, JNIEnv *env) override {
        api_ = api;
        env_ = env;
    }

    void preAppSpecialize(zygisk::AppSpecializeArgs *args) override {
        g_enabled_for_process = false;
        resource_hook_ready_ = false;
        g_process_name.fill('\0');
        if (!args) return;

        if (args->uid < kAppUidStart) {
            if (api_) api_->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
            return;
        }

        const std::string process_name = jstr_to_str(env_, args->nice_name);
        if (!process_name.empty()) {
            const size_t count = (process_name.size() < g_process_name.size() - 1)
                                     ? process_name.size()
                                     : g_process_name.size() - 1;
            std::memcpy(g_process_name.data(), process_name.data(), count);
            g_process_name[count] = '\0';
        }
        const std::string package = package_from_process_name(process_name);
        ModuleConfig config;
        read_module_config(api_, config);
        if (should_skip_injection(config, package)) {
            if (api_) api_->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
            return;
        }

        g_enabled_for_process = true;
        if (api_) api_->setOption(zygisk::Option::FORCE_DENYLIST_UNMOUNT);
        log_attach(api_);
        set_feature_filtering(true);
        set_broadcast_filtering(true);
        // The Zygisk API is guaranteed to be live in preAppSpecialize.  Hook
        // the boot-class native methods here, before post-specialization API
        // calls become implementation-defined.
        try {
            install_jni_hook(env_, api_);
        } catch (...) {
            log_error("JNI hook setup failed; Binder filtering is skipped");
        }
        try {
            resource_hook_ready_ = install_resource_hook(env_, api_);
        } catch (...) {
            resource_hook_ready_ = false;
            log_error("resource hook setup failed; resources stay visible");
        }
        try {
            install_field_hooks(env_, api_);
        } catch (...) {
            log_error("field hook setup failed; LINEAGE_APK_PATH stays visible");
        }
        if (!config.build_hardware.empty()) {
            try {
                apply_build_hardware_override(env_, config.build_hardware);
            } catch (...) {
                log_error("Build.HARDWARE override failed");
            }
        }
        log_info("enabled uid=%d process=%s", args->uid, g_process_name.data());
        // Close the companion socket before returning from preAppSpecialize;
        // Zygisk Next flags every connectCompanion() fd that survives the
        // callback as a module FD-leak issue.
        log_detach();
    }

    void postAppSpecialize(const zygisk::AppSpecializeArgs *) override {
        if (!g_enabled_for_process) return;
        // The logging companion socket was closed at the end of
        // preAppSpecialize (required by Zygisk Next); keep the remaining
        // setup work silent and never let a cleanup failure crash the app.
        try {
            clear_cache(env_);
        } catch (...) {
        }
    }

    void preServerSpecialize(zygisk::ServerSpecializeArgs *) override {
        // lineage_hide is app-scoped. Do not leave the module resident in
        // system_server, where no filtering is needed and a native mapping
        // would only add observable surface.
        if (api_) api_->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
    }

private:
    zygisk::Api *api_ = nullptr;
    JNIEnv *env_ = nullptr;
    bool resource_hook_ready_ = false;
};

REGISTER_ZYGISK_MODULE(lineage_hide_module)
REGISTER_ZYGISK_COMPANION(log_handle_companion)
