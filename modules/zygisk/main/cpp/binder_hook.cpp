#include "binder_hook.h"
#include "broadcast_filter.h"
#include "feature_filter.h"
#include "log.h"
#include "package_filter.h"
#include "parcel_codec.h"
#include "rom_packages.h"
#include "service_cache.h"
#include "service_filter.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <optional>
#include <pthread.h>
#include <string>
#include <string_view>
#include <unistd.h>

#ifndef TF_ONE_WAY
#define TF_ONE_WAY 0x01
#endif

// Upper bound for the parcels we inspect: that of a Binder transaction.
#define MAX_PARCEL_SIZE (1024 * 1024)

namespace {
// Performs a transaction without any filtering.
Transact g_transact = nullptr;
bool g_jni_hook_installed = false;
// Whether this process also has to filter what system_server says.
bool g_filter_system_services = true;

// system_server only.
Transact g_proxy_transact = nullptr;
void (*g_write_binder)(JNIEnv *env, jclass clazz, jlong parcel, jobject binder) = nullptr;
jobject (*g_read_binder)(JNIEnv *env, jclass clazz, jlong parcel) = nullptr;
jobject (*g_wait_for_service)(JNIEnv *env, jclass clazz, jstring name) = nullptr;
ServerCallbacks g_server;
jint g_add_service_code = 0;

constexpr const char *kIServiceManager = "android.os.IServiceManager";
constexpr const char *kIPackageManager = "android.content.pm.IPackageManager";
constexpr const char *kIPermissionManager = "android.permission.IPermissionManager";
constexpr const char *kIActivityManager = "android.app.IActivityManager";
constexpr const char *kIPackageManagerNative = "android.content.pm.IPackageManagerNative";
constexpr const char *kIActivityTaskManager = "android.app.IActivityTaskManager";
constexpr const char *kIDeviceIdleController = "android.os.IDeviceIdleController";
constexpr const char *kIUsageStatsManager = "android.app.usage.IUsageStatsManager";
constexpr const char *kIAppOpsService = "com.android.internal.app.IAppOpsService";
constexpr const char *kIDomainVerificationManager =
    "android.content.pm.verify.domain.IDomainVerificationManager";
constexpr const char *kILocaleManager = "android.app.ILocaleManager";
constexpr const char *kITextServicesManager =
    "com.android.internal.textservice.ITextServicesManager";
constexpr const char *kIBackupManager = "android.app.backup.IBackupManager";
constexpr const char *kIWebViewUpdateService = "android.webkit.IWebViewUpdateService";
constexpr const char *kILauncherApps = "android.content.pm.ILauncherApps";
constexpr const char *kIAppWidgetService = "com.android.internal.appwidget.IAppWidgetService";
constexpr const char *kIInputMethodManager = "com.android.internal.view.IInputMethodManager";
constexpr const char *kIAccessibilityManager = "android.view.accessibility.IAccessibilityManager";

using package_filter::Reply;

using NamePredicate = parcel_codec::NamePredicate;
using ReplyFilter = std::optional<parcel_codec::Bytes> (*)(const parcel_codec::Bytes &,
                                                           NamePredicate);

// What to do with a transaction.  Codes are resolved from the framework's own
// TRANSACTION_* constants; a rule whose constant is missing stays at code 0
// and never matches.
enum class Action {
    kRewriteName,    // the first argument is a String16 name
    kScanRequest,    // the name is a string somewhere near the start
    kRewriteIntent,  // likewise; RequestIntents.java does it in system_server
    kFilterReply,    // the reply enumerates names
    kFilterObjects,  // the reply carries package data, see package_filter.h
    kProviderLookup, // like kScanRequest once access has been denied
};

struct Rule {
    const char *descriptor;
    const char *transaction;
    Action action;
    NamePredicate hide;
    // Service lookups made by the framework itself keep the real service;
    // only lookups that originate from application code are rewritten.
    bool app_caller_only;
    ReplyFilter filter;
    jint code;
    Reply objects = Reply::kNone;
};

constexpr Rule object_rule(const char *descriptor, const char *transaction, Reply objects) {
    return {descriptor, transaction, Action::kFilterObjects, nullptr, false, nullptr, 0, objects};
}

std::array g_rules = {
    Rule{kIServiceManager, "getService", Action::kRewriteName, hide_service, true, nullptr, 0},
    Rule{kIServiceManager, "checkService", Action::kRewriteName, hide_service, true, nullptr, 0},
    Rule{kIServiceManager, "getService2", Action::kRewriteName, hide_service, true, nullptr, 0},
    Rule{kIServiceManager, "checkService2", Action::kRewriteName, hide_service, true, nullptr, 0},
    Rule{kIServiceManager, "listServices", Action::kFilterReply, hide_service, false,
         parcel_codec::filter_service_list, 0},
    Rule{kIServiceManager, "getServiceDebugInfo", Action::kFilterReply, hide_service, false,
         parcel_codec::filter_service_debug_info, 0},
    Rule{kIPackageManager, "hasSystemFeature", Action::kRewriteName, hide_feature, false, nullptr,
         0},
    Rule{kIPackageManager, "getSystemAvailableFeatures", Action::kFilterReply, hide_feature, false,
         parcel_codec::filter_feature_list, 0},
    Rule{kIPackageManager, "resolveContentProvider", Action::kRewriteName, hide_authority, false,
         nullptr, 0},
    Rule{kIPermissionManager, "getPermissionInfo", Action::kRewriteName, hide_rom_permission, false,
         nullptr, 0},
    Rule{kIActivityManager, "broadcastIntent", Action::kRewriteIntent, hide_broadcast_action, false,
         nullptr, 0},
    Rule{kIActivityManager, "broadcastIntentWithFeature", Action::kRewriteIntent,
         hide_broadcast_action, false, nullptr, 0},
    Rule{kIActivityManager, "getContentProvider", Action::kProviderLookup, hide_rom_authority, false,
         nullptr, 0},
    object_rule(kIPackageManager, "getPackageInfo", Reply::kPackageInfo),
    object_rule(kIPackageManager, "getPackageInfoVersioned", Reply::kPackageInfo),
    object_rule(kIPackageManager, "getApplicationInfo", Reply::kApplicationInfo),
    object_rule(kIPackageManager, "getActivityInfo", Reply::kActivityInfo),
    object_rule(kIPackageManager, "getReceiverInfo", Reply::kActivityInfo),
    object_rule(kIPackageManager, "getServiceInfo", Reply::kServiceInfo),
    object_rule(kIPackageManager, "getProviderInfo", Reply::kProviderInfo),
    object_rule(kIPackageManager, "resolveIntent", Reply::kResolveActivity),
    object_rule(kIPackageManager, "resolveService", Reply::kResolveInfo),
    object_rule(kIPackageManager, "findPersistentPreferredActivity", Reply::kResolveInfo),
    object_rule(kIPackageManager, "getLastChosenActivity", Reply::kResolveInfo),
    object_rule(kIPackageManager, "getInstalledPackages", Reply::kSlice),
    object_rule(kIPackageManager, "getInstalledApplications", Reply::kSlice),
    object_rule(kIPackageManager, "getPersistentApplications", Reply::kSlice),
    object_rule(kIPackageManager, "getPackagesHoldingPermissions", Reply::kSlice),
    object_rule(kIPackageManager, "queryIntentActivities", Reply::kActivities),
    object_rule(kIPackageManager, "queryIntentActivityOptions", Reply::kActivities),
    object_rule(kIPackageManager, "queryIntentReceivers", Reply::kSlice),
    object_rule(kIPackageManager, "queryIntentServices", Reply::kSlice),
    object_rule(kIPackageManager, "queryIntentContentProviders", Reply::kSlice),
    object_rule(kIPackageManager, "queryContentProviders", Reply::kSlice),
    object_rule(kIPackageManager, "queryInstrumentationAsUser", Reply::kSlice),
    object_rule(kIPackageManager, "getSharedLibraries", Reply::kSlice),
    object_rule(kIPackageManager, "getDeclaredSharedLibraries", Reply::kSlice),
    object_rule(kIPackageManager, "queryProperty", Reply::kSlice),
    object_rule(kIPackageManager, "getAllPackages", Reply::kStringList),
    object_rule(kIPackageManager, "getInitialNonStoppedSystemPackages", Reply::kStringList),
    object_rule(kIPackageManager, "getPackagesForUid", Reply::kStringArrayOrNull),
    object_rule(kIPackageManager, "getAppOpPermissionPackages", Reply::kStringArray),
    object_rule(kIPackageManager, "getNamesForUids", Reply::kStringPositions),
    object_rule(kIPackageManager, "getNameForUid", Reply::kString),
    object_rule(kIPackageManager, "getSetupWizardPackageName", Reply::kString),
    object_rule(kIPackageManager, "getHomeActivities", Reply::kHomeActivities),
    object_rule(kIPackageManager, "getPreferredActivities", Reply::kPreferredActivities),
    object_rule(kILauncherApps, "getLauncherActivities", Reply::kSlice),
    object_rule(kILauncherApps, "resolveLauncherActivityInternal", Reply::kLauncherActivity),
    object_rule(kILauncherApps, "getApplicationInfo", Reply::kApplicationInfo),
    object_rule(kILauncherApps, "getShortcutConfigActivities", Reply::kSlice),
    object_rule(kILauncherApps, "getPreInstalledSystemPackages", Reply::kStringList),
    object_rule(kIPermissionManager, "queryPermissionsByGroup", Reply::kSlice),
    object_rule(kIAppWidgetService, "getInstalledProvidersForProfile", Reply::kSlice),
    object_rule(kIInputMethodManager, "getInputMethodList", Reply::kInputMethods),
    object_rule(kIInputMethodManager, "getEnabledInputMethodList", Reply::kInputMethods),
    object_rule(kIAccessibilityManager, "getInstalledAccessibilityServiceList", Reply::kSlice),
    object_rule(kIDeviceIdleController, "getSystemPowerWhitelistExceptIdle", Reply::kStringArray),
    object_rule(kIDeviceIdleController, "getSystemPowerWhitelist", Reply::kStringArray),
    object_rule(kIDeviceIdleController, "getFullPowerWhitelistExceptIdle", Reply::kStringArray),
    object_rule(kIDeviceIdleController, "getFullPowerWhitelist", Reply::kStringArray),
    object_rule(kIDeviceIdleController, "getUserPowerWhitelist", Reply::kStringArray),
    object_rule(kIDeviceIdleController, "getRemovedSystemPowerWhitelistApps", Reply::kStringArray),
    object_rule(kIPackageManager, "getChangedPackages", Reply::kChangedPackages),
    object_rule(kIPackageManagerNative, "getPackageInfoWithSigningInfo", Reply::kNativePackage),
    object_rule(kIPackageManagerNative, "getPackageInfoWithSigningInfoForUid",
                Reply::kNativePackages),
    object_rule(kIPackageManagerNative, "getNamesForUids", Reply::kStringPositions),
    object_rule(kITextServicesManager, "getCurrentSpellChecker", Reply::kSpellChecker),
    object_rule(kITextServicesManager, "getEnabledSpellCheckers", Reply::kSpellCheckers),
    object_rule(kIInputMethodManager, "getInputMethodListLegacy", Reply::kInputMethodList),
    object_rule(kIInputMethodManager, "getEnabledInputMethodListLegacy", Reply::kInputMethodList),
    object_rule(kIUsageStatsManager, "queryUsageStats", Reply::kSlice),
    object_rule(kIUsageStatsManager, "getAppStandbyBuckets", Reply::kSlice),
    object_rule(kIUsageStatsManager, "queryEvents", Reply::kUsageEvents),
    object_rule(kIUsageStatsManager, "queryEventsWithFilter", Reply::kUsageEvents),
    object_rule(kIUsageStatsManager, "queryEventsForUser", Reply::kUsageEvents),
    object_rule(kIBackupManager, "getTransportWhitelist", Reply::kComponentStrings),
    object_rule(kIWebViewUpdateService, "waitForAndGetProvider", Reply::kWebViewProvider),
    object_rule(kIWebViewUpdateService, "getCurrentWebViewPackage", Reply::kPackageInfo),
    Rule{kIActivityManager, "bindService", Action::kRewriteIntent, hide_package_query, false, nullptr, 0},
    Rule{kIActivityManager, "bindServiceInstance", Action::kRewriteIntent, hide_package_query, false, nullptr, 0},
    Rule{kIActivityManager, "startService", Action::kRewriteIntent, hide_package_query, false, nullptr, 0},
    Rule{kIActivityManager, "peekService", Action::kRewriteIntent, hide_package_query, false, nullptr, 0},
    Rule{kIActivityManager, "grantUriPermission", Action::kScanRequest, hide_package_query, false, nullptr, 0},
    Rule{kIActivityTaskManager, "getPackageScreenCompatMode", Action::kRewriteName, hide_package, false, nullptr, 0},
    Rule{kIActivityTaskManager, "startActivity", Action::kRewriteIntent, hide_package_query, false, nullptr, 0},
    Rule{kIActivityTaskManager, "startActivities", Action::kRewriteIntent, hide_package_query, false, nullptr, 0},
};

struct ParcelMethods {
    jclass cls = nullptr;
    jmethodID data_size = nullptr;
    jmethodID data_position = nullptr;
    jmethodID set_data_position = nullptr;
    jmethodID read_string = nullptr;
    jmethodID write_string = nullptr;
    jmethodID read_string8 = nullptr;
    jmethodID write_string8 = nullptr;
    jmethodID read_int = nullptr;
    jmethodID obtain = nullptr;
    jmethodID append_from = nullptr;
    jmethodID recycle = nullptr;
    jmethodID marshall = nullptr;
    jmethodID unmarshall = nullptr;
    jmethodID write_token = nullptr;
    jmethodID write_int = nullptr;
    jmethodID write_long = nullptr;
    jmethodID set_data_size = nullptr;
};

struct CallerMethods {
    jclass thread_class = nullptr;
    jclass class_class = nullptr;
    jclass class_not_found = nullptr;
    jmethodID current_thread = nullptr;
    jmethodID get_stack_trace = nullptr;
    jmethodID get_class_name = nullptr;
    jmethodID for_name = nullptr;
};

CallerMethods g_caller_methods;
bool g_caller_methods_ready = false;

ParcelMethods g_parcel_methods;
pthread_mutex_t g_parcel_mutex = PTHREAD_MUTEX_INITIALIZER;
std::atomic<bool> g_parcel_methods_ready{false};

void clear_jni_exception(JNIEnv *env) {
    if (env && env->ExceptionCheck()) env->ExceptionClear();
}

jint read_transaction_field(JNIEnv *env, jclass stub, const char *name) {
    if (!env || !stub || !name) return 0;
    const jfieldID field = env->GetStaticFieldID(stub, name, "I");
    if (!field || env->ExceptionCheck()) {
        clear_jni_exception(env);
        return 0;
    }
    const jint value = env->GetStaticIntField(stub, field);
    if (env->ExceptionCheck()) {
        clear_jni_exception(env);
        return 0;
    }
    return value > 0 ? value : 0;
}

jint transaction_code(JNIEnv *env, const char *descriptor, const char *transaction) {
    std::string name = std::string(descriptor) + "$Stub";
    for (char &c : name) {
        if (c == '.') c = '/';
    }
    jclass stub = env->FindClass(name.c_str());
    clear_jni_exception(env);
    if (!stub) return 0;
    const jint code = read_transaction_field(env, stub, (std::string("TRANSACTION_") + transaction).c_str());
    env->DeleteLocalRef(stub);
    return code;
}

void init_transactions(JNIEnv *env) {
    const char *resolved_descriptor = nullptr;
    jclass stub = nullptr;
    int resolved = 0;
    for (Rule &rule : g_rules) {
        if (rule.descriptor != resolved_descriptor) {
            if (stub) env->DeleteLocalRef(stub);
            std::string name = std::string(rule.descriptor) + "$Stub";
            for (char &c : name) {
                if (c == '.') c = '/';
            }
            stub = env->FindClass(name.c_str());
            clear_jni_exception(env);
            resolved_descriptor = rule.descriptor;
        }
        const std::string field = std::string("TRANSACTION_") + rule.transaction;
        rule.code = stub ? read_transaction_field(env, stub, field.c_str()) : 0;
        if (rule.code > 0) {
            ++resolved;
        } else {
            log_info("no transaction %s.%s", rule.descriptor, rule.transaction);
        }
    }
    if (stub) env->DeleteLocalRef(stub);
    log_info("binder transactions resolved: %d/%d", resolved, static_cast<int>(g_rules.size()));
}

bool init_parcel_methods(JNIEnv *env) {
    if (!env) return false;
    if (g_parcel_methods_ready.load(std::memory_order_acquire)) return true;

    pthread_mutex_lock(&g_parcel_mutex);
    if (g_parcel_methods_ready.load(std::memory_order_relaxed)) {
        pthread_mutex_unlock(&g_parcel_mutex);
        return true;
    }

    jclass local = env->FindClass("android/os/Parcel");
    if (!local) {
        clear_jni_exception(env);
        pthread_mutex_unlock(&g_parcel_mutex);
        return false;
    }

    ParcelMethods methods;
    methods.cls = static_cast<jclass>(env->NewGlobalRef(local));
    env->DeleteLocalRef(local);
    if (!methods.cls) {
        clear_jni_exception(env);
        pthread_mutex_unlock(&g_parcel_mutex);
        return false;
    }

    const auto find_method = [&](const char *name, const char *signature) -> jmethodID {
        if (env->ExceptionCheck()) return nullptr;
        return env->GetMethodID(methods.cls, name, signature);
    };
    methods.data_size = find_method("dataSize", "()I");
    methods.data_position = find_method("dataPosition", "()I");
    methods.set_data_position = find_method("setDataPosition", "(I)V");
    methods.read_string = find_method("readString", "()Ljava/lang/String;");
    methods.write_string = find_method("writeString", "(Ljava/lang/String;)V");
    methods.read_int = find_method("readInt", "()I");
    if (env->ExceptionCheck() || !methods.data_size || !methods.data_position ||
        !methods.set_data_position || !methods.read_string || !methods.write_string ||
        !methods.read_int) {
        clear_jni_exception(env);
        env->DeleteGlobalRef(methods.cls);
        pthread_mutex_unlock(&g_parcel_mutex);
        return false;
    }

    // Intent actions moved from writeString (UTF-16) to writeString8 (UTF-8);
    // both accessors are optional so older releases still get the UTF-16 path.
    methods.read_string8 = find_method("readString8", "()Ljava/lang/String;");
    if (env->ExceptionCheck() || !methods.read_string8) {
        clear_jni_exception(env);
        methods.read_string8 = nullptr;
    }
    if (methods.read_string8) {
        methods.write_string8 = find_method("writeString8", "(Ljava/lang/String;)V");
    }
    if (env->ExceptionCheck() || !methods.write_string8) {
        clear_jni_exception(env);
        methods.read_string8 = nullptr;
        methods.write_string8 = nullptr;
    }

    methods.obtain = env->GetStaticMethodID(methods.cls, "obtain", "()Landroid/os/Parcel;");
    if (!env->ExceptionCheck() && methods.obtain) {
        methods.append_from = find_method("appendFrom", "(Landroid/os/Parcel;II)V");
        methods.recycle = find_method("recycle", "()V");
    }
    if (env->ExceptionCheck()) {
        clear_jni_exception(env);
        methods.obtain = nullptr;
        methods.append_from = nullptr;
        methods.recycle = nullptr;
    }

    methods.marshall = find_method("marshall", "()[B");
    methods.unmarshall = find_method("unmarshall", "([BII)V");
    if (env->ExceptionCheck() || !methods.marshall || !methods.unmarshall) {
        clear_jni_exception(env);
        methods.marshall = nullptr;
        methods.unmarshall = nullptr;
    }

    methods.write_token = find_method("writeInterfaceToken", "(Ljava/lang/String;)V");
    methods.write_int = find_method("writeInt", "(I)V");
    methods.write_long = find_method("writeLong", "(J)V");
    methods.set_data_size = find_method("setDataSize", "(I)V");
    clear_jni_exception(env);

    g_parcel_methods = methods;
    g_parcel_methods_ready.store(true, std::memory_order_release);
    pthread_mutex_unlock(&g_parcel_mutex);
    return true;
}

std::string jstring_ascii(JNIEnv *env, jstring value) {
    if (!env || !value) return {};
    const jsize length = env->GetStringLength(value);
    if (env->ExceptionCheck() || length <= 0 || length > 512) return {};
    const jchar *chars = env->GetStringChars(value, nullptr);
    if (!chars) return {};
    try {
        std::string out;
        out.reserve(static_cast<size_t>(length));
        for (jsize i = 0; i < length; ++i) {
            const jchar c = chars[i];
            out.push_back(c <= 0x7f ? static_cast<char>(c) : '?');
        }
        env->ReleaseStringChars(value, chars);
        return out;
    } catch (...) {
        env->ReleaseStringChars(value, chars);
        return {};
    }
}

jstring replacement_for(JNIEnv *env, jstring value) {
    if (!env || !value) return nullptr;
    const jsize length = env->GetStringLength(value);
    if (env->ExceptionCheck() || length <= 0 || length > 512) return nullptr;
    try {
        std::u16string replacement(static_cast<size_t>(length), u'_');
        return env->NewString(reinterpret_cast<const jchar *>(replacement.data()), length);
    } catch (...) {
        return nullptr;
    }
}

// Measures where writeInterfaceToken() puts the interface descriptor on this
// release by writing one and looking for it.  Returns -1 if that fails.
jint measure_token_offset(JNIEnv *env) {
    if (!g_parcel_methods.obtain || !g_parcel_methods.recycle || !g_parcel_methods.marshall) return -1;
    if (env->PushLocalFrame(8) < 0) {
        clear_jni_exception(env);
        return -1;
    }
    jint result = -1;
    constexpr char kProbe[] = "lh";
    const jmethodID write_token =
        env->GetMethodID(g_parcel_methods.cls, "writeInterfaceToken", "(Ljava/lang/String;)V");
    jstring probe = !env->ExceptionCheck() ? env->NewStringUTF(kProbe) : nullptr;
    jobject parcel = probe && !env->ExceptionCheck()
                         ? env->CallStaticObjectMethod(g_parcel_methods.cls, g_parcel_methods.obtain)
                         : nullptr;
    if (parcel && !env->ExceptionCheck()) {
        env->CallVoidMethod(parcel, write_token, probe);
        auto raw = !env->ExceptionCheck() ? static_cast<jbyteArray>(env->CallObjectMethod(
                                                parcel, g_parcel_methods.marshall))
                                          : nullptr;
        if (raw && !env->ExceptionCheck()) {
            // int length, two UTF-16 units, terminator and padding.
            constexpr std::uint8_t kEncoded[] = {2, 0, 0, 0, 'l', 0, 'h', 0, 0, 0, 0, 0};
            const jsize length = env->GetArrayLength(raw);
            const jsize offset = length - static_cast<jsize>(sizeof(kEncoded));
            std::uint8_t tail[sizeof(kEncoded)] = {};
            if (offset >= 0 && offset <= 64) {
                env->GetByteArrayRegion(raw, offset, sizeof(tail), reinterpret_cast<jbyte *>(tail));
                if (std::memcmp(tail, kEncoded, sizeof(tail)) == 0) result = offset;
            }
        }
        clear_jni_exception(env);
        env->CallVoidMethod(parcel, g_parcel_methods.recycle);
    }
    clear_jni_exception(env);
    env->PopLocalFrame(nullptr);
    return result;
}

// Measured at the first transaction and never during the setup:
// writeInterfaceToken() opens /dev/binder.  Before the process is specialized
// that happens in zygote's SELinux domain, and the kernel then refuses every
// transaction of the app; system_server loses the descriptor altogether.
jint token_offset(JNIEnv *env) {
    static const jint offset = measure_token_offset(env);
    return offset;
}

jint interface_name_position(JNIEnv *env, jobject parcel, const char *descriptor) {
    if (!env || !parcel || !descriptor) return -1;
    const jint original_position = env->CallIntMethod(parcel, g_parcel_methods.data_position);
    if (env->ExceptionCheck() || original_position < 0) {
        clear_jni_exception(env);
        return -1;
    }
    const jint size = env->CallIntMethod(parcel, g_parcel_methods.data_size);
    if (env->ExceptionCheck()) {
        clear_jni_exception(env);
        return -1;
    }
    // writeInterfaceToken prepends a kernel request header.  Its size changed
    // across releases: one int (O/P), two ints (Q), three ints (R), and four
    // ints on newer builds.  RPC parcels have no header and use offset zero.
    // The offset is measured once; common transaction codes are shared by many
    // interfaces, so a mismatch must stay cheap.
    constexpr std::array<jint, 5> kCandidateOffsets = {0, 4, 8, 12, 16};
    const std::array<jint, 1> measured_offset = {token_offset(env)};
    const bool measured = measured_offset[0] >= 0;
    const jint *offsets = measured ? measured_offset.data() : kCandidateOffsets.data();
    const std::size_t offset_count = measured ? measured_offset.size() : kCandidateOffsets.size();
    const jint descriptor_length = static_cast<jint>(std::strlen(descriptor));
    const jint descriptor_bytes = 4 + ((2 * (descriptor_length + 1) + 3) & ~3);
    for (std::size_t index = 0; index < offset_count; ++index) {
        const jint offset = offsets[index];
        if (offset > size - descriptor_bytes) continue;
        env->CallVoidMethod(parcel, g_parcel_methods.set_data_position, offset);
        if (env->ExceptionCheck()) {
            clear_jni_exception(env);
            break;
        }
        const jint length = env->CallIntMethod(parcel, g_parcel_methods.read_int);
        if (env->ExceptionCheck()) {
            clear_jni_exception(env);
            continue;
        }
        if (length != descriptor_length) continue;
        env->CallVoidMethod(parcel, g_parcel_methods.set_data_position, offset);
        if (env->ExceptionCheck()) {
            clear_jni_exception(env);
            break;
        }
        jstring token = static_cast<jstring>(env->CallObjectMethod(parcel, g_parcel_methods.read_string));
        if (env->ExceptionCheck()) {
            if (token) env->DeleteLocalRef(token);
            clear_jni_exception(env);
            continue;
        }
        const std::string value = jstring_ascii(env, token);
        if (token) env->DeleteLocalRef(token);
        if (env->ExceptionCheck()) {
            clear_jni_exception(env);
            break;
        }
        if (value == descriptor) {
            const jint name_position = env->CallIntMethod(parcel, g_parcel_methods.data_position);
            const bool valid = !env->ExceptionCheck() && name_position >= 0 && name_position <= size;
            clear_jni_exception(env);
            env->CallVoidMethod(parcel, g_parcel_methods.set_data_position, original_position);
            const bool restored = !env->ExceptionCheck();
            clear_jni_exception(env);
            return valid && restored ? name_position : -1;
        }
    }
    env->CallVoidMethod(parcel, g_parcel_methods.set_data_position, original_position);
    clear_jni_exception(env);
    return -1;
}

bool init_caller_methods(JNIEnv *env) {
    if (g_caller_methods_ready) return true;
    if (!env || env->ExceptionCheck()) return false;
    if (env->PushLocalFrame(8) < 0) {
        clear_jni_exception(env);
        return false;
    }
    CallerMethods methods;
    jclass thread = env->FindClass("java/lang/Thread");
    jclass element = !env->ExceptionCheck() ? env->FindClass("java/lang/StackTraceElement") : nullptr;
    jclass class_class = !env->ExceptionCheck() ? env->FindClass("java/lang/Class") : nullptr;
    jclass class_not_found = !env->ExceptionCheck() ? env->FindClass("java/lang/ClassNotFoundException") : nullptr;
    if (thread && element && class_class && class_not_found && !env->ExceptionCheck()) {
        methods.current_thread = env->GetStaticMethodID(thread, "currentThread", "()Ljava/lang/Thread;");
        if (!env->ExceptionCheck()) {
            methods.get_stack_trace = env->GetMethodID(thread, "getStackTrace", "()[Ljava/lang/StackTraceElement;");
        }
        if (!env->ExceptionCheck()) {
            methods.get_class_name = env->GetMethodID(element, "getClassName", "()Ljava/lang/String;");
        }
        if (!env->ExceptionCheck()) {
            methods.for_name = env->GetStaticMethodID(class_class, "forName",
                                                     "(Ljava/lang/String;ZLjava/lang/ClassLoader;)Ljava/lang/Class;");
        }
        if (!env->ExceptionCheck()) methods.thread_class = static_cast<jclass>(env->NewGlobalRef(thread));
        if (!env->ExceptionCheck()) methods.class_class = static_cast<jclass>(env->NewGlobalRef(class_class));
        if (!env->ExceptionCheck()) methods.class_not_found = static_cast<jclass>(env->NewGlobalRef(class_not_found));
    }
    const bool ready = !env->ExceptionCheck() && methods.current_thread && methods.get_stack_trace &&
                       methods.get_class_name && methods.for_name && methods.thread_class &&
                       methods.class_class && methods.class_not_found;
    clear_jni_exception(env);
    env->PopLocalFrame(nullptr);
    if (!ready) {
        if (methods.thread_class) env->DeleteGlobalRef(methods.thread_class);
        if (methods.class_class) env->DeleteGlobalRef(methods.class_class);
        if (methods.class_not_found) env->DeleteGlobalRef(methods.class_not_found);
        return false;
    }
    g_caller_methods = methods;
    g_caller_methods_ready = true;
    return true;
}

bool is_app_service_caller(JNIEnv *env) {
    if (!g_caller_methods_ready || !env || env->ExceptionCheck()) return false;
    if (env->PushLocalFrame(8) < 0) {
        clear_jni_exception(env);
        return false;
    }
    bool app_caller = false;
    jobject thread = env->CallStaticObjectMethod(g_caller_methods.thread_class, g_caller_methods.current_thread);
    auto stack = thread && !env->ExceptionCheck()
                     ? static_cast<jobjectArray>(env->CallObjectMethod(thread, g_caller_methods.get_stack_trace))
                     : nullptr;
    const jsize count = stack && !env->ExceptionCheck() ? env->GetArrayLength(stack) : 0;
    for (jsize index = 0; !env->ExceptionCheck() && index < count && index < 96; ++index) {
        jobject element = env->GetObjectArrayElement(stack, index);
        auto name = element && !env->ExceptionCheck()
                        ? static_cast<jstring>(env->CallObjectMethod(element, g_caller_methods.get_class_name))
                        : nullptr;
        const std::string class_name = !env->ExceptionCheck() ? jstring_ascii(env, name) : std::string();
        if (env->ExceptionCheck() || class_name.empty()) break;
        constexpr const char *kPlumbing[] = {
            "android.os.BinderProxy", "android.os.ServiceManager", "android.os.IServiceManager$",
            "java.lang.Thread", "java.lang.reflect.", "java.lang.invoke.", "jdk.internal.reflect.",
            "sun.reflect.", "libcore.reflect.", "dalvik.system.VMStack",
        };
        bool plumbing = false;
        for (const char *prefix : kPlumbing) {
            if (class_name.starts_with(prefix)) {
                plumbing = true;
                break;
            }
        }
        if (plumbing) {
            if (name) env->DeleteLocalRef(name);
            if (element) env->DeleteLocalRef(element);
            continue;
        }
        constexpr const char *kSystemPrefixes[] = {
            "android.", "com.android.", "java.", "javax.", "jdk.", "sun.", "libcore.",
            "dalvik.", "lineageos.", "org.lineageos.", "com.lineageos.",
        };
        bool framework = false;
        for (const char *prefix : kSystemPrefixes) {
            if (class_name.starts_with(prefix)) {
                framework = true;
                break;
            }
        }
        if (!framework) {
            jobject boot_class = env->CallStaticObjectMethod(g_caller_methods.class_class,
                                                            g_caller_methods.for_name, name, JNI_FALSE, nullptr);
            if (env->ExceptionCheck()) {
                jthrowable failure = env->ExceptionOccurred();
                env->ExceptionClear();
                app_caller = failure && env->IsInstanceOf(failure, g_caller_methods.class_not_found);
                if (failure) env->DeleteLocalRef(failure);
            }
            if (boot_class) env->DeleteLocalRef(boot_class);
        }
        break;
    }
    clear_jni_exception(env);
    env->PopLocalFrame(nullptr);
    return app_caller;
}

void recycle_request(JNIEnv *env, jobject parcel) {
    if (!parcel) return;
    jthrowable pending = env->ExceptionOccurred();
    if (pending) env->ExceptionClear();
    env->CallVoidMethod(parcel, g_parcel_methods.recycle);
    clear_jni_exception(env);
    env->DeleteLocalRef(parcel);
    if (pending) {
        env->Throw(pending);
        env->DeleteLocalRef(pending);
    }
}

// Builds a length-preserving copy of the request Parcel with the name at
// name_position replaced by underscores when the predicate matches.  Service
// lookups additionally require an application caller so framework/Lineage
// initialization keeps the real service; package feature requests do not.
jobject filtered_name_request(JNIEnv *env, jobject parcel, jint name_position,
                              NamePredicate hide, bool require_app_caller) {
    if (!g_parcel_methods.obtain || !g_parcel_methods.append_from || !g_parcel_methods.recycle ||
        env->ExceptionCheck()) return nullptr;
    if (env->PushLocalFrame(8) < 0) {
        clear_jni_exception(env);
        return nullptr;
    }
    const jint original_position = env->CallIntMethod(parcel, g_parcel_methods.data_position);
    const jint size = !env->ExceptionCheck() ? env->CallIntMethod(parcel, g_parcel_methods.data_size) : -1;
    jstring name = nullptr;
    jint end = -1;
    if (!env->ExceptionCheck() && original_position >= 0 && size <= MAX_PARCEL_SIZE &&
        name_position >= 0 && name_position <= size - 4) {
        env->CallVoidMethod(parcel, g_parcel_methods.set_data_position, name_position);
        if (!env->ExceptionCheck()) {
            name = static_cast<jstring>(env->CallObjectMethod(parcel, g_parcel_methods.read_string));
        }
        if (!env->ExceptionCheck()) end = env->CallIntMethod(parcel, g_parcel_methods.data_position);
    }
    const bool valid = !env->ExceptionCheck() && name && end >= name_position + 4 && end <= size;
    clear_jni_exception(env);
    if (original_position >= 0) env->CallVoidMethod(parcel, g_parcel_methods.set_data_position, original_position);
    const std::string service = valid && !env->ExceptionCheck() ? jstring_ascii(env, name) : std::string();
    jobject copy = nullptr;
    if (!env->ExceptionCheck() && !service.empty() && hide(service) &&
        (!require_app_caller || is_app_service_caller(env))) {
        jstring replacement = replacement_for(env, name);
        if (replacement && !env->ExceptionCheck()) {
            copy = env->CallStaticObjectMethod(g_parcel_methods.cls, g_parcel_methods.obtain);
        }
        if (copy && !env->ExceptionCheck()) env->CallVoidMethod(copy, g_parcel_methods.append_from, parcel, 0, size);
        if (copy && !env->ExceptionCheck()) env->CallVoidMethod(copy, g_parcel_methods.set_data_position, name_position);
        if (copy && !env->ExceptionCheck()) env->CallVoidMethod(copy, g_parcel_methods.write_string, replacement);
        const jint copy_end = copy && !env->ExceptionCheck() ? env->CallIntMethod(copy, g_parcel_methods.data_position) : -1;
        const jint copy_size = copy && !env->ExceptionCheck() ? env->CallIntMethod(copy, g_parcel_methods.data_size) : -1;
        if (copy && !env->ExceptionCheck() && copy_end == end && copy_size == size) {
            env->CallVoidMethod(copy, g_parcel_methods.set_data_position, original_position);
        } else if (copy) {
            clear_jni_exception(env);
            recycle_request(env, copy);
            copy = nullptr;
        }
    }
    if (env->ExceptionCheck()) {
        clear_jni_exception(env);
        if (copy) recycle_request(env, copy);
        copy = nullptr;
    }
    jobject retained = env->PopLocalFrame(copy);
    if (env->ExceptionCheck()) {
        clear_jni_exception(env);
        if (retained) recycle_request(env, retained);
        return nullptr;
    }
    return retained;
}

// Some requests carry the name behind a Binder object and optional strings, so
// its offset is not fixed.  Provider lookups put the authority after the
// calling package.  Broadcasts embed the Intent action, a length-prefixed
// string (UTF-8 on newer releases, UTF-16 before that).
// ActivityManager rejects lineage* protected actions from apps, so scan a
// bounded prefix of a private copy and replace any hidden name with an
// equal-length placeholder; the broadcast is then accepted as an ordinary,
// unprotected one.  The copy is owned by this process, so writing is safe.
constexpr jint kMaxScanBytes = 1024;
constexpr jint kMinScannedNameLength = 10;
constexpr jint kMaxScannedNameLength = 80;

bool scrub_name_at(JNIEnv *env, jobject parcel, jint position, jmethodID read, jmethodID write,
                   NamePredicate hide) {
    env->CallVoidMethod(parcel, g_parcel_methods.set_data_position, position);
    if (env->ExceptionCheck()) {
        clear_jni_exception(env);
        return false;
    }
    auto value = static_cast<jstring>(env->CallObjectMethod(parcel, read));
    if (env->ExceptionCheck()) {
        clear_jni_exception(env);
        if (value) env->DeleteLocalRef(value);
        return false;
    }
    if (!value) return false;
    const std::string name = jstring_ascii(env, value);
    jstring replacement = !name.empty() && hide(name) ? replacement_for(env, value) : nullptr;
    env->DeleteLocalRef(value);
    if (!replacement || env->ExceptionCheck()) {
        if (replacement) env->DeleteLocalRef(replacement);
        clear_jni_exception(env);
        return false;
    }
    env->CallVoidMethod(parcel, g_parcel_methods.set_data_position, position);
    if (!env->ExceptionCheck()) {
        env->CallVoidMethod(parcel, write, replacement);
    }
    env->DeleteLocalRef(replacement);
    if (env->ExceptionCheck()) {
        clear_jni_exception(env);
        return false;
    }
    return true;
}

// Copies the raw bytes of a parcel.  Fails if it carries a Binder object.
bool read_bytes(JNIEnv *env, jobject parcel, std::string &bytes) {
    if (!g_parcel_methods.marshall || env->PushLocalFrame(4) < 0) {
        clear_jni_exception(env);
        return false;
    }
    auto raw = static_cast<jbyteArray>(env->CallObjectMethod(parcel, g_parcel_methods.marshall));
    const bool readable = !env->ExceptionCheck() && raw;
    clear_jni_exception(env);
    if (readable) {
        bytes.resize(static_cast<std::size_t>(env->GetArrayLength(raw)));
        env->GetByteArrayRegion(raw, 0, static_cast<jsize>(bytes.size()),
                                reinterpret_cast<jbyte *>(bytes.data()));
    }
    env->PopLocalFrame(nullptr);
    return readable;
}

// Reads up to limit bytes of a request.  Binder objects in it, which marshall()
// refuses, read as zeros.
bool read_request(JNIEnv *env, jobject parcel, std::string &bytes, jint limit = MAX_PARCEL_SIZE) {
    if (read_bytes(env, parcel, bytes)) {
        if (bytes.size() > static_cast<std::size_t>(limit)) bytes.resize(static_cast<std::size_t>(limit));
        return true;
    }
    const jint original_position = env->CallIntMethod(parcel, g_parcel_methods.data_position);
    const jint size = std::min(limit, env->CallIntMethod(parcel, g_parcel_methods.data_size));
    env->CallVoidMethod(parcel, g_parcel_methods.set_data_position, 0);
    bytes.clear();
    for (jint position = 0; position + 4 <= size && !env->ExceptionCheck(); position += 4) {
        const jint word = env->CallIntMethod(parcel, g_parcel_methods.read_int);
        bytes.append(reinterpret_cast<const char *>(&word), sizeof(word));
    }
    const bool complete = !env->ExceptionCheck();
    clear_jni_exception(env);
    env->CallVoidMethod(parcel, g_parcel_methods.set_data_position, original_position);
    clear_jni_exception(env);
    return complete;
}

// Whether a name to replace starts at position, in UTF-8 or UTF-16.
bool names_hidden_at(std::string_view bytes, std::size_t position, std::size_t length,
                     NamePredicate hide) {
    position += sizeof(jint);
    if (position + length <= bytes.size() && hide(bytes.substr(position, length))) return true;
    if (position + length * 2 > bytes.size()) return false;
    std::string name;
    for (std::size_t i = 0; i < length; ++i) {
        if (bytes[position + i * 2 + 1] != 0) return false;
        name.push_back(bytes[position + i * 2]);
    }
    return hide(name);
}

jobject filtered_scanned_request(JNIEnv *env, jobject parcel, NamePredicate hide,
                                 jint scan_limit = kMaxScanBytes) {
    if (!g_parcel_methods.obtain || !g_parcel_methods.append_from || !g_parcel_methods.recycle ||
        env->ExceptionCheck()) return nullptr;
    const jint size = env->CallIntMethod(parcel, g_parcel_methods.data_size);
    if (env->ExceptionCheck() || size <= 0 || size > MAX_PARCEL_SIZE) {
        clear_jni_exception(env);
        return nullptr;
    }
    if (env->PushLocalFrame(4) < 0) {
        clear_jni_exception(env);
        return nullptr;
    }
    jobject copy = env->CallStaticObjectMethod(g_parcel_methods.cls, g_parcel_methods.obtain);
    if (copy && !env->ExceptionCheck()) {
        env->CallVoidMethod(copy, g_parcel_methods.append_from, parcel, 0, size);
    }
    int hits = 0;
    std::string bytes;
    // The last name may start right before the limit.
    const jint readable = scan_limit + 4 + 2 * kMaxScannedNameLength;
    if (!copy || env->ExceptionCheck() || !read_request(env, copy, bytes, readable)) bytes.clear();
    const jint limit = std::min(scan_limit, static_cast<jint>(bytes.size()));
    for (jint position = 0; !env->ExceptionCheck() && position <= limit - 4; position += 4) {
        jint length = 0;
        std::memcpy(&length, bytes.data() + position, sizeof(length));
        if (length < kMinScannedNameLength || length > kMaxScannedNameLength ||
            !names_hidden_at(bytes, static_cast<std::size_t>(position),
                             static_cast<std::size_t>(length), hide)) {
            continue;
        }
        if (g_parcel_methods.read_string8 &&
            scrub_name_at(env, copy, position, g_parcel_methods.read_string8,
                          g_parcel_methods.write_string8, hide)) {
            ++hits;
            continue;
        }
        if (scrub_name_at(env, copy, position, g_parcel_methods.read_string,
                          g_parcel_methods.write_string, hide)) {
            ++hits;
        }
    }
    if (env->ExceptionCheck()) {
        clear_jni_exception(env);
        if (copy) recycle_request(env, copy);
        copy = nullptr;
    } else if (copy) {
        const jint copy_size = env->CallIntMethod(copy, g_parcel_methods.data_size);
        if (env->ExceptionCheck() || copy_size != size || hits == 0) {
            clear_jni_exception(env);
            recycle_request(env, copy);
            copy = nullptr;
        }
    }
    jobject retained = env->PopLocalFrame(copy);
    if (env->ExceptionCheck()) {
        clear_jni_exception(env);
        if (retained) recycle_request(env, retained);
        return nullptr;
    }
    return retained;
}

// Replaces a reply that enumerates hidden names with a filtered copy.
//
// Kernel-delivered replies are mapped read-only, so writing into them crashes
// the process.  Parcel.unmarshall() makes the parcel take ownership of a fresh
// buffer instead, and removing the entries leaves no placeholder names behind.
void filter_reply(JNIEnv *env, jobject reply, const Rule &rule) {
    if (!g_parcel_methods.marshall || !g_parcel_methods.unmarshall) return;
    const jint size = env->CallIntMethod(reply, g_parcel_methods.data_size);
    if (env->ExceptionCheck() || size < 8 || size > MAX_PARCEL_SIZE) {
        clear_jni_exception(env);
        return;
    }
    if (env->PushLocalFrame(4) < 0) {
        clear_jni_exception(env);
        return;
    }
    // Throws for parcels with Binder objects, which none of the fully inlined
    // lists contain; such a reply stays untouched.
    auto raw = static_cast<jbyteArray>(env->CallObjectMethod(reply, g_parcel_methods.marshall));
    if (raw && !env->ExceptionCheck()) {
        parcel_codec::Bytes bytes(static_cast<std::size_t>(env->GetArrayLength(raw)));
        env->GetByteArrayRegion(raw, 0, static_cast<jsize>(bytes.size()),
                                reinterpret_cast<jbyte *>(bytes.data()));
        const auto filtered = rule.filter(bytes, rule.hide);
        if (filtered && !env->ExceptionCheck()) {
            const auto length = static_cast<jsize>(filtered->size());
            jbyteArray replacement = env->NewByteArray(length);
            if (replacement && !env->ExceptionCheck()) {
                env->SetByteArrayRegion(replacement, 0, length,
                                        reinterpret_cast<const jbyte *>(filtered->data()));
                env->CallVoidMethod(reply, g_parcel_methods.unmarshall, replacement, 0, length);
                clear_jni_exception(env);
                env->CallVoidMethod(reply, g_parcel_methods.set_data_position, 0);
            }
        }
    }
    clear_jni_exception(env);
    env->PopLocalFrame(nullptr);
}

// Returns unknown if the request cannot be read.
bool request_mentions_hidden_package(JNIEnv *env, jobject parcel, bool unknown) {
    std::string bytes;
    return read_request(env, parcel, bytes) ? mentions_hidden_package(bytes) : unknown;
}

// The server repeats names from the request, in error messages for example.
// Puts back what the caller had written.
void restore_names(JNIEnv *env, jobject original, jobject rewritten, jobject reply) {
    std::string before, after, bytes;
    if (!g_parcel_methods.unmarshall || !read_bytes(env, reply, bytes) ||
        !parcel_codec::has_placeholder(bytes) || !read_request(env, original, before) ||
        !read_request(env, rewritten, after) ||
        !parcel_codec::restore_placeholders(before, after, bytes)) {
        return;
    }
    const auto length = static_cast<jsize>(bytes.size());
    jbyteArray replacement = env->NewByteArray(length);
    if (replacement) {
        env->SetByteArrayRegion(replacement, 0, length, reinterpret_cast<const jbyte *>(bytes.data()));
        env->CallVoidMethod(reply, g_parcel_methods.unmarshall, replacement, 0, length);
        clear_jni_exception(env);
        env->CallVoidMethod(reply, g_parcel_methods.set_data_position, 0);
        env->DeleteLocalRef(replacement);
    }
    clear_jni_exception(env);
}

// PackageManager answers for a hidden package in about a hundred different
// calls.  Rewriting its name in the request gives the server's own answer for a
// package that is not installed, whatever the call is.
jobject filtered_package_query(JNIEnv *env, jobject parcel) {
    // Few requests name a hidden package, and scanning them is slow.
    return g_parcel_methods.marshall && request_mentions_hidden_package(env, parcel, true)
               ? filtered_scanned_request(env, parcel, hide_package_query, MAX_PARCEL_SIZE)
               : nullptr;
}

struct PackageCall {
    jobject target;
    jobject request;
    jint uid;
};

// Reads the ActivityInfo of the system's resolver through the PackageManager
// proxy that is being called.  Returns null if the request itself names the
// ROM: only a hidden app handles such an intent, so "nothing found" is the
// answer that a stock build gives.
jobject system_resolver(JNIEnv *env, void *cookie) {
    const auto &call = *static_cast<const PackageCall *>(cookie);
    if (request_mentions_hidden_package(env, call.request, false)) return nullptr;
    jint code = 0;
    for (const Rule &rule : g_rules) {
        if (rule.objects == Reply::kActivityInfo) {
            code = rule.code;
            break;
        }
    }
    const ParcelMethods &m = g_parcel_methods;
    if (code <= 0 || !m.obtain || !m.recycle || !m.write_token || !m.write_int || !m.write_long) {
        return nullptr;
    }
    jobject data = env->CallStaticObjectMethod(m.cls, m.obtain);
    jobject reply = env->CallStaticObjectMethod(m.cls, m.obtain);
    jstring token = env->NewStringUTF(kIPackageManager);
    jstring package = env->NewStringUTF("android");
    jstring name = env->NewStringUTF("com.android.internal.app.ResolverActivity");
    jobject activity = nullptr;
    if (data && reply && token && package && name) {
        env->CallVoidMethod(data, m.write_token, token);
        env->CallVoidMethod(data, m.write_int, 1);  // ComponentName is present
        env->CallVoidMethod(data, m.write_string, package);
        env->CallVoidMethod(data, m.write_string, name);
        env->CallVoidMethod(data, m.write_long, static_cast<jlong>(0));
        env->CallVoidMethod(data, m.write_int, call.uid / 100000);
        if (!env->ExceptionCheck() &&
            g_transact(env, call.target, code, data, reply, 0)) {
            activity = package_filter::read_activity(env, reply);
        }
        clear_jni_exception(env);
    }
    clear_jni_exception(env);
    if (data) recycle_request(env, data);
    if (reply) recycle_request(env, reply);
    return activity;
}

// True when the reply carries an exception.
bool reply_is_exception(JNIEnv *env, jobject reply) {
    env->CallVoidMethod(reply, g_parcel_methods.set_data_position, 0);
    const jint code = env->CallIntMethod(reply, g_parcel_methods.read_int);
    env->CallVoidMethod(reply, g_parcel_methods.set_data_position, 0);
    if (env->ExceptionCheck()) {
        clear_jni_exception(env);
        return false;
    }
    constexpr jint kSecurityException = -1;
    return code == kSecurityException;
}

// Services that answer questions about a package given its name.
constexpr std::array kPackageInterfaces = {
    kIPackageManager, kIPackageManagerNative, kILauncherApps, kIPermissionManager,
    kIAppOpsService, kIDeviceIdleController, kIUsageStatsManager,
    kIDomainVerificationManager, kILocaleManager,
    // These reject a package that does not belong to the caller, but in another
    // way than one that does not exist.
    "android.os.IPermissionController", "android.app.usage.IStorageStatsManager",
    "android.app.admin.IDevicePolicyManager", "android.app.IWallpaperManager",
    "android.media.session.ISessionManager", "android.hardware.fingerprint.IFingerprintService",
    "android.app.sdksandbox.ISdkSandboxManager", "android.app.job.IJobScheduler",
    "android.accounts.IAccountManager", "android.net.wifi.p2p.IWifiP2pManager",
};

bool is_package_interface(JNIEnv *env, jobject data) {
    for (const char *descriptor : kPackageInterfaces) {
        if (interface_name_position(env, data, descriptor) >= 0) return true;
    }
    return false;
}

const Rule *find_rule(JNIEnv *env, jint code, jobject data_obj, jint *name_position) {
    for (const Rule &rule : g_rules) {
        if (rule.code != code || code <= 0) continue;
        if (!g_filter_system_services && rule.descriptor != kIServiceManager) return nullptr;
        if (!init_parcel_methods(env)) return nullptr;
        const jint position = interface_name_position(env, data_obj, rule.descriptor);
        if (position < 0) continue;
        *name_position = position;
        return &rule;
    }
    return nullptr;
}

// Sends request in place of original, and recycles it.
jboolean transact_rewritten(JNIEnv *env, jobject target, jint code, jobject original,
                            jobject request, jobject reply, jint flags) {
    const jboolean result = g_transact(env, target, code, request, reply, flags);
    if (result != JNI_FALSE && reply && (flags & TF_ONE_WAY) == 0 && !env->ExceptionCheck()) {
        try {
            restore_names(env, original, request, reply);
        } catch (...) {
            clear_jni_exception(env);
        }
    }
    recycle_request(env, request);
    return result;
}

// package_queries tells whether the target answers questions about packages; if
// it is null, the request does.
jboolean transact_filtered(JNIEnv *env, jobject target, jint uid, jint code, jobject data_obj,
                           jobject reply_obj, jint flags, const bool *package_queries) {
    const bool one_way = (flags & TF_ONE_WAY) != 0;
    // The framework's own one-way calls name nothing that is hidden.
    if (!env || env->ExceptionCheck() || !data_obj || (one_way && !package_queries)) {
        return g_transact(env, target, code, data_obj, reply_obj, flags);
    }

    jint name_position = -1;
    const Rule *rule = nullptr;
    jobject request = nullptr;
    // Allocation failures must never unwind through JNI into the caller.
    try {
        rule = find_rule(env, code, data_obj, &name_position);
        if (rule && rule->action == Action::kRewriteName) {
            request = filtered_name_request(env, data_obj, name_position, rule->hide,
                                            rule->app_caller_only);
        } else if (rule && (rule->action == Action::kScanRequest ||
                            (rule->action == Action::kRewriteIntent && !package_queries))) {
            request = filtered_scanned_request(env, data_obj, rule->hide);
        } else if (rule && rule->action == Action::kProviderLookup) {
            request = filtered_scanned_request(env, data_obj, hide_authority);
        } else if (package_filter::ready() && g_filter_system_services &&
                   (rule              ? rule->action == Action::kFilterObjects
                    : package_queries ? *package_queries
                                      : is_package_interface(env, data_obj))) {
            request = filtered_package_query(env, data_obj);
        }
    } catch (...) {
        clear_jni_exception(env);
    }

    const jboolean result =
        request ? transact_rewritten(env, target, code, data_obj, request, reply_obj, flags)
                : g_transact(env, target, code, data_obj, reply_obj, flags);
    if (one_way) return result;
    if (rule && rule->action == Action::kProviderLookup && result != JNI_FALSE && reply_obj &&
        !env->ExceptionCheck() && reply_is_exception(env, reply_obj)) {
        // Files that a ROM app shares arrive through its provider, and then
        // access has been granted.  Without a grant "denied" would reveal the
        // provider, so ask again for a name that does not exist.
        jobject retry = filtered_scanned_request(env, data_obj, rule->hide);
        return retry ? transact_rewritten(env, target, code, data_obj, retry, reply_obj, flags) : result;
    }
    if (rule && rule->action == Action::kFilterObjects && result != JNI_FALSE && reply_obj &&
        !env->ExceptionCheck()) {
        try {
            PackageCall call{target, data_obj, uid};
            package_filter::filter(env, reply_obj, rule->objects, system_resolver, &call);
        } catch (...) {
            clear_jni_exception(env);
        }
        return result;
    }
    // Never swallow an exception raised by the real Binder implementation;
    // callers rely on RemoteException propagation semantics.
    if (!rule || rule->action != Action::kFilterReply || result == JNI_FALSE || !reply_obj ||
        env->ExceptionCheck()) {
        return result;
    }
    try {
        filter_reply(env, reply_obj, *rule);
    } catch (...) {
        clear_jni_exception(env);
    }
    return result;
}

jboolean hook_transact_native(JNIEnv *env, jobject proxy, jint code, jobject data, jobject reply,
                              jint flags) {
    if (!g_transact) return JNI_FALSE;
    return transact_filtered(env, proxy, static_cast<jint>(getuid()), code, data, reply, flags, nullptr);
}

// In system_server.  Every outgoing call passes here, so the rest is cheap.
jboolean hook_registration(JNIEnv *env, jobject proxy, jint code, jobject data, jobject reply,
                           jint flags) {
    if (!g_proxy_transact) return JNI_FALSE;
    jobject request = nullptr;
    if (code == g_add_service_code && data && !env->ExceptionCheck()) {
        const jint name_position = interface_name_position(env, data, kIServiceManager);
        if (name_position >= 0) {
            request = g_server.change_registration(env, data, name_position);
            env->CallVoidMethod(data, g_parcel_methods.set_data_position, 0);
            clear_jni_exception(env);
        }
    }
    const jboolean result = g_proxy_transact(env, proxy, code, request ? request : data, reply, flags);
    if (request) recycle_request(env, request);
    return result;
}

void hook_write_binder(JNIEnv *env, jclass clazz, jlong parcel, jobject binder) {
    jobject wrapper = binder ? g_server.wrapper_of(env, binder) : nullptr;
    g_write_binder(env, clazz, parcel, wrapper ? wrapper : binder);
    if (wrapper) env->DeleteLocalRef(wrapper);
}

// The original functions may return a global reference, which must stay.
jobject hook_read_binder(JNIEnv *env, jclass clazz, jlong parcel) {
    jobject binder = g_read_binder(env, clazz, parcel);
    return binder && !env->ExceptionCheck() ? g_server.service_of(env, binder) : binder;
}

jobject hook_wait_for_service(JNIEnv *env, jclass clazz, jstring name) {
    jobject binder = g_wait_for_service(env, clazz, name);
    return binder && !env->ExceptionCheck() ? g_server.service_of(env, binder) : binder;
}

Transact hook_binder_proxy(JNIEnv *env, zygisk::Api *api, Transact hook) {
    jclass binder_proxy = env->FindClass("android/os/BinderProxy");
    if (!binder_proxy) {
        clear_jni_exception(env);
        log_error("JNI BinderProxy hook unavailable: class not found");
        return nullptr;
    }
    const jmethodID transact = env->GetMethodID(
        binder_proxy, "transactNative", "(ILandroid/os/Parcel;Landroid/os/Parcel;I)Z");
    env->DeleteLocalRef(binder_proxy);
    if (env->ExceptionCheck() || !transact) {
        clear_jni_exception(env);
        log_error("JNI BinderProxy hook unavailable: transactNative signature changed");
        return nullptr;
    }

    JNINativeMethod method{"transactNative", "(ILandroid/os/Parcel;Landroid/os/Parcel;I)Z",
                           reinterpret_cast<void *>(hook)};
    api->hookJniNativeMethods(env, "android/os/BinderProxy", &method, 1);
    clear_jni_exception(env);

    auto original = reinterpret_cast<Transact>(method.fnPtr);
    if (!original || original == hook) {
        log_error("JNI BinderProxy hook did not return original function");
        return nullptr;
    }
    return original;
}
} // namespace

