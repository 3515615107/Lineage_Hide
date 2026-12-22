#include "binder_hook.h"
#include "broadcast_filter.h"
#include "feature_filter.h"
#include "log.h"
#include "parcel_codec.h"
#include "service_cache.h"
#include "service_filter.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <optional>
#include <pthread.h>
#include <string>
#include <string_view>

#ifndef TF_ONE_WAY
#define TF_ONE_WAY 0x01
#endif

// Upper bound for the parcels we inspect.  Keep the historical 256 KiB
// ceiling so large OEM service/debug enumerations are still filtered.
#define MAX_REPLY_BUF (256 * 1024)

namespace {
using TransactNativeFn = jboolean (*)(JNIEnv *, jobject, jint, jobject, jobject, jint);
TransactNativeFn g_original_transact_native = nullptr;
bool g_jni_hook_installed = false;

constexpr const char *kIServiceManager = "android.os.IServiceManager";
constexpr const char *kIPackageManager = "android.content.pm.IPackageManager";
constexpr const char *kIPermissionManager = "android.permission.IPermissionManager";
constexpr const char *kIActivityManager = "android.app.IActivityManager";

using NamePredicate = parcel_codec::NamePredicate;
using ReplyFilter = std::optional<parcel_codec::Bytes> (*)(const parcel_codec::Bytes &,
                                                           NamePredicate);

// What to do with a transaction.  Codes are resolved from the framework's own
// TRANSACTION_* constants; a rule whose constant is missing stays at code 0
// and never matches.
enum class Action {
    kRewriteName,    // the first argument is a String16 name
    kScanRequest,    // the name is a string somewhere near the start
    kFilterReply,    // the reply enumerates names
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
};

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
    Rule{kIPermissionManager, "getPermissionInfo", Action::kRewriteName, hide_permission, false,
         nullptr, 0},
    Rule{kIActivityManager, "broadcastIntent", Action::kScanRequest, hide_broadcast_action, false,
         nullptr, 0},
    Rule{kIActivityManager, "broadcastIntentWithFeature", Action::kScanRequest,
         hide_broadcast_action, false, nullptr, 0},
    Rule{kIActivityManager, "getContentProvider", Action::kScanRequest, hide_authority, false,
         nullptr, 0},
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
// Offset of the interface descriptor inside a request parcel, or -1 when it
// could not be measured.
jint g_token_offset = -1;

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
        if (rule.code > 0) ++resolved;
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
    // The offset is measured once at install time; common transaction codes are
    // shared by many interfaces, so a mismatch must stay cheap.
    constexpr std::array<jint, 5> kCandidateOffsets = {0, 4, 8, 12, 16};
    const std::array<jint, 1> measured_offset = {g_token_offset};
    const jint *offsets = g_token_offset >= 0 ? measured_offset.data() : kCandidateOffsets.data();
    const std::size_t offset_count =
        g_token_offset >= 0 ? measured_offset.size() : kCandidateOffsets.size();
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
    if (!env->ExceptionCheck() && original_position >= 0 && size <= MAX_REPLY_BUF &&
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
constexpr jint kMinScannedNameLength = 15;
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

jobject filtered_scanned_request(JNIEnv *env, jobject parcel, NamePredicate hide) {
    if (!g_parcel_methods.obtain || !g_parcel_methods.append_from || !g_parcel_methods.recycle ||
        env->ExceptionCheck()) return nullptr;
    const jint size = env->CallIntMethod(parcel, g_parcel_methods.data_size);
    if (env->ExceptionCheck() || size <= 0 || size > MAX_REPLY_BUF) {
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
    const jint limit = size < kMaxScanBytes ? size : kMaxScanBytes;
    for (jint position = 0; copy && !env->ExceptionCheck() && position <= limit - 4;
         position += 4) {
        env->CallVoidMethod(copy, g_parcel_methods.set_data_position, position);
        if (env->ExceptionCheck()) {
            clear_jni_exception(env);
            break;
        }
        const jint length = env->CallIntMethod(copy, g_parcel_methods.read_int);
        if (env->ExceptionCheck()) {
            clear_jni_exception(env);
            continue;
        }
        if (length < kMinScannedNameLength || length > kMaxScannedNameLength) continue;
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
    if (env->ExceptionCheck() || size < 8 || size > MAX_REPLY_BUF) {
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

const Rule *find_rule(JNIEnv *env, jint code, jobject data_obj, jint *name_position) {
    for (const Rule &rule : g_rules) {
        if (rule.code != code || code <= 0) continue;
        if (!init_parcel_methods(env)) return nullptr;
        const jint position = interface_name_position(env, data_obj, rule.descriptor);
        if (position < 0) continue;
        *name_position = position;
        return &rule;
    }
    return nullptr;
}

jboolean hook_transact_native(JNIEnv *env, jobject thiz, jint code, jobject data_obj, jobject reply_obj,
                              jint flags) {
    if (!g_original_transact_native) return JNI_FALSE;
    if (!env || env->ExceptionCheck() || !data_obj || (flags & TF_ONE_WAY) != 0) {
        return g_original_transact_native(env, thiz, code, data_obj, reply_obj, flags);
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
        } else if (rule && rule->action == Action::kScanRequest) {
            request = filtered_scanned_request(env, data_obj, rule->hide);
        }
    } catch (...) {
        clear_jni_exception(env);
    }

    const jboolean result = g_original_transact_native(env, thiz, code, request ? request : data_obj,
                                                       reply_obj, flags);
    if (request) recycle_request(env, request);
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

// Measures where writeInterfaceToken() puts the descriptor on this release by
// writing one and looking for it.
void measure_token_offset(JNIEnv *env) {
    if (!g_parcel_methods.obtain || !g_parcel_methods.recycle || !g_parcel_methods.marshall) return;
    if (env->PushLocalFrame(8) < 0) {
        clear_jni_exception(env);
        return;
    }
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
                if (std::memcmp(tail, kEncoded, sizeof(tail)) == 0) g_token_offset = offset;
            }
        }
        clear_jni_exception(env);
        env->CallVoidMethod(parcel, g_parcel_methods.recycle);
    }
    clear_jni_exception(env);
    env->PopLocalFrame(nullptr);
}

} // namespace

bool install_jni_hook(JNIEnv *env, zygisk::Api *api) {
    if (g_jni_hook_installed) return true;
    if (!env || !api || !init_parcel_methods(env)) {
        log_error("JNI BinderProxy hook unavailable: Parcel methods not found");
        return false;
    }
    init_transactions(env);
    measure_token_offset(env);
    if (!init_caller_methods(env)) {
        log_error("caller classification unavailable; direct service lookups left unchanged");
    }

    jclass binder_proxy = env->FindClass("android/os/BinderProxy");
    if (!binder_proxy) {
        clear_jni_exception(env);
        log_error("JNI BinderProxy hook unavailable: class not found");
        return false;
    }
    const jmethodID transact = env->GetMethodID(
        binder_proxy, "transactNative", "(ILandroid/os/Parcel;Landroid/os/Parcel;I)Z");
    if (env->ExceptionCheck() || !transact) {
        clear_jni_exception(env);
        env->DeleteLocalRef(binder_proxy);
        log_error("JNI BinderProxy hook unavailable: transactNative signature changed");
        return false;
    }

    JNINativeMethod method{"transactNative", "(ILandroid/os/Parcel;Landroid/os/Parcel;I)Z",
                           reinterpret_cast<void *>(hook_transact_native)};
    api->hookJniNativeMethods(env, "android/os/BinderProxy", &method, 1);
    env->DeleteLocalRef(binder_proxy);
    clear_jni_exception(env);

    auto original = reinterpret_cast<TransactNativeFn>(method.fnPtr);
    if (!original || original == hook_transact_native) {
        log_error("JNI BinderProxy hook did not return original function");
        return false;
    }
    g_original_transact_native = original;
    g_jni_hook_installed = true;
    log_info("BinderProxy.transactNative hook installed");
    return true;
}
