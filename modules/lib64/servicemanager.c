/*
 * ServiceManager Binder filter injected into servicemanager.
 *
 * Hides LineageOS services and the exact "profile" service from caller app
 * IDs 10000..19999 excluding system apps from packages.list, by patching
 * BnServiceManager::onTransact vtable slots in the servicemanager process and
 * filtering Binder Parcel request/reply data.
 *
 * SPDX-License-Identifier: GPL-2.0
 */
#include <android/log.h>
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <link.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define TAG "SMFilter"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)

#define SERVICE_DESCRIPTOR "android.os.IServiceManager"
#define SERVICE_DESCRIPTOR_CHARS (sizeof(SERVICE_DESCRIPTOR) - 1)
#define APP_UID_START 10000u
#define APP_UID_END 19999u
#define ANDROID_PER_USER_RANGE 100000u
#define MAX_EXCLUDED_UIDS 1024

enum {
    kCodeGetService = 1,
    kCodeGetService2 = 2,
    kCodeCheckService = 3,
    kCodeCheckService2 = 4,
    kCodeListServices = 6,
    kCodeGetServiceDebugInfo = 16,
};

typedef const uint8_t *(*ParcelDataFn)(const void *);
typedef size_t (*ParcelSizeFn)(const void *);
typedef void (*ParcelCtorFn)(void *);
typedef void (*ParcelDtorFn)(void *);
typedef int32_t (*ParcelAppendFn)(void *, const void *, size_t, size_t);
typedef int32_t (*ParcelSetPosFn)(const void *, size_t);
typedef void *(*IpcSelfFn)(void);
typedef uint32_t (*GetCallingUidFn)(const void *);
typedef int32_t (*OnTransactFn)(void *, uint32_t, const void *, void *, uint32_t);

static OnTransactFn g_real_on_transact = NULL;
static void *g_orig_on_transact = NULL;
static void *g_orig_on_transact_thunk = NULL;
static ParcelDataFn g_parcel_data = NULL;
static ParcelSizeFn g_parcel_size = NULL;
static ParcelCtorFn g_parcel_ctor = NULL;
static ParcelDtorFn g_parcel_dtor = NULL;
static ParcelAppendFn g_parcel_append = NULL;
static ParcelSetPosFn g_parcel_set_pos = NULL;
static IpcSelfFn g_ipc_self = NULL;
static GetCallingUidFn g_get_calling_uid = NULL;
static uint32_t g_excluded_uids[MAX_EXCLUDED_UIDS];
static int g_excluded_uid_count;
static bool g_system_packages_loaded;

static int32_t read_i32(const uint8_t *p)
{
    int32_t v;
    memcpy(&v, p, sizeof(v));
    return v;
}

static uint16_t read_u16(const uint8_t *p)
{
    uint16_t v;
    memcpy(&v, p, sizeof(v));
    return v;
}

static void write_u16(uint8_t *p, uint16_t v)
{
    memcpy(p, &v, sizeof(v));
}

static bool ascii_equal_ci(uint16_t ch, char expected)
{
    char c;

    if (ch > 0x7f)
        return false;
    c = (char)ch;
    if (c >= 'A' && c <= 'Z')
        c = (char)(c + ('a' - 'A'));
    return c == expected;
}

static bool hide_service_utf16(const uint8_t *chars, uint32_t len)
{
    static const char kProfile[] = "profile";
    static const char kNeedle[] = "lineage";
    uint32_t i, j;

    if (!chars)
        return false;
    if (len == sizeof(kProfile) - 1) {
        for (i = 0; i < len; i++) {
            if (!ascii_equal_ci(read_u16(chars + i * 2), kProfile[i]))
                break;
        }
        if (i == len)
            return true;
    }
    if (len < sizeof(kNeedle) - 1)
        return false;
    for (i = 0; i + sizeof(kNeedle) - 1 <= len; i++) {
        for (j = 0; j < sizeof(kNeedle) - 1; j++) {
            if (!ascii_equal_ci(read_u16(chars + (i + j) * 2), kNeedle[j]))
                break;
        }
        if (j == sizeof(kNeedle) - 1)
            return true;
    }
    return false;
}

static void scrub_service_utf16(uint8_t *chars, uint32_t len)
{
    static const char replacement[] = "unknown";
    const uint32_t replacement_len = sizeof(replacement) - 1;
    uint32_t i;

    for (i = 0; i < len; i++) {
        uint16_t original = read_u16(chars + i * 2);
        uint16_t value = (uint8_t)replacement[i % replacement_len];

        if (original >= 'A' && original <= 'Z')
            value = (uint16_t)(value - 'a' + 'A');
        write_u16(chars + i * 2, value);
    }
}