bool install_jni_hook(JNIEnv *env, zygisk::Api *api, bool system_filter_active) {
    if (g_jni_hook_installed) return true;
    if (!env || !api || !init_parcel_methods(env)) {
        log_error("JNI BinderProxy hook unavailable: Parcel methods not found");
        return false;
    }
    g_filter_system_services = !system_filter_active;
    init_transactions(env);
    if (g_filter_system_services && !package_filter::init(env)) {
        log_error("package filter unavailable; ROM packages stay visible");
    }
    if (!init_caller_methods(env)) {
        log_error("caller classification unavailable; direct service lookups left unchanged");
    }
    g_transact = hook_binder_proxy(env, api, hook_transact_native);
    if (!g_transact) return false;
    g_jni_hook_installed = true;
    log_info("BinderProxy.transactNative hook installed");
    return true;
}

bool install_server_hook(JNIEnv *env, zygisk::Api *api, const ServerCallbacks &callbacks) {
    if (!init_parcel_methods(env) || !g_parcel_methods.obtain || !g_parcel_methods.append_from ||
        !g_parcel_methods.recycle || !g_parcel_methods.marshall || !g_parcel_methods.unmarshall ||
        !package_filter::init(env)) {
        return false;
    }
    init_transactions(env);
    g_add_service_code = transaction_code(env, kIServiceManager, "addService");
    if (g_add_service_code <= 0) return false;
    g_server = callbacks;
    g_transact = callbacks.forward;

    // Services must not be wrapped without any of these.
    struct {
        const char *class_name;
        JNINativeMethod method;
        void **original;
    } hooks[] = {
        {"android/os/Parcel",
         {"nativeWriteStrongBinder", "(JLandroid/os/IBinder;)V", reinterpret_cast<void *>(hook_write_binder)},
         reinterpret_cast<void **>(&g_write_binder)},
        {"android/os/Parcel",
         {"nativeReadStrongBinder", "(J)Landroid/os/IBinder;", reinterpret_cast<void *>(hook_read_binder)},
         reinterpret_cast<void **>(&g_read_binder)},
        {"android/os/ServiceManager",
         {"waitForServiceNative", "(Ljava/lang/String;)Landroid/os/IBinder;",
          reinterpret_cast<void *>(hook_wait_for_service)},
         reinterpret_cast<void **>(&g_wait_for_service)},
    };
    bool complete = true;
    for (auto &hook : hooks) {
        void *const replacement = hook.method.fnPtr;
        api->hookJniNativeMethods(env, hook.class_name, &hook.method, 1);
        clear_jni_exception(env);
        if (hook.method.fnPtr == replacement) hook.method.fnPtr = nullptr;
        *hook.original = hook.method.fnPtr;
        if (hook.method.fnPtr) continue;
        log_error("%s.%s cannot be hooked", hook.class_name, hook.method.name);
        complete = false;
        break;
    }
    if (complete) g_proxy_transact = hook_binder_proxy(env, api, hook_registration);
    if (g_proxy_transact) return true;
    // Our library is unloaded after a failure.
    for (auto &hook : hooks) {
        if (*hook.original) api->hookJniNativeMethods(env, hook.class_name, &hook.method, 1);
        clear_jni_exception(env);
    }
    return false;
}

jboolean filter_transaction(JNIEnv *env, jobject target, jint uid, jint code, jobject data,
                            jobject reply, jint flags, bool answers_package_queries) {
    return transact_filtered(env, target, uid, code, data, reply, flags, &answers_package_queries);
}

void restore_request_names(JNIEnv *env, jobject original, jobject rewritten, jobject reply) {
    try {
        restore_names(env, original, rewritten, reply);
    } catch (...) {
        clear_jni_exception(env);
    }
}

jint service_kind(std::string_view descriptor) {
    jint kind = 0;
    for (const Rule &rule : g_rules) {
        if (descriptor != rule.descriptor || descriptor == kIServiceManager) continue;
        kind |= kFiltered;
        if (rule.action == Action::kRewriteIntent) kind |= kTakesIntents;
    }
    if (std::find(kPackageInterfaces.begin(), kPackageInterfaces.end(), descriptor) !=
        kPackageInterfaces.end()) {
        kind |= kFiltered | kAnswersPackageQueries;
    }
    return kind;
}
