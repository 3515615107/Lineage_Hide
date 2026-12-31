/*
 * System_server startup filter injected with AndKittyInjector.
 *
 * After boot completes this library runs JNI_OnLoad inside system_server and
 * hooks JavaBBinderExt::onTransact in libandroid_runtime. For Binder callers
 * with app ID 10000..19999 (not system apps listed in packages.list),
 * transactions are filtered per call without modifying shared system state:
 *   - IPackageManager requests containing lineage strings are rewritten on a
 *     private Parcel copy; replies have lineage strings masked in place.
 *   - IPermissionManager requests and replies are filtered the same way.
 *   - IActivityManager broadcast actions and content-provider replies are
 *     filtered so protected broadcasts are accepted and overlay paths stay
 *     hidden.
 *   - getSystemAvailableFeatures drops org.lineageos.* FeatureInfo entries.
 * System and root callers keep the original unfiltered results.
 *
 * No application process is touched.
 *
 * SPDX-License-Identifier: GPL-2.0
 */
#include <jni.h>

#include <android/log.h>
#include <dlfcn.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define LOG_TAG "SysFilter"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

#define PACKAGE_DESCRIPTOR "android.content.pm.IPackageManager"
#define PERMISSION_DESCRIPTOR "android.permission.IPermissionManager"
#define ACTIVITY_DESCRIPTOR "android.app.IActivityManager"
#define APP_UID_START 10000u
#define APP_UID_END 19999u
#define ANDROID_PER_USER_RANGE 100000u

// AIDL transaction codes from android.content.pm.IPackageManager$Stub.
#define TRANSACTION_IS_PROTECTED_BROADCAST 16u
#define TRANSACTION_GET_SYSTEM_AVAILABLE_FEATURES 107u
#define TRANSACTION_HAS_SYSTEM_FEATURE 108u
// AIDL transaction codes from android.app.IActivityManager$Stub.
#define TRANSACTION_BROADCAST_INTENT 25u
#define TRANSACTION_BROADCAST_INTENT_WITH_FEATURE 26u

// Android 17 libandroid_runtime JavaBBinderExt vtable slot for onTransact.
#define JAVA_BBINDER_ONT_TRANSACT_SLOT_OFFSET 0x98u

#define SCRUB_LOG_LIMIT 64

enum interface_kind {
    IFACE_OTHER = 0,
    IFACE_PACKAGE_MANAGER,
    IFACE_PERMISSION_MANAGER,
    IFACE_ACTIVITY_MANAGER,
};

typedef const uint8_t *(*ParcelDataFn)(const void *);
typedef size_t (*ParcelSizeFn)(const void *);
typedef void (*ParcelSetPosFn)(const void *, size_t);
typedef int32_t (*ParcelSetSizeFn)(void *, size_t);
typedef int32_t (*ParcelWriteNoExceptionFn)(void *);
typedef int32_t (*ParcelWriteBoolFn)(void *, bool);
typedef void (*ParcelCtorFn)(void *);
typedef void (*ParcelDtorFn)(void *);
typedef int32_t (*ParcelAppendFn)(void *, const void *, size_t, size_t);
typedef void *(*IpcSelfFn)(void);
typedef uint32_t (*GetCallingUidFn)(const void *);
typedef int32_t (*OnTransactFn)(void *, uint32_t, const void *, void *, uint32_t);

static OnTransactFn g_orig_on_transact;
static ParcelDataFn g_parcel_data;
static ParcelSizeFn g_parcel_size;
static ParcelSetPosFn g_parcel_set_pos;
static ParcelSetSizeFn g_parcel_set_size;
static ParcelWriteNoExceptionFn g_parcel_write_no_exception;
static ParcelWriteBoolFn g_parcel_write_bool;
static ParcelCtorFn g_parcel_ctor;
static ParcelDtorFn g_parcel_dtor;
static ParcelAppendFn g_parcel_append;
static IpcSelfFn g_ipc_self;
static GetCallingUidFn g_get_calling_uid;
static bool g_hook_installed;
static int g_log_count;
#define MAX_EXCLUDED_UIDS 512
static uint32_t g_excluded_uids[MAX_EXCLUDED_UIDS];
static int g_excluded_uid_count;
static bool g_system_packages_loaded;

