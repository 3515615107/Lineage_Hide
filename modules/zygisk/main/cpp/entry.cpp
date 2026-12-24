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
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <string_view>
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
constexpr const char *kRomWordListName = "rom_words";
constexpr const char *kRomSignerListName = "rom_signers";
constexpr const char *kFrameworkNameListName = "framework_names";
constexpr const char *kHiddenServiceListName = "hidden_services";
constexpr const char *kHiddenPackageListName = "hidden_packages.txt";
constexpr const char *kHiddenUidListName = "hidden_uids";
constexpr const char *kHiddenAppIdListName = "hidden_app_ids";
constexpr const char *kRomCertificateListName = "rom_certificates";
constexpr const char *kHiddenPathListName = "hidden_paths.txt";
constexpr const char *kFdAliasMapName = "fd_aliases";
constexpr const char *kAppZygoteAliasesName = "app_zygote_aliases"; // empty
constexpr const char *kPropertyListName = "rom_properties";
// The system packages that need these properties; see RomPackages.java.
constexpr const char *kPropertyReaderListName = "property_readers";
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
// Some implementations of Zygisk also call the module in the children of an App Zygote,
// which inherit its hooks.
bool g_hooked = false;
// The package of this process.
std::string g_package;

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
// An App Zygote and its children have no data directory.  Nothing else in the
// arguments is out of the app's control, so the result is empty and the process
// counts as an ordinary app.  Such a process of a system package does not need the
// ROM's packages either.
std::string resolve_package(JNIEnv *env, const zygisk::AppSpecializeArgs *args) {
    const std::string data_dir = jstr_to_str(env, args->app_data_dir);
    const std::size_t slash = data_dir.rfind('/');
    return slash == std::string::npos ? std::string() : data_dir.substr(slash + 1);
}

// The files of the module.  Zygisk's daemon opens their directory for each call of
// getModuleDir(), so one descriptor serves the whole callback.
class ModuleFiles {
public:
    explicit ModuleFiles(zygisk::Api *api) : directory_(api->getModuleDir()) {}
    ModuleFiles(const ModuleFiles &) = delete;
    ModuleFiles &operator=(const ModuleFiles &) = delete;
    ~ModuleFiles() {
        if (directory_ >= 0) close(directory_);
        if (fallback_ >= 0) close(fallback_);
    }

