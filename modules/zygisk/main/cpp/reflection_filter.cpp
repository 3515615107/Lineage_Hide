#include "reflection_filter.h"

#include <string>

#include "log.h"
#include "rom_packages.h"

namespace {
// LineageOS adds this public constant to AssetManager; reflection on it is a
// permissionless ROM fingerprint.
constexpr const char *kHiddenField = "LINEAGE_APK_PATH";

using GetFieldByNameFn = jobject (*)(JNIEnv *, jobject, jstring);
using GetFieldsFn = jobjectArray (*)(JNIEnv *, jobject);
using GetFieldsBoolFn = jobjectArray (*)(JNIEnv *, jobject, jboolean);

GetFieldByNameFn g_original_get_declared_field = nullptr;
GetFieldByNameFn g_original_get_public_field = nullptr;
GetFieldsFn g_original_get_declared_fields = nullptr;
GetFieldsBoolFn g_original_get_declared_fields0 = nullptr;
GetFieldsBoolFn g_original_get_declared_fields_unchecked = nullptr;
jmethodID g_field_get_name = nullptr;
jclass g_asset_manager_class = nullptr;
bool g_field_hooks_installed = false;

void clear_jni_exception(JNIEnv *env) {
    if (env && env->ExceptionCheck()) env->ExceptionClear();
}

std::string jstring_to_ascii(JNIEnv *env, jstring value) {
    if (!env || !value) return {};
    const char *chars = env->GetStringUTFChars(value, nullptr);
    if (!chars) {
        clear_jni_exception(env);
        return {};
    }
    try {
        std::string out = chars;
        env->ReleaseStringUTFChars(value, chars);
        return out;
    } catch (...) {
        env->ReleaseStringUTFChars(value, chars);
        return {};
    }
}

bool jstring_equals(JNIEnv *env, jstring value, const char *needle) {
    if (!env || !value || !needle) return false;
    return jstring_to_ascii(env, value) == needle;
}

// Filtering is scoped to AssetManager so unrelated reflection in target apps
// is left alone.  When the class could not be resolved at install time the
// filter falls back to name matching, keeping the fingerprint hidden at the
// cost of touching every class.
bool is_asset_manager_class(JNIEnv *env, jobject clazz) {
    if (!env || !clazz) return false;
    if (!g_asset_manager_class) return true;
    return env->IsSameObject(clazz, g_asset_manager_class);
}

bool field_is_hidden(JNIEnv *env, jobject field) {
    if (!env || !field || !g_field_get_name) return false;
    auto name = static_cast<jstring>(env->CallObjectMethod(field, g_field_get_name));
    if (env->ExceptionCheck()) {
        clear_jni_exception(env);
        if (name) env->DeleteLocalRef(name);
        return false;
    }
    const bool hidden = name && jstring_equals(env, name, kHiddenField);
    if (name) env->DeleteLocalRef(name);
    return hidden;
}

// Returns the original array or a copy without the hidden field.
jobjectArray filter_field_array(JNIEnv *env, jobjectArray fields) {
    if (!env || !fields || env->ExceptionCheck()) return fields;
    const jsize length = env->GetArrayLength(fields);
    if (env->ExceptionCheck() || length <= 0) {
        clear_jni_exception(env);
        return fields;
    }
    jsize dropped = 0;
    for (jsize index = 0; index < length; ++index) {
        jobject field = env->GetObjectArrayElement(fields, index);
        if (!field) continue;
        if (field_is_hidden(env, field)) ++dropped;
        env->DeleteLocalRef(field);
        if (env->ExceptionCheck()) {
            clear_jni_exception(env);
            return fields;
        }
    }
    if (dropped == 0) return fields;

    jclass field_class = env->FindClass("java/lang/reflect/Field");
    if (!field_class || env->ExceptionCheck()) {
        clear_jni_exception(env);
        return fields;
    }
    jobjectArray filtered = env->NewObjectArray(length - dropped, field_class, nullptr);
    if (!filtered || env->ExceptionCheck()) {
        clear_jni_exception(env);
        env->DeleteLocalRef(field_class);
        return fields;
    }
    jsize write = 0;
    for (jsize index = 0; index < length; ++index) {
        jobject field = env->GetObjectArrayElement(fields, index);
        if (!field) continue;
        if (!field_is_hidden(env, field)) {
            env->SetObjectArrayElement(filtered, write++, field);
            if (env->ExceptionCheck()) {
                clear_jni_exception(env);
                env->DeleteLocalRef(field);
                env->DeleteLocalRef(filtered);
                env->DeleteLocalRef(field_class);
                return fields;
            }
        }
        env->DeleteLocalRef(field);
    }
    env->DeleteLocalRef(field_class);
    return filtered;
}

// Throws what ART throws for a field that does not exist.  The runtime's
// message names the class and its dex location ("No field X in class ...;
// (declaration of ... appears in ...)"), so let the original implementation
// fail on a name of the same length and put the requested name back.
void throw_no_such_field(JNIEnv *env, jobject clazz) {
    std::string message = kHiddenField;
    const std::string absent(message.size(), 'Z');
    if (env->PushLocalFrame(8) < 0) return; // OutOfMemoryError is pending
    jstring probe = env->NewStringUTF(absent.c_str());
    if (probe) (void) g_original_get_declared_field(env, clazz, probe);
    jthrowable failure = env->ExceptionOccurred();
    env->ExceptionClear();
    if (failure) {
        jclass throwable = env->GetObjectClass(failure);
        const jmethodID get_message =
            env->GetMethodID(throwable, "getMessage", "()Ljava/lang/String;");
        auto text = get_message
                        ? static_cast<jstring>(env->CallObjectMethod(failure, get_message))
                        : nullptr;
        clear_jni_exception(env);
        std::string original = jstring_to_ascii(env, text);
        const std::size_t position = original.find(absent);
        if (position != std::string::npos) {
            message = original.replace(position, absent.size(), kHiddenField);
        }
    }
    jclass exception = env->FindClass("java/lang/NoSuchFieldException");
    if (exception) env->ThrowNew(exception, message.c_str());
    env->PopLocalFrame(nullptr);
}

jobject hook_get_declared_field(JNIEnv *env, jobject clazz, jstring name) {
    if (!g_original_get_declared_field) return nullptr;
    if (is_asset_manager_class(env, clazz) && jstring_equals(env, name, kHiddenField)) {
        throw_no_such_field(env, clazz);
        return nullptr;
    }
    return g_original_get_declared_field(env, clazz, name);
}

// Class.getField() turns a null result into NoSuchFieldException.
jobject hook_get_public_field(JNIEnv *env, jobject clazz, jstring name) {
    if (!g_original_get_public_field) return nullptr;
    if (is_asset_manager_class(env, clazz) && jstring_equals(env, name, kHiddenField)) {
        return nullptr;
    }
    return g_original_get_public_field(env, clazz, name);
}

jobjectArray hook_get_declared_fields(JNIEnv *env, jobject clazz) {
    if (!g_original_get_declared_fields) return nullptr;
    jobjectArray fields = g_original_get_declared_fields(env, clazz);
    if (!is_asset_manager_class(env, clazz)) return fields;
    return filter_field_array(env, fields);
}

jobjectArray hook_get_declared_fields0(JNIEnv *env, jobject clazz, jboolean public_only) {
    if (!g_original_get_declared_fields0) return nullptr;
    jobjectArray fields = g_original_get_declared_fields0(env, clazz, public_only);
    if (!is_asset_manager_class(env, clazz)) return fields;
    return filter_field_array(env, fields);
}

jobjectArray hook_get_declared_fields_unchecked(JNIEnv *env, jobject clazz, jboolean public_only) {
    if (!g_original_get_declared_fields_unchecked) return nullptr;
    jobjectArray fields =
        g_original_get_declared_fields_unchecked(env, clazz, public_only);
    if (!is_asset_manager_class(env, clazz)) return fields;
    return filter_field_array(env, fields);
}
} // namespace