static int32_t read_i32(const uint8_t *p)
{
    int32_t value;

    memcpy(&value, p, sizeof(value));
    return value;
}

static uint16_t read_u16(const uint8_t *p)
{
    uint16_t value;

    memcpy(&value, p, sizeof(value));
    return value;
}

static bool ascii_contains_lineage(const uint8_t *text, size_t length)
{
    static const char needle[] = "lineage";
    size_t i, j;

    if (!text || length < sizeof(needle) - 1)
        return false;
    for (i = 0; i + sizeof(needle) - 1 <= length; i++) {
        for (j = 0; j < sizeof(needle) - 1; j++) {
            uint8_t c = text[i + j];
            if (c >= 'A' && c <= 'Z')
                c = (uint8_t)(c + ('a' - 'A'));
            if (c != (uint8_t)needle[j])
                break;
        }
        if (j == sizeof(needle) - 1)
            return true;
    }
    return false;
}

static bool utf16_contains_lineage(const uint8_t *text, uint32_t length)
{
    static const char needle[] = "lineage";
    uint32_t i, j;

    if (!text || length < sizeof(needle) - 1)
        return false;
    for (i = 0; i + sizeof(needle) - 1 <= length; i++) {
        for (j = 0; j < sizeof(needle) - 1; j++) {
            uint16_t ch = read_u16(text + (i + j) * 2);
            uint8_t c;
            if (ch > 0x7f)
                break;
            c = (uint8_t)ch;
            if (c >= 'A' && c <= 'Z')
                c = (uint8_t)(c + ('a' - 'A'));
            if (c != (uint8_t)needle[j])
                break;
        }
        if (j == sizeof(needle) - 1)
            return true;
    }
    return false;
}

static void add_excluded_uid(uint32_t uid)
{
    int i;

    for (i = 0; i < g_excluded_uid_count; i++) {
        if (g_excluded_uids[i] == uid)
            return;
    }
    if (g_excluded_uid_count < MAX_EXCLUDED_UIDS)
        g_excluded_uids[g_excluded_uid_count++] = uid;
}

static bool is_excluded_uid(uint32_t appid)
{
    int i;

    for (i = 0; i < g_excluded_uid_count; i++) {
        if (g_excluded_uids[i] == appid)
            return true;
    }
    return false;
}

static bool is_target_app_uid(uint32_t uid)
{
    uint32_t appid = uid % ANDROID_PER_USER_RANGE;

    if (!g_system_packages_loaded)
        return false;
    return appid >= APP_UID_START && appid <= APP_UID_END &&
           !is_excluded_uid(appid);
}

static bool is_system_package_line(const char *line)
{
    const char *last = strrchr(line, ' ');

    return last && strncmp(last + 1, "@system", 7) == 0 &&
           (last[8] == '\0' || last[8] == '\n' || last[8] == '\r');
}

static void load_excluded_uids(void)
{
    FILE *fp = fopen("/data/system/packages.list", "r");
    char line[1024];

    if (!fp) {
        LOGE("cannot open packages.list errno=%d", errno);
        return;
    }
    g_system_packages_loaded = true;
    while (fgets(line, sizeof(line), fp)) {
        char name[256];
        unsigned int uid;

        if (sscanf(line, "%255s %u", name, &uid) != 2)
            continue;
        if (ascii_contains_lineage((const uint8_t *)name, strlen(name)) ||
            is_system_package_line(line))
            add_excluded_uid((uint32_t)uid % ANDROID_PER_USER_RANGE);
    }
    fclose(fp);
    LOGI("excluded %d system uid(s)", g_excluded_uid_count);
}