static bool ascii_contains_lineage(const char *text)
{
    static const char needle[] = "lineage";
    size_t i, j;

    if (!text)
        return false;
    for (i = 0; text[i]; i++) {
        for (j = 0; j < sizeof(needle) - 1; j++) {
            char c = text[i + j];
            if (!c)
                return false;
            if (c >= 'A' && c <= 'Z')
                c = (char)(c + ('a' - 'A'));
            if (c != needle[j])
                break;
        }
        if (j == sizeof(needle) - 1)
            return true;
    }
    return false;
}

static void add_excluded_uid(uint32_t appid)
{
    int i;

    for (i = 0; i < g_excluded_uid_count; i++) {
        if (g_excluded_uids[i] == appid)
            return;
    }
    if (g_excluded_uid_count < MAX_EXCLUDED_UIDS)
        g_excluded_uids[g_excluded_uid_count++] = appid;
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
        if (ascii_contains_lineage(name) || is_system_package_line(line))
            add_excluded_uid((uint32_t)uid % ANDROID_PER_USER_RANGE);
    }
    fclose(fp);
    LOGI("excluded %d system uid(s)", g_excluded_uid_count);
}

static bool is_target_app_uid(uint32_t uid)
{
    uint32_t appid = uid % ANDROID_PER_USER_RANGE;

    if (!g_system_packages_loaded)
        return false;
    return appid >= APP_UID_START && appid <= APP_UID_END &&
           !is_excluded_uid(appid);
}

static bool descriptor_matches(const uint8_t *chars)
{
    uint32_t i;

    for (i = 0; i < SERVICE_DESCRIPTOR_CHARS; i++) {
        if (read_u16(chars + i * 2) != (uint8_t)SERVICE_DESCRIPTOR[i])
            return false;
    }
    return true;
}

static bool find_service_arg(const uint8_t *data, size_t size,
                             uint8_t **out_chars, uint32_t *out_len)
{
    size_t max_scan, desc_off = 0, arg_off, chars_off;
    size_t desc_bytes = SERVICE_DESCRIPTOR_CHARS * sizeof(uint16_t);
    bool found = false;
    size_t off;
    int32_t len;

    if (!data || size < 32)
        return false;
    max_scan = size < 256 ? size : 256;
    for (off = 4; off + desc_bytes <= max_scan; off += 4) {
        if (read_i32(data + off - 4) == (int32_t)SERVICE_DESCRIPTOR_CHARS &&
            descriptor_matches(data + off)) {
            desc_off = off;
            found = true;
            break;
        }
    }
    if (!found)
        return false;
    arg_off = desc_off + (SERVICE_DESCRIPTOR_CHARS + 1) * sizeof(uint16_t);
    arg_off = (arg_off + 3u) & ~(size_t)3u;
    if (arg_off + 4 > size)
        return false;
    len = read_i32(data + arg_off);
    if (len <= 0 || len > 512)
        return false;
    chars_off = arg_off + 4;
    if (chars_off + ((size_t)len + 1) * sizeof(uint16_t) > size)
        return false;
    *out_chars = (uint8_t *)(data + chars_off);
    *out_len = (uint32_t)len;
    return true;
}

static void filter_reply_strings(uint8_t *bytes, size_t size, uint32_t code)
{
    int32_t status;
    uint32_t count;

    if (!bytes || size < 8)
        return;
    status = read_i32(bytes);
    if (status != 0)
        return;
    count = (uint32_t)read_i32(bytes + 4);
    if (count > 8192)
        return;

    if (code == kCodeListServices) {
        size_t pos = 8;
        uint32_t i, changed = 0;

        for (i = 0; i < count; i++) {
            int32_t len;
            size_t chars_off, need;
            uint8_t *chars;

            if (pos + 4 > size)
                break;
            len = read_i32(bytes + pos);
            if (len < 0 || len > 1024)
                break;
            chars_off = pos + 4;
            need = ((size_t)len + 1) * sizeof(uint16_t);
            if (chars_off + need > size)
                break;
            chars = bytes + chars_off;
            if (hide_service_utf16(chars, (uint32_t)len)) {
                scrub_service_utf16(chars, (uint32_t)len);
                changed++;
            }
            pos = (chars_off + need + 3u) & ~(size_t)3u;
        }
        if (changed)
            LOGI("filtered %u service list entries", changed);
        return;
    }

    if (code == kCodeGetServiceDebugInfo) {
        size_t pos = 8;
        uint32_t i, changed = 0;

        for (i = 0; i < count; i++) {
            int32_t present, obj_size, len;
            size_t obj_start, chars_off, need;
            uint8_t *chars;

            if (pos + 8 > size)
                break;
            present = read_i32(bytes + pos);
            pos += 4;
            if (present == 0)
                continue;
            if (present != 1)
                break;
            obj_start = pos;
            obj_size = read_i32(bytes + pos);
            if (obj_size < 8 || (size_t)obj_size > size - obj_start)
                break;
            if (obj_start + 8 <= size) {
                len = read_i32(bytes + obj_start + 4);
                if (len >= 0 && len <= 1024) {
                    chars_off = obj_start + 8;
                    need = ((size_t)len + 1) * sizeof(uint16_t);
                    if (chars_off + need <= obj_start + (size_t)obj_size &&
                        chars_off + need <= size) {
                        chars = bytes + chars_off;
                        if (hide_service_utf16(chars, (uint32_t)len)) {
                            scrub_service_utf16(chars, (uint32_t)len);
                            changed++;
                        }
                    }
                }
            }
            pos = obj_start + (size_t)obj_size;
        }
        if (changed)
            LOGI("filtered %u debug info entries", changed);
    }
}

