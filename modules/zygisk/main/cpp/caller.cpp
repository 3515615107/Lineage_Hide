#include "caller.h"

#include "rom_packages.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <pthread.h>
#include <string>
#include <string_view>

namespace {
struct {
    jclass thread, class_class;
    jobject framework_loader;
    jmethodID current_thread, get_stack_trace, get_class_name, for_name, get_class_loader;
} g{};
bool g_ready = false;
// Set while a thread looks at its callers.  Not thread_local: for versions before Android 10
// the compiler makes that a key with a destructor in this library, which SUSFS hides from
// the memory map, so an app would find a pointer into memory that seems not to exist.
pthread_key_t g_checking;

bool is_checking() { return pthread_getspecific(g_checking) != nullptr; }
void set_checking(bool checking) {
    pthread_setspecific(g_checking, reinterpret_cast<void *>(static_cast<std::uintptr_t>(checking)));
}

void clear_exception(JNIEnv *env) {
    if (env->ExceptionCheck()) env->ExceptionClear();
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

// What lies between somebody who looks something up and our hooks.
bool is_plumbing(std::string_view name) {
    constexpr std::string_view kPrefixes[] = {
        "android.os.BinderProxy", "android.os.ServiceManager", "android.os.IServiceManager$",
        // These load a class that the app names.
        "android.app.AppComponentFactory", "android.app.Fragment", "android.app.Instrumentation",
        "android.os.Parcel", "android.view.LayoutInflater", "java.io.ObjectInputStream",
        "android.content.Context", "android.content.res.", "dalvik.system.", "java.lang.BootClassLoader",
        "java.lang.Class", "java.lang.Thread", "java.lang.VMClassLoader", "java.lang.invoke.",
        "java.lang.reflect.", "jdk.internal.reflect.", "libcore.reflect.", "sun.reflect.",
    };
    return std::any_of(std::begin(kPrefixes), std::end(kPrefixes),
                       [&](std::string_view prefix) { return name.starts_with(prefix); });
}

// The boot class loader finds only what comes with Android.
bool is_framework_name(JNIEnv *env, jstring name) {
    jobject found = env->CallStaticObjectMethod(g.class_class, g.for_name, name, JNI_FALSE, nullptr);
    clear_exception(env);
    if (found) env->DeleteLocalRef(found);
    return found != nullptr;
}

enum class Answer { kContinue, kYes, kNo };

// Asks about each caller, the innermost first.
template <typename Visitor>
bool walk(JNIEnv *env, Visitor visit, bool at_end) {
    if (!g_ready || is_checking() || env->ExceptionCheck() || env->PushLocalFrame(8) < 0) {
        if (!g_ready || !is_checking()) clear_exception(env);
        return false;
    }
    set_checking(true);
    jobject thread = env->CallStaticObjectMethod(g.thread, g.current_thread);
    auto stack = thread && !env->ExceptionCheck()
                     ? static_cast<jobjectArray>(env->CallObjectMethod(thread, g.get_stack_trace))
                     : nullptr;
    Answer answer = stack && !env->ExceptionCheck() ? Answer::kContinue : Answer::kNo;
    const jsize count = answer == Answer::kContinue ? env->GetArrayLength(stack) : 0;
    for (jsize i = 0; i < count && answer == Answer::kContinue; ++i) {
        jobject element = env->GetObjectArrayElement(stack, i);
        auto name = static_cast<jstring>(env->CallObjectMethod(element, g.get_class_name));
        if (env->ExceptionCheck() || !name) {
            answer = Answer::kNo;
            break;
        }
        answer = visit(name, to_string(env, name));
        env->DeleteLocalRef(name);
        env->DeleteLocalRef(element);
    }
    clear_exception(env);
    env->PopLocalFrame(nullptr);
    set_checking(false);
    return answer == Answer::kContinue ? at_end : answer == Answer::kYes;
}
} // namespace

bool prepare_caller_check(JNIEnv *env) {
    if (g_ready) return true;
    if (env->PushLocalFrame(8) < 0) {
        clear_exception(env);
        return false;
    }
    jclass thread = env->FindClass("java/lang/Thread");
    jclass element = thread ? env->FindClass("java/lang/StackTraceElement") : nullptr;
    jclass class_class = element ? env->FindClass("java/lang/Class") : nullptr;
    if (class_class) {
        g.current_thread = env->GetStaticMethodID(thread, "currentThread", "()Ljava/lang/Thread;");
        if (g.current_thread) {
            g.get_stack_trace = env->GetMethodID(thread, "getStackTrace", "()[Ljava/lang/StackTraceElement;");
        }
        if (g.get_stack_trace) {
            g.get_class_name = env->GetMethodID(element, "getClassName", "()Ljava/lang/String;");
        }
        if (g.get_class_name) {
            g.for_name = env->GetStaticMethodID(class_class, "forName",
                                                "(Ljava/lang/String;ZLjava/lang/ClassLoader;)Ljava/lang/Class;");
        }
        if (g.for_name) {
            g.get_class_loader = env->GetMethodID(class_class, "getClassLoader", "()Ljava/lang/ClassLoader;");
        }
        if (g.get_class_loader) {
            jobject loader = env->CallObjectMethod(thread, g.get_class_loader);
            g.framework_loader = loader ? env->NewGlobalRef(loader) : nullptr;
            g.thread = static_cast<jclass>(env->NewGlobalRef(thread));
            g.class_class = static_cast<jclass>(env->NewGlobalRef(class_class));
            g_ready = !env->ExceptionCheck() && g.framework_loader && g.thread && g.class_class &&
                      pthread_key_create(&g_checking, nullptr) == 0;
        }
    }
    clear_exception(env);
    env->PopLocalFrame(nullptr);
    return g_ready;
}

bool called_by_app(JNIEnv *env) {
    // Native code calls without a frame of its own; that of Android does not look
    // for the ROM in this way.
    return walk(env, [&](jstring name, const std::string &text) {
        if (is_plumbing(text)) return Answer::kContinue;
        return is_framework_name(env, name) ? Answer::kNo : Answer::kYes;
    }, true);
}

bool called_by_rom_class(JNIEnv *env) {
    return walk(env, [&](jstring name, const std::string &text) {
        if (!is_framework_name(env, name)) return Answer::kNo;
        return contains_rom_name(text) ? Answer::kYes : Answer::kContinue;
    }, false);
}

bool is_framework_class(JNIEnv *env, jclass clazz) {
    if (!g_ready || !clazz) return false;
    jobject loader = env->CallObjectMethod(clazz, g.get_class_loader);
    clear_exception(env);
    const bool same = loader && env->IsSameObject(loader, g.framework_loader);
    if (loader) env->DeleteLocalRef(loader);
    return same;
}

bool checking_caller() { return g_ready && is_checking(); }
