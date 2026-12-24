#include "binder_hook.h"
#include "caller.h"
#include "cert_scrub.h"
#include "log.h"
#include "package_filter.h"
#include "parcel_codec.h"
#include "rom_packages.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <optional>
#include <pthread.h>
#include <string>
#include <string_view>
#include <unistd.h>
#include <utility>

#ifndef TF_ONE_WAY
#define TF_ONE_WAY 0x01
#endif

// Upper bound for the parcels we inspect: that of a Binder transaction.
#define MAX_PARCEL_SIZE (1024 * 1024)

namespace {
// Performs a transaction without any filtering.
Transact g_transact = nullptr;
// The hooks pass everything on until the process has its identity and the
// framework's classes have been looked up; see prepare_binder_hook().
std::atomic<bool> g_ready{false};
// Whether this process also has to filter what system_server says.
bool g_filter_system_services = true;

// system_server only.
Transact g_proxy_transact = nullptr;
void (*g_write_binder)(JNIEnv *env, jclass clazz, jlong parcel, jobject binder) = nullptr;
jobject (*g_read_binder)(JNIEnv *env, jclass clazz, jlong parcel) = nullptr;
jobject (*g_wait_for_service)(JNIEnv *env, jclass clazz, jstring name) = nullptr;
ServerCallbacks g_server;
jint g_add_service_code = 0;

// Apps only; see confirms_caller().
struct {
    jint code = 0;
    jclass binder = nullptr;
    jmethodID calling_uid = nullptr;
    jmethodID is_handling = nullptr;
} g_caller_check;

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
constexpr const char *kIContentService = "android.content.IContentService";
constexpr const char *kIPermissionController = "android.os.IPermissionController";
constexpr const char *kIPermissionChecker = "android.permission.IPermissionChecker";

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
    kUidQuery,         // the request names an app by its UID
    kCertificateQuery, // the request asks whether a certificate is that of an app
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
    // For the authority in a content URI, when a request may have one.
    NamePredicate hide_uri = nullptr;
    // Bytes of the arguments before the name.
    jint name_offset = 0;
};

constexpr const char *kHasUidCertificate = "hasUidSigningCertificate";

constexpr Rule object_rule(const char *descriptor, const char *transaction, Reply objects) {
    return {descriptor, transaction, Action::kFilterObjects, nullptr, false, nullptr, 0, objects};
}

