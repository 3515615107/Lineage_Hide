#include "package_filter.h"

#include "cert_scrub.h"
#include "log.h"
#include "rom_packages.h"

#include <string>
#include <string_view>
#include <sys/system_properties.h>
#include <vector>

namespace package_filter {
namespace {
constexpr const char *kString = "Ljava/lang/String;";
constexpr const char *kStrings = "[Ljava/lang/String;";

bool clear_exception(JNIEnv *env) {
    if (!env->ExceptionCheck()) return false;
    env->ExceptionClear();
    return true;
}

struct Class {
    jclass ref = nullptr;
    jobject creator = nullptr;

    void find(JNIEnv *env, const char *name) {
        jclass local = env->FindClass(name);
        if (clear_exception(env) || !local) return;
        ref = static_cast<jclass>(env->NewGlobalRef(local));
        for (const char *type : {"Landroid/os/Parcelable$Creator;",
                                 "Landroid/os/Parcelable$ClassLoaderCreator;"}) {
            jfieldID field = env->GetStaticFieldID(local, "CREATOR", type);
            if (clear_exception(env) || !field) continue;
            jobject value = env->GetStaticObjectField(local, field);
            if (value) creator = env->NewGlobalRef(value);
            env->DeleteLocalRef(value);
            break;
        }
        env->DeleteLocalRef(local);
    }
    jfieldID field(JNIEnv *env, const char *name, const char *signature) const {
        if (!ref) return nullptr;
        jfieldID id = env->GetFieldID(ref, name, signature);
        return clear_exception(env) ? nullptr : id;
    }
    jmethodID method(JNIEnv *env, const char *name, const char *signature) const {
        if (!ref) return nullptr;
        jmethodID id = env->GetMethodID(ref, name, signature);
        return clear_exception(env) ? nullptr : id;
    }
    jmethodID static_method(JNIEnv *env, const char *name, const char *signature) const {
        if (!ref) return nullptr;
        jmethodID id = env->GetStaticMethodID(ref, name, signature);
        return clear_exception(env) ? nullptr : id;
    }
};

struct {
    Class string, parcel, slice, package_list, array_list, list, array_set;
    Class package, application, item, component, activity, service, provider, resolve, permission,
        instrumentation, library, versioned, signature, signing_info, signing_details, launcher,
        component_name, widget, accessibility, input_method, input_methods, property, intent_filter,
        changed_packages, spell_checker, webview_provider, native_package, native_signing, native_signature,
        usage_stats, usage_bucket, usage_events, usage_event;

    jmethodID read_exception, write_no_exception, read_typed, write_typed, read_string, write_string,
        read_int, write_int, create_strings, write_strings, create_string_list, write_string_list,
        create_typed_list, write_typed_list, create_typed_array, write_typed_array, set_data_position, set_data_size;
    jmethodID slice_new, slice_list, package_list_new, list_get, list_size, list_new, list_add, set_new, set_add;

