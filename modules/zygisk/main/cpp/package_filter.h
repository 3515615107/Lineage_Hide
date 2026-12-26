#pragma once

#include "cert_scrub.h"

#include <jni.h>
#include <optional>

// Removes the ROM's packages from replies that carry package data, and what
// identifies the ROM from the remaining packages: overlay paths, permissions,
// components, signing certificates and the launcher's label.
//
// The framework's own classes read and write the reply, so its layout, which
// changes with every release, does not matter here.
namespace package_filter {

enum class Reply {
    kNone,
    kSlice,          // ParceledListSlice
    kPackages,       // PackageInfoList since Android 17, before that like kSlice
    kActivities,     // like kSlice, but never turns into "no activity"
    kPackageInfo,    // one nullable object
    kApplicationInfo,
    kActivityInfo,
    kServiceInfo,
    kProviderInfo,
    kResolveInfo,
    kResolveActivity,    // like kResolveInfo, but never turns into "no activity"
    kLauncherActivity,
    kString,
    kStringArray,
    kStringArrayOrNull,  // null when nothing is left
    kComponentStrings,   // String[] of "package/class"
    kStringPositions,  // String[] whose positions matter
    kNativeStringPositions,  // likewise, for native callers, which expect no null
    kStringList,
    kHomeActivities,       // ComponentName, out List<ResolveInfo>
    kPreferredActivities,  // int, out List<IntentFilter>, out List<ComponentName>
    kInputMethods,         // InputMethodInfoSafeList
    kInputMethodList,      // List<InputMethodInfo>
    kChangedPackages,
    kSpellChecker,
    kSpellCheckers,  // SpellCheckerInfo[]
    // The WebView loader compares the certificate in this reply with the one
    // PackageManager returns, so both have to be scrubbed.
    kWebViewProvider,
    kNativePackage,   // PackageInfoNative, the AIDL variant for native callers
    kNativePackages,
    kUsageEvents,
};

// Looks up classes and fields; call right after specialization, see
// prepare_binder_hook().
bool init(JNIEnv *env);
bool ready();

// Rewrites reply in place and leaves its position at 0.  resolver supplies the
// ActivityInfo that stands in when only hidden activities match; it may return
// null.
void filter(JNIEnv *env, jobject reply, Reply kind, jobject (*resolver)(JNIEnv *env, void *cookie),
            void *cookie);

// For a question about the certificate with this digest; see cert_scrub.h.
std::optional<cert_scrub::Digest> exchange_digest(const cert_scrub::Digest &asked);

// Reads the ActivityInfo of a getActivityInfo() reply; null if there is none.
jobject read_activity(JNIEnv *env, jobject reply);

} // namespace package_filter
