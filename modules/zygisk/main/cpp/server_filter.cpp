#include "server_filter.h"

#include "binder_hook.h"
#include "log.h"
#include "package_filter.h"
#include "rom_packages.h"
#include "shell_filter.h"
#include "start_guard.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fcntl.h>
#include <iterator>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <sys/system_properties.h>
#include <unistd.h>
#include <vector>

namespace {
constexpr const char *kWrapperClass = "com.lineage_hide.module.FilteredService";
constexpr const char *kIntentClass = "com.lineage_hide.module.RequestIntents";
constexpr int kUidsPerUser = 100000;
constexpr int kFirstAppId = 10000;
constexpr std::size_t kMaxDexSize = 1024 * 1024;

std::vector<int> g_visible_app_ids;
// Stays in memory: the class loader does not copy it.
std::string g_dex;
jclass g_wrapper = nullptr;
jmethodID g_change_registration = nullptr;
jmethodID g_wrapper_of = nullptr;
jfieldID g_service = nullptr;
jclass g_binder = nullptr;
jmethodID g_forward = nullptr;
jmethodID g_is_installed = nullptr;
JavaVM *g_vm = nullptr;

bool clear_exception(JNIEnv *env) {
    if (!env->ExceptionCheck()) return false;
    env->ExceptionClear();
    return true;
}

std::string read_all(int fd, std::size_t limit) {
    std::string data;
    if (fd < 0) return data;
    char buffer[4096];
    for (ssize_t size; (size = read(fd, buffer, sizeof(buffer))) != 0;) {
        if (size < 0 && errno == EINTR) continue;
        if (size < 0 || data.size() > limit) {
            data.clear();
            break;
        }
        data.append(buffer, static_cast<std::size_t>(size));
    }
    close(fd);
    return data;
}

std::string to_string(JNIEnv *env, jstring value) {
    const char *text = value ? env->GetStringUTFChars(value, nullptr) : nullptr;
    if (!text) {
        clear_exception(env);
        return {};
    }
    std::string copy(text);
    env->ReleaseStringUTFChars(value, text);
    return copy;
}

jboolean forward(JNIEnv *env, jobject wrapper, jint code, jobject data, jobject reply, jint flags) {
    return env->CallBooleanMethod(wrapper, g_forward, code, data, reply, flags);
}

jobject change_registration(JNIEnv *env, jobject request, jint position) {
    jobject copy = env->CallStaticObjectMethod(g_wrapper, g_change_registration, request, position);
    // The service is registered as it is, then.
    return clear_exception(env) ? nullptr : copy;
}

bool is_installed(std::string_view package) {
    JNIEnv *env = nullptr;
    if (g_vm->GetEnv(reinterpret_cast<void **>(&env), JNI_VERSION_1_6) != JNI_OK || env->ExceptionCheck()) {
        return false;
    }
    jstring name = env->NewStringUTF(std::string(package).c_str());
    const bool installed = name && env->CallStaticBooleanMethod(g_wrapper, g_is_installed, name);
    if (clear_exception(env)) return false;
    env->DeleteLocalRef(name);
    return installed;
}

jobject wrapper_of(JNIEnv *env, jobject binder) {
    // Most are proxies for objects of other processes.
    if (!env->IsInstanceOf(binder, g_binder)) return nullptr;
    jobject wrapper = env->CallStaticObjectMethod(g_wrapper, g_wrapper_of, binder);
    return clear_exception(env) ? nullptr : wrapper;
}

jobject service_of(JNIEnv *env, jobject binder) {
    return env->IsInstanceOf(binder, g_wrapper) ? env->GetObjectField(binder, g_service) : binder;
}

jint service_kind_of(JNIEnv *env, jclass, jstring name, jstring descriptor) {
    try {
        // "cmd settings" describes an option that only LineageOS has.
        return service_kind(to_string(env, descriptor)) | (to_string(env, name) == "settings" ? kFiltered : 0);
    } catch (...) {
        return 0;
    }
}

// Calls a predicate for a Java string.
template <bool (*predicate)(std::string_view)>
jboolean matches(JNIEnv *env, jclass, jstring value) {
    try {
        return predicate(to_string(env, value));
    } catch (...) {
        return JNI_FALSE;
    }
}

jboolean is_hidden_service(JNIEnv *env, jclass, jstring name, jstring descriptor) {
    try {
        return hide_service(to_string(env, name)) || contains_rom_name(to_string(env, descriptor));
    } catch (...) {
        return JNI_FALSE;
    }
}

jboolean is_ordinary_app(JNIEnv *, jclass, jint uid) {
    const int app_id = uid % kUidsPerUser;
    return app_id >= kFirstAppId &&
           !std::binary_search(g_visible_app_ids.begin(), g_visible_app_ids.end(), app_id);
}

jboolean filter(JNIEnv *env, jobject wrapper, jint uid, jint code, jobject data, jobject reply,
                jint flags, jboolean answers_package_queries) {
    return filter_transaction(env, wrapper, uid, code, data, reply, flags, answers_package_queries);
}

jstring to_java(JNIEnv *env, const std::optional<std::string> &text) {
    if (!text) return nullptr;
    // Latin-1, see FilteredService.java.
    std::u16string wide;
    for (char c : *text) wide.push_back(static_cast<unsigned char>(c));
    return env->NewString(reinterpret_cast<const jchar *>(wide.data()), static_cast<jsize>(wide.size()));
}

std::string from_latin1(JNIEnv *env, jstring value) {
    std::string text;
    if (!value) return text;
    std::u16string wide(static_cast<std::size_t>(env->GetStringLength(value)), u'\0');
    env->GetStringRegion(value, 0, static_cast<jsize>(wide.size()), reinterpret_cast<jchar *>(wide.data()));
    for (char16_t c : wide) text.push_back(static_cast<char>(c));
    return text;
}

jstring placeholder_for(JNIEnv *env, jclass, jstring argument) {
    try {
        return to_java(env, shell_filter::placeholder_for(to_string(env, argument)));
    } catch (...) {
        return nullptr;
    }
}

jlong create_output_filter(JNIEnv *, jclass) {
    return reinterpret_cast<jlong>(new (std::nothrow) shell_filter::OutputFilter);
}

jstring filter_output(JNIEnv *env, jclass, jlong filter, jstring line) {
    auto *output = reinterpret_cast<shell_filter::OutputFilter *>(filter);
    std::string visible;
    try {
        if (output) visible = line ? output->add(from_latin1(env, line)) : output->finish();
        return to_java(env, visible);
    } catch (...) {
        return env->NewStringUTF("");
    }
}

void destroy_output_filter(JNIEnv *, jclass, jlong filter) {
    delete reinterpret_cast<shell_filter::OutputFilter *>(filter);
}

void restore_names(JNIEnv *env, jclass, jobject original, jobject rewritten, jobject reply) {
    restore_request_names(env, original, rewritten, reply);
}

jclass load_class(JNIEnv *env, jobject loader, jmethodID load, const char *name,
                  const JNINativeMethod *natives, jint count) {
    jstring java_name = env->NewStringUTF(name);
    auto loaded = java_name ? static_cast<jclass>(env->CallObjectMethod(loader, load, java_name)) : nullptr;
    return !env->ExceptionCheck() && loaded && env->RegisterNatives(loaded, natives, count) == JNI_OK
               ? loaded
               : nullptr;
}

bool load_wrapper(JNIEnv *env, std::string &dex) {
    if (env->PushLocalFrame(16) < 0) {
        clear_exception(env);
        return false;
    }
    jclass loader_class = env->FindClass("dalvik/system/InMemoryDexClassLoader");
    jclass class_class = env->FindClass("java/lang/Class");
    jobject buffer = env->NewDirectByteBuffer(dex.data(), static_cast<jlong>(dex.size()));
    jobject loader = nullptr;
    jmethodID load = nullptr;
    if (loader_class && class_class && buffer) {
        jmethodID create = env->GetMethodID(loader_class, "<init>",
                                            "(Ljava/nio/ByteBuffer;Ljava/lang/ClassLoader;)V");
        jmethodID get_loader = env->GetMethodID(class_class, "getClassLoader", "()Ljava/lang/ClassLoader;");
        load = env->GetMethodID(loader_class, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
        // The loader of framework classes; the wrapper needs no others.
        jobject boot = env->CallObjectMethod(class_class, get_loader);
        loader = env->NewObject(loader_class, create, buffer, boot);
    }
    if (loader && !env->ExceptionCheck()) {
        const JNINativeMethod wrapper_natives[] = {
            {"serviceKind", "(Ljava/lang/String;Ljava/lang/String;)I", reinterpret_cast<void *>(service_kind_of)},
            {"isHiddenService", "(Ljava/lang/String;Ljava/lang/String;)Z", reinterpret_cast<void *>(is_hidden_service)},
            {"isOrdinaryApp", "(I)Z", reinterpret_cast<void *>(is_ordinary_app)},
            {"filter", "(IILandroid/os/Parcel;Landroid/os/Parcel;IZ)Z", reinterpret_cast<void *>(filter)},
            {"restoreNames", "(Landroid/os/Parcel;Landroid/os/Parcel;Landroid/os/Parcel;)V",
             reinterpret_cast<void *>(restore_names)},
            {"placeholderFor", "(Ljava/lang/String;)Ljava/lang/String;", reinterpret_cast<void *>(placeholder_for)},
            {"createOutputFilter", "()J", reinterpret_cast<void *>(create_output_filter)},
            {"filterOutput", "(JLjava/lang/String;)Ljava/lang/String;", reinterpret_cast<void *>(filter_output)},
            {"destroyOutputFilter", "(J)V", reinterpret_cast<void *>(destroy_output_filter)},
        };
        const JNINativeMethod intent_natives[] = {
            {"isHiddenTarget", "(Ljava/lang/String;)Z", reinterpret_cast<void *>(matches<hide_package_query>)},
            {"isHiddenAction", "(Ljava/lang/String;)Z", reinterpret_cast<void *>(matches<hide_action>)},
            {"isHiddenAuthority", "(Ljava/lang/String;)Z", reinterpret_cast<void *>(matches<hide_unused_authority>)},
        };
        jclass wrapper = load_class(env, loader, load, kWrapperClass, wrapper_natives, std::size(wrapper_natives));
        jclass intents = wrapper ? load_class(env, loader, load, kIntentClass, intent_natives, std::size(intent_natives))
                                 : nullptr;
        if (intents) {
            g_change_registration = env->GetStaticMethodID(wrapper, "changeRegistration",
                                                           "(Landroid/os/Parcel;I)Landroid/os/Parcel;");
            g_wrapper_of = env->GetStaticMethodID(
                wrapper, "wrapperOf", "(Landroid/os/IBinder;)Lcom/lineage_hide/module/FilteredService;");
            g_service = env->GetFieldID(wrapper, "service", "Landroid/os/Binder;");
            g_forward = env->GetMethodID(wrapper, "forward", "(ILandroid/os/Parcel;Landroid/os/Parcel;I)Z");
            g_is_installed = env->GetStaticMethodID(wrapper, "isInstalled", "(Ljava/lang/String;)Z");
            jclass binder = env->FindClass("android/os/Binder");
            if (!env->ExceptionCheck()) {
                g_binder = static_cast<jclass>(env->NewGlobalRef(binder));
                g_wrapper = static_cast<jclass>(env->NewGlobalRef(wrapper));
            }
        }
    }
    clear_exception(env);
    env->PopLocalFrame(nullptr);
    return g_wrapper != nullptr;
}
} // namespace

bool install_server_filter(JNIEnv *env, zygisk::Api *api, int dex_fd, int visible_uids_fd) {
    g_dex = read_all(dex_fd, kMaxDexSize);
    for (const std::string &line : read_list(visible_uids_fd)) {
        g_visible_app_ids.push_back(std::atoi(line.c_str()));
    }
    std::sort(g_visible_app_ids.begin(), g_visible_app_ids.end());
    // Without the list, the ROM's own apps would be filtered.
    if (g_dex.empty() || g_visible_app_ids.empty()) return false;
    // Some implementations of Zygisk can also be started when the system is
    // running.  Its services have been registered long ago, then.
    if (getuid() != 0) return false;

    const int companion = api->connectCompanion();
    if (companion < 0) return false;
    // Nothing that could fail may come before this.
    bool installed = false;
    if (start_guard::request_start(companion)) {
        installed = install_server_hook(env, api);
        start_guard::report(companion, installed);
    }
    close(companion);
    return installed;
}

void prepare_server_filter(JNIEnv *env) {
    if (env->GetJavaVM(&g_vm) == JNI_OK && load_wrapper(env, g_dex)) {
        set_installed_check(is_installed);
        prepare_server_hook(env, {change_registration, wrapper_of, service_of, forward});
    }
}

namespace {
// Each start of Android sets the property again, if only to the same value.
std::uint32_t boot_completed_serial() {
    std::uint32_t serial = 0;
    if (const prop_info *info = __system_property_find("sys.boot_completed")) {
        __system_property_read_callback(
            info, [](void *cookie, const char *, const char *, std::uint32_t current) {
                *static_cast<std::uint32_t *>(cookie) = current;
            }, &serial);
    }
    return serial;
}

bool property_is_set(const char *name, std::string_view value = {}) {
    char current[PROP_VALUE_MAX] = {};
    const int length = __system_property_get(name, current);
    return length > 0 && (value.empty() || value == current);
}

// Without a log there is no telling, so the answer is yes.
bool system_server_crashed(int pid) {
    std::FILE *log = popen("exec /system/bin/logcat -d -v brief -b crash,system 2>/dev/null", "re");
    if (!log) return true;
    bool crashed = false, empty = true;
    char *line = nullptr;
    std::size_t capacity = 0;
    for (ssize_t length; (length = getline(&line, &capacity, log)) >= 0;) {
        empty = false;
        crashed = crashed || start_guard::reports_crash({line, static_cast<std::size_t>(length)}, pid);
    }
    std::free(line);
    return pclose(log) != 0 || empty || crashed;
}

// There is one system_server at a time.
std::atomic<std::uint32_t> g_previous_serial;
} // namespace

void serve_start_request(int client_fd, int pid, const char *state_path) {
    g_previous_serial = boot_completed_serial();
    std::string boot = read_all(open("/proc/sys/kernel/random/boot_id", O_RDONLY | O_CLOEXEC), 64);
    while (!boot.empty() && boot.back() == '\n') boot.pop_back();
    const auto uptime = [] {
        timespec now{};
        clock_gettime(CLOCK_BOOTTIME, &now);
        return static_cast<long>(now.tv_sec);
    };
    const auto booted = [] {
        return boot_completed_serial() != g_previous_serial && property_is_set("sys.boot_completed", "1");
    };
    const auto in_use = [] { return property_is_set("sys.user.0.ce_available", "true"); };
    const auto shutting_down = [] {
        return property_is_set("sys.shutdown.requested") || property_is_set("sys.powerctl");
    };
    start_guard::supervise(client_fd, pid, state_path, {boot, uptime, booted, in_use, shutting_down, 2000, 180, system_server_crashed});
}