    jfieldID package_name, package_application, package_permissions, package_requested,
        package_requested_flags, package_signatures, package_signing, package_activities,
        package_receivers, package_services, package_providers;
    jfieldID application_resource_dirs, application_overlay_paths, application_libraries;
    jfieldID item_name, item_package, item_label, item_label_res, component_application;
    jfieldID resolve_activity, resolve_service, resolve_provider;
    jmethodID resolve_new;
    jfieldID signing_info_details, details_signatures, details_past, details_keys, signature_bytes;
    jmethodID signature_key;
    jfieldID library_name, library_package, library_declaring, library_dependents,
        library_optional_dependents, versioned_name;
    jfieldID launcher_activity, component_package, widget_provider, widget_activity,
        accessibility_resolve, input_method_resolve, property_package, changed_names,
        spell_checker_resolve, webview_package, native_name, native_signing_info, native_signers,
        native_signature_bytes, usage_stats_package, usage_bucket_package, usage_events_list,
        usage_events_count, usage_event_package, usage_event_class, usage_event_root;
    jmethodID input_methods_extract, input_methods_create;
} g;
bool g_ready = false;
std::string g_manufacturer;

std::string to_string(JNIEnv *env, jobject value) {
    std::string out;
    if (!value) return out;
    auto text = static_cast<jstring>(value);
    const jsize length = env->GetStringUTFLength(text);
    out.resize(static_cast<std::size_t>(length) + 1);
    env->GetStringUTFRegion(text, 0, env->GetStringLength(text), out.data());
    out.resize(static_cast<std::size_t>(length));
    return out;
}

jobject get(JNIEnv *env, jobject object, jfieldID field) {
    return object && field ? env->GetObjectField(object, field) : nullptr;
}

std::string get_string(JNIEnv *env, jobject object, jfieldID field) {
    jobject value = get(env, object, field);
    std::string out = to_string(env, value);
    if (value) env->DeleteLocalRef(value);
    return out;
}

using Predicate = bool (*)(std::string_view);

// Drops matching strings; an int[] field that runs in parallel is kept in step.
void filter_strings(JNIEnv *env, jobject object, jfieldID field, Predicate hide,
                    jfieldID parallel = nullptr) {
    auto values = static_cast<jobjectArray>(get(env, object, field));
    if (!values) return;
    const jsize count = env->GetArrayLength(values);
    std::vector<jsize> kept;
    for (jsize i = 0; i < count; ++i) {
        jobject value = env->GetObjectArrayElement(values, i);
        if (!hide(to_string(env, value))) kept.push_back(i);
        if (value) env->DeleteLocalRef(value);
    }
    if (static_cast<jsize>(kept.size()) != count) {
        const auto size = static_cast<jsize>(kept.size());
        jobjectArray replacement = env->NewObjectArray(size, g.string.ref, nullptr);
        for (jsize i = 0; replacement && i < size; ++i) {
            jobject value = env->GetObjectArrayElement(values, kept[static_cast<std::size_t>(i)]);
            env->SetObjectArrayElement(replacement, i, value);
            if (value) env->DeleteLocalRef(value);
        }
        env->SetObjectField(object, field, replacement);
        auto flags = static_cast<jintArray>(get(env, object, parallel));
        if (flags && env->GetArrayLength(flags) == count) {
            std::vector<jint> all(static_cast<std::size_t>(count));
            env->GetIntArrayRegion(flags, 0, count, all.data());
            std::vector<jint> rest;
            for (jsize i : kept) rest.push_back(all[static_cast<std::size_t>(i)]);
            jintArray shorter = env->NewIntArray(size);
            if (shorter) {
                env->SetIntArrayRegion(shorter, 0, size, rest.data());
                env->SetObjectField(object, parallel, shorter);
                env->DeleteLocalRef(shorter);
            }
        }
        if (flags) env->DeleteLocalRef(flags);
        if (replacement) env->DeleteLocalRef(replacement);
    }
    env->DeleteLocalRef(values);
}

bool scrub_signatures(JNIEnv *env, jobject holder, jfieldID field, jfieldID bytes_field) {
    auto signatures = static_cast<jobjectArray>(get(env, holder, field));
    if (!signatures) return false;
    bool changed = false;
    const jsize count = env->GetArrayLength(signatures);
    for (jsize i = 0; i < count; ++i) {
        jobject signature = env->GetObjectArrayElement(signatures, i);
        auto raw = static_cast<jbyteArray>(get(env, signature, bytes_field));
        if (raw) {
            cert_scrub::Bytes bytes(static_cast<std::size_t>(env->GetArrayLength(raw)));
            env->GetByteArrayRegion(raw, 0, static_cast<jsize>(bytes.size()),
                                    reinterpret_cast<jbyte *>(bytes.data()));
            if (const auto scrubbed = cert_scrub::scrub_certificate(bytes, rom_signers(), g_manufacturer)) {
                const auto size = static_cast<jsize>(scrubbed->size());
                jbyteArray replacement = env->NewByteArray(size);
                if (replacement) {
                    env->SetByteArrayRegion(replacement, 0, size,
                                            reinterpret_cast<const jbyte *>(scrubbed->data()));
                    env->SetObjectField(signature, bytes_field, replacement);
                    env->DeleteLocalRef(replacement);
                    changed = true;
                }
            }
            env->DeleteLocalRef(raw);
        }
        if (signature) env->DeleteLocalRef(signature);
    }
    env->DeleteLocalRef(signatures);
    return changed;
}

void scrub_signing_info(JNIEnv *env, jobject info) {
    jobject details = get(env, info, g.signing_info_details);
    if (!details) return;
    const bool changed = scrub_signatures(env, details, g.details_signatures, g.signature_bytes);
    scrub_signatures(env, details, g.details_past, g.signature_bytes);
    jobject keys = changed ? get(env, details, g.details_keys) : nullptr;
    if (keys && g.set_new && g.signature_key) {
        // SigningInfo.getPublicKeys() must match the certificates.
        jobject set = env->NewObject(g.array_set.ref, g.set_new);
        auto signatures = static_cast<jobjectArray>(get(env, details, g.details_signatures));
        for (jsize i = 0; set && signatures && i < env->GetArrayLength(signatures); ++i) {
            jobject signature = env->GetObjectArrayElement(signatures, i);
            jobject key = env->CallObjectMethod(signature, g.signature_key);
            if (!clear_exception(env) && key) env->CallBooleanMethod(set, g.set_add, key);
            if (key) env->DeleteLocalRef(key);
            env->DeleteLocalRef(signature);
        }
        if (!clear_exception(env) && set) env->SetObjectField(details, g.details_keys, set);
    }
    env->DeleteLocalRef(details);
}

void scrub_application(JNIEnv *env, jobject application) {
    if (!application) return;
    filter_strings(env, application, g.application_resource_dirs, hide_system_path);
    filter_strings(env, application, g.application_overlay_paths, hide_system_path);
    filter_strings(env, application, g.application_libraries, hide_system_path);
    // The ROM's launcher keeps the AOSP package name but not its label.
    if (g.item_label && get_string(env, application, g.item_package) == "com.android.launcher3") {
        jstring label = env->NewStringUTF("Launcher3");
        env->SetIntField(application, g.item_label_res, 0);
        env->SetObjectField(application, g.item_label, label);
        env->DeleteLocalRef(label);
    }
}

bool keep_component(JNIEnv *env, jobject component) {
    if (!component) return true;
    if (hide_package(get_string(env, component, g.item_package)) ||
        hide_system_class(get_string(env, component, g.item_name))) {
        return false;
    }
    jobject application = get(env, component, g.component_application);
    if (application) {
        // Activities of the launcher repeat its label.
        if (g.item_label &&
            get_string(env, component, g.item_package) == "com.android.launcher3") {
            env->SetIntField(component, g.item_label_res, 0);
            env->SetObjectField(component, g.item_label, nullptr);
        }
        scrub_application(env, application);
        env->DeleteLocalRef(application);
    }
    return true;
}

bool keep_field(JNIEnv *env, jobject object, jfieldID field, bool (*keep)(JNIEnv *, jobject)) {
    jobject value = get(env, object, field);
    const bool result = keep(env, value);
    if (value) env->DeleteLocalRef(value);
    return result;
}

bool keep_resolve(JNIEnv *env, jobject info) {
    return !info || (keep_field(env, info, g.resolve_activity, keep_component) &&
                     keep_field(env, info, g.resolve_service, keep_component) &&
                     keep_field(env, info, g.resolve_provider, keep_component));
}

bool keep_component_name(JNIEnv *env, jobject name) {
    return !hide_package(get_string(env, name, g.component_package));
}

bool keep_versioned(JNIEnv *env, jobject package) {
    return !hide_package(get_string(env, package, g.versioned_name));
}

// Drops components from an array field of PackageInfo.
void filter_components(JNIEnv *env, jobject package, jfieldID field, jclass type) {
    auto values = static_cast<jobjectArray>(get(env, package, field));
    if (!values) return;
    const jsize count = env->GetArrayLength(values);
    std::vector<jsize> kept;
    for (jsize i = 0; i < count; ++i) {
        jobject value = env->GetObjectArrayElement(values, i);
        if (keep_component(env, value)) kept.push_back(i);
        if (value) env->DeleteLocalRef(value);
    }
    const auto size = static_cast<jsize>(kept.size());
    if (size != count) {
        // PackageManager reports null rather than an empty array.
        jobjectArray replacement = size > 0 ? env->NewObjectArray(size, type, nullptr) : nullptr;
        for (jsize i = 0; replacement && i < size; ++i) {
            jobject value = env->GetObjectArrayElement(values, kept[static_cast<std::size_t>(i)]);
            env->SetObjectArrayElement(replacement, i, value);
            if (value) env->DeleteLocalRef(value);
        }
        env->SetObjectField(package, field, replacement);
        if (replacement) env->DeleteLocalRef(replacement);
    }
    env->DeleteLocalRef(values);
}

bool keep_permission(JNIEnv *env, jobject permission) {
    return !hide_rom_permission(get_string(env, permission, g.item_name)) &&
           !hide_package(get_string(env, permission, g.item_package));
}

bool keep_package(JNIEnv *env, jobject package) {
    if (hide_package(get_string(env, package, g.package_name))) return false;
    jobject application = get(env, package, g.package_application);
    scrub_application(env, application);
    if (application) env->DeleteLocalRef(application);
    filter_strings(env, package, g.package_requested, hide_rom_permission, g.package_requested_flags);
    filter_components(env, package, g.package_activities, g.activity.ref);
    filter_components(env, package, g.package_receivers, g.activity.ref);
    filter_components(env, package, g.package_services, g.service.ref);
    filter_components(env, package, g.package_providers, g.provider.ref);
    scrub_signatures(env, package, g.package_signatures, g.signature_bytes);
    jobject signing = get(env, package, g.package_signing);
    if (signing) {
        scrub_signing_info(env, signing);
        env->DeleteLocalRef(signing);
    }
    return true;
}

jobject filter_list(JNIEnv *env, jobject list);

void filter_list_field(JNIEnv *env, jobject object, jfieldID field) {
    jobject list = get(env, object, field);
    if (!list) return;
    jobject filtered = filter_list(env, list);
    if (filtered) {
        env->SetObjectField(object, field, filtered);
        env->DeleteLocalRef(filtered);
    }
    env->DeleteLocalRef(list);
}

bool keep_library(JNIEnv *env, jobject library) {
    if (hide_library(get_string(env, library, g.library_name)) ||
        hide_package(get_string(env, library, g.library_package)) ||
        !keep_field(env, library, g.library_declaring, keep_versioned)) {
        return false;
    }
    filter_list_field(env, library, g.library_dependents);
    filter_list_field(env, library, g.library_optional_dependents);
    return true;
}

bool keep(JNIEnv *env, jobject element) {
    const auto is = [&](const Class &type) {
        return type.ref && env->IsInstanceOf(element, type.ref);
    };
    if (!element) return true;
    if (is(g.string)) return !hide_package_query(to_string(env, element));
    if (is(g.package)) return keep_package(env, element);
    if (is(g.application)) {
        if (hide_package(get_string(env, element, g.item_package))) return false;
        scrub_application(env, element);
        return true;
    }
    if (is(g.component)) return keep_component(env, element);
    if (is(g.resolve)) return keep_resolve(env, element);
    if (is(g.permission)) return keep_permission(env, element);
    if (is(g.instrumentation)) {
        return !hide_package(get_string(env, element, g.item_package));
    }
    if (is(g.library)) return keep_library(env, element);
    if (is(g.versioned)) return keep_versioned(env, element);
    if (is(g.launcher)) return keep_field(env, element, g.launcher_activity, keep_component);
    if (is(g.component_name)) return keep_component_name(env, element);
    if (is(g.widget)) {
        return keep_field(env, element, g.widget_provider, keep_component_name) &&
               keep_field(env, element, g.widget_activity, keep_component);
    }
    if (is(g.accessibility)) {
        return keep_field(env, element, g.accessibility_resolve, keep_resolve);
    }
    if (is(g.input_method)) return keep_field(env, element, g.input_method_resolve, keep_resolve);
    if (is(g.native_package)) {
        if (hide_package(get_string(env, element, g.native_name))) return false;
        jobject signing = get(env, element, g.native_signing_info);
        scrub_signatures(env, signing, g.native_signers, g.native_signature_bytes);
        return true;
    }
    if (is(g.spell_checker)) return keep_field(env, element, g.spell_checker_resolve, keep_resolve);
    if (is(g.webview_provider)) {
        // The provider itself always stays; only its certificate changes.
        keep_field(env, element, g.webview_package, keep_package);
        return true;
    }
    if (is(g.changed_packages)) {
        // The server returns null instead of an empty list.
        filter_list_field(env, element, g.changed_names);
        jobject names = get(env, element, g.changed_names);
        return names && env->CallIntMethod(names, g.list_size) > 0;
    }
    if (is(g.property)) return !hide_package(get_string(env, element, g.property_package));
    if (is(g.usage_stats)) return !hide_package(get_string(env, element, g.usage_stats_package));
    if (is(g.usage_bucket)) {
        // Android remembers any name that an app has asked about, even one that
        // replaced a hidden name.
        const std::string name = get_string(env, element, g.usage_bucket_package);
        return !name.starts_with('_') && !hide_package(name);
    }
    if (is(g.usage_event)) {
        return !hide_package(get_string(env, element, g.usage_event_package)) &&
               !hide_package(get_string(env, element, g.usage_event_root)) &&
               !hide_system_class(get_string(env, element, g.usage_event_class));
    }
    if (is(g.usage_events)) {
        // Releases before Android 16 keep the events in another form.
        filter_list_field(env, element, g.usage_events_list);
        jobject events = get(env, element, g.usage_events_list);
        if (events) env->SetIntField(element, g.usage_events_count, env->CallIntMethod(events, g.list_size));
        return true;
    }
    return true;
}

jobject filter_list(JNIEnv *env, jobject list) {
    jobject out = env->NewObject(g.array_list.ref, g.list_new);
    const jint size = out ? env->CallIntMethod(list, g.list_size) : 0;
    for (jint i = 0; i < size && !env->ExceptionCheck(); ++i) {
        jobject element = env->CallObjectMethod(list, g.list_get, i);
        if (env->ExceptionCheck()) break;
        const bool visible = keep(env, element);
        // An element that could not be examined is dropped rather than shown.
        if (!clear_exception(env) && visible) env->CallBooleanMethod(out, g.list_add, element);
        if (element) env->DeleteLocalRef(element);
    }
    return clear_exception(env) ? nullptr : out;
}

jobject read_typed(JNIEnv *env, jobject reply, const Class &type) {
    if (!type.creator) return nullptr;
    jobject value = env->CallObjectMethod(reply, g.read_typed, type.creator);
    return clear_exception(env) ? nullptr : value;
}

// setDataSize(0) releases the kernel's read-only buffer; everything written
// afterwards goes to memory of this process.
void restart(JNIEnv *env, jobject reply) {
    env->CallVoidMethod(reply, g.set_data_size, 0);
    env->CallVoidMethod(reply, g.write_no_exception);
}

void write_object(JNIEnv *env, jobject reply, jobject value) {
    restart(env, reply);
    env->CallVoidMethod(reply, g.write_typed, value, 0);
}

void filter_object(JNIEnv *env, jobject reply, const Class &type) {
    jobject value = read_typed(env, reply, type);
    if (!value) return;
    const bool visible = keep(env, value);
    write_object(env, reply, !clear_exception(env) && visible ? value : nullptr);
}

using Resolver = jobject (*)(JNIEnv *, void *);

// Apps commonly check that an activity exists before they start an implicit
// intent.  If a hidden app is the only one, name the system's own resolver, like
// a device with several candidates and no default.  The intent itself still
// starts the hidden app, and so does starting the resolver with it.
//
// Only for hidden apps: nobody needs a hidden activity of a visible app, and an
// app that asks for it by name must find nothing.
bool of_hidden_app(JNIEnv *env, jobject info) {
    jobject activity = info ? get(env, info, g.resolve_activity) : nullptr;
    const bool hidden = activity && hide_package(get_string(env, activity, g.item_package));
    if (activity) env->DeleteLocalRef(activity);
    return !clear_exception(env) && hidden;
}

jobject stand_in(JNIEnv *env, Resolver resolver, void *cookie) {
    jobject activity = resolver ? resolver(env, cookie) : nullptr;
    clear_exception(env);
    jobject info = activity && g.resolve_new ? env->NewObject(g.resolve.ref, g.resolve_new) : nullptr;
    if (info) env->SetObjectField(info, g.resolve_activity, activity);
    return clear_exception(env) ? nullptr : info;
}

void filter_resolved_activity(JNIEnv *env, jobject reply, Resolver resolver, void *cookie) {
    jobject value = read_typed(env, reply, g.resolve);
    if (!value) return;
    const bool replaceable = of_hidden_app(env, value);
    const bool visible = keep(env, value);
    if (!clear_exception(env) && visible) return write_object(env, reply, value);
    write_object(env, reply, replaceable ? stand_in(env, resolver, cookie) : nullptr);
}

void filter_slice(JNIEnv *env, jobject reply, const Class &type, jmethodID create,
                  Resolver resolver = nullptr, void *cookie = nullptr) {
    if (!create) return;
    jobject slice = read_typed(env, reply, type);
    if (!slice) return;
    jobject list = env->CallObjectMethod(slice, g.slice_list);
    jobject filtered = !clear_exception(env) && list ? filter_list(env, list) : nullptr;
    if (filtered && resolver && env->CallIntMethod(filtered, g.list_size) == 0) {
        const jint size = env->CallIntMethod(list, g.list_size);
        for (jint i = 0; i < size && !env->ExceptionCheck(); ++i) {
            if (!of_hidden_app(env, env->CallObjectMethod(list, g.list_get, i))) continue;
            jobject info = stand_in(env, resolver, cookie);
            if (info) env->CallBooleanMethod(filtered, g.list_add, info);
            break;
        }
    }
    clear_exception(env);
    // Large lists arrive in parts that can be fetched only once, so the reply
    // has to be rewritten even if nothing was removed.
    jobject replacement = filtered ? env->NewObject(type.ref, create, filtered) : nullptr;
    clear_exception(env);
    if (replacement) write_object(env, reply, replacement);
}

void filter_string_array(JNIEnv *env, jobject reply, Reply kind) {
    auto values = static_cast<jobjectArray>(env->CallObjectMethod(reply, g.create_strings));
    if (clear_exception(env) || !values) return;
    std::vector<jobject> kept;
    const jsize count = env->GetArrayLength(values);
    for (jsize i = 0; i < count; ++i) {
        jobject value = env->GetObjectArrayElement(values, i);
        const std::string text = to_string(env, value);
        const bool hidden =
            kind == Reply::kComponentStrings ? hide_framework_string(text) : hide_package(text);
        if (!hidden) {
            kept.push_back(value);
        } else if (kind == Reply::kStringPositions) {
            kept.push_back(nullptr);
        } else if (kind == Reply::kNativeStringPositions) {
            kept.push_back(env->NewStringUTF(""));
        }
    }
    const auto size = static_cast<jsize>(kept.size());
    jobjectArray replacement = nullptr;
    if (size > 0 || count == 0 || kind != Reply::kStringArrayOrNull) {
        replacement = env->NewObjectArray(size, g.string.ref, nullptr);
        for (jsize i = 0; replacement && i < size; ++i) {
            env->SetObjectArrayElement(replacement, i, kept[static_cast<std::size_t>(i)]);
        }
    }
    restart(env, reply);
    env->CallVoidMethod(reply, g.write_strings, replacement);
}

void filter_typed_list(JNIEnv *env, jobject reply, const Class &type) {
    if (!type.creator) return;
    jobject list = env->CallObjectMethod(reply, g.create_typed_list, type.creator);
    jobject filtered = !clear_exception(env) && list ? filter_list(env, list) : nullptr;
    if (!filtered) return;
    restart(env, reply);
    env->CallVoidMethod(reply, g.write_typed_list, filtered);
}

void filter_typed_array(JNIEnv *env, jobject reply, const Class &type) {
    if (!type.creator || !g.create_typed_array || !g.write_typed_array) return;
    auto values = static_cast<jobjectArray>(
        env->CallObjectMethod(reply, g.create_typed_array, type.creator));
    if (clear_exception(env) || !values) return;
    std::vector<jobject> kept;
    for (jsize i = 0; i < env->GetArrayLength(values); ++i) {
        jobject value = env->GetObjectArrayElement(values, i);
        const bool visible = keep(env, value);
        if (!clear_exception(env) && visible) kept.push_back(value);
    }
    jobjectArray replacement =
        env->NewObjectArray(static_cast<jsize>(kept.size()), type.ref, nullptr);
    for (std::size_t i = 0; replacement && i < kept.size(); ++i) {
        env->SetObjectArrayElement(replacement, static_cast<jsize>(i), kept[i]);
    }
    if (clear_exception(env) || !replacement) return;
    restart(env, reply);
    env->CallVoidMethod(reply, g.write_typed_array, replacement, 0);
}

void filter_home(JNIEnv *env, jobject reply) {
    if (!g.component_name.creator || !g.resolve.creator) return;
    jobject preferred = read_typed(env, reply, g.component_name);
    jobject list = env->CallObjectMethod(reply, g.create_typed_list, g.resolve.creator);
    jobject filtered = !clear_exception(env) && list ? filter_list(env, list) : nullptr;
    if (!filtered) return;
    write_object(env, reply, preferred && keep_component_name(env, preferred) ? preferred : nullptr);
    env->CallVoidMethod(reply, g.write_typed_list, filtered);
}

void filter_preferred(JNIEnv *env, jobject reply) {
    if (!g.component_name.creator || !g.intent_filter.creator) return;
    const jint result = env->CallIntMethod(reply, g.read_int);
    jobject filters = env->CallObjectMethod(reply, g.create_typed_list, g.intent_filter.creator);
    jobject names = !env->ExceptionCheck() ? env->CallObjectMethod(reply, g.create_typed_list,
                                                                   g.component_name.creator)
                                           : nullptr;
    if (clear_exception(env) || !filters || !names) return;
    jobject kept_filters = env->NewObject(g.array_list.ref, g.list_new);
    jobject kept_names = env->NewObject(g.array_list.ref, g.list_new);
    const jint size = env->CallIntMethod(names, g.list_size);
    const bool parallel = env->CallIntMethod(filters, g.list_size) == size;
    for (jint i = 0; kept_names && i < size && !env->ExceptionCheck(); ++i) {
        jobject name = env->CallObjectMethod(names, g.list_get, i);
        if (name && keep_component_name(env, name)) {
            env->CallBooleanMethod(kept_names, g.list_add, name);
            jobject item = parallel ? env->CallObjectMethod(filters, g.list_get, i) : nullptr;
            if (item) env->CallBooleanMethod(kept_filters, g.list_add, item);
            if (item) env->DeleteLocalRef(item);
        }
        if (name) env->DeleteLocalRef(name);
    }
    if (clear_exception(env)) return;
    restart(env, reply);
    env->CallVoidMethod(reply, g.write_int, result);
    env->CallVoidMethod(reply, g.write_typed_list, kept_filters);
    env->CallVoidMethod(reply, g.write_typed_list, kept_names);
}

void filter_input_methods(JNIEnv *env, jobject reply) {
    if (!g.input_methods_extract || !g.input_methods_create) return;
    jobject packed = read_typed(env, reply, g.input_methods);
    if (!packed) return;
    jobject list = env->CallStaticObjectMethod(g.input_methods.ref, g.input_methods_extract, packed);
    jobject filtered = !clear_exception(env) && list ? filter_list(env, list) : nullptr;
    jobject replacement = filtered ? env->CallStaticObjectMethod(g.input_methods.ref,
                                                                 g.input_methods_create, filtered)
                                   : nullptr;
    if (!clear_exception(env) && replacement) write_object(env, reply, replacement);
}
} // namespace

bool init(JNIEnv *env) {
    if (g_ready) return true;
    g.string.find(env, "java/lang/String");
    g.parcel.find(env, "android/os/Parcel");
    g.slice.find(env, "android/content/pm/ParceledListSlice");
    g.array_list.find(env, "java/util/ArrayList");
    g.list.find(env, "java/util/List");
    g.array_set.find(env, "android/util/ArraySet");
    g.package.find(env, "android/content/pm/PackageInfo");
    g.application.find(env, "android/content/pm/ApplicationInfo");
    g.item.find(env, "android/content/pm/PackageItemInfo");
    g.component.find(env, "android/content/pm/ComponentInfo");
    g.activity.find(env, "android/content/pm/ActivityInfo");
    g.service.find(env, "android/content/pm/ServiceInfo");
    g.provider.find(env, "android/content/pm/ProviderInfo");
    g.resolve.find(env, "android/content/pm/ResolveInfo");
    g.permission.find(env, "android/content/pm/PermissionInfo");
    g.instrumentation.find(env, "android/content/pm/InstrumentationInfo");
    g.library.find(env, "android/content/pm/SharedLibraryInfo");
    g.versioned.find(env, "android/content/pm/VersionedPackage");
    g.signature.find(env, "android/content/pm/Signature");
    g.signing_info.find(env, "android/content/pm/SigningInfo");
    g.signing_details.find(env, "android/content/pm/SigningDetails");
    g.launcher.find(env, "android/content/pm/LauncherActivityInfoInternal");
    g.component_name.find(env, "android/content/ComponentName");
    g.widget.find(env, "android/appwidget/AppWidgetProviderInfo");
    g.accessibility.find(env, "android/accessibilityservice/AccessibilityServiceInfo");
    g.input_method.find(env, "android/view/inputmethod/InputMethodInfo");
    g.input_methods.find(env, "com/android/internal/inputmethod/InputMethodInfoSafeList");
    g.property.find(env, "android/content/pm/PackageManager$Property");
    g.intent_filter.find(env, "android/content/IntentFilter");
    g.changed_packages.find(env, "android/content/pm/ChangedPackages");
    g.spell_checker.find(env, "android/view/textservice/SpellCheckerInfo");
    g.usage_stats.find(env, "android/app/usage/UsageStats");
    g.usage_bucket.find(env, "android/app/usage/AppStandbyInfo");
    g.usage_events.find(env, "android/app/usage/UsageEvents");
    g.usage_event.find(env, "android/app/usage/UsageEvents$Event");
    g.webview_provider.find(env, "android/webkit/WebViewProviderResponse");

    g.native_package.find(env, "android/content/pm/PackageInfoNative");
    g.native_signing.find(env, "android/content/pm/SigningInfoNative");
    g.native_signature.find(env, "android/content/pm/SignatureNative");

    const auto parcel = [&](const char *name, const char *signature) {
        return g.parcel.method(env, name, signature);
    };
    g.read_exception = parcel("readExceptionCode", "()I");
    g.write_no_exception = parcel("writeNoException", "()V");
    g.read_typed = parcel("readTypedObject", "(Landroid/os/Parcelable$Creator;)Ljava/lang/Object;");
    g.write_typed = parcel("writeTypedObject", "(Landroid/os/Parcelable;I)V");
    g.read_string = parcel("readString", "()Ljava/lang/String;");
    g.write_string = parcel("writeString", "(Ljava/lang/String;)V");
    g.read_int = parcel("readInt", "()I");
    g.write_int = parcel("writeInt", "(I)V");
    g.create_strings = parcel("createStringArray", "()[Ljava/lang/String;");
    g.write_strings = parcel("writeStringArray", "([Ljava/lang/String;)V");
    g.create_string_list = parcel("createStringArrayList", "()Ljava/util/ArrayList;");
    g.write_string_list = parcel("writeStringList", "(Ljava/util/List;)V");
    g.create_typed_list =
        parcel("createTypedArrayList", "(Landroid/os/Parcelable$Creator;)Ljava/util/ArrayList;");
    g.write_typed_list = parcel("writeTypedList", "(Ljava/util/List;)V");
    g.create_typed_array =
        parcel("createTypedArray", "(Landroid/os/Parcelable$Creator;)[Ljava/lang/Object;");
    g.write_typed_array = parcel("writeTypedArray", "([Landroid/os/Parcelable;I)V");
    g.set_data_position = parcel("setDataPosition", "(I)V");
    g.set_data_size = parcel("setDataSize", "(I)V");
    g.slice_new = g.slice.method(env, "<init>", "(Ljava/util/List;)V");
    g.slice_list = g.slice.method(env, "getList", "()Ljava/util/List;");
    // The two classes pack strings differently; the interface says which one
    // this Android uses.
    Class packages;
    packages.find(env, "android/content/pm/IPackageManager");
    if (packages.method(env, "getInstalledPackages",
                        "(JI)Landroid/content/pm/PackageInfoList;")) {
        g.package_list.find(env, "android/content/pm/PackageInfoList");
        g.package_list_new = g.package_list.method(env, "<init>", "(Ljava/util/List;)V");
    } else {
        g.package_list = g.slice;
        g.package_list_new = g.slice_new;
    }
    g.list_get = g.list.method(env, "get", "(I)Ljava/lang/Object;");
    g.list_size = g.list.method(env, "size", "()I");
    g.list_new = g.array_list.method(env, "<init>", "()V");
    g.list_add = g.list.method(env, "add", "(Ljava/lang/Object;)Z");
    g.set_new = g.array_set.method(env, "<init>", "()V");
    g.set_add = g.array_set.method(env, "add", "(Ljava/lang/Object;)Z");

    g.package_name = g.package.field(env, "packageName", kString);
    g.package_application =
        g.package.field(env, "applicationInfo", "Landroid/content/pm/ApplicationInfo;");
    g.package_requested = g.package.field(env, "requestedPermissions", kStrings);
    g.package_requested_flags = g.package.field(env, "requestedPermissionsFlags", "[I");
    g.package_signatures = g.package.field(env, "signatures", "[Landroid/content/pm/Signature;");
    g.package_signing = g.package.field(env, "signingInfo", "Landroid/content/pm/SigningInfo;");
    g.package_activities =
        g.package.field(env, "activities", "[Landroid/content/pm/ActivityInfo;");
    g.package_receivers = g.package.field(env, "receivers", "[Landroid/content/pm/ActivityInfo;");
    g.package_services = g.package.field(env, "services", "[Landroid/content/pm/ServiceInfo;");
    g.package_providers = g.package.field(env, "providers", "[Landroid/content/pm/ProviderInfo;");
    g.application_resource_dirs = g.application.field(env, "resourceDirs", kStrings);
    g.application_overlay_paths = g.application.field(env, "overlayPaths", kStrings);
    g.application_libraries = g.application.field(env, "sharedLibraryFiles", kStrings);
    g.item_name = g.item.field(env, "name", kString);
    g.item_package = g.item.field(env, "packageName", kString);
    g.item_label = g.item.field(env, "nonLocalizedLabel", "Ljava/lang/CharSequence;");
    g.item_label_res = g.item.field(env, "labelRes", "I");
    g.component_application =
        g.component.field(env, "applicationInfo", "Landroid/content/pm/ApplicationInfo;");
    g.resolve_activity = g.resolve.field(env, "activityInfo", "Landroid/content/pm/ActivityInfo;");
    g.resolve_service = g.resolve.field(env, "serviceInfo", "Landroid/content/pm/ServiceInfo;");
    g.resolve_provider = g.resolve.field(env, "providerInfo", "Landroid/content/pm/ProviderInfo;");
    g.resolve_new = g.resolve.method(env, "<init>", "()V");
    g.signing_info_details =
        g.signing_info.field(env, "mSigningDetails", "Landroid/content/pm/SigningDetails;");
    const bool nested = !g.signing_info_details; // before Android 13
    if (nested) {
        g.signing_details.find(env, "android/content/pm/PackageParser$SigningDetails");
        g.signing_info_details = g.signing_info.field(
            env, "mSigningDetails", "Landroid/content/pm/PackageParser$SigningDetails;");
    }
    g.details_signatures = g.signing_details.field(env, nested ? "signatures" : "mSignatures",
                                                   "[Landroid/content/pm/Signature;");
    g.details_past = g.signing_details.field(
        env, nested ? "pastSigningCertificates" : "mPastSigningCertificates",
        "[Landroid/content/pm/Signature;");
    g.details_keys = g.signing_details.field(env, nested ? "publicKeys" : "mPublicKeys",
                                             "Landroid/util/ArraySet;");
    g.signature_bytes = g.signature.field(env, "mSignature", "[B");
    g.signature_key = g.signature.method(env, "getPublicKey", "()Ljava/security/PublicKey;");
    g.library_name = g.library.field(env, "mName", kString);
    g.library_package = g.library.field(env, "mPackageName", kString);
    g.library_declaring =
        g.library.field(env, "mDeclaringPackage", "Landroid/content/pm/VersionedPackage;");
    g.library_dependents = g.library.field(env, "mDependentPackages", "Ljava/util/List;");
    g.library_optional_dependents =
        g.library.field(env, "mOptionalDependentPackages", "Ljava/util/List;");
    g.versioned_name = g.versioned.field(env, "mPackageName", kString);
    g.launcher_activity =
        g.launcher.field(env, "mActivityInfo", "Landroid/content/pm/ActivityInfo;");
    g.component_package = g.component_name.field(env, "mPackage", kString);
    g.widget_provider = g.widget.field(env, "provider", "Landroid/content/ComponentName;");
    g.widget_activity = g.widget.field(env, "providerInfo", "Landroid/content/pm/ActivityInfo;");
    g.accessibility_resolve =
        g.accessibility.field(env, "mResolveInfo", "Landroid/content/pm/ResolveInfo;");
    g.input_method_resolve =
        g.input_method.field(env, "mService", "Landroid/content/pm/ResolveInfo;");
    g.property_package = g.property.field(env, "mPackageName", kString);
    g.changed_names = g.changed_packages.field(env, "mPackageNames", "Ljava/util/List;");
    g.spell_checker_resolve =
        g.spell_checker.field(env, "mService", "Landroid/content/pm/ResolveInfo;");
    g.webview_package =
        g.webview_provider.field(env, "packageInfo", "Landroid/content/pm/PackageInfo;");
    g.native_name = g.native_package.field(env, "packageName", kString);
    g.native_signing_info =
        g.native_package.field(env, "signingInfo", "Landroid/content/pm/SigningInfoNative;");
    g.native_signers = g.native_signing.field(env, "apkContentSigners",
                                              "[Landroid/content/pm/SignatureNative;");
    g.native_signature_bytes = g.native_signature.field(env, "signature", "[B");
    g.usage_stats_package = g.usage_stats.field(env, "mPackageName", kString);
    g.usage_bucket_package = g.usage_bucket.field(env, "mPackageName", kString);
    g.usage_events_list = g.usage_events.field(env, "mEventsToWrite", "Ljava/util/List;");
    g.usage_events_count = g.usage_events.field(env, "mEventCount", "I");
    g.usage_event_package = g.usage_event.field(env, "mPackage", kString);
    g.usage_event_class = g.usage_event.field(env, "mClass", kString);
    g.usage_event_root = g.usage_event.field(env, "mTaskRootPackage", kString);
    g.input_methods_extract = g.input_methods.static_method(
        env, "extractFrom",
        "(Lcom/android/internal/inputmethod/InputMethodInfoSafeList;)Ljava/util/List;");
    g.input_methods_create = g.input_methods.static_method(
        env, "create",
        "(Ljava/util/List;)Lcom/android/internal/inputmethod/InputMethodInfoSafeList;");

    char manufacturer[PROP_VALUE_MAX] = {};
    __system_property_get("ro.product.manufacturer", manufacturer);
    g_manufacturer = manufacturer[0] ? manufacturer : "Android";

    const struct {
        const char *name;
        bool found;
    } required[] = {
        {"String", g.string.ref != nullptr},
        {"ParceledListSlice", g.slice.creator && g.slice_new && g.slice_list},
        {"List", g.list_get && g.list_size && g.list_new && g.list_add},
        {"Parcel.exceptions", g.read_exception && g.write_no_exception},
        {"Parcel.objects",
         g.read_typed && g.write_typed && g.create_typed_list && g.write_typed_list},
        {"Parcel.strings", g.read_string && g.write_string && g.create_strings &&
                               g.write_strings && g.create_string_list && g.write_string_list},
        {"Parcel.ints", g.read_int && g.write_int},
        {"Parcel.size", g.set_data_position && g.set_data_size},
        {"package names", g.package_name && g.item_package},
        {"WebView", g.webview_provider.creator && g.webview_package},
    };
    g_ready = true;
    for (const auto &item : required) {
        if (item.found) continue;
        log_error("package filter: %s not available", item.name);
        g_ready = false;
    }
    return g_ready;
}

bool ready() { return g_ready; }

std::optional<cert_scrub::Digest> exchange_digest(const cert_scrub::Digest &asked) {
    return cert_scrub::exchange_digest(asked, rom_certificates(), rom_signers(), g_manufacturer);
}

jobject read_activity(JNIEnv *env, jobject reply) {
    env->CallVoidMethod(reply, g.set_data_position, 0);
    const jint exception = env->CallIntMethod(reply, g.read_exception);
    return !clear_exception(env) && exception == 0 ? read_typed(env, reply, g.activity) : nullptr;
}

void filter(JNIEnv *env, jobject reply, Reply kind, Resolver resolver, void *cookie) {
    if (!g_ready || kind == Reply::kNone || env->ExceptionCheck()) return;
    if (env->PushLocalFrame(32) < 0) {
        clear_exception(env);
        return;
    }
    env->CallVoidMethod(reply, g.set_data_position, 0);
    // Handles the StrictMode and AppOps headers that may precede the result.
    const jint exception = env->CallIntMethod(reply, g.read_exception);
    if (!clear_exception(env) && exception == 0) {
        switch (kind) {
        case Reply::kNone: break;
        case Reply::kSlice: filter_slice(env, reply, g.slice, g.slice_new); break;
        case Reply::kPackages: filter_slice(env, reply, g.package_list, g.package_list_new); break;
        case Reply::kActivities:
            filter_slice(env, reply, g.slice, g.slice_new, resolver, cookie);
            break;
        case Reply::kPackageInfo: filter_object(env, reply, g.package); break;
        case Reply::kApplicationInfo: filter_object(env, reply, g.application); break;
        case Reply::kActivityInfo: filter_object(env, reply, g.activity); break;
        case Reply::kServiceInfo: filter_object(env, reply, g.service); break;
        case Reply::kProviderInfo: filter_object(env, reply, g.provider); break;
        case Reply::kResolveInfo: filter_object(env, reply, g.resolve); break;
        case Reply::kLauncherActivity: filter_object(env, reply, g.launcher); break;
        case Reply::kResolveActivity:
            filter_resolved_activity(env, reply, resolver, cookie);
            break;
        case Reply::kString: {
            jobject value = env->CallObjectMethod(reply, g.read_string);
            if (!clear_exception(env) && value && hide_package(to_string(env, value))) {
                restart(env, reply);
                env->CallVoidMethod(reply, g.write_string, nullptr);
            }
            break;
        }
        case Reply::kStringArray:
        case Reply::kStringArrayOrNull:
        case Reply::kStringPositions:
        case Reply::kNativeStringPositions:
        case Reply::kComponentStrings: filter_string_array(env, reply, kind); break;
        case Reply::kInputMethodList: filter_typed_list(env, reply, g.input_method); break;
        case Reply::kChangedPackages: filter_object(env, reply, g.changed_packages); break;
        case Reply::kSpellChecker: filter_object(env, reply, g.spell_checker); break;
        case Reply::kSpellCheckers: filter_typed_array(env, reply, g.spell_checker); break;
        case Reply::kNativePackage: filter_object(env, reply, g.native_package); break;
        case Reply::kNativePackages: filter_typed_array(env, reply, g.native_package); break;
        case Reply::kWebViewProvider: filter_object(env, reply, g.webview_provider); break;
        case Reply::kUsageEvents: filter_object(env, reply, g.usage_events); break;
        case Reply::kStringList: {
            jobject list = env->CallObjectMethod(reply, g.create_string_list);
            jobject filtered = !clear_exception(env) && list ? filter_list(env, list) : nullptr;
            if (filtered) {
                restart(env, reply);
                env->CallVoidMethod(reply, g.write_string_list, filtered);
            }
            break;
        }
        case Reply::kHomeActivities: filter_home(env, reply); break;
        case Reply::kPreferredActivities: filter_preferred(env, reply); break;
        case Reply::kInputMethods: filter_input_methods(env, reply); break;
        }
    }
    clear_exception(env);
    env->CallVoidMethod(reply, g.set_data_position, 0);
    clear_exception(env);
    env->PopLocalFrame(nullptr);
}

} // namespace package_filter