static int32_t hook_on_transact_impl(void *self, uint32_t code,
                                     const void *data, void *reply,
                                     uint32_t flags)
{
    uint32_t uid = 0xffffffffu;
    bool app_caller;
    unsigned char copy_storage[512] __attribute__((aligned(16)));
    void *request = (void *)data;
    bool copied = false;
    int32_t ret;

    if (!g_real_on_transact)
        return -1;
    if (g_ipc_self && g_get_calling_uid) {
        void *state = g_ipc_self();
        if (state)
            uid = g_get_calling_uid(state);
    }
    app_caller = uid != 0xffffffffu && is_target_app_uid(uid);

    if (app_caller && data &&
        (code == kCodeGetService || code == kCodeGetService2 ||
         code == kCodeCheckService || code == kCodeCheckService2) &&
        g_parcel_data && g_parcel_size && g_parcel_ctor && g_parcel_dtor &&
        g_parcel_append && g_parcel_set_pos) {
        const uint8_t *bytes = g_parcel_data(data);
        size_t size = g_parcel_size(data);
        uint8_t *chars = NULL;
        uint32_t len = 0;

        if (find_service_arg(bytes, size, &chars, &len) &&
            hide_service_utf16(chars, len)) {
            memset(copy_storage, 0, sizeof(copy_storage));
            g_parcel_ctor(copy_storage);
            if (g_parcel_append(copy_storage, data, 0, size) == 0) {
                uint8_t *copy_chars = NULL;
                uint32_t copy_len = 0;

                (void)g_parcel_set_pos(copy_storage, 0);
                if (find_service_arg(g_parcel_data(copy_storage),
                                     g_parcel_size(copy_storage),
                                     &copy_chars, &copy_len) &&
                    copy_len == len) {
                    scrub_service_utf16(copy_chars, copy_len);
                    request = copy_storage;
                    copied = true;
                    LOGI("hid service lookup uid=%u code=%u len=%u", uid, code, len);
                } else {
                    g_parcel_dtor(copy_storage);
                }
            } else {
                g_parcel_dtor(copy_storage);
            }
        }
    }

    ret = g_real_on_transact(self, code, request, reply, flags);
    if (copied && g_parcel_dtor)
        g_parcel_dtor(copy_storage);

    if (app_caller && ret == 0 && reply && g_parcel_data && g_parcel_size &&
        (code == kCodeListServices || code == kCodeGetServiceDebugInfo)) {
        uint8_t *reply_bytes = (uint8_t *)g_parcel_data(reply);
        filter_reply_strings(reply_bytes, g_parcel_size(reply), code);
    }
    return ret;
}

static int32_t hook_on_transact(void *self, uint32_t code,
                                const void *data, void *reply, uint32_t flags)
{
    return hook_on_transact_impl(self, code, data, reply, flags);
}

static int32_t hook_on_transact_thunk(void *self, uint32_t code,
                                      const void *data, void *reply,
                                      uint32_t flags)
{
    return hook_on_transact_impl((uint8_t *)self - 8, code, data, reply, flags);
}

struct patch_state {
    int regular_patches;
    int thunk_patches;
    int errors;
    bool done;
};

static int patch_slot(uintptr_t *slot, void *replacement, int orig_prot)
{
    long page_size = sysconf(_SC_PAGESIZE);
    uintptr_t page;
    uintptr_t value;

    if (page_size <= 0)
        return -1;
    page = (uintptr_t)slot & ~((uintptr_t)page_size - 1);
    if (mprotect((void *)page, (size_t)page_size, orig_prot | PROT_WRITE) != 0) {
        LOGE("mprotect rw failed page=%p errno=%d", (void *)page, errno);
        return -1;
    }
    value = (uintptr_t)replacement;
    __atomic_store_n(slot, value, __ATOMIC_RELEASE);
    if (mprotect((void *)page, (size_t)page_size, orig_prot) != 0) {
        LOGE("mprotect restore failed page=%p errno=%d", (void *)page, errno);
        return -1;
    }
    return 0;
}

