#include "property_restore.h"

#include <android/api-level.h>

#include <array>
#include <cerrno>
#include <cstdlib>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "rom_packages.h"

namespace {
std::map<std::string, std::string, std::less<>> g_values;

// The original value of one of the ROM's properties, or null.  An exception may be
// pending afterwards.
const char *original_value(JNIEnv *env, jstring key) {
    const char *name = key ? env->GetStringUTFChars(key, nullptr) : nullptr;
    if (!name) return nullptr;
    const auto entry = g_values.find(std::string_view(name));
    env->ReleaseStringUTFChars(key, name);
    return entry != g_values.end() ? entry->second.c_str() : nullptr;
}

// Like Android's own ParseInt() and ParseBool().
template <typename Value>
std::optional<Value> parse(const char *text) {
    char *end = nullptr;
    errno = 0;
    const long long value = std::strtoll(text, &end, 0);
    if (errno != 0 || end == text || *end != '\0' || value < std::numeric_limits<Value>::min() ||
        value > std::numeric_limits<Value>::max()) {
        return std::nullopt;
    }
    return static_cast<Value>(value);
}

template <>
std::optional<jboolean> parse(const char *text) {
    const std::string_view value(text);
    for (std::string_view yes : {"1", "y", "yes", "on", "true"}) {
        if (value == yes) return JNI_TRUE;
    }
    for (std::string_view no : {"0", "n", "no", "off", "false"}) {
        if (value == no) return JNI_FALSE;
    }
    return std::nullopt;
}

using GetFn = jstring (*)(JNIEnv *, jclass, jstring);
using GetOrFn = jstring (*)(JNIEnv *, jclass, jstring, jstring);
template <typename Value>
using ParsedFn = Value (*)(JNIEnv *, jclass, jstring, Value);

GetFn g_original_get = nullptr;
GetOrFn g_original_get_or = nullptr;
template <typename Value>
ParsedFn<Value> g_original_parsed = nullptr;

jstring hook_get(JNIEnv *env, jclass clazz, jstring key) {
    if (const char *value = original_value(env, key)) return env->NewStringUTF(value);
    return env->ExceptionCheck() ? nullptr : g_original_get(env, clazz, key);
}

jstring hook_get_or(JNIEnv *env, jclass clazz, jstring key, jstring fallback) {
    if (const char *value = original_value(env, key)) return env->NewStringUTF(value);
    return env->ExceptionCheck() ? nullptr : g_original_get_or(env, clazz, key, fallback);
}

template <typename Value>
Value hook_parsed(JNIEnv *env, jclass clazz, jstring key, Value fallback) {
    if (const char *value = original_value(env, key)) return parse<Value>(value).value_or(fallback);
    return env->ExceptionCheck() ? fallback : g_original_parsed<Value>(env, clazz, key, fallback);
}

// Leaves original at null if there is no such method.
template <typename Fn>
void hook(JNIEnv *env, zygisk::Api *api, const char *name, const char *signature, Fn replacement,
          Fn &original) {
    JNINativeMethod method{name, signature, reinterpret_cast<void *>(replacement)};
    api->hookJniNativeMethods(env, "android/os/SystemProperties", &method, 1);
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (method.fnPtr != reinterpret_cast<void *>(replacement)) original = reinterpret_cast<Fn>(method.fnPtr);
}
} // namespace

bool restore_properties(JNIEnv *env, zygisk::Api *api, int list_fd) {
    for (const std::string &line : read_list(list_fd)) {
        const std::size_t separator = line.find('=');
        if (separator == std::string::npos || separator == 0) continue;
        g_values.emplace(line.substr(0, separator), line.substr(separator + 1));
    }
    if (g_values.empty() || !env || !api) return false;
    hook(env, api, "native_get", "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;", hook_get_or,
         g_original_get_or);
    // Later versions call the other one from Java.
    if (android_get_device_api_level() < 30) {
        hook(env, api, "native_get", "(Ljava/lang/String;)Ljava/lang/String;", hook_get, g_original_get);
    }
    hook(env, api, "native_get_int", "(Ljava/lang/String;I)I", hook_parsed<jint>, g_original_parsed<jint>);
    hook(env, api, "native_get_long", "(Ljava/lang/String;J)J", hook_parsed<jlong>, g_original_parsed<jlong>);
    hook(env, api, "native_get_boolean", "(Ljava/lang/String;Z)Z", hook_parsed<jboolean>,
         g_original_parsed<jboolean>);
    return g_original_get_or || g_original_get || g_original_parsed<jint> || g_original_parsed<jlong> ||
           g_original_parsed<jboolean>;
}
