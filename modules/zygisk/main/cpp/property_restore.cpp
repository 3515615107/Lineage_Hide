#include "property_restore.h"

#include <map>
#include <string>

#include "rom_packages.h"

namespace {
using GetFn = jstring (*)(JNIEnv *, jclass, jstring, jstring);

GetFn g_original_get = nullptr;
std::map<std::string, std::string, std::less<>> g_values;

jstring hook_get(JNIEnv *env, jclass clazz, jstring key, jstring fallback) {
    if (key) {
        if (const char *name = env->GetStringUTFChars(key, nullptr)) {
            const auto entry = g_values.find(std::string_view(name));
            env->ReleaseStringUTFChars(key, name);
            if (entry != g_values.end()) return env->NewStringUTF(entry->second.c_str());
        } else {
            return nullptr; // OutOfMemoryError is pending
        }
    }
    return g_original_get(env, clazz, key, fallback);
}
} // namespace

bool restore_properties(JNIEnv *env, zygisk::Api *api, int list_fd) {
    for (const std::string &line : read_list(list_fd)) {
        const std::size_t separator = line.find('=');
        if (separator == std::string::npos || separator == 0) continue;
        g_values.emplace(line.substr(0, separator), line.substr(separator + 1));
    }
    if (g_values.empty() || !env || !api) return false;
    JNINativeMethod method{"native_get",
                           "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",
                           reinterpret_cast<void *>(hook_get)};
    api->hookJniNativeMethods(env, "android/os/SystemProperties", &method, 1);
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (!method.fnPtr || method.fnPtr == reinterpret_cast<void *>(hook_get)) return false;
    g_original_get = reinterpret_cast<GetFn>(method.fnPtr);
    return true;
}