static bool find_interface_token(const uint8_t *data, size_t size,
                                 const char *descriptor, size_t *args_pos)
{
    const size_t descriptor_len = strlen(descriptor);
    const size_t limit = size < 256 ? size : 256;
    size_t pos;

    if (!data || !args_pos || size < 4)
        return false;
    for (pos = 4; pos + descriptor_len * 2 <= limit; pos += 2) {
        size_t i, padded;
        bool match = true;

        if (read_i32(data + pos - 4) != (int32_t)descriptor_len)
            continue;
        for (i = 0; i < descriptor_len; i++) {
            if (read_u16(data + pos + i * 2) != (uint16_t)(uint8_t)descriptor[i]) {
                match = false;
                break;
            }
        }
        if (!match)
            continue;
        padded = (descriptor_len * 2 + 2 + 3) & ~(size_t)3;
        if (pos + padded > size)
            return false;
        *args_pos = pos + padded;
        return true;
    }
    return false;
}

static int classify_interface(const uint8_t *data, size_t size, size_t *args_pos)
{
    static const struct {
        const char *descriptor;
        int kind;
    } descriptors[] = {
        {PACKAGE_DESCRIPTOR, IFACE_PACKAGE_MANAGER},
        {PERMISSION_DESCRIPTOR, IFACE_PERMISSION_MANAGER},
        {ACTIVITY_DESCRIPTOR, IFACE_ACTIVITY_MANAGER},
    };
    size_t i;

    if (!data || !args_pos)
        return IFACE_OTHER;
    for (i = 0; i < sizeof(descriptors) / sizeof(descriptors[0]); i++) {
        if (find_interface_token(data, size, descriptors[i].descriptor, args_pos))
            return descriptors[i].kind;
    }
    return IFACE_OTHER;
}

static uint8_t lower_ascii(uint8_t c)
{
    if (c >= 'A' && c <= 'Z')
        return (uint8_t)(c + ('a' - 'A'));
    return c;
}

static bool matches_lineage_ascii(const uint8_t *p)
{
    static const char needle[] = "lineage";
    size_t i;

    for (i = 0; i < sizeof(needle) - 1; i++) {
        if (lower_ascii(p[i]) != (uint8_t)needle[i])
            return false;
    }
    return true;
}

static bool matches_lineage_utf16(const uint8_t *p)
{
    static const char needle[] = "lineage";
    size_t i;

    for (i = 0; i < sizeof(needle) - 1; i++) {
        if (p[i * 2 + 1] != 0 || lower_ascii(p[i * 2]) != (uint8_t)needle[i])
            return false;
    }
    return true;
}

static uint8_t replacement_case(uint8_t original, uint8_t lower)
{
    if (original >= 'A' && original <= 'Z')
        return (uint8_t)(lower - 'a' + 'A');
    return lower;
}

// Replaces each case-insensitive ASCII or UTF-16LE "lineage" occurrence with
// "unknown", preserving the case of each original character.  Returns the
// number of matches.  When dest is NULL the source is only scanned.
static int scrub_lineage_bytes(const uint8_t *source, size_t size, uint8_t *dest)
{
    static const char replacement[] = "unknown";
    const size_t needle_len = 7;
    size_t i = 0;
    int hits = 0;

    if (!source || size < needle_len)
        return 0;
    while (i + needle_len <= size) {
        if (matches_lineage_ascii(source + i)) {
            size_t j;
            if (dest) {
                for (j = 0; j < needle_len; j++)
                    dest[i + j] =
                        replacement_case(source[i + j], (uint8_t)replacement[j]);
            }
            hits++;
            i += needle_len;
            continue;
        }
        if (i + needle_len * 2 <= size && matches_lineage_utf16(source + i)) {
            size_t j;
            if (dest) {
                for (j = 0; j < needle_len; j++) {
                    dest[i + j * 2] =
                        replacement_case(source[i + j * 2], (uint8_t)replacement[j]);
                    dest[i + j * 2 + 1] = 0;
                }
            }
            hits++;
            i += needle_len * 2;
            continue;
        }
        i++;
    }
    return hits;
}