std::array g_rules = {
    Rule{kIServiceManager, "getService", Action::kRewriteName, hide_service, true, nullptr, 0},
    Rule{kIServiceManager, "checkService", Action::kRewriteName, hide_service, true, nullptr, 0},
    Rule{kIServiceManager, "getService2", Action::kRewriteName, hide_service, true, nullptr, 0},
    Rule{kIServiceManager, "checkService2", Action::kRewriteName, hide_service, true, nullptr, 0},
    // An interface that is declared, but out of reach, gives an exception.
    Rule{kIServiceManager, "getDeclaredInstances", Action::kRewriteName, hide_service, true, nullptr, 0},
    Rule{kIServiceManager, "listServices", Action::kFilterReply, hide_service, false,
         parcel_codec::filter_string_list, 0},
    Rule{kIServiceManager, "getServiceDebugInfo", Action::kFilterReply, hide_service, false,
         parcel_codec::filter_service_debug_info, 0},
    Rule{kIPackageManager, "hasSystemFeature", Action::kRewriteName, hide_feature, false, nullptr,
         0},
    Rule{kIPackageManager, "getSystemAvailableFeatures", Action::kFilterReply, hide_feature, false,
         parcel_codec::filter_feature_list, 0},
    Rule{kIPackageManager, "getSystemSharedLibraryNames", Action::kFilterReply, hide_library, false,
         parcel_codec::filter_string_list, 0},
    Rule{kIPackageManager, "getSystemSharedLibraryNamesAndPaths", Action::kFilterReply, hide_library,
         false, parcel_codec::filter_string_map, 0},
    Rule{kIPackageManagerNative, "hasSystemFeature", Action::kRewriteName, hide_feature, false,
         nullptr, 0},
    Rule{kIPermissionManager, "getPermissionInfo", Action::kRewriteName, hide_rom_permission, false,
         nullptr, 0},
    // Only the names: an app also asks about the ID of a hidden app that has called it, when
    // the ROM's backup app opens its provider, for example.
    Rule{kIActivityManager, "checkPermission", Action::kRewriteName, hide_rom_permission, false, nullptr, 0},
    Rule{kIActivityManager, "checkPermissionForDevice", Action::kRewriteName, hide_rom_permission, false,
         nullptr, 0},
    Rule{kIActivityManager, "checkPermissionWithToken", Action::kRewriteName, hide_rom_permission, false,
         nullptr, 0},
    Rule{kIPermissionChecker, "checkPermission", Action::kRewriteName, hide_rom_permission, false, nullptr, 0},
    // The exception for the package of somebody else contains its UID.
    Rule{kIActivityManager, "getIntentSender", Action::kRewriteName, hide_package, false, nullptr, 0,
         Reply::kNone, nullptr, sizeof(jint)},
    Rule{kIActivityManager, "getIntentSenderWithFeature", Action::kRewriteName, hide_package, false, nullptr, 0,
         Reply::kNone, nullptr, sizeof(jint)},
    Rule{kIActivityManager, "broadcastIntent", Action::kRewriteIntent, hide_action, false,
         nullptr, 0},
    Rule{kIActivityManager, "broadcastIntentWithFeature", Action::kRewriteIntent,
         hide_action, false, nullptr, 0},
    Rule{kIActivityManager, "getContentProvider", Action::kProviderLookup, hide_rom_authority, false,
         nullptr, 0},
    // An observer of a provider that does not exist gets an exception.
    Rule{kIContentService, "registerContentObserver", Action::kProviderLookup, hide_rom_authority,
         false, nullptr, 0, Reply::kNone, hide_rom_authority},
    // ContentResolver asks this only after the provider itself was out of reach.
    Rule{kIActivityManager, "getMimeTypeFilterAsync", Action::kScanRequest, hide_rom_authority, false,
         nullptr, 0, Reply::kNone, hide_rom_authority},
    Rule{kIActivityManager, "checkContentUriPermissionFull", Action::kScanRequest, hide_authority,
         false, nullptr, 0, Reply::kNone, hide_authority},
    // Android itself answers these for an app that the caller cannot see as if there were
    // none.
    Rule{kIPackageManager, "checkUidPermission", Action::kUidQuery, nullptr, false, nullptr, 0},
    Rule{kIPackageManager, "checkUidSignatures", Action::kUidQuery, nullptr, false, nullptr, 0},
    Rule{kIPackageManager, "getFlagsForUid", Action::kUidQuery, nullptr, false, nullptr, 0},
    Rule{kIPackageManager, "getPrivateFlagsForUid", Action::kUidQuery, nullptr, false, nullptr, 0},
    Rule{kIPackageManager, "isUidPrivileged", Action::kUidQuery, nullptr, false, nullptr, 0},
    Rule{kIPackageManager, kHasUidCertificate, Action::kCertificateQuery, nullptr, false, nullptr, 0},
    Rule{kIPackageManager, "hasSigningCertificate", Action::kCertificateQuery, nullptr, false, nullptr, 0},
    object_rule(kIPackageManager, "getPackageInfo", Reply::kPackageInfo),
    object_rule(kIPackageManager, "getPackageInfoVersioned", Reply::kPackageInfo),
    object_rule(kIPackageManager, "getApplicationInfo", Reply::kApplicationInfo),
    object_rule(kIPackageManager, "getActivityInfo", Reply::kActivityInfo),
    object_rule(kIPackageManager, "getReceiverInfo", Reply::kActivityInfo),
    object_rule(kIPackageManager, "getServiceInfo", Reply::kServiceInfo),
    object_rule(kIPackageManager, "getProviderInfo", Reply::kProviderInfo),
    object_rule(kIPackageManager, "resolveContentProvider", Reply::kProviderInfo),
    object_rule(kIPackageManager, "resolveIntent", Reply::kResolveActivity),
    object_rule(kIPackageManager, "resolveService", Reply::kResolveInfo),
    object_rule(kIPackageManager, "findPersistentPreferredActivity", Reply::kResolveInfo),
    object_rule(kIPackageManager, "getLastChosenActivity", Reply::kResolveInfo),
    object_rule(kIPackageManager, "getInstalledPackages", Reply::kPackages),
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
    Rule{kIPermissionManager, "checkUidPermission", Action::kUidQuery, nullptr, false, nullptr, 0},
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
    Rule{kIPackageManagerNative, "hasSha256SigningCertificate", Action::kCertificateQuery, nullptr, false,
         nullptr, 0},
    object_rule(kIPackageManagerNative, "getPackageInfoWithSigningInfo", Reply::kNativePackage),
    object_rule(kIPackageManagerNative, "getPackageInfoWithSigningInfoForUid",
                Reply::kNativePackages),
    object_rule(kIPackageManagerNative, "getNamesForUids", Reply::kNativeStringPositions),
    object_rule(kIPermissionController, "getPackagesForUid", Reply::kStringArrayOrNull),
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
    // A provider may grant access to an app that has called it.  Only a failure would
    // tell that the ROM's package exists.
    Rule{kIActivityManager, "grantUriPermission", Action::kProviderLookup, hide_package_query, false, nullptr, 0,
         Reply::kNone, hide_authority},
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
    jmethodID read_bytes = nullptr;
    jmethodID write_bytes = nullptr;
    jmethodID has_binders = nullptr;
    jmethodID has_file_descriptors = nullptr;
};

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

