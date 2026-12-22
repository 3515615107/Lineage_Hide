#include "build_fields.h"

#include <cstdint>
#include <string>
#include <sys/system_properties.h>

namespace {
struct BuildField {
    const char *name;
    const char *property;
};

constexpr BuildField kBuildFields[] = {
    {"ID", "ro.build.id"},
    {"DISPLAY", "ro.build.display.id"},
    {"PRODUCT", "ro.product.name"},
    {"TYPE", "ro.build.type"},
    {"TAGS", "ro.build.tags"},
    {"FINGERPRINT", "ro.build.fingerprint"},
};

constexpr BuildField kVersionFields[] = {
    {"INCREMENTAL", "ro.build.version.incremental"},
};

void clear_jni_exception(JNIEnv *env) {
    if (env->ExceptionCheck()) env->ExceptionClear();
}

std::string read_property(const char *name) {
    std::string value;
    const prop_info *info = __system_property_find(name);
    if (!info) return value;
    __system_property_read_callback(
        info,
        [](void *cookie, const char *, const char *text, std::uint32_t) {
            *static_cast<std::string *>(cookie) = text;
        },
        &value);
    return value;
}

void sync_field(JNIEnv *env, jclass clazz, const BuildField &field) {
    const std::string expected = read_property(field.property);
    if (expected.empty()) return;
    const jfieldID id = env->GetStaticFieldID(clazz, field.name, "Ljava/lang/String;");
    if (!id) return clear_jni_exception(env);
    auto current = static_cast<jstring>(env->GetStaticObjectField(clazz, id));
    if (current) {
        const char *text = env->GetStringUTFChars(current, nullptr);
        const bool same = text && expected == text;
        if (text) env->ReleaseStringUTFChars(current, text);
        env->DeleteLocalRef(current);
        if (same) return;
    }
    jstring value = env->NewStringUTF(expected.c_str());
    if (value) {
        env->SetStaticObjectField(clazz, id, value);
        env->DeleteLocalRef(value);
    }
    clear_jni_exception(env);
}

void sync_boolean(JNIEnv *env, jclass clazz, const char *name, bool value) {
    const jfieldID id = env->GetStaticFieldID(clazz, name, "Z");
    if (id) env->SetStaticBooleanField(clazz, id, value ? JNI_TRUE : JNI_FALSE);
    clear_jni_exception(env);
}
} // namespace

void sync_build_fields(JNIEnv *env) {
    if (!env || env->ExceptionCheck()) return;
    if (jclass build = env->FindClass("android/os/Build")) {
        for (const BuildField &field : kBuildFields) sync_field(env, build, field);
        const std::string type = read_property("ro.build.type");
        if (!type.empty()) {
            sync_boolean(env, build, "IS_USER", type == "user");
            sync_boolean(env, build, "IS_USERDEBUG", type == "userdebug");
        }
        env->DeleteLocalRef(build);
    }
    clear_jni_exception(env);
    if (jclass version = env->FindClass("android/os/Build$VERSION")) {
        for (const BuildField &field : kVersionFields) sync_field(env, version, field);
        env->DeleteLocalRef(version);
    }
    clear_jni_exception(env);
}