bool install_field_hooks(JNIEnv *env, zygisk::Api *api) {
    if (g_field_hooks_installed) return true;
    if (!env || !api) return false;

    if (!g_asset_manager_class) {
        jclass local = env->FindClass("android/content/res/AssetManager");
        if (local && !env->ExceptionCheck()) {
            g_asset_manager_class = static_cast<jclass>(env->NewGlobalRef(local));
            clear_jni_exception(env);
        }
        if (local) env->DeleteLocalRef(local);
        clear_jni_exception(env);
    }

    jclass field_class = env->FindClass("java/lang/reflect/Field");
    if (field_class && !env->ExceptionCheck()) {
        g_field_get_name = env->GetMethodID(field_class, "getName", "()Ljava/lang/String;");
    }
    clear_jni_exception(env);

    JNINativeMethod field_methods[] = {
        {"getDeclaredField", "(Ljava/lang/String;)Ljava/lang/reflect/Field;",
         reinterpret_cast<void *>(hook_get_declared_field)},
        {"getPublicFieldRecursive", "(Ljava/lang/String;)Ljava/lang/reflect/Field;",
         reinterpret_cast<void *>(hook_get_public_field)},
        {"getDeclaredFields", "()[Ljava/lang/reflect/Field;",
         reinterpret_cast<void *>(hook_get_declared_fields)},
        {"getDeclaredFields0", "(Z)[Ljava/lang/reflect/Field;",
         reinterpret_cast<void *>(hook_get_declared_fields0)},
        {"getDeclaredFieldsUnchecked", "(Z)[Ljava/lang/reflect/Field;",
         reinterpret_cast<void *>(hook_get_declared_fields_unchecked)},
    };
    api->hookJniNativeMethods(env, "java/lang/Class", field_methods,
                              static_cast<int>(sizeof(field_methods) / sizeof(field_methods[0])));

    int installed = 0;
    if (field_methods[0].fnPtr &&
        field_methods[0].fnPtr != reinterpret_cast<void *>(hook_get_declared_field)) {
        g_original_get_declared_field = reinterpret_cast<GetFieldByNameFn>(field_methods[0].fnPtr);
        ++installed;
    } else {
        log_info("field hook Class.getDeclaredField unavailable");
    }
    if (field_methods[1].fnPtr &&
        field_methods[1].fnPtr != reinterpret_cast<void *>(hook_get_public_field)) {
        g_original_get_public_field = reinterpret_cast<GetFieldByNameFn>(field_methods[1].fnPtr);
        ++installed;
    } else {
        log_info("field hook Class.getPublicFieldRecursive unavailable");
    }
    if (field_methods[2].fnPtr &&
        field_methods[2].fnPtr != reinterpret_cast<void *>(hook_get_declared_fields)) {
        g_original_get_declared_fields = reinterpret_cast<GetFieldsFn>(field_methods[2].fnPtr);
        ++installed;
    } else {
        log_info("field hook Class.getDeclaredFields unavailable");
    }
    if (field_methods[3].fnPtr &&
        field_methods[3].fnPtr != reinterpret_cast<void *>(hook_get_declared_fields0)) {
        g_original_get_declared_fields0 =
            reinterpret_cast<GetFieldsBoolFn>(field_methods[3].fnPtr);
        ++installed;
    } else {
        log_info("field hook Class.getDeclaredFields0 unavailable");
    }
    if (field_methods[4].fnPtr &&
        field_methods[4].fnPtr != reinterpret_cast<void *>(hook_get_declared_fields_unchecked)) {
        g_original_get_declared_fields_unchecked =
            reinterpret_cast<GetFieldsBoolFn>(field_methods[4].fnPtr);
        ++installed;
    } else {
        log_info("field hook Class.getDeclaredFieldsUnchecked unavailable");
    }

    if (installed == 0) {
        log_error("field hooks unavailable; LINEAGE_APK_PATH stays visible");
        return false;
    }
    g_field_hooks_installed = true;
    log_info("LINEAGE_APK_PATH hidden from reflection (%d/5 hooks, scope=%s)", installed,
             g_asset_manager_class ? "AssetManager" : "name-only");
    return true;
}