void init_transactions(JNIEnv *env, bool all) {
    const char *resolved_descriptor = nullptr;
    jclass stub = nullptr;
    for (Rule &rule : g_rules) {
        if (!all && rule.descriptor != kIServiceManager) continue;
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
    }
    if (stub) env->DeleteLocalRef(stub);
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
    methods.read_bytes = find_method("createByteArray", "()[B");
    methods.write_bytes = find_method("writeByteArray", "([B)V");
    clear_jni_exception(env);
    methods.has_binders = find_method("hasBinders", "(II)Z");
    methods.has_file_descriptors = find_method("hasFileDescriptors", "(II)Z");
    if (env->ExceptionCheck()) {
        clear_jni_exception(env);
        methods.has_binders = methods.has_file_descriptors = nullptr;
    }

    g_parcel_methods = methods;
    g_parcel_methods_ready.store(true, std::memory_order_release);
    pthread_mutex_unlock(&g_parcel_mutex);
    return true;
}

// A content URI can be long.
constexpr jsize kMaxTextLength = 1 << 16;

std::string jstring_ascii(JNIEnv *env, jstring value) {
    if (!env || !value) return {};
    const jsize length = env->GetStringLength(value);
    if (env->ExceptionCheck() || length <= 0 || length > kMaxTextLength) return {};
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

// Underscores for the characters from begin to end, or for all of them.
jstring replacement_for(JNIEnv *env, jstring value, std::size_t begin = 0,
                        std::size_t end = std::string_view::npos) {
    if (!env || !value) return nullptr;
    const jsize length = env->GetStringLength(value);
    if (env->ExceptionCheck() || length <= 0 || length > kMaxTextLength) return nullptr;
    try {
        std::u16string replacement(static_cast<size_t>(length), u'\0');
        env->GetStringRegion(value, 0, length, reinterpret_cast<jchar *>(replacement.data()));
        if (env->ExceptionCheck()) return nullptr;
        end = std::min(end, replacement.size());
        std::fill(replacement.begin() + static_cast<std::ptrdiff_t>(begin),
                  replacement.begin() + static_cast<std::ptrdiff_t>(end), u'_');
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
        (!require_app_caller || called_by_app(env))) {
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

// What to replace in a request.
struct HiddenNames {
    NamePredicate hide;
    NamePredicate hide_uri = nullptr; // see Rule

    // The part of text to replace, as offsets; empty if there is none.
    std::pair<std::size_t, std::size_t> find(std::string_view text) const {
        constexpr std::string_view kContent = "content://";
        if (!hide_uri || !text.starts_with(kContent)) return {0, hide(text) ? text.size() : 0};
        const std::size_t end = std::min(text.find_first_of("/?#", kContent.size()), text.size());
        // "10@authority" is that of another user.
        const std::size_t at = text.substr(0, end).rfind('@');
        const std::size_t begin = at == std::string_view::npos ? kContent.size() : at + 1;
        // "lineage%73ettings" is another spelling.
        const std::string name = without_escapes(text.substr(begin, end - begin));
        const bool hidden = hide_uri(std::string_view(name).substr(name.rfind('@') + 1));
        return {begin, hidden ? end : begin};
    }
    static std::string without_escapes(std::string_view text) {
        std::string out;
        for (std::size_t at = 0; at < text.size(); ++at) {
            unsigned value = 0;
            if (text[at] == '%' && at + 2 < text.size() &&
                std::from_chars(text.data() + at + 1, text.data() + at + 3, value, 16).ptr == text.data() + at + 3) {
                out += static_cast<char>(value);
                at += 2;
            } else {
                out += text[at];
            }
        }
        return out;
    }
    jint max_length() const { return hide_uri ? kMaxTextLength : kMaxScannedNameLength; }
};

bool scrub_name_at(JNIEnv *env, jobject parcel, jint position, jmethodID read, jmethodID write,
                   const HiddenNames &names) {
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
    const auto [begin, end] = names.find(jstring_ascii(env, value));
    jstring replacement = begin < end ? replacement_for(env, value, begin, end) : nullptr;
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

// Copies the raw bytes from begin to end, which must not contain an object.
bool read_segment(JNIEnv *env, jobject parcel, jint begin, jint end, std::string &bytes) {
    if (begin == end) return true;
    std::string segment;
    jobject copy = env->CallStaticObjectMethod(g_parcel_methods.cls, g_parcel_methods.obtain);
    if (copy && !env->ExceptionCheck()) {
        env->CallVoidMethod(copy, g_parcel_methods.append_from, parcel, begin, end - begin);
    }
    const bool complete = copy && !env->ExceptionCheck() && read_bytes(env, copy, segment) &&
                          segment.size() == static_cast<std::size_t>(end - begin);
    clear_jni_exception(env);
    if (copy) recycle_request(env, copy);
    bytes += segment;
    return complete;
}

// Reads a request around its Binder objects.  Reading into one makes Parcel write
// a line to the log, and an app can read its own lines.
bool read_around_objects(JNIEnv *env, jobject parcel, jint size, std::string &bytes) {
    constexpr jint kObjectSize = 24; // flat_binder_object
    // Each search looks at all objects, so a request with very many would take minutes.
    int objects_left = 64;
    const ParcelMethods &m = g_parcel_methods;
    if (!m.has_binders || !m.obtain || !m.append_from || !m.recycle) return false;
    for (jint begin = 0; begin < size;) {
        const auto contains_object = [&](jint end) {
            return env->CallBooleanMethod(parcel, m.has_binders, begin, end - begin) ||
                   (!env->ExceptionCheck() &&
                    env->CallBooleanMethod(parcel, m.has_file_descriptors, begin, end - begin));
        };
        if (!contains_object(size)) {
            return !env->ExceptionCheck() && read_segment(env, parcel, begin, size, bytes);
        }
        // The first object ends at the shortest range that contains one.
        jint without = begin, with = size;
        while (with - without > 4 && !env->ExceptionCheck()) {
            const jint middle = without + (with - without) / 8 * 4;
            (contains_object(middle) ? with : without) = middle;
        }
        if (objects_left-- == 0 || env->ExceptionCheck() || with - begin < kObjectSize ||
            !read_segment(env, parcel, begin, with - kObjectSize, bytes)) {
            return false;
        }
        bytes.append(kObjectSize, '\0');
        begin = with;
    }
    return true;
}

// Reads up to limit bytes of a request.  Binder objects in it, which marshall()
// refuses, read as zeros.
bool read_request(JNIEnv *env, jobject parcel, std::string &bytes, jint limit = MAX_PARCEL_SIZE) {
    if (read_bytes(env, parcel, bytes)) {
        if (bytes.size() > static_cast<std::size_t>(limit)) bytes.resize(static_cast<std::size_t>(limit));
        return true;
    }
    bytes.clear();
    const jint readable = std::min(MAX_PARCEL_SIZE, env->CallIntMethod(parcel, g_parcel_methods.data_size));
    if (!env->ExceptionCheck() && readable % 4 == 0 && read_around_objects(env, parcel, readable, bytes)) {
        if (bytes.size() > static_cast<std::size_t>(limit)) bytes.resize(static_cast<std::size_t>(limit));
        return true;
    }
    clear_jni_exception(env);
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

enum class Encoding { kNone, kUtf8, kUtf16 };

// Whether a name to replace starts at position, and in which encoding.  Reading it in
// the other one makes Parcel report an error to the log.
Encoding hidden_name_at(std::string_view bytes, std::size_t position, std::size_t length,
                        const HiddenNames &names) {
    const auto is_hidden = [&](std::string_view text) {
        const auto [begin, end] = names.find(text);
        return begin < end;
    };
    position += sizeof(jint);
    if (position + length <= bytes.size() && is_hidden(bytes.substr(position, length))) return Encoding::kUtf8;
    if (position + length * 2 > bytes.size()) return Encoding::kNone;
    std::string name;
    for (std::size_t i = 0; i < length; ++i) {
        if (bytes[position + i * 2 + 1] != 0) return Encoding::kNone;
        name.push_back(bytes[position + i * 2]);
    }
    return is_hidden(name) ? Encoding::kUtf16 : Encoding::kNone;
}

jobject filtered_scanned_request(JNIEnv *env, jobject parcel, const HiddenNames &names,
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
    const jint readable = scan_limit + 4 + 2 * names.max_length();
    if (!copy || env->ExceptionCheck() || !read_request(env, copy, bytes, readable)) bytes.clear();
    const jint limit = std::min(scan_limit, static_cast<jint>(bytes.size()));
    for (jint position = 0; !env->ExceptionCheck() && position <= limit - 4; position += 4) {
        jint length = 0;
        std::memcpy(&length, bytes.data() + position, sizeof(length));
        if (length < kMinScannedNameLength || length > names.max_length()) continue;
        const Encoding encoding = hidden_name_at(bytes, static_cast<std::size_t>(position),
                                                 static_cast<std::size_t>(length), names);
        const bool wide = encoding == Encoding::kUtf16;
        const ParcelMethods &m = g_parcel_methods;
        if (encoding != Encoding::kNone && (wide || m.read_string8) &&
            scrub_name_at(env, copy, position, wide ? m.read_string : m.read_string8,
                          wide ? m.write_string : m.write_string8, names)) {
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
               ? filtered_scanned_request(env, parcel, {hide_package_query}, MAX_PARCEL_SIZE)
               : nullptr;
}

// Copies the first bytes of a request, for more to be written behind them.
jobject copy_request(JNIEnv *env, jobject parcel, jint size) {
    const ParcelMethods &m = g_parcel_methods;
    jobject copy = m.obtain && m.append_from && m.recycle ? env->CallStaticObjectMethod(m.cls, m.obtain) : nullptr;
    if (copy && !env->ExceptionCheck()) env->CallVoidMethod(copy, m.append_from, parcel, 0, size);
    return copy;
}

// Returns a request without an error, and recycles any other.
jobject finished_request(JNIEnv *env, jobject request) {
    if (!env->ExceptionCheck()) return request;
    clear_jni_exception(env);
    if (request) recycle_request(env, request);
    return nullptr;
}

// Asks about an ID without a package in place of a hidden app.
jobject filtered_uid_request(JNIEnv *env, jobject parcel, jint position, jint caller) {
    constexpr jint kUidsPerUser = 100000;
    constexpr jint kUnusedAppId = 19999; // the last one that Android would give to an app
    std::string bytes;
    if (!g_parcel_methods.write_int || !read_request(env, parcel, bytes)) return nullptr;
    jobject copy = nullptr;
    for (std::size_t at = static_cast<std::size_t>(position); at + sizeof(jint) <= bytes.size(); at += sizeof(jint)) {
        jint uid = 0;
        std::memcpy(&uid, bytes.data() + at, sizeof(uid));
        // An app knows about itself, whatever the list says.
        if (uid == caller || !is_hidden_uid(uid)) continue;
        if (!copy) copy = copy_request(env, parcel, static_cast<jint>(bytes.size()));
        if (!copy || env->ExceptionCheck()) break;
        env->CallVoidMethod(copy, g_parcel_methods.set_data_position, static_cast<jint>(at));
        env->CallVoidMethod(copy, g_parcel_methods.write_int, uid - uid % kUidsPerUser + kUnusedAppId);
    }
    return finished_request(env, copy);
}

// Android compares with the ROM's own certificates, which this app never sees.
jobject filtered_certificate_request(JNIEnv *env, jobject parcel, const Rule &rule, jint position) {
    constexpr jint kRaw = 0, kSha256 = 1; // PackageManager.CERT_INPUT_*
    const ParcelMethods &m = g_parcel_methods;
    if (!m.read_bytes || !m.write_bytes || !m.write_int || env->PushLocalFrame(8) < 0) {
        clear_jni_exception(env);
        return nullptr;
    }
    const bool native = rule.descriptor == kIPackageManagerNative;
    env->CallVoidMethod(parcel, m.set_data_position, position);
    if (rule.transaction == kHasUidCertificate) {
        env->CallIntMethod(parcel, m.read_int);
    } else {
        env->CallObjectMethod(parcel, m.read_string);
    }
    jobject request = nullptr;
    if (!env->ExceptionCheck()) {
        const jint begin = env->CallIntMethod(parcel, m.data_position);
        auto raw = static_cast<jbyteArray>(env->CallObjectMethod(parcel, m.read_bytes));
        const jint type = native || env->ExceptionCheck() ? kSha256 : env->CallIntMethod(parcel, m.read_int);
        if (raw && !env->ExceptionCheck()) {
            cert_scrub::Bytes bytes(static_cast<std::size_t>(env->GetArrayLength(raw)));
            env->GetByteArrayRegion(raw, 0, static_cast<jsize>(bytes.size()), reinterpret_cast<jbyte *>(bytes.data()));
            cert_scrub::Digest digest{};
            if (type == kRaw) {
                digest = cert_scrub::sha256(bytes);
            } else if (type == kSha256 && bytes.size() == digest.size()) {
                std::copy(bytes.begin(), bytes.end(), digest.begin());
            }
            const auto exchanged = package_filter::exchange_digest(digest);
            constexpr auto kSize = static_cast<jsize>(digest.size());
            jbyteArray replacement = exchanged ? env->NewByteArray(kSize) : nullptr;
            if (replacement) {
                env->SetByteArrayRegion(replacement, 0, kSize, reinterpret_cast<const jbyte *>(exchanged->data()));
                request = copy_request(env, parcel, begin);
                if (request && !env->ExceptionCheck()) {
                    env->CallVoidMethod(request, m.write_bytes, replacement);
                    if (!native) env->CallVoidMethod(request, m.write_int, kSha256);
                }
            }
        }
    }
    request = finished_request(env, request);
    env->CallVoidMethod(parcel, m.set_data_position, 0);
    clear_jni_exception(env);
    return env->PopLocalFrame(request);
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
    kIPermissionController, "android.app.usage.IStorageStatsManager",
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

// Whether a one-way call with this code may ask about a content URI.
bool may_have_uri(jint code) {
    return std::any_of(g_rules.begin(), g_rules.end(), [&](const Rule &rule) {
        return rule.code == code && rule.hide_uri;
    });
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

bool answers_package_query(const Rule &rule) {
    return rule.action == Action::kFilterObjects || rule.action == Action::kUidQuery ||
           rule.action == Action::kCertificateQuery;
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
    // Few of the framework's one-way calls can name anything that is hidden.
    if (!env || env->ExceptionCheck() || !data_obj ||
        (one_way && !package_queries && !may_have_uri(code))) {
        return g_transact(env, target, code, data_obj, reply_obj, flags);
    }

    jint name_position = -1;
    const Rule *rule = nullptr;
    jobject request = nullptr;
    // Allocation failures must never unwind through JNI into the caller.
    try {
        rule = find_rule(env, code, data_obj, &name_position);
        if (rule && rule->action == Action::kRewriteName) {
            request = filtered_name_request(env, data_obj, name_position + rule->name_offset, rule->hide,
                                            rule->app_caller_only);
        } else if (rule && (rule->action == Action::kScanRequest ||
                            (rule->action == Action::kRewriteIntent && !package_queries))) {
            request = filtered_scanned_request(env, data_obj, {rule->hide, rule->hide_uri});
        } else if (rule && rule->action == Action::kProviderLookup) {
            const NamePredicate hide = package_queries ? hide_unused_authority : hide_authority;
            request = filtered_scanned_request(env, data_obj, {hide, rule->hide_uri ? hide : nullptr});
            // The classes of the ROM rely on its settings provider.
            if (request && !package_queries && called_by_rom_class(env)) {
                recycle_request(env, std::exchange(request, nullptr));
            }
        } else if (package_filter::ready() && g_filter_system_services &&
                   (rule              ? answers_package_query(*rule)
                    : package_queries ? *package_queries
                                      : is_package_interface(env, data_obj))) {
            request = filtered_package_query(env, data_obj);
            if (rule && rule->action != Action::kFilterObjects) {
                jobject query = request ? request : data_obj;
                const bool by_uid = rule->action == Action::kUidQuery || rule->transaction == kHasUidCertificate;
                jobject changed = by_uid ? filtered_uid_request(env, query, name_position, uid) : nullptr;
                if (!changed && rule->action == Action::kCertificateQuery) {
                    changed = filtered_certificate_request(env, query, *rule, name_position);
                }
                if (changed && request) recycle_request(env, request);
                if (changed) request = changed;
            }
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
        jobject retry = filtered_scanned_request(env, data_obj, {rule->hide, rule->hide_uri});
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

// ContentProvider.getCallingPackage() has AppOpsManager check what the caller says, and
// fails if that is wrong.  An app of the ROM has told its name by calling, so the
// provider of an ordinary app must not turn it away because that name is hidden.
bool confirms_caller(JNIEnv *env, jobject data, jobject reply) {
    if (!reply || !init_parcel_methods(env)) return false;
    const ParcelMethods &m = g_parcel_methods;
    const jint position = interface_name_position(env, data, kIAppOpsService);
    if (position < 0 || !m.write_int) return false;
    const jint end = env->CallIntMethod(data, m.data_position);
    env->CallVoidMethod(data, m.set_data_position, position);
    const jint uid = env->CallIntMethod(data, m.read_int);
    auto name = static_cast<jstring>(env->CallObjectMethod(data, m.read_string));
    bool confirmed = false;
    if (!env->ExceptionCheck() && name) {
        const char *package = env->GetStringUTFChars(name, nullptr);
        confirmed = package && is_hidden_app(package, uid) &&
                    env->CallStaticBooleanMethod(g_caller_check.binder, g_caller_check.is_handling) &&
                    env->CallStaticIntMethod(g_caller_check.binder, g_caller_check.calling_uid) == uid;
        if (package) env->ReleaseStringUTFChars(name, package);
    }
    clear_jni_exception(env);
    if (name) env->DeleteLocalRef(name);
    env->CallVoidMethod(data, m.set_data_position, end);
    if (confirmed) {
        env->CallVoidMethod(reply, m.write_int, 0); // no exception
        env->CallVoidMethod(reply, m.write_int, 0); // MODE_ALLOWED
        env->CallVoidMethod(reply, m.set_data_position, 0);
    }
    clear_jni_exception(env);
    return confirmed;
}

void prepare_confirmation(JNIEnv *env) {
    jclass binder = env->FindClass("android/os/Binder");
    clear_jni_exception(env);
    if (!binder) return;
    g_caller_check.calling_uid = env->GetStaticMethodID(binder, "getCallingUid", "()I");
    clear_jni_exception(env);
    // The first name is that of Android 13 and later.
    for (const char *name : {"isDirectlyHandlingTransaction", "isHandlingTransaction"}) {
        g_caller_check.is_handling = env->GetStaticMethodID(binder, name, "()Z");
        clear_jni_exception(env);
        if (g_caller_check.is_handling) break;
    }
    g_caller_check.binder = static_cast<jclass>(env->NewGlobalRef(binder));
    env->DeleteLocalRef(binder);
    if (g_caller_check.binder && g_caller_check.calling_uid && g_caller_check.is_handling) {
        g_caller_check.code = transaction_code(env, kIAppOpsService, "checkPackage");
    }
}

jboolean hook_transact_native(JNIEnv *env, jobject proxy, jint code, jobject data, jobject reply,
                              jint flags) {
    if (!g_transact) return JNI_FALSE;
    if (!g_ready.load(std::memory_order_acquire)) return g_transact(env, proxy, code, data, reply, flags);
    if (code > 0 && code == g_caller_check.code && data && !env->ExceptionCheck()) {
        try {
            if (confirms_caller(env, data, reply)) return JNI_TRUE;
        } catch (...) {
            clear_jni_exception(env);
        }
    }
    return transact_filtered(env, proxy, static_cast<jint>(getuid()), code, data, reply, flags, nullptr);
}

// In system_server.  Every outgoing call passes here, so the rest is cheap.
jboolean hook_registration(JNIEnv *env, jobject proxy, jint code, jobject data, jobject reply,
                           jint flags) {
    if (!g_proxy_transact) return JNI_FALSE;
    jobject request = nullptr;
    if (g_ready.load(std::memory_order_acquire) && code == g_add_service_code && data &&
        !env->ExceptionCheck()) {
        try {
            const jint name_position = interface_name_position(env, data, kIServiceManager);
            if (name_position >= 0) request = g_server.change_registration(env, data, name_position);
        } catch (...) {
            // Out of memory; the service is registered as it is.
        }
        clear_jni_exception(env);
        env->CallVoidMethod(data, g_parcel_methods.set_data_position, 0);
        clear_jni_exception(env);
    }
    const jboolean result = g_proxy_transact(env, proxy, code, request ? request : data, reply, flags);
    if (request) recycle_request(env, request);
    return result;
}

void hook_write_binder(JNIEnv *env, jclass clazz, jlong parcel, jobject binder) {
    const bool ready = g_ready.load(std::memory_order_acquire);
    jobject wrapper = ready && binder ? g_server.wrapper_of(env, binder) : nullptr;
    g_write_binder(env, clazz, parcel, wrapper ? wrapper : binder);
    if (wrapper) env->DeleteLocalRef(wrapper);
}

// The original functions may return a global reference, which must stay.
jobject hook_read_binder(JNIEnv *env, jclass clazz, jlong parcel) {
    jobject binder = g_read_binder(env, clazz, parcel);
    return binder && g_ready.load(std::memory_order_acquire) && !env->ExceptionCheck()
               ? g_server.service_of(env, binder)
               : binder;
}

jobject hook_wait_for_service(JNIEnv *env, jclass clazz, jstring name) {
    jobject binder = g_wait_for_service(env, clazz, name);
    return binder && g_ready.load(std::memory_order_acquire) && !env->ExceptionCheck()
               ? g_server.service_of(env, binder)
               : binder;
}

Transact hook_binder_proxy(JNIEnv *env, zygisk::Api *api, Transact hook) {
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
    g_filter_system_services = !system_filter_active;
    // A Zygisk that also runs modules in the children of an App Zygote gets here twice.
    if (Transact original = hook_binder_proxy(env, api, hook_transact_native)) g_transact = original;
    return g_transact != nullptr;
}

void prepare_binder_hook(JNIEnv *env) {
    if (!g_transact || !init_parcel_methods(env)) return;
    init_transactions(env, g_filter_system_services);
    if (g_filter_system_services) package_filter::init(env);
    prepare_confirmation(env);
    g_ready.store(true, std::memory_order_release);
}

bool install_server_hook(JNIEnv *env, zygisk::Api *api) {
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
    const auto install = [&](auto &hook) {
        void *const replacement = hook.method.fnPtr;
        api->hookJniNativeMethods(env, hook.class_name, &hook.method, 1);
        clear_jni_exception(env);
        *hook.original = hook.method.fnPtr == replacement ? nullptr : hook.method.fnPtr;
        if (!*hook.original) hook.method.fnPtr = replacement;
        return *hook.original != nullptr;
    };
    bool complete = true;
    for (auto &hook : hooks) {
        if (install(hook)) continue;
        // Before Android 13, the public method is the native one.
        if (hook.original == reinterpret_cast<void **>(&g_wait_for_service)) {
            hook.method.name = "waitForService";
            if (install(hook)) continue;
        }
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

void prepare_server_hook(JNIEnv *env, const ServerCallbacks &callbacks) {
    if (!init_parcel_methods(env) || !g_parcel_methods.obtain || !g_parcel_methods.append_from ||
        !g_parcel_methods.recycle || !g_parcel_methods.marshall || !g_parcel_methods.unmarshall ||
        !package_filter::init(env)) {
        return;
    }
    init_transactions(env, true);
    g_add_service_code = transaction_code(env, kIServiceManager, "addService");
    if (g_add_service_code <= 0) return;
    g_server = callbacks;
    g_transact = callbacks.forward;
    g_ready.store(true, std::memory_order_release);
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