static int scan_main_cb(struct dl_phdr_info *info, size_t size, void *data)
{
    struct patch_state *state = (struct patch_state *)data;
    const char *name;
    ElfW(Half) i;

    (void)size;
    if (!info || state->done)
        return 0;
    name = info->dlpi_name ? info->dlpi_name : "";
    if (name[0] != '\0' && !strstr(name, "servicemanager"))
        return 0;
    state->done = true;
    LOGI("scan obj name=\"%s\" bias=%p orig=%p thunk=%p", name,
         (void *)info->dlpi_addr, g_orig_on_transact, g_orig_on_transact_thunk);
    for (i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        uintptr_t start, end, pos;
        int orig_prot;

        if (ph->p_type != PT_LOAD || !(ph->p_flags & PF_R) ||
            !(ph->p_flags & PF_W))
            continue;
        start = (uintptr_t)info->dlpi_addr + (uintptr_t)ph->p_vaddr;
        end = start + (uintptr_t)ph->p_memsz;
        orig_prot = PROT_READ |
                    ((ph->p_flags & PF_W) ? PROT_WRITE : 0) |
                    ((ph->p_flags & PF_X) ? PROT_EXEC : 0);
        pos = (start + 7u) & ~(uintptr_t)7u;
        for (; pos + sizeof(uintptr_t) <= end; pos += sizeof(uintptr_t)) {
            uintptr_t *slot = (uintptr_t *)pos;
            uintptr_t value = __atomic_load_n(slot, __ATOMIC_ACQUIRE);

            if (value == (uintptr_t)g_orig_on_transact) {
                if (patch_slot(slot, (void *)hook_on_transact, orig_prot) == 0) {
                    state->regular_patches++;
                    LOGI("patched onTransact vtable slot at %p", (void *)slot);
                } else {
                    state->errors++;
                }
            } else if (value == (uintptr_t)g_orig_on_transact_thunk) {
                if (patch_slot(slot, (void *)hook_on_transact_thunk, orig_prot) == 0) {
                    state->thunk_patches++;
                    LOGI("patched onTransact thunk vtable slot at %p", (void *)slot);
                } else {
                    state->errors++;
                }
            }
        }
    }
    return 1;
}

static void *resolve_symbol(const char *name)
{
    void *ptr = dlsym(RTLD_DEFAULT, name);

    if (!ptr)
        LOGE("missing symbol %s", name);
    return ptr;
}

__attribute__((constructor)) static void smfilter_init(void)
{
    struct patch_state state = {0, 0, 0, false};
    load_excluded_uids();
    union {
        void *ptr;
        OnTransactFn fn;
    } cast;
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
        ParcelSetPosFn fn;
    } pos_cast;
    union {
        void *ptr;
        IpcSelfFn fn;
    } self_cast;
    union {
        void *ptr;
        GetCallingUidFn fn;
    } uid_cast;

    g_orig_on_transact = resolve_symbol(
        "_ZN7android2os16BnServiceManager10onTransactEjRKNS_6ParcelEPS2_j");
    g_orig_on_transact_thunk = resolve_symbol(
        "_ZThn8_N7android2os16BnServiceManager10onTransactEjRKNS_6ParcelEPS2_j");
    cast.ptr = g_orig_on_transact;
    g_real_on_transact = cast.fn;

    data_cast.ptr = resolve_symbol("_ZNK7android6Parcel4dataEv");
    g_parcel_data = data_cast.fn;
    size_cast.ptr = resolve_symbol("_ZNK7android6Parcel8dataSizeEv");
    g_parcel_size = size_cast.fn;
    ctor_cast.ptr = resolve_symbol("_ZN7android6ParcelC1Ev");
    g_parcel_ctor = ctor_cast.fn;
    dtor_cast.ptr = resolve_symbol("_ZN7android6ParcelD2Ev");
    g_parcel_dtor = dtor_cast.fn;
    append_cast.ptr = resolve_symbol("_ZN7android6Parcel10appendFromEPKS0_mm");
    g_parcel_append = append_cast.fn;
    pos_cast.ptr = resolve_symbol("_ZNK7android6Parcel15setDataPositionEm");
    g_parcel_set_pos = pos_cast.fn;
    self_cast.ptr = resolve_symbol("_ZN7android14IPCThreadState4selfEv");
    g_ipc_self = self_cast.fn;
    uid_cast.ptr = resolve_symbol("_ZNK7android14IPCThreadState13getCallingUidEv");
    g_get_calling_uid = uid_cast.fn;

    if (!g_orig_on_transact || !g_real_on_transact ||
        !g_orig_on_transact_thunk) {
        LOGE("required onTransact symbols missing");
        return;
    }
    dl_iterate_phdr(scan_main_cb, &state);
    LOGI("init complete: regular=%d thunk=%d errors=%d",
         state.regular_patches, state.thunk_patches, state.errors);
}