namespace {
using ClassForNameFn = jclass (*)(JNIEnv *, jclass, jstring, jboolean, jobject);
using FindLoadedClassFn = jclass (*)(JNIEnv *, jclass, jobject, jstring);
ClassForNameFn g_original_class_for_name = nullptr;
FindLoadedClassFn g_original_find_loaded_class = nullptr;

bool is_hidden_class_name(JNIEnv *env, jstring name) {
    return name && hide_boot_class(jstring_to_ascii(env, name));
}

// Fails like a lookup of a class that does not exist, including the cause: let
// the original look for an absent name and put the requested one back.
void throw_class_not_found(JNIEnv *env, jclass clazz, jstring name, jobject loader) {
    const std::string requested = jstring_to_ascii(env, name);
    const std::string wanted(element_class(requested));
    const std::string absent(wanted.size(), 'Z');
    std::string probe_name = requested;
    probe_name.replace(probe_name.find(wanted), wanted.size(), absent);
    if (env->PushLocalFrame(16) < 0) return; // OutOfMemoryError is pending
    jclass exception = env->FindClass("java/lang/ClassNotFoundException");
    jclass throwable = exception ? env->FindClass("java/lang/Throwable") : nullptr;
    const jmethodID get_message =
        throwable ? env->GetMethodID(throwable, "getMessage", "()Ljava/lang/String;") : nullptr;
    const jmethodID get_cause =
        get_message ? env->GetMethodID(throwable, "getCause", "()Ljava/lang/Throwable;") : nullptr;
    const jmethodID create =
        get_cause ? env->GetMethodID(exception, "<init>",
                                     "(Ljava/lang/String;Ljava/lang/Throwable;)V")
                  : nullptr;
    jstring probe = create ? env->NewStringUTF(probe_name.c_str()) : nullptr;
    if (probe) (void) g_original_class_for_name(env, clazz, probe, JNI_FALSE, loader);
    jthrowable failure = env->ExceptionOccurred();
    env->ExceptionClear();
    auto cause = failure ? static_cast<jthrowable>(env->CallObjectMethod(failure, get_cause))
                         : nullptr;
    jobject replacement_cause = nullptr;
    if (cause) {
        std::string text = jstring_to_ascii(
            env, static_cast<jstring>(env->CallObjectMethod(cause, get_message)));
        const std::size_t position = text.find(absent);
        if (position != std::string::npos) text.replace(position, absent.size(), wanted);
        jclass type = env->GetObjectClass(cause);
        const jmethodID with_message = env->GetMethodID(type, "<init>", "(Ljava/lang/String;)V");
        clear_jni_exception(env);
        jstring message = env->NewStringUTF(text.c_str());
        if (with_message && message) replacement_cause = env->NewObject(type, with_message, message);
    }
    clear_jni_exception(env);
    jobject result = create ? env->NewObject(exception, create, name, replacement_cause) : nullptr;
    if (result) {
        env->Throw(static_cast<jthrowable>(result));
    } else if (exception && !env->ExceptionCheck()) {
        env->ThrowNew(exception, requested.c_str());
    }
    env->PopLocalFrame(nullptr);
}

jclass hook_class_for_name(JNIEnv *env, jclass clazz, jstring name, jboolean initialize,
                           jobject loader) {
    if (is_hidden_class_name(env, name)) {
        throw_class_not_found(env, clazz, name, loader);
        return nullptr;
    }
    return g_original_class_for_name(env, clazz, name, initialize, loader);
}

// Consulted first by ClassLoader.loadClass(); null means "ask the parent",
// which ends in Class.classForName().
jclass hook_find_loaded_class(JNIEnv *env, jclass clazz, jobject loader, jstring name) {
    if (is_hidden_class_name(env, name)) return nullptr;
    return g_original_find_loaded_class(env, clazz, loader, name);
}
} // namespace