static int scrub_reply_lineage(void *reply)
{
    uint8_t *bytes;
    size_t size;

    if (!reply || !g_parcel_data || !g_parcel_size)
        return 0;
    bytes = (uint8_t *)g_parcel_data(reply);
    size = g_parcel_size(reply);
    if (!bytes || size < 7)
        return 0;
    return scrub_lineage_bytes(bytes, size, bytes);
}

static bool clone_and_scrub_request(const void *source, uint8_t *storage,
                                    size_t storage_size, int *hits_out)
{
    size_t size;
    const uint8_t *original;
    uint8_t *copy;
    int hits;

    if (!source || !storage || storage_size < 512 || !hits_out ||
        !g_parcel_ctor || !g_parcel_dtor || !g_parcel_append ||
        !g_parcel_data || !g_parcel_size || !g_parcel_set_pos)
        return false;
    original = g_parcel_data(source);
    size = g_parcel_size(source);
    if (!original || size == 0 || size > (1u << 20))
        return false;
    memset(storage, 0, storage_size);
    g_parcel_ctor(storage);
    if (g_parcel_append(storage, source, 0, size) != 0) {
        g_parcel_dtor(storage);
        return false;
    }
    copy = (uint8_t *)g_parcel_data(storage);
    if (!copy || g_parcel_size(storage) != size) {
        g_parcel_dtor(storage);
        return false;
    }
    hits = scrub_lineage_bytes(original, size, copy);
    if (hits <= 0) {
        g_parcel_dtor(storage);
        return false;
    }
    g_parcel_set_pos(storage, 0);
    *hits_out = hits;
    return true;
}

static void log_scrub(const char *what, int kind, uint32_t code,
                      uint32_t uid, int hits)
{
    if (g_log_count++ >= SCRUB_LOG_LIMIT)
        return;
    LOGI("scrubbed %s lineage iface=%d code=%u uid=%u hits=%d",
         what, kind, code, uid, hits);
}

static bool read_string16_arg(const uint8_t *data, size_t size, size_t pos,
                              const uint8_t **chars, uint32_t *length)
{
    int32_t len;
    size_t bytes, padded;

    if (pos + 4 > size)
        return false;
    len = read_i32(data + pos);
    if (len < 0) {
        *chars = NULL;
        *length = 0;
        return true;
    }
    if (len > 4096)
        return false;
    bytes = (size_t)len * 2;
    padded = (bytes + 2 + 3) & ~(size_t)3;
    if (pos + 4 + padded > size)
        return false;
    *chars = data + pos + 4;
    *length = (uint32_t)len;
    return true;
}

static bool skip_string16(const uint8_t *data, size_t size, size_t pos, size_t *next)
{
    int32_t len;
    size_t bytes, padded;

    if (pos + 4 > size)
        return false;
    len = read_i32(data + pos);
    if (len < 0) {
        *next = pos + 4;
        return true;
    }
    if (len > 4096)
        return false;
    bytes = (size_t)len * 2;
    padded = (bytes + 2 + 3) & ~(size_t)3;
    if (pos + 4 + padded > size)
        return false;
    *next = pos + 4 + padded;
    return true;
}

static bool read_feature_info(const uint8_t *data, size_t size, size_t pos,
                              const uint8_t **name, size_t *name_len,
                              bool *has_name, size_t *next)
{
    int32_t len;
    size_t bytes, padded;

    if (pos + 4 > size)
        return false;
    len = read_i32(data + pos);
    pos += 4;
    if (len < 0) {
        *name = NULL;
        *name_len = 0;
        *has_name = false;
    } else {
        bytes = (size_t)len;
        if (bytes > size - pos)
            return false;
        padded = (bytes + 1 + 3) & ~(size_t)3;
        if (padded > size - pos)
            return false;
        *name = data + pos;
        *name_len = bytes;
        *has_name = true;
        pos += padded;
    }
    if (pos + 12 > size)
        return false;
    *next = pos + 12;
    return true;
}

