#include "binder_hook.h"
#include "build_fields.h"
#include "caller.h"
#include "code_mapping.h"
#include "config.h"
#include "environment.h"
#include "fd_alias.h"
#include "log.h"
#include "property_restore.h"
#include "reflection_filter.h"
#include "resource_hook.h"
#include "rom_packages.h"
#include "server_filter.h"
#include "service_cache.h"
#include "start_guard.h"
#include "zygisk.hpp"

#include <jni.h>
#include <array>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <unistd.h>
#include <vector>

namespace {
// Android assigns application processes uids starting at 10000; system
// components live below that.  Injection is controlled by config.json
// (system_packages / exclude_packages).
constexpr jint kAppUidStart = 10000;
// Every Android user owns a block of 100000 uids; com.android.phone is 1001 for
// the owner but 1001001 in a work profile.
constexpr jint kUidsPerUser = 100000;

// System packages and user exclusions live in config.json in the module root.
// Prefer the module-directory fd supplied by Zygisk; keep a path fallback for
// unusual Zygisk implementations where getModuleDir() is unavailable.
constexpr const char *kConfigFileName = "config.json";
// Written by the boot scripts: the system packages that only a ROM has and
// where they are installed, copies of the files that zygote holds open (see
// fd_alias.h) and original property values (see property_restore.h).
constexpr const char *kRomNameListName = "rom_names";
constexpr const char *kRomSignerListName = "rom_signers";
constexpr const char *kFrameworkNameListName = "framework_names";
constexpr const char *kHiddenServiceListName = "hidden_services";
constexpr const char *kHiddenPackageListName = "hidden_packages.txt";
constexpr const char *kHiddenPathListName = "hidden_paths.txt";
constexpr const char *kFdAliasMapName = "fd_aliases";
constexpr const char *kPropertyListName = "rom_properties";
constexpr const char *kVisibleUidListName = "visible_uids";
constexpr const char *kDexName = "classes.dex";
// Of the running system, written by post-fs-data.sh.
constexpr const char *kBootIdName = "boot_id";
// Holds the ID of a boot in which an ordinary app got filtered answers.
constexpr const char *kFilterCheckedName = "system_filter_checked";
// Holds the ID of a boot in which the kernel hides these files from maps.
constexpr const char *kHiddenLibraryName = "hidden_library";
#if defined(__LP64__)
constexpr const char *kLibraryName = "zygisk/arm64-v8a.so";
#else
constexpr const char *kLibraryName = "zygisk/armeabi-v7a.so";
#endif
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

// The data directory names the package.  The process name does not: components
// may run under any android:process value ("com.google.process.gapps" belongs to
// Play services), so an app could otherwise opt out of the module by naming a
// process after a system package.
//
// Isolated processes and App Zygotes have no data directory.  Nothing else in
// the arguments is out of the app's control, so the result is empty and the
// process counts as an ordinary app.  Such a process of a system package (a
// WebView renderer, for example) does not need the ROM's packages either.
std::string resolve_package(JNIEnv *env, const zygisk::AppSpecializeArgs *args) {
    const std::string data_dir = jstr_to_str(env, args->app_data_dir);
    const std::size_t slash = data_dir.rfind('/');
    return slash == std::string::npos ? std::string() : data_dir.substr(slash + 1);
}

int open_module_file(zygisk::Api *api, const char *name) {
    int fd = -1;
    const int dir_fd = api ? api->getModuleDir() : -1;
    if (dir_fd >= 0) {
        fd = openat(dir_fd, name, O_RDONLY | O_CLOEXEC);
        close(dir_fd);
    }
    if (fd < 0) {
        const int fallback_dir = open(kFallbackModuleDir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fallback_dir >= 0) {
            fd = openat(fallback_dir, name, O_RDONLY | O_CLOEXEC);
            close(fallback_dir);
        }
    }
    return fd;
}

bool read_module_config(zygisk::Api *api, ModuleConfig &config) {
    const int fd = open_module_file(api, kConfigFileName);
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

// Written by the scripts of the module, see RomPackages.java.
void load_rom_lists(zygisk::Api *api) {
    load_rom_names(open_module_file(api, kRomNameListName));
    load_rom_signers(open_module_file(api, kRomSignerListName));
    load_hidden_packages(open_module_file(api, kHiddenPackageListName));
    load_hidden_paths(open_module_file(api, kHiddenPathListName));
    load_hidden_services(open_module_file(api, kHiddenServiceListName));
}

bool system_filter_is_active(zygisk::Api *api) {
    const std::vector<std::string> state = read_list(open_module_file(api, start_guard::kStateName));
    const std::vector<std::string> boot = read_list(open_module_file(api, kBootIdName));
    return !state.empty() && !boot.empty() && boot == read_list(open_module_file(api, kFilterCheckedName)) &&
           start_guard::is_active(start_guard::parse(state.front()), boot.front());
}

bool library_is_hidden(zygisk::Api *api) {
    const std::vector<std::string> hidden = read_list(open_module_file(api, kHiddenLibraryName));
    return !hidden.empty() && hidden == read_list(open_module_file(api, kBootIdName));
}

bool should_skip_injection(const ModuleConfig &config, const std::string &package) {
    // Without the installer's list there is no telling who needs the ROM.
    if (config.system_packages.empty()) return true;
    return config.exclude_packages.count(package) != 0 || config.system_packages.count(package) != 0;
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
        g_process_name.fill('\0');
        if (!args) return;

        if (args->uid % kUidsPerUser < kAppUidStart) {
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
        const std::string package = resolve_package(env_, args);
        ModuleConfig config;
        read_module_config(api_, config);
        const bool skip = should_skip_injection(config, package);
        // App Zygotes of system packages (a preinstalled Chrome, for example)
        // reopen the inherited descriptors as well and would crash the same way.
        const bool child_zygote = args->is_child_zygote && *args->is_child_zygote;
        int aliased = 0;
        if (!skip || child_zygote) {
            try {
                aliased = alias_inherited_fds(open_module_file(api_, kFdAliasMapName));
            } catch (...) {
                // Out of memory; the inherited descriptors stay as they are.
            }
        }
        if (skip) {
            bool needed = false;
            try {
                load_hidden_packages(open_module_file(api_, kHiddenPackageListName));
                needed = hide_package(package) &&
                         restore_properties(env_, api_, open_module_file(api_, kPropertyListName));
            } catch (...) {
                // Out of memory; the app sees the changed properties.
            }
            if (!needed && api_) api_->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
            return;
        }

        g_enabled_for_process = true;
        if (api_) api_->setOption(zygisk::Option::FORCE_DENYLIST_UNMOUNT);
        log_attach(api_);
        try {
            load_rom_lists(api_);
        } catch (...) {
            log_error("lists of the ROM's parts unavailable");
        }
        // The Zygisk API is guaranteed to be live in preAppSpecialize only, so
        // the native methods are hooked here.  Everything else that touches the
        // framework waits for postAppSpecialize; see prepare_binder_hook().
        try {
            install_jni_hook(env_, api_, system_filter_is_active(api_));
        } catch (...) {
            log_error("JNI hook setup failed; Binder filtering is skipped");
        }
        try {
            install_resource_hook(env_, api_);
        } catch (...) {
            log_error("resource hook setup failed; resources stay visible");
        }
        try {
            install_field_hooks(env_, api_);
        } catch (...) {
            log_error("field hook setup failed; LINEAGE_APK_PATH stays visible");
        }
        try {
            install_class_hooks(env_, api_);
        } catch (...) {
            log_error("class hook setup failed; ROM classes stay visible");
        }
        try {
            if (library_is_hidden(api_)) map_code_from_file(open_module_file(api_, kLibraryName));
        } catch (...) {
            // Out of memory; the code stays where it is.
        }
        scrub_environment();
        build_hardware_ = config.build_hardware;
        if (!build_hardware_.empty()) log_info("Build.HARDWARE override: %s", build_hardware_.c_str());
        log_info("enabled uid=%d process=%s aliased_fds=%d", args->uid, g_process_name.data(),
                 aliased);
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
        const auto run = [&](auto step) {
            try {
                step();
            } catch (...) {
                // Out of memory; the other steps do not depend on it.
            }
        };
        run([&] { prepare_binder_hook(env_); });
        run([&] { prepare_resource_hook(env_); });
        run([&] { prepare_field_hooks(env_); });
        run([&] { sync_build_fields(env_, build_hardware_); });
        run([&] { clear_cache(env_); });
        // Until here, nobody counts as an app.
        run([&] { prepare_caller_check(env_); });
    }

    void preServerSpecialize(zygisk::ServerSpecializeArgs *) override {
        if (!api_) return;
        bool installed = false;
        try {
            load_rom_lists(api_);
            const int framework_names = open_module_file(api_, kFrameworkNameListName);
            load_framework_names(framework_names);
            // After an OTA, nobody knows yet what the new framework needs.
            installed = framework_names >= 0 && install_server_filter(env_, api_, open_module_file(api_, kDexName),
                                              open_module_file(api_, kVisibleUidListName));
        } catch (...) {
            // Out of memory; the apps filter for themselves.
        }
        if (!installed) api_->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
        filters_server_ = installed;
    }

    void postServerSpecialize(const zygisk::ServerSpecializeArgs *) override {
        if (!filters_server_) return;
        try {
            prepare_server_filter(env_);
        } catch (...) {
            // Out of memory; the apps filter for themselves.
        }
    }

private:
    zygisk::Api *api_ = nullptr;
    JNIEnv *env_ = nullptr;
    std::string build_hardware_;
    bool filters_server_ = false;
};

REGISTER_ZYGISK_MODULE(lineage_hide_module)
REGISTER_ZYGISK_COMPANION(log_handle_companion)
