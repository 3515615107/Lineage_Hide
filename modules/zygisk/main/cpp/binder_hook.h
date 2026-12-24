#pragma once

#include <jni.h>
#include <string_view>

#include "zygisk.hpp"

// Installs the preferred BinderProxy.transactNative hook. This path receives
// the framework-owned Java Parcel objects directly, does not take native
// ownership, and leaves libbinder's PLT/GOT relocation tables untouched.
// Returns false when the framework API is unavailable, in which case Binder
// filtering is skipped for this process.  Call from preAppSpecialize.
// If system_server filters its answers (server_filter.h), only the lists of
// Android's service manager are left to do.
bool install_jni_hook(JNIEnv *env, zygisk::Api *api, bool system_filter_active);
// Looks up the framework's classes, and puts the hook into use.  Which of them
// zygote has initialized depends on the release and the ROM, and an initializer
// may open /dev/binder.  Before the process has its own identity, that makes the
// kernel refuse every transaction of the app, so call this from
// postAppSpecialize.
void prepare_binder_hook(JNIEnv *env);

// The same rules on the other side, in system_server.
using Transact = jboolean (*)(JNIEnv *env, jobject target, jint code, jobject data, jobject reply,
                              jint flags);
struct ServerCallbacks {
    // Gets the request of IServiceManager.addService(), whose arguments start at
    // position, and returns the one to send instead, or null.
    jobject (*change_registration)(JNIEnv *env, jobject request, jint position);
    // Returns the wrapper of a service, or null for any other binder.
    jobject (*wrapper_of)(JNIEnv *env, jobject binder);
    // Returns the service of a wrapper, and any other binder as it is.
    jobject (*service_of)(JNIEnv *env, jobject binder);
    // Calls the service behind the wrapper.
    Transact forward;
};
// Hooks the registration of services, and exchanges service and wrapper wherever
// a binder leaves or enters the process.  Code in system_server therefore only
// ever sees the service itself, whose class it may rely on.
// The first function is for preServerSpecialize, the second one for
// postServerSpecialize.
bool install_server_hook(JNIEnv *env, zygisk::Api *api);
void prepare_server_hook(JNIEnv *env, const ServerCallbacks &callbacks);
// Calls target on behalf of the app uid, and filters the request and the reply.
jboolean filter_transaction(JNIEnv *env, jobject target, jint uid, jint code, jobject data,
                            jobject reply, jint flags, bool answers_package_queries);
// Puts names that rewritten hides from the service back into its reply.
void restore_request_names(JNIEnv *env, jobject original, jobject rewritten, jobject reply);
// What the rules demand for an interface; the constants of FilteredService.java.
enum ServiceKind : jint {
    kFiltered = 1,
    kAnswersPackageQueries = 2,  // given the name of a package
    kTakesIntents = 4,
};
jint service_kind(std::string_view descriptor);