    int open_file(const char *name) {
        const int fd = directory_ >= 0 ? openat(directory_, name, O_RDONLY | O_CLOEXEC) : -1;
        if (fd >= 0) return fd;
        if (fallback_ < 0) fallback_ = open(kFallbackModuleDir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        return fallback_ >= 0 ? openat(fallback_, name, O_RDONLY | O_CLOEXEC) : -1;
    }

    bool has_file(const char *name) {
        const int fd = open_file(name);
        if (fd >= 0) close(fd);
        return fd >= 0;
    }

private:
    int directory_;
    int fallback_ = -1;
};

bool read_module_config(ModuleFiles &files, ModuleConfig &config) {
    const int fd = files.open_file(kConfigFileName);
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
void load_rom_lists(ModuleFiles &files) {
    load_rom_names(files.open_file(kRomNameListName), files.open_file(kRomWordListName));
    load_rom_signers(files.open_file(kRomSignerListName));
    load_hidden_packages(files.open_file(kHiddenPackageListName));
    load_hidden_paths(files.open_file(kHiddenPathListName));
    load_hidden_services(files.open_file(kHiddenServiceListName));
    load_hidden_app_ids(files.open_file(kHiddenAppIdListName));
}

bool system_filter_is_active(ModuleFiles &files) {
    const std::vector<std::string> state = read_list(files.open_file(start_guard::kStateName));
    const std::vector<std::string> boot = read_list(files.open_file(kBootIdName));
    return !state.empty() && !boot.empty() && boot == read_list(files.open_file(kFilterCheckedName)) &&
           start_guard::is_active(start_guard::parse(state.front()), boot.front());
}

bool library_is_hidden(ModuleFiles &files) {
    const std::vector<std::string> hidden = read_list(files.open_file(kHiddenLibraryName));
    return !hidden.empty() && hidden == read_list(files.open_file(kBootIdName));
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
        if (!args || !api_) return;

        ModuleFiles files(api_);
        const std::string package = resolve_package(env_, args);
        const bool child_zygote = args->is_child_zygote && *args->is_child_zygote;
        if (args->uid % kUidsPerUser < kAppUidStart) {
            // webview_zygote, which starts in every boot before the first app
            if (child_zygote) {
                log_attach(api_);
                log_report_child_zygote();
                log_detach();
            }
            leave_unfiltered(files, package);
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
        ModuleConfig config;
        read_module_config(files, config);
        const bool skip = should_skip_injection(config, package);
        // App Zygotes of system packages (a preinstalled Chrome, for example)
        // reopen the inherited descriptors as well and would crash the same way.
        AliasResult aliases;
        if (!skip || child_zygote) {
            log_attach(api_);
            if (!child_zygote || files.has_file(kAppZygoteAliasesName)) {
                try {
                    aliases = alias_inherited_fds(files.open_file(kFdAliasMapName));
                } catch (...) {
                    aliases.failed = 1; // Out of memory; some may still be the originals.
                }
            }
            if (child_zygote && aliases.replaced > 0 && aliases.failed == 0) log_report_child_zygote();
        }
        if (skip) {
            leave_unfiltered(files, package);
            log_detach();
            return;
        }

        g_enabled_for_process = true;
        const std::uint32_t flags = api_->getFlags();
        // An App Zygote may have inherited a file that only a module's mount
        // provides, and its children open it again.
        if (!child_zygote && !(flags & zygisk::StateFlag::PROCESS_GRANTED_ROOT)) {
            api_->setOption(zygisk::Option::FORCE_DENYLIST_UNMOUNT);
        }
        try {
            load_rom_lists(files);
            load_hidden_uids(files.open_file(kHiddenUidListName));
        } catch (...) {
            log_error("lists of the ROM's parts unavailable");
        }
        try {
            g_package = package;
            // Nothing else is known here without asking the system.
            set_installed_check([](std::string_view name) { return name == g_package; });
        } catch (...) {
            // Out of memory; this matters to few apps.
        }
        g_hooked = true;
        // The Zygisk API is guaranteed to be live in preAppSpecialize only, so
        // the native methods are hooked here.  Everything else that touches the
        // framework waits for postAppSpecialize; see prepare_binder_hook().
        try {
            const bool system_filter_active = system_filter_is_active(files);
            if (!system_filter_active) load_rom_certificates(files.open_file(kRomCertificateListName));
            install_jni_hook(env_, api_, system_filter_active);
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
            // The kernel hides the name of the file only from these processes.
            if ((flags & zygisk::StateFlag::PROCESS_ON_DENYLIST) && library_is_hidden(files)) {
                map_code_from_file(files.open_file(kLibraryName));
            }
        } catch (...) {
            // Out of memory; the code stays where it is.
        }
        scrub_environment();
        log_info("enabled uid=%d process=%s aliased_fds=%d", args->uid, g_process_name.data(),
                 aliases.replaced);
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
        run([&] { sync_build_fields(env_); });
        run([&] { clear_cache(env_); });
        // Until here, nobody counts as an app.
        run([&] { prepare_caller_check(env_); });
    }

    void preServerSpecialize(zygisk::ServerSpecializeArgs *) override {
        if (!api_) return;
        // The companion notes that Zygisk works in this boot.
        log_attach(api_);
        log_detach();
        ModuleFiles files(api_);
        bool installed = false;
        try {
            load_rom_lists(files);
            load_rom_certificates(files.open_file(kRomCertificateListName));
            const int framework_names = files.open_file(kFrameworkNameListName);
            load_framework_names(framework_names);
            // After an OTA, nobody knows yet what the new framework needs.
            installed = framework_names >= 0 && install_server_filter(env_, api_, files.open_file(kDexName),
                                              files.open_file(kVisibleUidListName));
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
    // The library stays only in a process that gets the ROM's properties back.
    void leave_unfiltered(ModuleFiles &files, const std::string &package) {
        bool needed = false;
        try {
            const std::vector<std::string> readers = read_list(files.open_file(kPropertyReaderListName));
            needed = std::binary_search(readers.begin(), readers.end(), package) &&
                     restore_properties(env_, api_, files.open_file(kPropertyListName));
        } catch (...) {
            // Out of memory; the app sees the changed properties.
        }
        if (!needed && !g_hooked) api_->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
    }

    zygisk::Api *api_ = nullptr;
    JNIEnv *env_ = nullptr;
    bool filters_server_ = false;
};

REGISTER_ZYGISK_MODULE(lineage_hide_module)
REGISTER_ZYGISK_COMPANION(log_handle_companion)
