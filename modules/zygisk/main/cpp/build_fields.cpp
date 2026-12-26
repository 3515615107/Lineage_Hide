#include "build_fields.h"
#include "rom_packages.h"

#include <cstdint>
#include <string>
#include <string_view>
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

// These change only if they name the ROM: other modules give an app the values of another
// device.
constexpr BuildField kDeviceFields[] = {
    {"BRAND", "ro.product.brand"},
    {"DEVICE", "ro.product.device"},
    {"MODEL", "ro.product.model"},
    {"USER", "ro.build.user"},
    {"HOST", "ro.build.host"},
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

// Writes static fields of Build.  They are final, and a write through JNI or
// reflection depends on the release and the target SDK: it may end the process.
// Unsafe stores a value at an offset, as the runtime itself does.
class StaticFields {
public:
    StaticFields(JNIEnv *env, const char *class_name) : env_(env) {
        class_ = env->FindClass(class_name);
        jclass field = class_ ? env->FindClass("java/lang/reflect/Field") : nullptr;
        jclass type = field ? env->FindClass("sun/misc/Unsafe") : nullptr;
        if (type) {
            get_offset_ = env->GetMethodID(field, "getOffset", "()I");
            const jfieldID instance =
                get_offset_ ? env->GetStaticFieldID(type, "theUnsafe", "Lsun/misc/Unsafe;") : nullptr;
            if (instance) put_object_ = env->GetMethodID(type, "putObject", "(Ljava/lang/Object;JLjava/lang/Object;)V");
            if (put_object_) put_boolean_ = env->GetMethodID(type, "putBoolean", "(Ljava/lang/Object;JZ)V");
            if (put_boolean_) unsafe_ = env->GetStaticObjectField(type, instance);
        }
        clear_jni_exception(env);
    }

    void write(const char *name, const std::string &value, bool (*replaces)(std::string_view) = nullptr) {
        const jfieldID id = find(name, "Ljava/lang/String;");
        if (!id || value.empty()) return;
        auto current = static_cast<jstring>(env_->GetStaticObjectField(class_, id));
        const char *text = current ? env_->GetStringUTFChars(current, nullptr) : nullptr;
        const bool same = text && (value == text || (replaces && !replaces(text)));
        if (text) env_->ReleaseStringUTFChars(current, text);
        jstring replacement = same ? nullptr : env_->NewStringUTF(value.c_str());
        const jlong at = replacement ? offset(id) : 0;
        if (at > 0) env_->CallVoidMethod(unsafe_, put_object_, class_, at, replacement);
        clear_jni_exception(env_);
    }

    void write(const char *name, bool value) {
        const jfieldID id = find(name, "Z");
        const jlong at = id ? offset(id) : 0;
        if (at > 0) env_->CallVoidMethod(unsafe_, put_boolean_, class_, at, value ? JNI_TRUE : JNI_FALSE);
        clear_jni_exception(env_);
    }

private:
    jfieldID find(const char *name, const char *type) {
        const jfieldID id = unsafe_ ? env_->GetStaticFieldID(class_, name, type) : nullptr;
        clear_jni_exception(env_);
        return id;
    }

    jlong offset(jfieldID id) {
        jobject field = env_->ToReflectedField(class_, id, JNI_TRUE);
        const jint offset = field ? env_->CallIntMethod(field, get_offset_) : 0;
        return env_->ExceptionCheck() ? 0 : offset;
    }

    JNIEnv *env_;
    jclass class_ = nullptr;
    jobject unsafe_ = nullptr;
    jmethodID get_offset_ = nullptr;
    jmethodID put_object_ = nullptr;
    jmethodID put_boolean_ = nullptr;
};
} // namespace

void sync_build_fields(JNIEnv *env) {
    if (env->ExceptionCheck() || env->PushLocalFrame(64) < 0) return clear_jni_exception(env);
    StaticFields build(env, "android/os/Build");
    for (const BuildField &field : kBuildFields) build.write(field.name, read_property(field.property));
    for (const BuildField &field : kDeviceFields) {
        build.write(field.name, read_property(field.property), contains_rom_name);
    }
    const std::string type = read_property("ro.build.type");
    if (!type.empty()) {
        build.write("IS_USER", type == "user");
        build.write("IS_USERDEBUG", type == "userdebug");
    }
    const std::string debuggable = read_property("ro.debuggable");
    if (!debuggable.empty()) build.write("IS_DEBUGGABLE", debuggable == "1");
    // Like Build.getVendorDeviceIdProperty().
    std::string product = read_property("ro.product.name_for_attestation");
    if (product.empty()) product = read_property("ro.product.vendor.name");
    build.write("PRODUCT_FOR_ATTESTATION", product);
    StaticFields version(env, "android/os/Build$VERSION");
    for (const BuildField &field : kVersionFields) version.write(field.name, read_property(field.property));
    env->PopLocalFrame(nullptr);
}
