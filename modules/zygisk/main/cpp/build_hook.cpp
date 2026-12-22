#include "build_hook.h"

#include "log.h"

namespace {
bool clear_pending_exception(JNIEnv *env) {
    if (env && env->ExceptionCheck()) {
        env->ExceptionClear();
        return true;
    }
    return false;
}
} // namespace

bool apply_build_hardware_override(JNIEnv *env, const std::string &hardware) {
    if (!env || hardware.empty()) return true;
    if (hardware.size() > 512) {
        log_error("Build.HARDWARE override is too long; ignored");
        return false;
    }

    jclass build = env->FindClass("android/os/Build");
    if (!build) {
        clear_pending_exception(env);
        log_error("Build class not found; Build.HARDWARE override skipped");
        return false;
    }

    jfieldID field = env->GetStaticFieldID(build, "HARDWARE", "Ljava/lang/String;");
    if (!field) {
        clear_pending_exception(env);
        log_error("Build.HARDWARE field not found; override skipped");
        env->DeleteLocalRef(build);
        return false;
    }
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        log_error("Failed to resolve Build.HARDWARE; override skipped");
        env->DeleteLocalRef(build);
        return false;
    }

    // Read the field once to force class initialization before replacing it.
    jobject current = env->GetStaticObjectField(build, field);
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        log_error("Failed to read Build.HARDWARE; override skipped");
        env->DeleteLocalRef(build);
        return false;
    }
    if (current) env->DeleteLocalRef(current);

    jstring replacement = env->NewStringUTF(hardware.c_str());
    if (!replacement) {
        clear_pending_exception(env);
        log_error("Failed to allocate Build.HARDWARE value; override skipped");
        env->DeleteLocalRef(build);
        return false;
    }
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        env->DeleteLocalRef(replacement);
        env->DeleteLocalRef(build);
        log_error("Failed to allocate Build.HARDWARE value; override skipped");
        return false;
    }

    env->SetStaticObjectField(build, field, replacement);
    const bool ok = !clear_pending_exception(env);
    env->DeleteLocalRef(replacement);
    env->DeleteLocalRef(build);
    if (!ok) {
        log_error("Failed to override Build.HARDWARE");
        return false;
    }
    log_info("Build.HARDWARE overridden");
    return true;
}