static void reset_reply(void *reply)
{
    if (g_parcel_set_pos)
        g_parcel_set_pos(reply, 0);
    if (g_parcel_set_size)
        g_parcel_set_size(reply, 0);
    if (g_parcel_set_pos)
        g_parcel_set_pos(reply, 0);
}

static bool write_false_reply(void *reply)
{
    if (!reply || !g_parcel_set_pos || !g_parcel_set_size ||
        !g_parcel_write_no_exception || !g_parcel_write_bool)
        return false;
    reset_reply(reply);
    if (g_parcel_write_no_exception(reply) != 0)
        return false;
    return g_parcel_write_bool(reply, false) == 0;
}

static int filter_features_reply(void *reply)
{
    const uint8_t *raw;
    uint8_t *bytes;
    size_t size, pos, entries_start, scan;
    int32_t status, present, count, kept;
    int i, removed = 0;

    if (!reply || !g_parcel_data || !g_parcel_size ||
        !g_parcel_set_pos || !g_parcel_set_size)
        return 0;
    raw = g_parcel_data(reply);
    size = g_parcel_size(reply);
    if (!raw || size < 16)
        return 0;
    bytes = (uint8_t *)raw;
    status = read_i32(bytes);
    present = read_i32(bytes + 4);
    count = read_i32(bytes + 8);
    if (status != 0 || present != 1 || count <= 0 || count > 10000)
        return 0;
    if (!skip_string16(bytes, size, 12, &pos))
        return 0;
    entries_start = pos;

    scan = entries_start;
    for (i = 0; i < count; i++) {
        const uint8_t *name;
        size_t name_len, next;
        bool has_name;

        if (scan + 4 > size || read_i32(bytes + scan) != 1)
            return 0;
        scan += 4;
        if (!read_feature_info(bytes, size, scan, &name, &name_len,
                               &has_name, &next))
            return 0;
        if (has_name && ascii_contains_lineage(name, name_len))
            removed++;
        scan = next;
    }
    if (removed == 0)
        return 0;

    scan = entries_start;
    pos = entries_start;
    kept = 0;
    for (i = 0; i < count; i++) {
        const uint8_t *name;
        size_t name_len, next, record_start = scan;
        bool has_name, hide;

        scan += 4;
        if (!read_feature_info(bytes, size, scan, &name, &name_len,
                               &has_name, &next))
            return 0;
        hide = has_name && ascii_contains_lineage(name, name_len);
        if (!hide) {
            size_t record_len = next - record_start;
            if (pos != record_start)
                memmove(bytes + pos, bytes + record_start, record_len);
            pos += record_len;
            kept++;
        }
        scan = next;
    }
    memcpy(bytes + 8, &kept, sizeof(kept));
    if (kept == 0)
        pos = 12;
    g_parcel_set_pos(reply, 0);
    if (g_parcel_set_size(reply, pos) != 0)
        return 0;
    return removed;
}