bool install_class_hooks(JNIEnv *env, zygisk::Api *api) {
    if (!env || !api || g_original_class_for_name) return false;
    JNINativeMethod find_loaded{"findLoadedClass",
                                "(Ljava/lang/ClassLoader;Ljava/lang/String;)Ljava/lang/Class;",
                                reinterpret_cast<void *>(hook_find_loaded_class)};
    api->hookJniNativeMethods(env, "java/lang/VMClassLoader", &find_loaded, 1);
    clear_jni_exception(env);
    if (find_loaded.fnPtr && find_loaded.fnPtr != reinterpret_cast<void *>(hook_find_loaded_class)) {
        g_original_find_loaded_class = reinterpret_cast<FindLoadedClassFn>(find_loaded.fnPtr);
    }
    JNINativeMethod for_name{"classForName",
                             "(Ljava/lang/String;ZLjava/lang/ClassLoader;)Ljava/lang/Class;",
                             reinterpret_cast<void *>(hook_class_for_name)};
    api->hookJniNativeMethods(env, "java/lang/Class", &for_name, 1);
    clear_jni_exception(env);
    if (for_name.fnPtr && for_name.fnPtr != reinterpret_cast<void *>(hook_class_for_name)) {
        g_original_class_for_name = reinterpret_cast<ClassForNameFn>(for_name.fnPtr);
    }
    log_info("ROM classes hidden (forName=%d loadClass=%d)", g_original_class_for_name ? 1 : 0,
             g_original_find_loaded_class ? 1 : 0);
    return g_original_class_for_name && g_original_find_loaded_class;
}
