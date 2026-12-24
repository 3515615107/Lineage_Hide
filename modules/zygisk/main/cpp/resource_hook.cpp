#include "resource_hook.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <sys/system_properties.h>
#include <unistd.h>
#include <utility>
#include <vector>

#include "caller.h"
#include "log.h"
#include "rom_packages.h"

namespace {
using GetResourceIdentifierFn = jint (*)(JNIEnv *, jclass, jlong, jstring, jstring, jstring);
using GetResourceValueFn = jint (*)(JNIEnv *, jclass, jlong, jint, jshort, jobject, jboolean);
using GetResourceNameFn = jstring (*)(JNIEnv *, jclass, jlong, jint);

GetResourceIdentifierFn g_original_identifier = nullptr;
GetResourceValueFn g_original_value = nullptr;
GetResourceNameFn g_original_name = nullptr;
GetResourceNameFn g_original_package_name = nullptr;
GetResourceNameFn g_original_type_name = nullptr;
GetResourceNameFn g_original_entry_name = nullptr;
// The ROM's resource packages.  They are part of the resources of every app:
// LineageOS has "lineageos.platform" with the ID 0x3f.
std::vector<std::string> g_rom_packages;
std::vector<std::uint32_t> g_rom_package_ids;

std::string to_string(JNIEnv *env, jobject value) {
    if (!value) return {};
    const char *chars = env->GetStringUTFChars(static_cast<jstring>(value), nullptr);
    if (!chars) {
        env->ExceptionClear();
        return {};
    }
    std::string out = chars;
    env->ReleaseStringUTFChars(static_cast<jstring>(value), chars);
    return out;
}

// The framework of a ROM may use these resources in every app.
bool is_hidden_resource(JNIEnv *env, jint res_id) {
    for (const std::uint32_t id : g_rom_package_ids) {
        if (static_cast<std::uint32_t>(res_id) >> 24 == id) return called_by_app(env);
    }
    return false;
}

bool is_hidden_package(JNIEnv *env, jstring package) {
    if (!package || g_rom_packages.empty()) return false;
    const std::string wanted = to_string(env, package);
    for (const std::string &name : g_rom_packages) {
        if (wanted == name) return called_by_app(env);
    }
    return false;
}

// Every successful native hook takes the original function pointer; a null or
// unchanged fnPtr means the method/signature was not registered and the entry
// was left untouched.
bool took_original(void *fn_ptr, void *hook) {
    return fn_ptr != nullptr && fn_ptr != hook;
}

jint hook_get_resource_identifier(JNIEnv *env, jclass clazz, jlong ptr, jstring name,
                                  jstring def_type, jstring def_package) {
    if (!g_original_identifier) return 0;
    if (is_hidden_package(env, def_package)) return 0;
    const jint result = g_original_identifier(env, clazz, ptr, name, def_type, def_package);
    return is_hidden_resource(env, result) ? 0 : result;
}

jint hook_get_resource_value(JNIEnv *env, jclass clazz, jlong ptr, jint res_id, jshort density,
                             jobject out_value, jboolean resolve_refs) {
    if (!g_original_value) return 0;
    if (is_hidden_resource(env, res_id)) return 0;
    return g_original_value(env, clazz, ptr, res_id, density, out_value, resolve_refs);
}

jstring hook_get_resource_name(JNIEnv *env, jclass clazz, jlong ptr, jint res_id) {
    if (!g_original_name || is_hidden_resource(env, res_id)) return nullptr;
    return g_original_name(env, clazz, ptr, res_id);
}

jstring hook_get_resource_package_name(JNIEnv *env, jclass clazz, jlong ptr, jint res_id) {
    if (!g_original_package_name || is_hidden_resource(env, res_id)) return nullptr;
    return g_original_package_name(env, clazz, ptr, res_id);
}

jstring hook_get_resource_type_name(JNIEnv *env, jclass clazz, jlong ptr, jint res_id) {
    if (!g_original_type_name || is_hidden_resource(env, res_id)) return nullptr;
    return g_original_type_name(env, clazz, ptr, res_id);
}

jstring hook_get_resource_entry_name(JNIEnv *env, jclass clazz, jlong ptr, jint res_id) {
    if (!g_original_entry_name || is_hidden_resource(env, res_id)) return nullptr;
    return g_original_entry_name(env, clazz, ptr, res_id);
}

using GetNameFn = jstring (*)(JNIEnv *, jclass, jlong);
using GetAssignedPackagesFn = jobject (*)(JNIEnv *, jclass, jlong, jboolean, jboolean);
using GetStringArrayFn = jobjectArray (*)(JNIEnv *, jclass, jlong, jint);
using GetPoolStringFn = jstring (*)(JNIEnv *, jclass, jlong, jint);

GetNameFn g_original_asset_path = nullptr;
GetNameFn g_original_debug_name = nullptr;
GetAssignedPackagesFn g_original_assigned_packages = nullptr;
GetStringArrayFn g_original_string_array = nullptr;
GetPoolStringFn g_original_pool_string = nullptr;
jmethodID g_sparse_size = nullptr;
jmethodID g_sparse_value_at = nullptr;
jmethodID g_sparse_remove_at = nullptr;
// String pools of the framework's own resource files.  Strings of an app's
// resources are never touched.
std::vector<jlong> g_framework_pools;

jstring neutral_name(JNIEnv *env, jstring name) {
    if (!name || env->ExceptionCheck()) return name;
    const std::string path = to_string(env, name);
    return hide_system_path(path) && called_by_app(env)
               ? env->NewStringUTF(neutral_system_path(path).c_str())
               : name;
}

jstring hook_get_asset_path(JNIEnv *env, jclass clazz, jlong ptr) {
    return neutral_name(env, g_original_asset_path(env, clazz, ptr));
}

jstring hook_get_debug_name(JNIEnv *env, jclass clazz, jlong ptr) {
    return neutral_name(env, g_original_debug_name(env, clazz, ptr));
}

jobject hook_get_assigned_packages(JNIEnv *env, jclass clazz, jlong ptr, jboolean overlays,
                                   jboolean loaders) {
    jobject packages = g_original_assigned_packages(env, clazz, ptr, overlays, loaders);
    if (!packages || !g_sparse_remove_at || env->ExceptionCheck() || !called_by_app(env)) return packages;
    for (jint i = env->CallIntMethod(packages, g_sparse_size) - 1; i >= 0; --i) {
        jobject name = env->CallObjectMethod(packages, g_sparse_value_at, i);
        const std::string package = to_string(env, name);
        if (hide_package(package) || in_rom_namespace(package)) {
            env->CallVoidMethod(packages, g_sparse_remove_at, i);
        }
        if (name) env->DeleteLocalRef(name);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    return packages;
}

// Framework resources such as config_defaultQrCodeComponent name the ROM's
// apps.  AOSP leaves them empty.
jobjectArray hook_get_string_array(JNIEnv *env, jclass clazz, jlong ptr, jint res_id) {
    jobjectArray values = g_original_string_array(env, clazz, ptr, res_id);
    constexpr jint kFrameworkPackageId = 0x01;
    if (!values || env->ExceptionCheck() || res_id >> 24 != kFrameworkPackageId) return values;
    for (jsize i = 0; i < env->GetArrayLength(values); ++i) {
        jobject value = env->GetObjectArrayElement(values, i);
        if (value && hide_framework_string(to_string(env, value))) {
            env->SetObjectArrayElement(values, i, env->NewStringUTF(""));
        }
        if (value) env->DeleteLocalRef(value);
    }
    return values;
}

// Runs once per string: StringBlock caches the result.
jstring hook_get_pool_string(JNIEnv *env, jclass clazz, jlong pool, jint index) {
    jstring value = g_original_pool_string(env, clazz, pool, index);
    if (!value || env->ExceptionCheck()) return value;
    for (jlong framework_pool : g_framework_pools) {
        if (pool != framework_pool) continue;
        return hide_framework_string(to_string(env, value)) ? env->NewStringUTF("") : value;
    }
    return value;
}

jboolean (*g_original_up_to_date)(JNIEnv *, jclass, jlong) = nullptr;

// Before Android 14, this looks at the time of the file by its name, and a file that the
// kernel hides from the app would never be up to date: Android would load the resources
// again each time, and leave older objects behind when the configuration changes.
jboolean hook_is_up_to_date(JNIEnv *env, jclass clazz, jlong ptr) {
    const jboolean result = g_original_up_to_date(env, clazz, ptr);
    if (result != JNI_FALSE || !g_original_asset_path || env->ExceptionCheck()) return result;
    jstring name = g_original_asset_path(env, clazz, ptr);
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (!name) return result;
    try {
        const std::string path = to_string(env, name);
        env->DeleteLocalRef(name);
        return hide_system_path(path) && access(path.c_str(), F_OK) != 0 ? JNI_TRUE : result;
    } catch (...) {
        return result; // Out of memory.
    }
}

void collect_framework_pools(JNIEnv *env) {
    if (env->PushLocalFrame(16) < 0) return env->ExceptionClear();
    jclass manager = env->FindClass("android/content/res/AssetManager");
    jclass assets = manager ? env->FindClass("android/content/res/ApkAssets") : nullptr;
    jclass block = assets ? env->FindClass("android/content/res/StringBlock") : nullptr;
    jfieldID all = block ? env->GetStaticFieldID(manager, "sSystemApkAssets",
                                                 "[Landroid/content/res/ApkAssets;")
                         : nullptr;
    jfieldID pool = all ? env->GetFieldID(assets, "mStringBlock",
                                          "Landroid/content/res/StringBlock;")
                        : nullptr;
    jfieldID native = pool ? env->GetFieldID(block, "mNative", "J") : nullptr;
    auto list = native ? static_cast<jobjectArray>(env->GetStaticObjectField(manager, all))
                       : nullptr;
    for (jsize i = 0; list && i < env->GetArrayLength(list); ++i) {
        jobject item = env->GetObjectArrayElement(list, i);
        jobject strings = item ? env->GetObjectField(item, pool) : nullptr;
        if (strings) g_framework_pools.push_back(env->GetLongField(strings, native));
        if (strings) env->DeleteLocalRef(strings);
        if (item) env->DeleteLocalRef(item);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->PopLocalFrame(nullptr);
}

template <typename Function>
bool hook_one(JNIEnv *env, zygisk::Api *api, const char *clazz, const char *name,
              const char *signature, Function hook, Function &original) {
    JNINativeMethod method{name, signature, reinterpret_cast<void *>(hook)};
    api->hookJniNativeMethods(env, clazz, &method, 1);
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (!took_original(method.fnPtr, reinterpret_cast<void *>(hook))) return false;
    original = reinterpret_cast<Function>(method.fnPtr);
    return true;
}

// Asks the system's own resources.
template <typename Visitor>
void for_each_rom_package(JNIEnv *env, jobject packages, jmethodID size, jmethodID value_at, Visitor visit) {
    const jint count = packages && !env->ExceptionCheck() ? env->CallIntMethod(packages, size) : 0;
    for (jint i = 0; i < count; ++i) {
        jobject name = env->CallObjectMethod(packages, value_at, i);
        const std::string package = to_string(env, name);
        if (name) env->DeleteLocalRef(name);
        if (hide_package(package) || in_rom_namespace(package)) visit(i, package);
    }
}

void collect_rom_packages(JNIEnv *env) {
    if (env->PushLocalFrame(16) < 0) return env->ExceptionClear();
    jclass manager = env->FindClass("android/content/res/AssetManager");
    jclass sparse = manager ? env->FindClass("android/util/SparseArray") : nullptr;
    if (sparse) {
        jmethodID get_system = env->GetStaticMethodID(manager, "getSystem", "()Landroid/content/res/AssetManager;");
        jmethodID get_packages = get_system ? env->GetMethodID(manager, "getAssignedPackageIdentifiers",
                                                               "()Landroid/util/SparseArray;")
                                            : nullptr;
        jmethodID key_at = get_packages ? env->GetMethodID(sparse, "keyAt", "(I)I") : nullptr;
        jmethodID size = key_at ? env->GetMethodID(sparse, "size", "()I") : nullptr;
        jmethodID value_at = size ? env->GetMethodID(sparse, "valueAt", "(I)Ljava/lang/Object;") : nullptr;
        jmethodID remove_at = value_at ? env->GetMethodID(sparse, "removeAt", "(I)V") : nullptr;
        jobject system = remove_at ? env->CallStaticObjectMethod(manager, get_system) : nullptr;
        jobject packages = system && !env->ExceptionCheck() ? env->CallObjectMethod(system, get_packages) : nullptr;
        for_each_rom_package(env, packages, size, value_at, [&](jint, const std::string &package) {
            g_rom_packages.push_back(package);
        });
        // The IDs of overlays differ from app to app: the first one here may have
        // that of WebView in an app that uses WebView.
        jmethodID get_some = system && !env->ExceptionCheck()
                                 ? env->GetMethodID(manager, "getAssignedPackageIdentifiers",
                                                    "(ZZ)Landroid/util/SparseArray;")
                                 : nullptr;
        packages = get_some
                       ? env->CallObjectMethod(system, get_some, JNI_FALSE, JNI_TRUE)
                       : nullptr;
        for_each_rom_package(env, packages, size, value_at, [&](jint i, const std::string &) {
            g_rom_package_ids.push_back(static_cast<std::uint32_t>(env->CallIntMethod(packages, key_at, i)));
        });
        g_sparse_size = size;
        g_sparse_value_at = value_at;
        g_sparse_remove_at = remove_at;
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->PopLocalFrame(nullptr);
}

int install_name_hooks(JNIEnv *env, zygisk::Api *api) {
    constexpr const char *kAssetManager = "android/content/res/AssetManager";
    constexpr const char *kApkAssets = "android/content/res/ApkAssets";
    int installed = hook_one(env, api, kApkAssets, "nativeGetAssetPath", "(J)Ljava/lang/String;",
                             hook_get_asset_path, g_original_asset_path);
    installed += hook_one(env, api, kApkAssets, "nativeGetDebugName", "(J)Ljava/lang/String;",
                          hook_get_debug_name, g_original_debug_name);
    installed += hook_one(env, api, kAssetManager, "nativeGetResourceStringArray",
                          "(JI)[Ljava/lang/String;", hook_get_string_array,
                          g_original_string_array);
    installed += hook_one(env, api, "android/content/res/StringBlock", "nativeGetString",
                          "(JI)Ljava/lang/String;", hook_get_pool_string,
                          g_original_pool_string);
    installed += hook_one(env, api, kAssetManager, "nativeGetAssignedPackageIdentifiers",
                          "(JZZ)Landroid/util/SparseArray;", hook_get_assigned_packages,
                          g_original_assigned_packages);
    if (android_get_device_api_level() < 34) {
        hook_one(env, api, kApkAssets, "nativeIsUpToDate", "(J)Z", hook_is_up_to_date,
                 g_original_up_to_date);
    }
    return installed;
}
} // namespace

bool install_resource_hook(JNIEnv *env, zygisk::Api *api) {
    if (!env || !api) return false;

    JNINativeMethod methods[] = {
        {"nativeGetResourceIdentifier", "(JLjava/lang/String;Ljava/lang/String;Ljava/lang/String;)I",
         reinterpret_cast<void *>(hook_get_resource_identifier)},
        {"nativeGetResourceValue", "(JISLandroid/util/TypedValue;Z)I",
         reinterpret_cast<void *>(hook_get_resource_value)},
        {"nativeGetResourceName", "(JI)Ljava/lang/String;",
         reinterpret_cast<void *>(hook_get_resource_name)},
        {"nativeGetResourcePackageName", "(JI)Ljava/lang/String;",
         reinterpret_cast<void *>(hook_get_resource_package_name)},
        {"nativeGetResourceTypeName", "(JI)Ljava/lang/String;",
         reinterpret_cast<void *>(hook_get_resource_type_name)},
        {"nativeGetResourceEntryName", "(JI)Ljava/lang/String;",
         reinterpret_cast<void *>(hook_get_resource_entry_name)},
    };
    api->hookJniNativeMethods(env, "android/content/res/AssetManager", methods,
                              static_cast<int>(sizeof(methods) / sizeof(methods[0])));

    const bool identifier_ready =
        took_original(methods[0].fnPtr, reinterpret_cast<void *>(hook_get_resource_identifier));
    const bool value_ready =
        took_original(methods[1].fnPtr, reinterpret_cast<void *>(hook_get_resource_value));
    if (!identifier_ready && !value_ready) {
        log_error("AssetManager resource hook unavailable; the ROM's resources stay visible");
        return false;
    }
    if (identifier_ready) {
        g_original_identifier = reinterpret_cast<GetResourceIdentifierFn>(methods[0].fnPtr);
    }
    if (value_ready) {
        g_original_value = reinterpret_cast<GetResourceValueFn>(methods[1].fnPtr);
    }

    // Name lookups are only used for diagnostics and formatting; keep them as
    // best-effort so a signature change on an odd ROM cannot disable the value
    // filtering above.
    if (took_original(methods[2].fnPtr, reinterpret_cast<void *>(hook_get_resource_name))) {
        g_original_name = reinterpret_cast<GetResourceNameFn>(methods[2].fnPtr);
    }
    if (took_original(methods[3].fnPtr, reinterpret_cast<void *>(hook_get_resource_package_name))) {
        g_original_package_name = reinterpret_cast<GetResourceNameFn>(methods[3].fnPtr);
    }
    if (took_original(methods[4].fnPtr, reinterpret_cast<void *>(hook_get_resource_type_name))) {
        g_original_type_name = reinterpret_cast<GetResourceNameFn>(methods[4].fnPtr);
    }
    if (took_original(methods[5].fnPtr, reinterpret_cast<void *>(hook_get_resource_entry_name))) {
        g_original_entry_name = reinterpret_cast<GetResourceNameFn>(methods[5].fnPtr);
    }

    const int names = install_name_hooks(env, api);
    log_info("resource hooks: identifier=%d value=%d names=%d/5", identifier_ready ? 1 : 0, value_ready ? 1 : 0, names);
    return true;
}

void prepare_resource_hook(JNIEnv *env) {
    collect_framework_pools(env);
    collect_rom_packages(env);
}