static int32_t hook_on_transact(void *self, uint32_t code, const void *data,
                                void *reply, uint32_t flags)
{
    uint8_t copy_storage[512] __attribute__((aligned(16)));
    const uint8_t *bytes;
    const void *request = data;
    size_t size, args_pos = 0;
    uint32_t uid = 0xffffffffu;
    void *state;
    bool copied = false;
    bool filter_request = false;
    int kind, hits;
    int32_t ret;

    if (!g_orig_on_transact)
        return -1;
    if (!data || !g_ipc_self || !g_get_calling_uid ||
        !g_parcel_data || !g_parcel_size)
        return g_orig_on_transact(self, code, data, reply, flags);
    state = g_ipc_self();
    if (state)
        uid = g_get_calling_uid(state);
    if (!is_target_app_uid(uid))
        return g_orig_on_transact(self, code, data, reply, flags);
    bytes = g_parcel_data(data);
    size = g_parcel_size(data);
    if (!bytes)
        return g_orig_on_transact(self, code, data, reply, flags);
    kind = classify_interface(bytes, size, &args_pos);
    if (kind == IFACE_OTHER)
        return g_orig_on_transact(self, code, data, reply, flags);

    if (kind == IFACE_PACKAGE_MANAGER &&
        (code == TRANSACTION_IS_PROTECTED_BROADCAST ||
         code == TRANSACTION_HAS_SYSTEM_FEATURE)) {
        const uint8_t *chars = NULL;
        uint32_t length = 0;

        if (read_string16_arg(bytes, size, args_pos, &chars, &length) &&
            utf16_contains_lineage(chars, length)) {
            if (write_false_reply(reply))
                return 0;
            reset_reply(reply);
        }
        return g_orig_on_transact(self, code, data, reply, flags);
    }

    if (kind == IFACE_PACKAGE_MANAGER &&
        code == TRANSACTION_GET_SYSTEM_AVAILABLE_FEATURES) {
        ret = g_orig_on_transact(self, code, data, reply, flags);
        if (ret == 0 && reply) {
            filter_features_reply(reply);
            hits = scrub_reply_lineage(reply);
            if (hits)
                log_scrub("reply", kind, code, uid, hits);
        }
        return ret;
    }

    if (kind == IFACE_PACKAGE_MANAGER || kind == IFACE_PERMISSION_MANAGER ||
        (kind == IFACE_ACTIVITY_MANAGER &&
         (code == TRANSACTION_BROADCAST_INTENT ||
          code == TRANSACTION_BROADCAST_INTENT_WITH_FEATURE)))
        filter_request = true;

    if (filter_request &&
        scrub_lineage_bytes(bytes, size, NULL) > 0) {
        hits = 0;
        if (clone_and_scrub_request(data, copy_storage,
                                    sizeof(copy_storage), &hits)) {
            request = copy_storage;
            copied = true;
            log_scrub("request", kind, code, uid, hits);
        }
    }

    ret = g_orig_on_transact(self, code, request, reply, flags);
    if (copied)
        g_parcel_dtor(copy_storage);
    if (ret == 0 && reply) {
        hits = scrub_reply_lineage(reply);
        if (hits)
            log_scrub("reply", kind, code, uid, hits);
    }
    return ret;
}

static void *resolve_symbol(const char *name)
{
    void *ptr = dlsym(RTLD_DEFAULT, name);

    if (!ptr)
        LOGE("missing symbol %s", name);
    return ptr;
}

static int patch_vtable_slot(uintptr_t *slot, void *replacement)
{
    long page_size = sysconf(_SC_PAGESIZE);
    uintptr_t page, value;

    if (page_size <= 0)
        return -1;
    page = (uintptr_t)slot & ~((uintptr_t)page_size - 1);
    if (mprotect((void *)page, (size_t)page_size,
                 PROT_READ | PROT_WRITE) != 0) {
        LOGE("mprotect rw failed page=%p errno=%d", (void *)page, errno);
        return -1;
    }
    value = (uintptr_t)replacement;
    __atomic_store_n(slot, value, __ATOMIC_RELEASE);
    if (mprotect((void *)page, (size_t)page_size, PROT_READ) != 0) {
        LOGE("mprotect ro failed page=%p errno=%d", (void *)page, errno);
        return -1;
    }
    return 0;
}

static void install_hook(void)
{
    union {
        void *ptr;
        ParcelDataFn fn;
    } data_cast;
    union {
        void *ptr;
        ParcelSizeFn fn;
    } size_cast;
    union {
        void *ptr;
        ParcelSetPosFn fn;
    } pos_cast;
    union {
        void *ptr;
        ParcelSetSizeFn fn;
    } set_size_cast;
    union {
        void *ptr;
        ParcelWriteNoExceptionFn fn;
    } no_exception_cast;
    union {
        void *ptr;
        ParcelWriteBoolFn fn;
    } write_bool_cast;
    union {
        void *ptr;
        ParcelCtorFn fn;
    } ctor_cast;
    union {
        void *ptr;
        ParcelDtorFn fn;
    } dtor_cast;
    union {
        void *ptr;
        ParcelAppendFn fn;
    } append_cast;
    union {
        void *ptr;
        IpcSelfFn fn;
    } self_cast;
    union {
        void *ptr;
        GetCallingUidFn fn;
    } uid_cast;
    union {
        uintptr_t value;
        OnTransactFn fn;
    } orig_cast;
    void *runtime, *vtable;
    uintptr_t *slot;
    uintptr_t orig;

    if (g_hook_installed)
        return;
    data_cast.ptr = resolve_symbol("_ZNK7android6Parcel4dataEv");
    size_cast.ptr = resolve_symbol("_ZNK7android6Parcel8dataSizeEv");
    pos_cast.ptr = resolve_symbol("_ZNK7android6Parcel15setDataPositionEm");
    set_size_cast.ptr = resolve_symbol("_ZN7android6Parcel11setDataSizeEm");
    no_exception_cast.ptr = resolve_symbol("_ZN7android6Parcel16writeNoExceptionEv");
    write_bool_cast.ptr = resolve_symbol("_ZN7android6Parcel9writeBoolEb");
    ctor_cast.ptr = resolve_symbol("_ZN7android6ParcelC1Ev");
    dtor_cast.ptr = resolve_symbol("_ZN7android6ParcelD2Ev");
    append_cast.ptr = resolve_symbol("_ZN7android6Parcel10appendFromEPKS0_mm");
    self_cast.ptr = resolve_symbol("_ZN7android14IPCThreadState4selfEv");
    uid_cast.ptr = resolve_symbol("_ZNK7android14IPCThreadState13getCallingUidEv");
    g_parcel_data = data_cast.fn;
    g_parcel_size = size_cast.fn;
    g_parcel_set_pos = pos_cast.fn;
    g_parcel_set_size = set_size_cast.fn;
    g_parcel_write_no_exception = no_exception_cast.fn;
    g_parcel_write_bool = write_bool_cast.fn;
    g_parcel_ctor = ctor_cast.fn;
    g_parcel_dtor = dtor_cast.fn;
    g_parcel_append = append_cast.fn;
    g_ipc_self = self_cast.fn;
    g_get_calling_uid = uid_cast.fn;
    if (!g_parcel_data || !g_parcel_size || !g_parcel_set_pos ||
        !g_parcel_set_size || !g_parcel_write_no_exception ||
        !g_parcel_write_bool || !g_parcel_ctor || !g_parcel_dtor ||
        !g_parcel_append || !g_ipc_self || !g_get_calling_uid) {
        LOGE("required libbinder symbols missing");
        return;
    }

    runtime = dlopen("libandroid_runtime.so", RTLD_NOLOAD | RTLD_LAZY);
    vtable = runtime ? dlsym(runtime, "_ZTV14JavaBBinderExt") : NULL;
    if (!vtable)
        vtable = dlsym(RTLD_DEFAULT, "_ZTV14JavaBBinderExt");
    if (!vtable) {
        LOGE("JavaBBinderExt vtable missing");
        return;
    }
    slot = (uintptr_t *)((uint8_t *)vtable + JAVA_BBINDER_ONT_TRANSACT_SLOT_OFFSET);
    orig = __atomic_load_n(slot, __ATOMIC_ACQUIRE);
    if (!orig || orig == (uintptr_t)&hook_on_transact) {
        LOGE("unexpected onTransact slot value %p", (void *)orig);
        return;
    }
    orig_cast.value = orig;
    g_orig_on_transact = orig_cast.fn;
    if (patch_vtable_slot(slot, (void *)&hook_on_transact) != 0) {
        g_orig_on_transact = NULL;
        return;
    }
    g_hook_installed = true;
    LOGI("installed JavaBBinder onTransact hook slot=%p orig=%p",
         (void *)slot, (void *)orig);
}

__attribute__((visibility("default")))
JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved)
{
    (void)vm;
    (void)reserved;
    load_excluded_uids();
    install_hook();
    return JNI_VERSION_1_6;
}
