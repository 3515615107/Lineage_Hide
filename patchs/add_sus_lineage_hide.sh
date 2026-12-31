#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# lineage_hide - add_sus_lineage_hide.sh - consistent virtual path mapping for LineageOS names.
#
# The change maps "lineage" (case-insensitive) to an equal-length "lineag_"
# (lowercase final e) or "lineag-" (uppercase final E) virtual component for
# processes that SUSFS hides paths from.  Only the final byte of each occurrence
# is replaced, keeping the first six bytes and their ASCII ordering while
# preventing case variants from colliding on the same virtual name:
#   - fs/readdir.c: directory entries report the virtual names
#   - fs/namei.c:   virtual names resolve back to the real dentry; literal
#                   lineage names are hidden only after a positive lookup
#   - fs/d_path.c:  d_path()/getcwd() report the virtual names
#   - fs/seq_file.c: seq_path_root()/seq_dentry() report the virtual names
#   - fs/proc/base.c: proc readlink output uses the mapped d_path() result
#   - fs/susfs.c: open_redirect spoof readlink output is virtualized per-process
#   - fs/proc/task_mmu.c: open_redirect maps spoof output follows the same gate
#   - fs/read_write.c: read()/readv()/pread() data content is scrubbed too,
#                      including matches split across chunk/read boundaries
#   - include/linux/fs.h: per-filename state/scratch and directory path scope
# Mapping is limited to /data/resource-cache, /system, /system_ext, /vendor,
# /product and procfs pseudo-filesystems; all other paths keep their real
# names and contents.  Normal VFS resolution runs first, so a missing literal
# lineage name keeps natural errors such as EROFS on a read-only mount instead
# of being rejected early.  Existing literal lineage entries are hidden after
# a successful lookup.  Only the in-memory VFS view is virtualized; on-disk
# file names and file data are untouched.  Directory entries, paths, procfs
# output and read() buffers therefore agree on the virtual names.
#
# With CONFIG_KSU every hook is gated by lineage_hide_active(), which uses the
# same automatic app whitelist as the module-side hooks:
#   - the first lineage_hide_active() call schedules a workqueue that reads
#     /data/system/packages.list and marks every @system package (plus
#     lineage-named packages) as whitelisted/excluded;
#   - only app IDs 10000..19999 that are not in that whitelist are scrubbed;
#   - before the whitelist has been loaded successfully, nothing is scrubbed
#     (safe default, including when the module is disabled);
#   - SUSFS hooks additionally keep the add_path* exclusions: root-granted
#     apps, manager apps, apps whose "Umount modules" profile is disabled,
#     app_zygote processes and apps selected in SUSFS sus_path_uid_filter
#     remain visible;
#   - open_redirect readlink/maps output is only virtualized for active
#     processes, never at SUSFS registration time, so excluded apps see the
#     unmodified target pathname.
#
# The feature is controlled by CONFIG_KSU_SUSFS_LINEAGE_HIDE, added under the
# "KernelSU - SUSFS" menu in KernelSU/kernel/Kconfig (depends on KSU_SUSFS,
# default y).  The virtual path mapping is gated by this switch.
#
# The patch also unconditionally removes the "-dirty" suffix from both
# scripts/setlocalversion (kernel tree) and KernelSU/kernel/Kbuild (KSU commit
# SHA), so uname -r and the KernelSU version string never advertise local
# modifications whether or not the config option is enabled.
#
# The patcher is semantic (anchors on functions, not line numbers) and
# idempotent, so it also works on trees with vendor or SUSFS modifications.
# Edited files are backed up next to the originals as *.lineage_hide.bak.
#
# Usage:
#   patchs/add_sus_lineage_hide.sh [--check|--revert] <kernel-dir>
set -eu

usage() {
    cat <<'EOF'
Usage: add_sus_lineage_hide.sh [--check|--revert] <kernel-dir>

  (no option)  apply the virtual path mapping, dirty-suffix scrub and write the header
  --check      report whether the patch is fully applied; no changes
  --revert     remove the patch and the header

Examples:
  patchs/add_sus_lineage_hide.sh /path/to/kernel
  patchs/add_sus_lineage_hide.sh --check /path/to/kernel
  patchs/add_sus_lineage_hide.sh --revert /path/to/kernel

Rebuild and flash the kernel after applying.  Backups are written next to the
edited files as *.lineage_hide.bak.
EOF
}

MODE=apply
KDIR=
while [ $# -gt 0 ]; do
    case "$1" in
        --check) MODE=check ;;
        --revert) MODE=revert ;;
        -h|--help) usage; exit 0 ;;
        --*) echo "error: unknown option: $1" >&2; usage >&2; exit 2 ;;
        *)
            if [ -n "$KDIR" ]; then
                echo "error: only one kernel directory may be given" >&2
                exit 2
            fi
            KDIR=$1
            ;;
    esac
    shift
done

if [ -z "$KDIR" ]; then
    usage >&2
    exit 2
fi
if [ ! -f "$KDIR/Makefile" ] || [ ! -d "$KDIR/include/linux" ]; then
    echo "error: '$KDIR' does not look like a kernel source tree" >&2
    exit 1
fi
if ! command -v python3 >/dev/null 2>&1; then
    echo "error: python3 is required to apply the patch" >&2
    exit 1
fi

python3 - "$MODE" "$KDIR" <<'PY'
import os
import re
import shutil
import sys

MODE = sys.argv[1]
KDIR = sys.argv[2].rstrip("/")

BASE = os.path.join(KDIR, "fs/proc/base.c")
SEQ = os.path.join(KDIR, "fs/seq_file.c")
READDIR = os.path.join(KDIR, "fs/readdir.c")
NAMEI = os.path.join(KDIR, "fs/namei.c")
DPATH = os.path.join(KDIR, "fs/d_path.c")
READ_WRITE = os.path.join(KDIR, "fs/read_write.c")
SUSFS = os.path.join(KDIR, "fs/susfs.c")
TASK_MMU = os.path.join(KDIR, "fs/proc/task_mmu.c")
FS_H = os.path.join(KDIR, "include/linux/fs.h")
SETLOCALVERSION = os.path.join(KDIR, "scripts/setlocalversion")
HEADER = os.path.join(KDIR, "include/linux/lineage_hide.h")
KCONFIG_SYMBOL = "KSU_SUSFS_LINEAGE_HIDE"
KCONFIG_BLOCK = """config KSU_SUSFS_LINEAGE_HIDE
    bool "Enable consistent virtual path mapping for LineageOS names"
    depends on KSU_SUSFS
    default y
    help
        Expose LineageOS identifiers under /data/resource-cache, /system,
        /system_ext, /vendor, /product and procfs as equal-length virtual
        names, resolve those virtual names back to the real dentries, hide
        existing literal lineage entries after normal VFS lookup, and scrub
        read() data content only for app IDs 10000..19999 not whitelisted as
        system apps from /data/system/packages.list."""


def resolve_kconfig():
    default = os.path.join(KDIR, "KernelSU/kernel/Kconfig")
    if os.path.isfile(default):
        return default

    link = os.path.join(KDIR, "drivers/kernelsu")
    if os.path.exists(link):
        candidate = os.path.join(
            os.path.dirname(os.path.realpath(link)), "kernel", "Kconfig"
        )
        if os.path.isfile(candidate):
            return candidate
    return default


KCONFIG = resolve_kconfig()
KSU_KBUILD = os.path.join(os.path.dirname(KCONFIG), "Kbuild")

HEADER_TEXT = """/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Virtual path mapping for processes hidden by SUSFS.
 *
 * A path component containing "lineage" (case-insensitive) under one of the
 * configured system roots (/data/resource-cache, /system, /system_ext,
 * /vendor, /product) or on procfs is exposed under an equal-length virtual
 * name where the final byte of every occurrence is replaced with "_" for a
 * lowercase "e" ("lineage" -> "lineag_") or "-" for an uppercase "E"
 * ("lineagE" -> "lineag-").  Keeping the first six bytes preserves ASCII
 * directory ordering with non-hidden sibling names while keeping case variants
 * distinct.  Directory entries,
 * d_path()/getcwd(), procfs paths and read() data content report the virtual
 * names; namei resolves virtual names back to the real dentry and defers
 * hidden-name rejection until after normal VFS lookup succeeds.  Literal
 * lineage names that do not exist keep the natural VFS error (for example
 * EROFS on a read-only mount).  On-disk names and contents are never changed.
 * Paths outside the allowlist, F2FS outside /data/resource-cache, and
 * app_zygote processes keep their normal behavior.
 */
#ifndef _LINUX_LINEAGE_HIDE_H
#define _LINUX_LINEAGE_HIDE_H

#include <linux/fs.h>
#include <linux/types.h>

#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE
#include <linux/cred.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/magic.h>
#include <linux/preempt.h>
#include <linux/sched.h>
#include <linux/string.h>
#ifdef CONFIG_KSU_SUSFS
#include <linux/susfs_def.h>
#endif
#if defined(CONFIG_KSU_SUSFS) && defined(CONFIG_KSU_SUSFS_SUS_PATH)
extern bool susfs_is_uid_allowed_for_sus_path(uid_t uid);
#endif

#define LINEAGE_HIDE_APP_UID_MIN 10000
#define LINEAGE_HIDE_APP_UID_MAX 19999
#define LINEAGE_HIDE_APP_UID_COUNT (LINEAGE_HIDE_APP_UID_MAX - LINEAGE_HIDE_APP_UID_MIN + 1)
#define LINEAGE_HIDE_NEEDLE "lineage"
#define LINEAGE_HIDE_NEEDLE_LEN 7
#define LINEAGE_HIDE_NAME_MAX 255
#define LINEAGE_HIDE_STATE_NONE 0
#define LINEAGE_HIDE_STATE_VIRTUAL 1
#define LINEAGE_HIDE_STATE_LITERAL 2

bool lineage_hide_active(void);
bool lineage_hide_path_allowed(const struct path *path);
bool lineage_hide_dentry_allowed(const struct dentry *dentry);
void lineage_hide_maybe_init_roots(void);

static inline char lineage_hide_ascii_lower(char c)
{
\tif (c >= 'A' && c <= 'Z')
\t\treturn c + ('a' - 'A');
\treturn c;
}

static inline char lineage_hide_mask_char(char original)
{
\treturn (original >= 'A' && original <= 'Z') ? '-' : '_';
}

static inline bool lineage_hide_is_mask_char(char c)
{
\treturn c == '_' || c == '-';
}

static inline bool lineage_hide_name_contains(const char *name, size_t len)
{
\tsize_t i, j;

\tif (!name || len < LINEAGE_HIDE_NEEDLE_LEN)
\t\treturn false;
\tfor (i = 0; i + LINEAGE_HIDE_NEEDLE_LEN <= len; i++) {
\t\tfor (j = 0; j < LINEAGE_HIDE_NEEDLE_LEN; j++) {
\t\t\tif (lineage_hide_ascii_lower(name[i + j]) != LINEAGE_HIDE_NEEDLE[j])
\t\t\t\tbreak;
\t\t}
\t\tif (j == LINEAGE_HIDE_NEEDLE_LEN)
\t\t\treturn true;
\t}
\treturn false;
}

static inline bool lineage_hide_scrub_bytes_raw(char *buf, size_t len)
{
\tsize_t i, j;
\tbool changed = false;

\tif (!buf || len < LINEAGE_HIDE_NEEDLE_LEN)
\t\treturn false;
\tfor (i = 0; i + LINEAGE_HIDE_NEEDLE_LEN <= len; ) {
\t\tfor (j = 0; j < LINEAGE_HIDE_NEEDLE_LEN; j++) {
\t\t\tif (lineage_hide_ascii_lower(buf[i + j]) != LINEAGE_HIDE_NEEDLE[j])
\t\t\t\tbreak;
\t\t}
\t\tif (j == LINEAGE_HIDE_NEEDLE_LEN) {
\t\t\tbuf[i + LINEAGE_HIDE_NEEDLE_LEN - 1] =
\t\t\t\tlineage_hide_mask_char(buf[i + LINEAGE_HIDE_NEEDLE_LEN - 1]);
\t\t\tchanged = true;
\t\t\ti += LINEAGE_HIDE_NEEDLE_LEN;
\t\t} else {
\t\t\ti++;
\t\t}
\t}
\treturn changed;
}

static inline bool lineage_hide_scrub_bytes(char *buf, size_t len)
{
\tif (!lineage_hide_active())
\t\treturn false;
\treturn lineage_hide_scrub_bytes_raw(buf, len);
}

static inline void lineage_hide_scrub_path(const struct path *path, char *buf)
{
\tsize_t len;

\tif (!path || !path->dentry || !buf)
\t\treturn;
\tlen = strlen(buf);
\tif (!lineage_hide_name_contains(buf, len) || !lineage_hide_active())
\t\treturn;
\tif (!lineage_hide_path_allowed(path))
\t\treturn;
\tlineage_hide_scrub_bytes_raw(buf, len);
}

static inline void lineage_hide_scrub_dentry(const struct dentry *dentry, char *buf)
{
\tsize_t len;

\tif (!dentry || !buf)
\t\treturn;
\tlen = strlen(buf);
\tif (!lineage_hide_name_contains(buf, len) || !lineage_hide_active())
\t\treturn;
\tif (!lineage_hide_dentry_allowed(dentry))
\t\treturn;
\tlineage_hide_scrub_bytes_raw(buf, len);
}

static inline void lineage_hide_scrub_procfs(char *buf)
{
\tsize_t len;

\tif (!buf)
\t\treturn;
\tlen = strlen(buf);
\tif (!lineage_hide_name_contains(buf, len) || !lineage_hide_active())
\t\treturn;
\tlineage_hide_scrub_bytes_raw(buf, len);
}

static inline bool lineage_hide_last_is_hidden(const struct filename *fn)
{
\treturn fn && fn->lineage_hide_state == LINEAGE_HIDE_STATE_LITERAL;
}
#else
static inline bool lineage_hide_active(void)
{
\treturn false;
}

static inline bool lineage_hide_path_allowed(const struct path *path)
{
\t(void)path;
\treturn false;
}

static inline bool lineage_hide_dentry_allowed(const struct dentry *dentry)
{
\t(void)dentry;
\treturn false;
}

static inline void lineage_hide_maybe_init_roots(void)
{
}

static inline bool lineage_hide_name_contains(const char *name, size_t len)
{
\t(void)name;
\t(void)len;
\treturn false;
}

static inline bool lineage_hide_scrub_bytes(char *buf, size_t len)
{
\t(void)buf;
\t(void)len;
\treturn false;
}

static inline void lineage_hide_scrub_path(const struct path *path, char *buf)
{
\t(void)path;
\t(void)buf;
}

static inline void lineage_hide_scrub_dentry(const struct dentry *dentry, char *buf)
{
\t(void)dentry;
\t(void)buf;
}

static inline void lineage_hide_scrub_procfs(char *buf)
{
\t(void)buf;
}

static inline bool lineage_hide_last_is_hidden(const struct filename *fn)
{
\t(void)fn;
\treturn false;
}
#endif

#endif /* _LINUX_LINEAGE_HIDE_H */
"""

BASE_INCLUDE = "#include <linux/lineage_hide.h>"
BASE_CALL = "lineage_hide_scrub_procfs(pathname);"
BASE_INCLUDE_BLOCK = (
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "#include <linux/lineage_hide.h>\n"
    "#endif"
)
BASE_CALL_BLOCK = (
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\t" + BASE_CALL + "\n"
    "#endif"
)
BASE_ANCHOR = "\tlen = tmp + PAGE_SIZE - 1 - pathname;\n"
SEQ_INCLUDE = "#include <linux/lineage_hide.h>"
SEQ_INCLUDE_BLOCK = (
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "#include <linux/lineage_hide.h>\n"
    "#endif"
)
SEQ_SIG = "int seq_file_path(struct seq_file *m, struct file *file, const char *esc)"
SEQ_ORIGINAL = "\treturn seq_path(m, &file->f_path, esc);\n"
SEQ_PATCHED = (
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\tif (lineage_hide_active()) {\n"
    "\t\tchar *buf;\n"
    "\t\tsize_t size = seq_get_buf(m, &buf);\n"
    "\t\tint res = -1;\n"
    "\n"
    "\t\tif (size) {\n"
    "\t\t\tchar *p = d_path(&file->f_path, buf, size);\n"
    "\n"
    "\t\t\tif (!IS_ERR(p)) {\n"
    "\t\t\t\tchar *end;\n"
    "\n"
    "\t\t\t\tlineage_hide_scrub_procfs(p);\n"
    "\t\t\t\tend = mangle_path(buf, p, esc);\n"
    "\t\t\t\tif (end)\n"
    "\t\t\t\t\tres = end - buf;\n"
    "\t\t\t}\n"
    "\t\t}\n"
    "\t\tseq_commit(m, res);\n"
    "\n"
    "\t\treturn res;\n"
    "\t}\n"
    "#endif\n"
    "\n"
    "\treturn seq_path(m, &file->f_path, esc);\n"
)
SEQ_ROOT_ORIGINAL = (
    "\t\tp = __d_path(path, root, buf, size);\n"
    "\t\tif (!p)\n"
    "\t\t\treturn SEQ_SKIP;\n"
    "\t\tres = PTR_ERR(p);\n"
)
SEQ_ROOT_PATCHED = (
    "\t\tp = __d_path(path, root, buf, size);\n"
    "\t\tif (!p)\n"
    "\t\t\treturn SEQ_SKIP;\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\t\tif (!IS_ERR(p))\n"
    "\t\t\tlineage_hide_scrub_procfs(p);\n"
    "#endif\n"
    "\t\tres = PTR_ERR(p);\n"
)
SEQ_DENTRY_ORIGINAL = (
    "\tif (size) {\n"
    "\t\tchar *p = dentry_path(dentry, buf, size);\n"
    "\t\tif (!IS_ERR(p)) {\n"
)
SEQ_DENTRY_PATCHED = (
    "\tif (size) {\n"
    "\t\tchar *p = dentry_path(dentry, buf, size);\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\t\tif (!IS_ERR(p))\n"
    "\t\t\tlineage_hide_scrub_procfs(p);\n"
    "#endif\n"
    "\t\tif (!IS_ERR(p)) {\n"
)
READDIR_INCLUDE_BLOCK = (
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "#include <linux/lineage_hide.h>\n"
    "#endif"
)
READDIR_HELPER_BLOCK = """#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE
static int lineage_hide_mask_dirent(struct dir_context *ctx, const char *name,
\t\t\t\t    int namlen, char *masked)
{
\tif (!ctx || !ctx->lineage_allowed)
\t\treturn 0;
\tif (!name || namlen <= 0 || namlen > LINEAGE_HIDE_NAME_MAX)
\t\treturn 0;
\tif (!lineage_hide_name_contains(name, namlen))
\t\treturn 0;
\tmemcpy(masked, name, namlen);
\tlineage_hide_scrub_bytes(masked, namlen);
\treturn 1;
}

static int lineage_hide_copy_dirent_name(struct dir_context *ctx, char __user *dst,
\t\t\t\t\t const char *name, int namlen)
{
\tchar masked[LINEAGE_HIDE_NAME_MAX];

\tif (lineage_hide_mask_dirent(ctx, name, namlen, masked))
\t\treturn copy_to_user(dst, masked, namlen);
\treturn copy_to_user(dst, name, namlen);
}

static int lineage_hide_copy_dirent_name_raw(struct dir_context *ctx, char __user *dst,
\t\t\t\t\t     const char *name, int namlen)
{
\tchar masked[LINEAGE_HIDE_NAME_MAX];

\tif (lineage_hide_mask_dirent(ctx, name, namlen, masked))
\t\treturn __copy_to_user(dst, masked, namlen);
\treturn __copy_to_user(dst, name, namlen);
}
#else
static int lineage_hide_copy_dirent_name(struct dir_context *ctx, char __user *dst,
\t\t\t\t\t const char *name, int namlen)
{
\t(void)ctx;
\treturn copy_to_user(dst, name, namlen);
}

static int lineage_hide_copy_dirent_name_raw(struct dir_context *ctx, char __user *dst,
\t\t\t\t\t     const char *name, int namlen)
{
\t(void)ctx;
\treturn __copy_to_user(dst, name, namlen);
}
#endif
"""
READDIR_RAW_COPY = "__copy_to_user(dirent->d_name, name, namlen)"
READDIR_RAW_COPY_PATCHED = "lineage_hide_copy_dirent_name_raw(ctx, dirent->d_name, name, namlen)"
READDIR_CHECKED_COPY = "copy_to_user(dirent->d_name, name, namlen)"
READDIR_CHECKED_COPY_PATCHED = "lineage_hide_copy_dirent_name(ctx, dirent->d_name, name, namlen)"
READDIR_ITERATE_ORIGINAL = (
    "int iterate_dir(struct file *file, struct dir_context *ctx)\n"
    "{\n"
    "\tstruct inode *inode = file_inode(file);\n"
    "\tbool shared = false;\n"
    "\tint res = -ENOTDIR;\n"
)
READDIR_ITERATE_PATCHED = (
    "int iterate_dir(struct file *file, struct dir_context *ctx)\n"
    "{\n"
    "\tstruct inode *inode = file_inode(file);\n"
    "\tbool shared = false;\n"
    "\tint res = -ENOTDIR;\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\tctx->lineage_allowed = lineage_hide_active() &&\n"
    "\t\tlineage_hide_path_allowed(&file->f_path);\n"
    "#endif\n"
)
READ_WRITE_INCLUDE_BLOCK = (
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "#include <linux/lineage_hide.h>\n"
    "#endif"
)
READ_WRITE_INCLUDE_ANCHOR = "#include <asm/unistd.h>\n"
READ_WRITE_HELPER_ANCHOR = "const struct file_operations generic_ro_fops = {\n"
READ_WRITE_HELPER_BLOCK = """#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE
static void lineage_hide_scrub_user_buf(char __user *ubuf, size_t len,
\t\t\t\t\tchar *carry, size_t *carry_len)
{
\tchar chunk[256 + LINEAGE_HIDE_NEEDLE_LEN - 1];
\tsize_t done = 0;
\tsize_t cur = *carry_len;

\tif (!ubuf || !len || cur > LINEAGE_HIDE_NEEDLE_LEN - 1) {
\t\t*carry_len = 0;
\t\treturn;
\t}
\tif (cur)
\t\tmemcpy(chunk, carry, cur);
\twhile (done < len) {
\t\tsize_t n = min_t(size_t, 256, len - done);
\t\tsize_t total, i, j, keep;

\t\tif (copy_from_user(chunk + cur, ubuf + done, n)) {
\t\t\t*carry_len = 0;
\t\t\treturn;
\t\t}
\t\ttotal = cur + n;
\t\tfor (i = 0; i + LINEAGE_HIDE_NEEDLE_LEN <= total; ) {
\t\t\tfor (j = 0; j < LINEAGE_HIDE_NEEDLE_LEN; j++) {
\t\t\t\tif (lineage_hide_ascii_lower(chunk[i + j]) !=
\t\t\t\t    LINEAGE_HIDE_NEEDLE[j])
\t\t\t\t\tbreak;
\t\t\t}
\t\t\tif (j == LINEAGE_HIDE_NEEDLE_LEN) {
\t\t\t\tchunk[i + LINEAGE_HIDE_NEEDLE_LEN - 1] =
\t\t\t\t\tlineage_hide_mask_char(
\t\t\t\t\t\tchunk[i + LINEAGE_HIDE_NEEDLE_LEN - 1]);
\t\t\t\ti += LINEAGE_HIDE_NEEDLE_LEN;
\t\t\t} else {
\t\t\t\ti++;
\t\t\t}
\t\t}
\t\tif (copy_to_user(ubuf + done, chunk + cur, n)) {
\t\t\t*carry_len = 0;
\t\t\treturn;
\t\t}
\t\tkeep = min_t(size_t, total, LINEAGE_HIDE_NEEDLE_LEN - 1);
\t\tmemmove(carry, chunk + total - keep, keep);
\t\tmemmove(chunk, carry, keep);
\t\tcur = keep;
\t\tdone += n;
\t}
\t*carry_len = cur;
}

static void lineage_hide_load_carry(struct file *file, loff_t start,
\t\t\t\t    char *carry, size_t *carry_len)
{
\t*carry_len = 0;
\tif (!file->lineage_hide_pos_valid)
\t\treturn;
\tif (!(file->f_mode & FMODE_STREAM) &&
\t    file->lineage_hide_next_pos != start)
\t\treturn;
\tif (file->lineage_hide_carry_len > LINEAGE_HIDE_NEEDLE_LEN - 1)
\t\treturn;
\t*carry_len = file->lineage_hide_carry_len;
\tif (*carry_len)
\t\tmemcpy(carry, file->lineage_hide_carry, *carry_len);
}

static void lineage_hide_store_carry(struct file *file, loff_t next_pos,
\t\t\t\t     const char *carry, size_t carry_len)
{
\tif (carry_len > LINEAGE_HIDE_NEEDLE_LEN - 1)
\t\tcarry_len = 0;
\tif (carry_len)
\t\tmemcpy(file->lineage_hide_carry, carry, carry_len);
\tfile->lineage_hide_carry_len = carry_len;
\tfile->lineage_hide_next_pos = next_pos;
\tfile->lineage_hide_pos_valid = 1;
}

static void lineage_hide_scrub_read_user(struct file *file,
\t\t\t\t\t char __user *buf, size_t len,
\t\t\t\t\t loff_t start)
{
\tchar carry[LINEAGE_HIDE_NEEDLE_LEN - 1];
\tsize_t carry_len = 0;

\tif (!buf || !len || uaccess_kernel())
\t\treturn;
\tif (!lineage_hide_active()) {
\t\tfile->lineage_hide_pos_valid = 0;
\t\treturn;
\t}
\tlineage_hide_maybe_init_roots();
\tif (!lineage_hide_path_allowed(&file->f_path)) {
\t\tfile->lineage_hide_pos_valid = 0;
\t\treturn;
\t}
\tlineage_hide_load_carry(file, start, carry, &carry_len);
\tlineage_hide_scrub_user_buf(buf, len, carry, &carry_len);
\tlineage_hide_store_carry(file, start + len, carry, carry_len);
}

static void lineage_hide_scrub_read_iter(struct file *file,
\t\t\t\t\t struct iov_iter *iter, size_t len,
\t\t\t\t\t loff_t start)
{
\tstruct iov_iter tmp = *iter;
\tchar carry[LINEAGE_HIDE_NEEDLE_LEN - 1];
\tsize_t carry_len = 0;
\tsize_t total_len = len;
\tbool complete = true;

\tif (!len || !iter_is_iovec(&tmp))
\t\treturn;
\tif (!lineage_hide_active()) {
\t\tfile->lineage_hide_pos_valid = 0;
\t\treturn;
\t}
\tlineage_hide_maybe_init_roots();
\tif (!lineage_hide_path_allowed(&file->f_path)) {
\t\tfile->lineage_hide_pos_valid = 0;
\t\treturn;
\t}
\tlineage_hide_load_carry(file, start, carry, &carry_len);
\twhile (len) {
\t\tstruct iovec iov = iov_iter_iovec(&tmp);
\t\tsize_t n = min_t(size_t, len, iov.iov_len);

\t\tif (!n) {
\t\t\tcomplete = false;
\t\t\tbreak;
\t\t}
\t\tlineage_hide_scrub_user_buf(iov.iov_base, n, carry, &carry_len);
\t\tiov_iter_advance(&tmp, n);
\t\tlen -= n;
\t}
\tif (!complete)
\t\tcarry_len = 0;
\tlineage_hide_store_carry(file, start + total_len, carry, carry_len);
}
#endif
"""
READ_WRITE_VFS_READ_DECL_ORIGINAL = (
    "ssize_t vfs_read(struct file *file, char __user *buf, size_t count, loff_t *pos)\n"
    "{\n"
    "\tssize_t ret;\n"
    "\n"
)
READ_WRITE_VFS_READ_DECL_PATCHED = (
    "ssize_t vfs_read(struct file *file, char __user *buf, size_t count, loff_t *pos)\n"
    "{\n"
    "\tssize_t ret;\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\tloff_t lineage_start;\n"
    "#endif\n"
    "\n"
)
READ_WRITE_VFS_READ_ORIGINAL = (
    "\t\tif (count > MAX_RW_COUNT)\n"
    "\t\t\tcount =  MAX_RW_COUNT;\n"
    "\t\tret = __vfs_read(file, buf, count, pos);\n"
    "\t\tif (ret > 0) {\n"
    "\t\t\tfsnotify_access(file);\n"
)
READ_WRITE_VFS_READ_PATCHED = (
    "\t\tif (count > MAX_RW_COUNT)\n"
    "\t\t\tcount =  MAX_RW_COUNT;\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\t\tlineage_start = *pos;\n"
    "#endif\n"
    "\t\tret = __vfs_read(file, buf, count, pos);\n"
    "\t\tif (ret > 0) {\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\t\t\tlineage_hide_scrub_read_user(file, buf, ret, lineage_start);\n"
    "#endif\n"
    "\t\t\tfsnotify_access(file);\n"
)
READ_WRITE_DO_ITER_DECL_ORIGINAL = (
    "static ssize_t do_iter_read(struct file *file, struct iov_iter *iter,\n"
    "\t\tloff_t *pos, rwf_t flags)\n"
    "{\n"
    "\tsize_t tot_len;\n"
    "\tssize_t ret = 0;\n"
)
READ_WRITE_DO_ITER_DECL_PATCHED = (
    "static ssize_t do_iter_read(struct file *file, struct iov_iter *iter,\n"
    "\t\tloff_t *pos, rwf_t flags)\n"
    "{\n"
    "\tsize_t tot_len;\n"
    "\tssize_t ret = 0;\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\tstruct iov_iter lineage_iter;\n"
    "\tloff_t lineage_start;\n"
    "#endif\n"
)
READ_WRITE_DO_ITER_READ_ORIGINAL = (
    "\tif (file->f_op->read_iter)\n"
    "\t\tret = do_iter_readv_writev(file, iter, pos, READ, flags);\n"
    "\telse\n"
    "\t\tret = do_loop_readv_writev(file, iter, pos, READ, flags);\n"
    "out:\n"
    "\tif (ret >= 0)\n"
    "\t\tfsnotify_access(file);\n"
    "\treturn ret;\n"
    "}\n"
)
READ_WRITE_DO_ITER_READ_PATCHED = (
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\tlineage_iter = *iter;\n"
    "\tlineage_start = *pos;\n"
    "#endif\n"
    "\tif (file->f_op->read_iter)\n"
    "\t\tret = do_iter_readv_writev(file, iter, pos, READ, flags);\n"
    "\telse\n"
    "\t\tret = do_loop_readv_writev(file, iter, pos, READ, flags);\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\tif (ret > 0)\n"
    "\t\tlineage_hide_scrub_read_iter(file, &lineage_iter, ret,\n"
    "\t\t\t\t\t      lineage_start);\n"
    "#endif\n"
    "out:\n"
    "\tif (ret >= 0)\n"
    "\t\tfsnotify_access(file);\n"
    "\treturn ret;\n"
    "}\n"
)
NAMEI_INCLUDE_BLOCK = (
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "#include <linux/lineage_hide.h>\n"
    "#include <linux/bitmap.h>\n"
    "#include <linux/mutex.h>\n"
    "#include <linux/rcupdate.h>\n"
    "#include <linux/vmalloc.h>\n"
    "#include <linux/workqueue.h>\n"
    "#endif"
)
FS_H_FIELD_BLOCK = (
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\tchar\t\t\tlineage_name[256]; /* NAME_MAX + 1 */\n"
    "\tunsigned long\t\tlineage_hide_state;\n"
    "#endif // #ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
)
FS_H_ANCHOR = "\tconst char\t\tiname[];\n"
FS_H_DIR_CONTEXT_BLOCK = (
    "\tfilldir_t actor;\n"
    "\tloff_t pos;\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\tbool lineage_allowed;\n"
    "#endif // #ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
)
FS_H_DIR_CONTEXT_ANCHOR = "\tfilldir_t actor;\n\tloff_t pos;\n"
FS_H_FILE_BLOCK = (
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\tunsigned char\t\tlineage_hide_carry[6];\n"
    "\tunsigned char\t\tlineage_hide_carry_len;\n"
    "\tunsigned char\t\tlineage_hide_pos_valid;\n"
    "\tloff_t\t\t\tlineage_hide_next_pos;\n"
    "#endif // #ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
)
FS_H_FILE_ANCHOR = "\tstruct address_space\t*f_mapping;\n"
NAMEI_HELPER_BLOCK = """#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE
#if defined(CONFIG_KSU_SUSFS) && defined(CONFIG_KSU)
extern bool __ksu_is_allow_uid_for_current(uid_t uid);
extern bool ksu_uid_should_umount(uid_t uid);
extern struct cred *ksu_cred;
#endif

static unsigned long lineage_hide_zygote_cache;

static bool lineage_hide_is_app_zygote(void)
{
#ifdef CONFIG_SECURITY_SELINUX
\tu32 sid = 0;
\tchar *ctx = NULL;
\tu32 len = 0;
\tunsigned long cache;
\tbool app_zygote = false;

\tif (!strstr(current->comm, "zygote"))
\t\treturn false;
\tsecurity_cred_getsecid(current_cred(), &sid);
\tif (!sid)
\t\treturn false;
\tcache = READ_ONCE(lineage_hide_zygote_cache);
\tif (cache && (u32)(cache >> 1) == sid)
\t\treturn cache & 1;
\tif (!security_secid_to_secctx(sid, &ctx, &len) && ctx) {
\t\tif (len >= sizeof("u:r:app_zygote:") - 1 &&
\t\t    memcmp(ctx, "u:r:app_zygote:",
\t\t\t   sizeof("u:r:app_zygote:") - 1) == 0)
\t\t\tapp_zygote = true;
\t\tsecurity_release_secctx(ctx, len);
\t}
\tWRITE_ONCE(lineage_hide_zygote_cache,
\t\t   ((unsigned long)sid << 1) | (app_zygote ? 1UL : 0UL));
\treturn app_zygote;
#else
\treturn false;
#endif
}

struct lineage_hide_app_bitmap {
    struct rcu_head rcu;
    unsigned long bits[BITS_TO_LONGS(LINEAGE_HIDE_APP_UID_COUNT)];
};

static struct lineage_hide_app_bitmap __rcu *lineage_hide_app_bitmap;
static DEFINE_MUTEX(lineage_hide_app_bitmap_lock);
static unsigned int lineage_hide_system_whitelist_ready;
static unsigned long lineage_hide_system_whitelist_loading;

static bool lineage_hide_uid_whitelisted(uid_t appid)
{
    struct lineage_hide_app_bitmap *map;
    bool found = false;

    if (appid < LINEAGE_HIDE_APP_UID_MIN || appid > LINEAGE_HIDE_APP_UID_MAX)
        return false;
    rcu_read_lock();
    map = rcu_dereference(lineage_hide_app_bitmap);
    if (map)
        found = test_bit(appid - LINEAGE_HIDE_APP_UID_MIN, map->bits);
    rcu_read_unlock();
    return found;
}

static bool lineage_hide_line_is_system(const char *line)
{
    size_t len = strlen(line);

    while (len && (line[len - 1] == ' ' || line[len - 1] == '\\t' ||
                   line[len - 1] == '\\r' || line[len - 1] == '\\n'))
        len--;
    if (len < 7 || memcmp(line + len - 7, "@system", 7))
        return false;
    return len == 7 || line[len - 8] == ' ' || line[len - 8] == '\\t';
}

static void lineage_hide_fill_system_bitmap(char *packages,
                                            unsigned long *bits)
{
    char *line = packages;

    while (line && *line) {
        char *end = strchr(line, '\\n');
        char *p = line;
        char *space;
        bool system_line;

        if (end)
            *end = '\\0';
        system_line = lineage_hide_line_is_system(line);
        while (*p == ' ' || *p == '\\t' || *p == '\\r')
            p++;
        space = strpbrk(p, " \\t");
        if (space) {
            size_t name_len = space - p;
            char *uid_str = space + 1;
            char *uid_end;
            unsigned long uid;
            char saved;

            while (*uid_str == ' ' || *uid_str == '\\t')
                uid_str++;
            uid_end = uid_str;
            while (*uid_end >= '0' && *uid_end <= '9')
                uid_end++;
            saved = *uid_end;
            *uid_end = '\\0';
            if (name_len && *uid_str &&
                (saved == '\\0' || saved == ' ' || saved == '\\t' ||
                 saved == '\\r') &&
                (system_line ||
                 lineage_hide_name_contains(p, name_len)) &&
                !kstrtoul(uid_str, 10, &uid)) {
                uid %= 100000;
                if (uid >= LINEAGE_HIDE_APP_UID_MIN &&
                    uid <= LINEAGE_HIDE_APP_UID_MAX)
                    set_bit(uid - LINEAGE_HIDE_APP_UID_MIN, bits);
            }
            *uid_end = saved;
        }
        line = end ? end + 1 : NULL;
    }
}

static int lineage_hide_read_system_whitelist(void)
{
    struct lineage_hide_app_bitmap *new_map = NULL;
    struct lineage_hide_app_bitmap *old_map = NULL;
    struct file *fp = NULL;
    char *packages = NULL;
    const struct cred *saved = NULL;
    loff_t pos = 0;
    loff_t size;
    ssize_t got;
    int err = 0;

    new_map = kzalloc(sizeof(*new_map), GFP_KERNEL);
    if (!new_map)
        return -ENOMEM;
#if defined(CONFIG_KSU_SUSFS) && defined(CONFIG_KSU)
    if (ksu_cred)
        saved = override_creds(ksu_cred);
#endif
    fp = filp_open("/data/system/packages.list", O_RDONLY | O_NOATIME, 0);
    if (IS_ERR(fp)) {
        err = PTR_ERR(fp);
        fp = NULL;
        goto restore;
    }
    size = i_size_read(file_inode(fp));
    if (size <= 0 || size > 4 * 1024 * 1024) {
        err = -EFBIG;
        goto restore;
    }
    packages = vmalloc((size_t)size + 1);
    if (!packages) {
        err = -ENOMEM;
        goto restore;
    }
    got = kernel_read(fp, packages, (size_t)size, &pos);
    if (got != (ssize_t)size) {
        err = -EIO;
        goto restore;
    }
    packages[(size_t)size] = '\\0';
    lineage_hide_fill_system_bitmap(packages, new_map->bits);
restore:
#if defined(CONFIG_KSU_SUSFS) && defined(CONFIG_KSU)
    if (saved)
        revert_creds(saved);
#endif
    if (fp)
        filp_close(fp, NULL);
    if (packages)
        vfree(packages);
    if (!err) {
        mutex_lock(&lineage_hide_app_bitmap_lock);
        old_map = rcu_dereference_protected(lineage_hide_app_bitmap, 1);
        rcu_assign_pointer(lineage_hide_app_bitmap, new_map);
        new_map = NULL;
        smp_store_release(&lineage_hide_system_whitelist_ready, 1U);
        mutex_unlock(&lineage_hide_app_bitmap_lock);
        synchronize_rcu();
        if (old_map)
            kfree_rcu(old_map, rcu);
    }
    if (new_map)
        kfree(new_map);
    return err;
}

static void lineage_hide_refresh_work_fn(struct work_struct *work);
static DECLARE_DELAYED_WORK(lineage_hide_refresh_work,
                            lineage_hide_refresh_work_fn);

static void lineage_hide_refresh_work_fn(struct work_struct *work)
{
    int err;

    (void)work;
    err = lineage_hide_read_system_whitelist();
    if (err)
        clear_bit(0, &lineage_hide_system_whitelist_loading);
}

bool lineage_hide_active(void)
{
    uid_t uid = current_uid().val;
    uid_t appid = uid % 100000;

    if (!smp_load_acquire(&lineage_hide_system_whitelist_ready)) {
        if (!test_and_set_bit(0, &lineage_hide_system_whitelist_loading))
            schedule_delayed_work(&lineage_hide_refresh_work, 0);
        return false;
    }
    if (appid < LINEAGE_HIDE_APP_UID_MIN || appid > LINEAGE_HIDE_APP_UID_MAX)
        return false;
    if (lineage_hide_uid_whitelisted(appid))
        return false;
#if defined(CONFIG_KSU_SUSFS) && defined(CONFIG_KSU)
    if (__ksu_is_allow_uid_for_current(uid))
        return false;
    if (!ksu_uid_should_umount(uid))
        return false;
#endif
#ifdef CONFIG_KSU_SUSFS
    if (!susfs_is_current_proc_umounted_app())
        return false;
#ifdef CONFIG_KSU_SUSFS_SUS_PATH
    if (susfs_is_uid_allowed_for_sus_path(appid))
        return false;
#endif
#endif
    if (lineage_hide_is_app_zygote())
        return false;
    return true;
}
#define LINEAGE_HIDE_ROOT_COUNT 5
static const char * const lineage_hide_root_names[LINEAGE_HIDE_ROOT_COUNT] = {
\t"/data/resource-cache",
\t"/system",
\t"/system_ext",
\t"/vendor",
\t"/product",
};
static struct path lineage_hide_root_paths[LINEAGE_HIDE_ROOT_COUNT];
static unsigned long lineage_hide_roots_state;
static unsigned long lineage_hide_roots_next_retry;

static bool lineage_hide_path_allowed_slow(const struct path *path)
{
\tchar buf[512];
\tchar *p;
\tint i;

\tp = d_absolute_path(path, buf, sizeof(buf));
\tif (IS_ERR_OR_NULL(p))
\t\treturn false;
\tfor (i = 0; i < LINEAGE_HIDE_ROOT_COUNT; i++) {
\t\tsize_t len = strlen(lineage_hide_root_names[i]);

\t\tif (!strncmp(p, lineage_hide_root_names[i], len) &&
\t\t    (p[len] == '\\0' || p[len] == '/'))
\t\t\treturn true;
\t}
\treturn false;
}

void lineage_hide_maybe_init_roots(void)
{
\tconst struct cred *saved = NULL;
\tint i;
\tbool all = true;

\tif (smp_load_acquire(&lineage_hide_roots_state) == 2)
\t\treturn;
\tif (time_before(jiffies, READ_ONCE(lineage_hide_roots_next_retry)))
\t\treturn;
\tif (rcu_read_lock_held() || in_interrupt() || in_atomic())
\t\treturn;
\tif (cmpxchg(&lineage_hide_roots_state, 0UL, 1UL) != 0)
\t\treturn;
#if defined(CONFIG_KSU_SUSFS) && defined(CONFIG_KSU)
\tif (ksu_cred)
\t\tsaved = override_creds(ksu_cred);
#endif
\tfor (i = 0; i < LINEAGE_HIDE_ROOT_COUNT; i++) {
\t\tstruct path path;

\t\tif (lineage_hide_root_paths[i].dentry)
\t\t\tcontinue;
\t\tif (!kern_path(lineage_hide_root_names[i],
\t\t\t       LOOKUP_DIRECTORY | LOOKUP_FOLLOW, &path))
\t\t\tlineage_hide_root_paths[i] = path;
\t}
#if defined(CONFIG_KSU_SUSFS) && defined(CONFIG_KSU)
\tif (saved)
\t\trevert_creds(saved);
#endif
\tfor (i = 0; i < LINEAGE_HIDE_ROOT_COUNT; i++) {
\t\tif (!lineage_hide_root_paths[i].dentry) {
\t\t\tall = false;
\t\t\tbreak;
\t\t}
\t}
\tif (all) {
\t\tsmp_store_release(&lineage_hide_roots_state, 2UL);
\t} else {
\t\tWRITE_ONCE(lineage_hide_roots_next_retry, jiffies + HZ);
\t\tsmp_store_release(&lineage_hide_roots_state, 0UL);
\t}
}

bool lineage_hide_path_allowed(const struct path *path)
{
\tint i;

\tif (!path || !path->dentry || !path->dentry->d_sb)
\t\treturn false;
\tif (path->dentry->d_sb->s_magic == PROC_SUPER_MAGIC)
\t\treturn true;
\tif (smp_load_acquire(&lineage_hide_roots_state) == 2) {
\t\tfor (i = 0; i < LINEAGE_HIDE_ROOT_COUNT; i++) {
\t\t\tstruct path *root = &lineage_hide_root_paths[i];

\t\t\tif (root->dentry &&
\t\t\t    root->dentry->d_sb == path->dentry->d_sb &&
\t\t\t    is_subdir(path->dentry, root->dentry))
\t\t\t\treturn true;
\t\t}
\t\treturn false;
\t}
\treturn lineage_hide_path_allowed_slow(path);
}

bool lineage_hide_dentry_allowed(const struct dentry *dentry)
{
\tint i;

\tif (!dentry || !dentry->d_sb)
\t\treturn false;
\tif (dentry->d_sb->s_magic == PROC_SUPER_MAGIC)
\t\treturn true;
\tif (smp_load_acquire(&lineage_hide_roots_state) == 2) {
\t\tfor (i = 0; i < LINEAGE_HIDE_ROOT_COUNT; i++) {
\t\t\tstruct path *root = &lineage_hide_root_paths[i];

\t\t\tif (root->dentry &&
\t\t\t    root->dentry->d_sb == dentry->d_sb &&
\t\t\t    is_subdir((struct dentry *)dentry, root->dentry))
\t\t\t\treturn true;
\t\t}
\t}
\treturn false;
}

struct lineage_hide_dir_scan {
\tstruct dir_context ctx;
\tconst char *masked;
\tsize_t len;
\tchar *resolved;
\tstruct super_block *sb;
\tbool found;
};

static int lineage_hide_dir_actor(struct dir_context *ctx, const char *name,
\t\t\t\t  int namlen, loff_t offset, u64 ino,
\t\t\t\t  unsigned int d_type)
{
\tstruct lineage_hide_dir_scan *scan =
\t\tcontainer_of(ctx, struct lineage_hide_dir_scan, ctx);
\tchar masked[LINEAGE_HIDE_NAME_MAX + 1];

\tif (scan->found || !name || namlen <= 0 ||
\t    namlen > LINEAGE_HIDE_NAME_MAX || (size_t)namlen != scan->len)
\t\treturn 0;
#ifdef CONFIG_KSU_SUSFS_SUS_PATH
\t{
\t\tstruct inode *inode = ilookup(scan->sb, ino);

\t\tif (inode) {
\t\t\tif (susfs_is_inode_sus_path(inode)) {
\t\t\t\tiput(inode);
\t\t\t\treturn 0;
\t\t\t}
\t\t\tiput(inode);
\t\t}
\t}
#endif
\tif (!lineage_hide_name_contains(name, namlen))
\t\treturn 0;
\tmemcpy(masked, name, namlen);
\tif (!lineage_hide_scrub_bytes(masked, namlen))
\t\treturn 0;
\tif (memcmp(masked, scan->masked, scan->len) == 0) {
\t\tmemcpy(scan->resolved, name, namlen);
\t\tscan->resolved[namlen] = '\\0';
\t\tscan->found = true;
\t}
\treturn 0;
}

static bool lineage_hide_name_has_mask(const char *name, size_t len)
{
\tsize_t i, j;

\tif (!name || len < LINEAGE_HIDE_NEEDLE_LEN)
\t\treturn false;
\tfor (i = 0; i + LINEAGE_HIDE_NEEDLE_LEN <= len; i++) {
\t\tfor (j = 0; j < LINEAGE_HIDE_NEEDLE_LEN - 1; j++) {
\t\t\tif (lineage_hide_ascii_lower(name[i + j]) != LINEAGE_HIDE_NEEDLE[j])
\t\t\t\tbreak;
\t\t}
\t\tif (j == LINEAGE_HIDE_NEEDLE_LEN - 1 &&
\t\t    lineage_hide_is_mask_char(name[i + j]))
\t\t\treturn true;
\t}
\treturn false;
}

static int lineage_hide_component_kind(const char *name, size_t len)
{
\tsize_t i, j;
\tint kind = LINEAGE_HIDE_STATE_NONE;

\tif (!name || len < LINEAGE_HIDE_NEEDLE_LEN)
\t\treturn LINEAGE_HIDE_STATE_NONE;
\tfor (i = 0; i + LINEAGE_HIDE_NEEDLE_LEN <= len; i++) {
\t\tif (lineage_hide_ascii_lower(name[i]) != LINEAGE_HIDE_NEEDLE[0])
\t\t\tcontinue;
\t\tfor (j = 1; j < LINEAGE_HIDE_NEEDLE_LEN - 1; j++) {
\t\t\tif (lineage_hide_ascii_lower(name[i + j]) != LINEAGE_HIDE_NEEDLE[j])
\t\t\t\tbreak;
\t\t}
\t\tif (j != LINEAGE_HIDE_NEEDLE_LEN - 1)
\t\t\tcontinue;
\t\tif (lineage_hide_ascii_lower(name[i + j]) ==
\t\t    LINEAGE_HIDE_NEEDLE[LINEAGE_HIDE_NEEDLE_LEN - 1])
\t\t\treturn LINEAGE_HIDE_STATE_LITERAL;
\t\tif (lineage_hide_is_mask_char(name[i + j]))
\t\t\tkind = LINEAGE_HIDE_STATE_VIRTUAL;
\t}
\treturn kind;
}

static int lineage_hide_resolve_masked(struct nameidata *nd,
\t\t\t\t       const char *name, size_t len)
{
\tstruct lineage_hide_dir_scan scan;
\tstruct file *dir;
\tint err;

\tif (!lineage_hide_active() || !name || len < LINEAGE_HIDE_NEEDLE_LEN ||
\t    len > LINEAGE_HIDE_NAME_MAX || !lineage_hide_name_has_mask(name, len))
\t\treturn 0;
\tif (!nd->path.dentry || !lineage_hide_path_allowed(&nd->path))
\t\treturn 0;
\tif (lineage_hide_name_contains(name, len))
\t\treturn 0;
\tif (nd->flags & LOOKUP_RCU) {
\t\terr = unlazy_walk(nd);
\t\tif (err)
\t\t\treturn err;
\t}
\tdir = dentry_open(&nd->path, O_RDONLY | O_DIRECTORY | O_CLOEXEC,
\t\t\t  current_cred());
\tif (IS_ERR(dir))
\t\treturn 0;
\tmemset(&scan, 0, sizeof(scan));
\tscan.ctx.actor = lineage_hide_dir_actor;
\tscan.masked = name;
\tscan.len = len;
\tscan.resolved = nd->name->lineage_name;
\tscan.sb = nd->path.dentry->d_sb;
\terr = iterate_dir(dir, &scan.ctx);
\tfput(dir);
\tif (err < 0 && !scan.found)
\t\treturn 0;
\treturn scan.found ? 1 : 0;
}

static int lineage_hide_prepare_component(struct nameidata *nd,
\t\t\t\t\t  const char *name,
\t\t\t\t\t  const char **lookup_name)
{
\tconst char *end;
\tsize_t len;
\tint kind, resolved;

\tif (!nd->name)
\t\treturn 0;
\tnd->name->lineage_hide_state = LINEAGE_HIDE_STATE_NONE;
\tend = name;
\twhile (*end && *end != '/')
\t\tend++;
\tlen = end - name;
\tif (!len || len > LINEAGE_HIDE_NAME_MAX)
\t\treturn 0;
\tkind = lineage_hide_component_kind(name, len);
\tif (!kind)
\t\treturn 0;
\tif (!lineage_hide_active() || !lineage_hide_path_allowed(&nd->path))
\t\treturn 0;
\tif (kind == LINEAGE_HIDE_STATE_LITERAL) {
\t\tnd->name->lineage_hide_state = LINEAGE_HIDE_STATE_LITERAL;
\t\treturn 0;
\t}
\tresolved = lineage_hide_resolve_masked(nd, name, len);
\tif (resolved < 0)
\t\treturn resolved;
\tif (resolved > 0) {
\t\tnd->name->lineage_hide_state = LINEAGE_HIDE_STATE_VIRTUAL;
\t\tnd->name->lineage_name[len] = *end;
\t\t*lookup_name = nd->name->lineage_name;
\t}
\treturn 0;
}
#endif
"""
NAMEI_LOOP_DECL_ORIGINAL = "\tfor(;;) {\n\t\tu64 hash_len;\n\t\tint type;\n"
NAMEI_LOOP_DECL_PATCHED = (
    "\tfor(;;) {\n\t\tu64 hash_len;\n\t\tint type;\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\t\tconst char *lineage_lookup_name = name;\n"
    "#endif\n"
)
NAMEI_HASH_ORIGINAL = "\t\thash_len = hash_name(nd->path.dentry, name);\n"
NAMEI_HASH_PATCHED = (
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\t\terr = lineage_hide_prepare_component(nd, name, &lineage_lookup_name);\n"
    "\t\tif (err)\n"
    "\t\t\treturn err;\n"
    "\t\thash_len = hash_name(nd->path.dentry, lineage_lookup_name);\n"
    "#else\n"
    "\t\thash_len = hash_name(nd->path.dentry, name);\n"
    "#endif\n"
)
NAMEI_DHASH_QSTR_ORIGINAL = "\t\t\t\tstruct qstr this = { { .hash_len = hash_len }, .name = name };\n"
NAMEI_DHASH_QSTR_PATCHED = (
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\t\t\t\tstruct qstr this = { { .hash_len = hash_len }, .name = lineage_lookup_name };\n"
    "#else\n"
    "\t\t\t\tstruct qstr this = { { .hash_len = hash_len }, .name = name };\n"
    "#endif\n"
)
NAMEI_DHASH_NAME_ORIGINAL = "\t\t\t\tname = this.name;\n"
NAMEI_DHASH_NAME_PATCHED = (
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\t\t\t\tlineage_lookup_name = this.name;\n"
    "#else\n"
    "\t\t\t\tname = this.name;\n"
    "#endif\n"
)
NAMEI_LAST_NAME_ORIGINAL = "\t\tnd->last.name = name;\n"
NAMEI_LAST_NAME_PATCHED = (
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\t\tnd->last.name = lineage_lookup_name;\n"
    "#else\n"
    "\t\tnd->last.name = name;\n"
    "#endif\n"
)
NAMEI_STEP_INTO_ORIGINAL = (
    "static inline int step_into(struct nameidata *nd, struct path *path,\n"
    "\t\t\t    int flags, struct inode *inode, unsigned seq)\n"
    "{\n"
    "\tif (!(flags & WALK_MORE) && nd->depth)\n"
    "\t\tput_link(nd);\n"
    "\tif (likely(!d_is_symlink(path->dentry)) ||\n"
)
NAMEI_STEP_INTO_PATCHED = (
    "static inline int step_into(struct nameidata *nd, struct path *path,\n"
    "\t\t\t    int flags, struct inode *inode, unsigned seq)\n"
    "{\n"
    "\tif (!(flags & WALK_MORE) && nd->depth)\n"
    "\t\tput_link(nd);\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\tif (lineage_hide_last_is_hidden(nd->name)) {\n"
    "\t\tpath_to_nameidata(path, nd);\n"
    "\t\treturn -ENOENT;\n"
    "\t}\n"
    "#endif\n"
    "\tif (likely(!d_is_symlink(path->dentry)) ||\n"
)
NAMEI_CREATE_ORIGINAL = (
    "\tdentry = __lookup_hash(&last, path->dentry, lookup_flags);\n"
    "\tif (IS_ERR(dentry))\n"
    "\t\tgoto unlock;\n"
    "\n"
    "\terror = -EEXIST;\n"
)
NAMEI_CREATE_PATCHED = (
    "\tdentry = __lookup_hash(&last, path->dentry, lookup_flags);\n"
    "\tif (IS_ERR(dentry))\n"
    "\t\tgoto unlock;\n"
    "\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\tif (d_is_positive(dentry) && lineage_hide_last_is_hidden(name)) {\n"
    "\t\terror = -ENOENT;\n"
    "\t\tgoto fail;\n"
    "\t}\n"
    "#endif\n"
    "\terror = -EEXIST;\n"
)
NAMEI_LOOKUP_OPEN_ORIGINAL = (
    "\tif (dentry->d_inode) {\n"
    "\t\t/* Cached positive dentry: will open in f_op->open */\n"
    "\t\tgoto out_no_open;\n"
    "\t}\n"
)
NAMEI_LOOKUP_OPEN_PATCHED = (
    "\tif (dentry->d_inode) {\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\t\tif (lineage_hide_last_is_hidden(nd->name)) {\n"
    "\t\t\terror = -ENOENT;\n"
    "\t\t\tgoto out_dput;\n"
    "\t\t}\n"
    "#endif\n"
    "\t\t/* Cached positive dentry: will open in f_op->open */\n"
    "\t\tgoto out_no_open;\n"
    "\t}\n"
)
NAMEI_DO_LAST_ORIGINAL = (
    "\tif (file->f_mode & FMODE_OPENED) {\n"
    "\t\tif ((file->f_mode & FMODE_CREATED) ||\n"
)
NAMEI_DO_LAST_PATCHED = (
    "\tif (file->f_mode & FMODE_OPENED) {\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\t\tif (!(file->f_mode & FMODE_CREATED) &&\n"
    "\t\t    lineage_hide_last_is_hidden(nd->name)) {\n"
    "\t\t\terror = -ENOENT;\n"
    "\t\t\tgoto out;\n"
    "\t\t}\n"
    "#endif\n"
    "\t\tif ((file->f_mode & FMODE_CREATED) ||\n"
)
NAMEI_RMDIR_ORIGINAL = (
    "\tdentry = __lookup_hash(&last, path.dentry, lookup_flags);\n"
    "\terror = PTR_ERR(dentry);\n"
    "\tif (IS_ERR(dentry))\n"
    "\t\tgoto exit2;\n"
    "\tif (!dentry->d_inode) {\n"
)
NAMEI_RMDIR_PATCHED = (
    "\tdentry = __lookup_hash(&last, path.dentry, lookup_flags);\n"
    "\terror = PTR_ERR(dentry);\n"
    "\tif (IS_ERR(dentry))\n"
    "\t\tgoto exit2;\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\tif (d_is_positive(dentry) && lineage_hide_last_is_hidden(name)) {\n"
    "\t\terror = -ENOENT;\n"
    "\t\tgoto exit3;\n"
    "\t}\n"
    "#endif\n"
    "\tif (!dentry->d_inode) {\n"
)
NAMEI_UNLINK_ORIGINAL = (
    "\tdentry = __lookup_hash(&last, path.dentry, lookup_flags);\n"
    "\terror = PTR_ERR(dentry);\n"
    "\tif (!IS_ERR(dentry)) {\n"
    "\t\t/* Why not before? Because we want correct error value */\n"
)
NAMEI_UNLINK_PATCHED = (
    "\tdentry = __lookup_hash(&last, path.dentry, lookup_flags);\n"
    "\terror = PTR_ERR(dentry);\n"
    "\tif (!IS_ERR(dentry)) {\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\t\tif (d_is_positive(dentry) && lineage_hide_last_is_hidden(name)) {\n"
    "\t\t\terror = -ENOENT;\n"
    "\t\t\tgoto exit2;\n"
    "\t\t}\n"
    "#endif\n"
    "\t\t/* Why not before? Because we want correct error value */\n"
)
NAMEI_RENAME_OLD_ORIGINAL = (
    "\told_dentry = __lookup_hash(&old_last, old_path.dentry, lookup_flags);\n"
    "\terror = PTR_ERR(old_dentry);\n"
    "\tif (IS_ERR(old_dentry))\n"
    "\t\tgoto exit3;\n"
    "\t/* source must exist */\n"
)
NAMEI_RENAME_OLD_PATCHED = (
    "\told_dentry = __lookup_hash(&old_last, old_path.dentry, lookup_flags);\n"
    "\terror = PTR_ERR(old_dentry);\n"
    "\tif (IS_ERR(old_dentry))\n"
    "\t\tgoto exit3;\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\tif (d_is_positive(old_dentry) && lineage_hide_last_is_hidden(from)) {\n"
    "\t\terror = -ENOENT;\n"
    "\t\tgoto exit4;\n"
    "\t}\n"
    "#endif\n"
    "\t/* source must exist */\n"
)
NAMEI_RENAME_NEW_ORIGINAL = (
    "\tnew_dentry = __lookup_hash(&new_last, new_path.dentry, lookup_flags | target_flags);\n"
    "\terror = PTR_ERR(new_dentry);\n"
    "\tif (IS_ERR(new_dentry))\n"
    "\t\tgoto exit4;\n"
    "\terror = -EEXIST;\n"
)
NAMEI_RENAME_NEW_PATCHED = (
    "\tnew_dentry = __lookup_hash(&new_last, new_path.dentry, lookup_flags | target_flags);\n"
    "\terror = PTR_ERR(new_dentry);\n"
    "\tif (IS_ERR(new_dentry))\n"
    "\t\tgoto exit4;\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\tif (d_is_positive(new_dentry) && lineage_hide_last_is_hidden(to)) {\n"
    "\t\terror = -ENOENT;\n"
    "\t\tgoto exit5;\n"
    "\t}\n"
    "#endif\n"
    "\terror = -EEXIST;\n"
)
NAMEI_LINK_ANCHOR = "static int link_path_walk(const char *name, struct nameidata *nd)\n{\n"
NAMEI_SEQ_ANCHOR = "\tunsigned\tseq, m_seq;\n"
DPATH_INCLUDE_BLOCK = (
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "#include <linux/lineage_hide.h>\n"
    "#endif"
)
DPATH_DNAME_ORIGINAL = (
    "\tif (path->dentry->d_op && path->dentry->d_op->d_dname &&\n"
    "\t    (!IS_ROOT(path->dentry) || path->dentry != path->mnt->mnt_root))\n"
    "\t\treturn path->dentry->d_op->d_dname(path->dentry, buf, buflen);\n"
)
DPATH_DNAME_PATCHED = (
    "\tif (path->dentry->d_op && path->dentry->d_op->d_dname &&\n"
    "\t    (!IS_ROOT(path->dentry) || path->dentry != path->mnt->mnt_root)) {\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\t\tchar *res = path->dentry->d_op->d_dname(path->dentry, buf, buflen);\n"
    "\n"
    "\t\tif (!IS_ERR(res))\n"
    "\t\t\tlineage_hide_scrub_path(path, res);\n"
    "\t\treturn res;\n"
    "#else\n"
    "\t\treturn path->dentry->d_op->d_dname(path->dentry, buf, buflen);\n"
    "#endif\n"
    "\t}\n"
)
DPATH_RETURN_ORIGINAL = (
    "\tif (error < 0)\n"
    "\t\tres = ERR_PTR(error);\n"
    "\treturn res;\n"
)
DPATH_RETURN_PATCHED = (
    "\tif (error < 0)\n"
    "\t\tres = ERR_PTR(error);\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\telse\n"
    "\t\tlineage_hide_scrub_path(path, res);\n"
    "#endif\n"
    "\treturn res;\n"
)
DPATH_GETCWD_ORIGINAL = (
    "\t\terror = -ERANGE;\n"
    "\t\tlen = PATH_MAX + page - cwd;\n"
)
DPATH_GETCWD_PATCHED = (
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\t\tlineage_hide_scrub_path(&pwd, cwd);\n"
    "#endif\n"
    "\t\terror = -ERANGE;\n"
    "\t\tlen = PATH_MAX + page - cwd;\n"
)
SETLOCAL_DIRTY_MARKER = "# lineage_hide: dirty suffix suppressed"
SETLOCAL_HG_ORIGINAL = (
    "\t\tcase \"$hgid\" in\n"
    "\t\t\t*+|*+\\ *) printf '%s' -dirty ;;\n"
    "\t\tesac\n"
)
SETLOCAL_HG_SUPPRESSED = (
    "\t\tcase \"$hgid\" in\n"
    "\t\t\t*+|*+\\ *)\n"
    "\t\t\t\t" + SETLOCAL_DIRTY_MARKER + "\n"
    "\t\t\t\t:\n"
    "\t\t\t\t;;\n"
    "\t\tesac\n"
)
# Older versions of this script guarded the dirty suffix with the config
# option.  Keep their forms so apply upgrades them and revert can undo them.
SETLOCAL_HG_PATCHED = (
    "\t\tcase \"$hgid\" in\n"
    "\t\t\t*+|*+\\ *)\n"
    "\t\t\t\tif [ \"$CONFIG_KSU_SUSFS_LINEAGE_HIDE\" != \"y\" ] &&\n"
    "\t\t\t\t   ! grep -qx \"CONFIG_KSU_SUSFS_LINEAGE_HIDE=y\" include/config/auto.conf 2>/dev/null &&\n"
    "\t\t\t\t   ! grep -qx \"CONFIG_KSU_SUSFS_LINEAGE_HIDE=y\" .config 2>/dev/null; then\n"
    "\t\t\t\t\tprintf '%s' -dirty\n"
    "\t\t\t\tfi\n"
    "\t\t\t\t;;\n"
    "\t\tesac\n"
)
SETLOCAL_HG_PATCHED_LEGACY = (
    "\t\tcase \"$hgid\" in\n"
    "\t\t\t*+|*+\\ *)\n"
    "\t\t\t\tif [ \"$CONFIG_KSU_SUSFS_LINEAGE_HIDE\" != \"y\" ]; then\n"
    "\t\t\t\t\tprintf '%s' -dirty\n"
    "\t\t\t\tfi\n"
    "\t\t\t\t;;\n"
    "\t\tesac\n"
)


# The pipeline that looks for changes and the depth of this line differ between kernels.
def dirty_line(tabs):
    return tabs + "printf '%s' -dirty\n"


def suppressed_dirty_line(tabs):
    return tabs + SETLOCAL_DIRTY_MARKER + "\n" + tabs + ":\n"


def guarded_dirty_line(tabs):
    return (
        tabs + "if [ \"$CONFIG_KSU_SUSFS_LINEAGE_HIDE\" != \"y\" ] &&\n"
        + tabs + "   ! grep -qx \"CONFIG_KSU_SUSFS_LINEAGE_HIDE=y\" include/config/auto.conf 2>/dev/null &&\n"
        + tabs + "   ! grep -qx \"CONFIG_KSU_SUSFS_LINEAGE_HIDE=y\" .config 2>/dev/null; then\n"
        + tabs + "\tprintf '%s' -dirty\n"
        + tabs + "fi\n"
    )


def legacy_dirty_line(tabs):
    return (
        tabs + "if [ \"$CONFIG_KSU_SUSFS_LINEAGE_HIDE\" != \"y\" ]; then\n"
        + tabs + "\tprintf '%s' -dirty\n"
        + tabs + "fi\n"
    )


def replace_git_line(text, old, new):
    """Returns text with new in place of old after the search for changes, or None."""
    for tabs in ("\t", "\t\t", "\t\t\t"):
        match = re.search(r"\} \|[^\n]*; then\n(" + re.escape(old(tabs)) + ")", text)
        if match:
            return text[: match.start(1)] + new(tabs) + text[match.end(1):]
    return None


def read(path):
    with open(path, "r", encoding="utf-8", errors="surrogateescape") as fh:
        return fh.read()


def backup(path):
    bak = path + ".lineage_hide.bak"
    if os.path.exists(path) and not os.path.exists(bak):
        shutil.copy2(path, bak)


def write(path, text):
    backup(path)
    mode = os.stat(path).st_mode & 0o7777 if os.path.exists(path) else None
    tmp = path + ".lineage_hide.tmp"
    with open(tmp, "w", encoding="utf-8", errors="surrogateescape") as fh:
        fh.write(text)
    if mode is not None:
        os.chmod(tmp, mode)
    os.replace(tmp, path)


def kconfig_entry_bounds(lines, symbol):
    start = None
    for i, line in enumerate(lines):
        if line.rstrip("\r\n").strip() == "config " + symbol:
            start = i
            break
    if start is None:
        return None
    end = start + 1
    while end < len(lines):
        raw = lines[end]
        if raw.strip() and not raw[0].isspace():
            break
        end += 1
    return start, end


def kconfig_entry_text(lines, symbol):
    bounds = kconfig_entry_bounds(lines, symbol)
    if bounds is None:
        return None
    return "".join(lines[bounds[0]:bounds[1]]).strip("\n")


def plan_kconfig_apply(text):
    lines = text.splitlines(keepends=True)
    current = kconfig_entry_text(lines, KCONFIG_SYMBOL)
    expected = KCONFIG_BLOCK.strip("\n")
    if current is not None and current == expected:
        return text, "already applied"
    block_lines = [line + "\n" for line in KCONFIG_BLOCK.splitlines()]
    bounds = kconfig_entry_bounds(lines, KCONFIG_SYMBOL)
    if bounds is not None:
        old = lines[bounds[0]:bounds[1]]
        trailing = []
        while old and not old[-1].strip():
            trailing.insert(0, old.pop())
        lines[bounds[0]:bounds[1]] = block_lines + (trailing or ["\n"])
        return "".join(lines), "patched"
    menu_idx = None
    for i, line in enumerate(lines):
        if line.strip() == 'menu "KernelSU - SUSFS"':
            menu_idx = i
            break
    if menu_idx is None:
        raise RuntimeError('menu "KernelSU - SUSFS" not found in KernelSU/kernel/Kconfig')
    end_idx = None
    for i in range(menu_idx + 1, len(lines)):
        if lines[i].strip() == "endmenu":
            end_idx = i
            break
    if end_idx is None:
        raise RuntimeError('endmenu for "KernelSU - SUSFS" not found')
    insertion = block_lines + ["\n"]
    if end_idx > 0 and lines[end_idx - 1].strip():
        insertion = ["\n"] + insertion
    lines[end_idx:end_idx] = insertion
    return "".join(lines), "patched"


def plan_kconfig_revert(text):
    lines = text.splitlines(keepends=True)
    bounds = kconfig_entry_bounds(lines, KCONFIG_SYMBOL)
    if bounds is None:
        return text, "not applied"
    del lines[bounds[0]:bounds[1]]
    return "".join(lines), "reverted"


def add_include(text, include, anchor=None):
    if include in text:
        return text
    if anchor and text.count(anchor) == 1:
        return text.replace(anchor, anchor + include + "\n", 1)
    match = re.search(r"^#include[^\n]*\n", text, re.M)
    if not match:
        raise RuntimeError("cannot find the include block")
    return text[: match.end()] + include + "\n" + text[match.end():]


def remove_include(text, include):
    return "".join(
        line for line in text.splitlines(keepends=True) if line.strip() != include
    )


def find_function(text, name):
    match = re.search(
        r"^[A-Za-z_][^\n]*\b" + re.escape(name) + r"\s*\([^\n]*\)\n\{", text, re.M
    )
    if not match:
        return None
    index = match.end() - 1
    depth = 0
    while index < len(text):
        if text[index] == "{":
            depth += 1
        elif text[index] == "}":
            depth -= 1
            if depth == 0:
                return match.start(), index + 1
        index += 1
    return None


def find_seq_function(text):
    return re.search(
        r"(" + re.escape(SEQ_SIG) + r"\n\{\n)(.*?)(\n\}\n)", text, re.S
    )


def plan_base_apply(text):
    if BASE_CALL_BLOCK in text and BASE_INCLUDE_BLOCK in text:
        return text, "already applied"
    if BASE_CALL in text or BASE_INCLUDE in text:
        raise RuntimeError(
            "fs/proc/base.c looks partially patched; clean or revert it first"
        )
    text = add_include(text, BASE_INCLUDE_BLOCK, '#include "internal.h"\n')
    if text.count(BASE_ANCHOR) == 1:
        text = text.replace(BASE_ANCHOR, BASE_CALL_BLOCK + "\n" + BASE_ANCHOR, 1)
        return text, "patched"
    span = find_function(text, "do_proc_readlink")
    if not span:
        raise RuntimeError(
            "do_proc_readlink() not found; this kernel layout is not supported"
        )
    start, end = span
    body = text[start:end]
    match = re.search(r"^\tif \(len > buflen\)\n", body, re.M)
    if not match:
        raise RuntimeError("cannot find an insertion point inside do_proc_readlink()")
    position = start + match.start()
    text = text[:position] + BASE_CALL_BLOCK + "\n" + text[position:]
    return text, "patched"


def plan_base_revert(text):
    if BASE_CALL_BLOCK not in text and BASE_INCLUDE_BLOCK not in text:
        return text, "not applied"
    text = text.replace(BASE_CALL_BLOCK + "\n", "", 1)
    text = text.replace(BASE_INCLUDE_BLOCK + "\n", "", 1)
    return text, "reverted"


def plan_seq_apply(text):
    original = text
    if SEQ_PATCHED not in text:
        if "lineage_hide_active" in text or SEQ_INCLUDE in text:
            raise RuntimeError(
                "fs/seq_file.c looks partially patched; clean or revert it first"
            )
        text = add_include(text, SEQ_INCLUDE_BLOCK, "#include <linux/seq_file.h>\n")
        match = find_seq_function(text)
        if not match:
            raise RuntimeError("seq_file_path() not found; this kernel layout is not supported")
        if match.group(2).strip() != "return seq_path(m, &file->f_path, esc);":
            raise RuntimeError("seq_file_path() has an unexpected body; patch it manually")
        text = (
            text[: match.start()]
            + SEQ_SIG
            + "\n{\n"
            + SEQ_PATCHED
            + "}\n"
            + text[match.end():]
        )
    elif SEQ_INCLUDE_BLOCK not in text:
        raise RuntimeError(
            "fs/seq_file.c looks partially patched; clean or revert it first"
        )

    if SEQ_ROOT_PATCHED in text:
        pass
    elif SEQ_ROOT_ORIGINAL in text:
        text = text.replace(SEQ_ROOT_ORIGINAL, SEQ_ROOT_PATCHED, 1)
    else:
        raise RuntimeError("fs/seq_file.c seq_path_root() anchor not found")

    if SEQ_DENTRY_PATCHED in text:
        pass
    elif SEQ_DENTRY_ORIGINAL in text:
        text = text.replace(SEQ_DENTRY_ORIGINAL, SEQ_DENTRY_PATCHED, 1)
    else:
        raise RuntimeError("fs/seq_file.c seq_dentry() anchor not found")

    return text, "already applied" if text == original else "patched"


def plan_seq_revert(text):
    original = text
    if not (
        SEQ_ROOT_PATCHED in text
        or SEQ_DENTRY_PATCHED in text
        or "lineage_hide_active" in text
        or SEQ_INCLUDE_BLOCK in text
    ):
        return text, "not applied"

    if SEQ_ROOT_PATCHED in text:
        text = text.replace(SEQ_ROOT_PATCHED, SEQ_ROOT_ORIGINAL, 1)
    elif SEQ_ROOT_ORIGINAL not in text:
        raise RuntimeError("fs/seq_file.c seq_path_root() hunk missing")

    if SEQ_DENTRY_PATCHED in text:
        text = text.replace(SEQ_DENTRY_PATCHED, SEQ_DENTRY_ORIGINAL, 1)
    elif SEQ_DENTRY_ORIGINAL not in text:
        raise RuntimeError("fs/seq_file.c seq_dentry() hunk missing")

    if "lineage_hide_active" in text:
        match = find_seq_function(text)
        if not match:
            raise RuntimeError("seq_file_path() not found while reverting")
        text = (
            text[: match.start()]
            + SEQ_SIG
            + "\n{\n"
            + SEQ_ORIGINAL
            + "}\n"
            + text[match.end():]
        )

    if SEQ_INCLUDE_BLOCK in text:
        text = text.replace(SEQ_INCLUDE_BLOCK + "\n", "", 1)
    return text, "not applied" if text == original else "reverted"


def plan_readdir_apply(text):
    original = text
    if READDIR_INCLUDE_BLOCK in text or "lineage_hide_" in text:
        if (
            READDIR_INCLUDE_BLOCK not in text
            or READDIR_HELPER_BLOCK not in text
            or READDIR_ITERATE_PATCHED not in text
        ):
            raise RuntimeError(
                "fs/readdir.c looks partially patched; clean or revert it first"
            )
    else:
        anchor = "#include <linux/uaccess.h>\n"
        if text.count(anchor) != 1:
            raise RuntimeError("fs/readdir.c include anchor not found")
        block = (
            READDIR_INCLUDE_BLOCK
            + "\n\n"
            + READDIR_HELPER_BLOCK
            + "\n"
        )
        text = text.replace(anchor, anchor + block, 1)

    if READDIR_RAW_COPY in text:
        text = text.replace(READDIR_RAW_COPY, READDIR_RAW_COPY_PATCHED)
    if READDIR_CHECKED_COPY in text:
        text = text.replace(READDIR_CHECKED_COPY, READDIR_CHECKED_COPY_PATCHED)
    if READDIR_ITERATE_PATCHED not in text:
        if READDIR_ITERATE_ORIGINAL not in text:
            raise RuntimeError("fs/readdir.c iterate_dir anchor not found")
        text = text.replace(READDIR_ITERATE_ORIGINAL, READDIR_ITERATE_PATCHED, 1)
    if (
        READDIR_RAW_COPY_PATCHED not in text
        or READDIR_CHECKED_COPY_PATCHED not in text
        or READDIR_ITERATE_PATCHED not in text
    ):
        raise RuntimeError("fs/readdir.c patch sites not found")
    return text, "already applied" if text == original else "patched"


def plan_readdir_revert(text):
    if (
        READDIR_INCLUDE_BLOCK not in text
        and READDIR_HELPER_BLOCK not in text
        and "lineage_hide_" not in text
    ):
        return text, "not applied"
    if (
        READDIR_INCLUDE_BLOCK not in text
        or READDIR_HELPER_BLOCK not in text
        or READDIR_RAW_COPY_PATCHED not in text
        or READDIR_CHECKED_COPY_PATCHED not in text
        or READDIR_ITERATE_PATCHED not in text
    ):
        raise RuntimeError(
            "fs/readdir.c looks partially patched; cannot revert cleanly"
        )
    text = text.replace(READDIR_RAW_COPY_PATCHED, READDIR_RAW_COPY)
    text = text.replace(READDIR_CHECKED_COPY_PATCHED, READDIR_CHECKED_COPY)
    text = text.replace(READDIR_ITERATE_PATCHED, READDIR_ITERATE_ORIGINAL, 1)
    if READDIR_RAW_COPY_PATCHED in text or READDIR_CHECKED_COPY_PATCHED in text:
        raise RuntimeError("fs/readdir.c dirent copy site mismatch while reverting")
    block = (
        READDIR_INCLUDE_BLOCK
        + "\n\n"
        + READDIR_HELPER_BLOCK
        + "\n"
    )
    if block not in text:
        raise RuntimeError("fs/readdir.c helper block changed; cannot revert cleanly")
    text = text.replace(block, "", 1)
    if "lineage_hide_" in text:
        raise RuntimeError("fs/readdir.c has unexpected leftovers; cannot revert cleanly")
    return text, "reverted"


READ_WRITE_REPLACEMENTS = (
    (READ_WRITE_VFS_READ_DECL_ORIGINAL, READ_WRITE_VFS_READ_DECL_PATCHED, "vfs_read declaration"),
    (READ_WRITE_VFS_READ_ORIGINAL, READ_WRITE_VFS_READ_PATCHED, "vfs_read content scrub"),
    (READ_WRITE_DO_ITER_DECL_ORIGINAL, READ_WRITE_DO_ITER_DECL_PATCHED, "do_iter_read declaration"),
    (READ_WRITE_DO_ITER_READ_ORIGINAL, READ_WRITE_DO_ITER_READ_PATCHED, "do_iter_read content scrub"),
)


def read_write_fully_patched(text):
    return (
        READ_WRITE_INCLUDE_BLOCK in text
        and READ_WRITE_HELPER_BLOCK in text
        and all(patched in text for _, patched, _ in READ_WRITE_REPLACEMENTS)
    )


def plan_read_write_apply(text):
    if "lineage_hide_" in text or READ_WRITE_INCLUDE_BLOCK in text:
        if read_write_fully_patched(text):
            return text, "already applied"
        raise RuntimeError(
            "fs/read_write.c looks partially patched; clean or revert it first"
        )
    if text.count(READ_WRITE_INCLUDE_ANCHOR) != 1:
        raise RuntimeError("fs/read_write.c include anchor not found")
    text = text.replace(
        READ_WRITE_INCLUDE_ANCHOR,
        READ_WRITE_INCLUDE_ANCHOR + READ_WRITE_INCLUDE_BLOCK + "\n",
        1,
    )
    if text.count(READ_WRITE_HELPER_ANCHOR) != 1:
        raise RuntimeError("fs/read_write.c helper anchor not found")
    text = text.replace(
        READ_WRITE_HELPER_ANCHOR,
        READ_WRITE_HELPER_BLOCK + "\n" + READ_WRITE_HELPER_ANCHOR,
        1,
    )
    for old, new, label in READ_WRITE_REPLACEMENTS:
        if text.count(old) != 1:
            raise RuntimeError("fs/read_write.c %s anchor not found" % label)
        text = text.replace(old, new, 1)
    return text, "patched"


def plan_read_write_revert(text):
    if "lineage_hide_" not in text and READ_WRITE_INCLUDE_BLOCK not in text:
        return text, "not applied"
    if not read_write_fully_patched(text):
        raise RuntimeError(
            "fs/read_write.c looks partially patched; cannot revert cleanly"
        )
    for original, patched, label in reversed(READ_WRITE_REPLACEMENTS):
        if text.count(patched) != 1:
            raise RuntimeError("fs/read_write.c %s hunk is ambiguous" % label)
        text = text.replace(patched, original, 1)
    helper_anchor = READ_WRITE_HELPER_BLOCK + "\n" + READ_WRITE_HELPER_ANCHOR
    if helper_anchor not in text:
        raise RuntimeError("fs/read_write.c helper block changed; cannot revert cleanly")
    text = text.replace(helper_anchor, READ_WRITE_HELPER_ANCHOR, 1)
    if READ_WRITE_INCLUDE_BLOCK + "\n" not in text:
        raise RuntimeError("fs/read_write.c include missing; cannot revert cleanly")
    text = text.replace(READ_WRITE_INCLUDE_BLOCK + "\n", "", 1)
    if "lineage_hide_" in text:
        raise RuntimeError("fs/read_write.c has unexpected leftovers; cannot revert cleanly")
    return text, "reverted"


def plan_fs_h_apply(text):
    original = text
    if FS_H_FIELD_BLOCK in text:
        pass
    else:
        if "lineage_name" in text and "KSU_SUSFS_LINEAGE_HIDE" in text:
            raise RuntimeError(
                "include/linux/fs.h looks partially patched; clean or revert it first"
            )
        if text.count(FS_H_ANCHOR) != 1:
            raise RuntimeError("include/linux/fs.h struct filename anchor not found")
        text = text.replace(FS_H_ANCHOR, FS_H_FIELD_BLOCK + FS_H_ANCHOR, 1)
    if FS_H_DIR_CONTEXT_BLOCK in text:
        pass
    else:
        if "lineage_allowed" in text and "KSU_SUSFS_LINEAGE_HIDE" in text:
            raise RuntimeError(
                "include/linux/fs.h dir_context looks partially patched"
            )
        if text.count(FS_H_DIR_CONTEXT_ANCHOR) != 1:
            raise RuntimeError("include/linux/fs.h dir_context anchor not found")
        text = text.replace(
            FS_H_DIR_CONTEXT_ANCHOR, FS_H_DIR_CONTEXT_BLOCK, 1
        )
    if FS_H_FILE_BLOCK in text:
        pass
    else:
        if "lineage_hide_carry" in text and "KSU_SUSFS_LINEAGE_HIDE" in text:
            raise RuntimeError(
                "include/linux/fs.h struct file looks partially patched"
            )
        if text.count(FS_H_FILE_ANCHOR) != 1:
            raise RuntimeError("include/linux/fs.h struct file anchor not found")
        text = text.replace(
            FS_H_FILE_ANCHOR, FS_H_FILE_BLOCK + FS_H_FILE_ANCHOR, 1
        )
    return text, "already applied" if text == original else "patched"


def plan_fs_h_revert(text):
    original = text
    if FS_H_FIELD_BLOCK in text:
        text = text.replace(FS_H_FIELD_BLOCK, "", 1)
    if FS_H_DIR_CONTEXT_BLOCK in text:
        text = text.replace(FS_H_DIR_CONTEXT_BLOCK, FS_H_DIR_CONTEXT_ANCHOR, 1)
    if FS_H_FILE_BLOCK in text:
        text = text.replace(FS_H_FILE_BLOCK, "", 1)
    if text == original:
        if ("lineage_name" in text or "lineage_allowed" in text or
                "lineage_hide_carry" in text) and "KSU_SUSFS_LINEAGE_HIDE" in text:
            raise RuntimeError(
                "include/linux/fs.h looks partially patched; cannot revert cleanly"
            )
        return text, "not applied"
    if ("lineage_name" in text or "lineage_allowed" in text or
            "lineage_hide_carry" in text) and "KSU_SUSFS_LINEAGE_HIDE" in text:
        raise RuntimeError("include/linux/fs.h has unexpected leftovers")
    return text, "reverted"


NAMEI_REPLACEMENTS = (
    (NAMEI_LOOP_DECL_ORIGINAL, NAMEI_LOOP_DECL_PATCHED, "loop declaration"),
    (NAMEI_HASH_ORIGINAL, NAMEI_HASH_PATCHED, "hash_name"),
    (NAMEI_DHASH_QSTR_ORIGINAL, NAMEI_DHASH_QSTR_PATCHED, "d_hash qstr"),
    (NAMEI_DHASH_NAME_ORIGINAL, NAMEI_DHASH_NAME_PATCHED, "d_hash name"),
    (NAMEI_LAST_NAME_ORIGINAL, NAMEI_LAST_NAME_PATCHED, "nd->last.name"),
    (NAMEI_STEP_INTO_ORIGINAL, NAMEI_STEP_INTO_PATCHED, "step_into hidden check"),
    (NAMEI_CREATE_ORIGINAL, NAMEI_CREATE_PATCHED, "filename_create hidden check"),
    (NAMEI_LOOKUP_OPEN_ORIGINAL, NAMEI_LOOKUP_OPEN_PATCHED, "lookup_open hidden check"),
    (NAMEI_DO_LAST_ORIGINAL, NAMEI_DO_LAST_PATCHED, "do_last hidden check"),
    (NAMEI_RMDIR_ORIGINAL, NAMEI_RMDIR_PATCHED, "do_rmdir hidden check"),
    (NAMEI_UNLINK_ORIGINAL, NAMEI_UNLINK_PATCHED, "do_unlinkat hidden check"),
    (NAMEI_RENAME_OLD_ORIGINAL, NAMEI_RENAME_OLD_PATCHED, "rename source hidden check"),
    (NAMEI_RENAME_NEW_ORIGINAL, NAMEI_RENAME_NEW_PATCHED, "rename target hidden check"),
)


def namei_fully_patched(text):
    return (
        NAMEI_INCLUDE_BLOCK in text
        and NAMEI_HELPER_BLOCK in text
        and all(patched in text for _, patched, _ in NAMEI_REPLACEMENTS)
    )


SUSFS_INCLUDE_BLOCK = (
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "#include <linux/lineage_hide.h>\n"
    "#endif"
)
SUSFS_INCLUDE_ANCHOR = "#include <linux/susfs.h>\n"
SUSFS_REVERSE_OLD = (
    "\tstrscpy(new_entry_redirected->info.redirected_pathname, "
    "info.target_pathname, SUSFS_MAX_LEN_PATHNAME - 1);\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\tlineage_hide_scrub_bytes(new_entry_redirected->info.redirected_pathname,\n"
    "\t\t\t\t strlen(new_entry_redirected->info.redirected_pathname));\n"
    "#endif\n"
)
SUSFS_REVERSE_BASE = (
    "\tstrscpy(new_entry_redirected->info.redirected_pathname, "
    "info.target_pathname, SUSFS_MAX_LEN_PATHNAME - 1);\n"
)
SUSFS_PROC_READLINK_ORIGINAL = (
    "\t\t\tstrscpy(tmp_buf, entry->info.redirected_pathname,\n"
    "\t\t\t\t\tmin_t(size_t, buflen, SUSFS_MAX_LEN_PATHNAME));\n"
)
SUSFS_PROC_READLINK_PATCHED = (
    SUSFS_PROC_READLINK_ORIGINAL
    + "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    + "\t\t\tlineage_hide_scrub_procfs(tmp_buf);\n"
    + "#endif\n"
)
SUSFS_VFS_READLINK_ORIGINAL = (
    "\t\t\tlen = readlink_copy(buffer, buflen, entry->info.redirected_pathname);\n"
)
SUSFS_VFS_READLINK_PATCHED = (
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\t\t\t{\n"
    "\t\t\t\tchar lineage_target[SUSFS_MAX_LEN_PATHNAME];\n"
    "\n"
    "\t\t\t\tstrscpy(lineage_target, entry->info.redirected_pathname,\n"
    "\t\t\t\t\tsizeof(lineage_target));\n"
    "\t\t\t\tlineage_hide_scrub_procfs(lineage_target);\n"
    "\t\t\t\tlen = readlink_copy(buffer, buflen, lineage_target);\n"
    "\t\t\t}\n"
    "#else\n"
    "\t\t\tlen = readlink_copy(buffer, buflen, entry->info.redirected_pathname);\n"
    "#endif\n"
)
TASK_MMU_INCLUDE_BLOCK = (
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "#include <linux/lineage_hide.h>\n"
    "#endif"
)
TASK_MMU_INCLUDE_ANCHOR = '#include "internal.h"\n'
TASK_MMU_SPOOF_ORIGINAL = (
    "\t\t\t\tif (spoofed_redirected_name)\n"
    "\t\t\t\t\tseq_puts(m, spoofed_redirected_name);\n"
)
TASK_MMU_SPOOF_PATCHED = (
    "\t\t\t\tif (spoofed_redirected_name) {\n"
    "#ifdef CONFIG_KSU_SUSFS_LINEAGE_HIDE\n"
    "\t\t\t\t\tif (lineage_hide_active()) {\n"
    "\t\t\t\t\t\tchar lineage_target[256];\n"
    "\n"
    "\t\t\t\t\t\tstrscpy(lineage_target, spoofed_redirected_name,\n"
    "\t\t\t\t\t\t\tsizeof(lineage_target));\n"
    "\t\t\t\t\t\tlineage_hide_scrub_procfs(lineage_target);\n"
    "\t\t\t\t\t\tseq_puts(m, lineage_target);\n"
    "\t\t\t\t\t} else\n"
    "#endif\n"
    "\t\t\t\t\t\tseq_puts(m, spoofed_redirected_name);\n"
    "\t\t\t\t}\n"
)


def plan_susfs_apply(text):
    has_new = (
        SUSFS_PROC_READLINK_PATCHED in text
        and SUSFS_VFS_READLINK_PATCHED in text
        and SUSFS_INCLUDE_BLOCK in text
    )
    if has_new and SUSFS_REVERSE_OLD not in text:
        return text, "already applied"
    if SUSFS_REVERSE_OLD in text:
        text = text.replace(SUSFS_REVERSE_OLD, SUSFS_REVERSE_BASE, 1)
    if text.count(SUSFS_INCLUDE_ANCHOR) != 1:
        raise RuntimeError("fs/susfs.c SUSFS include anchor mismatch")
    if SUSFS_INCLUDE_BLOCK not in text:
        text = text.replace(
            SUSFS_INCLUDE_ANCHOR,
            SUSFS_INCLUDE_ANCHOR + SUSFS_INCLUDE_BLOCK + "\n",
            1,
        )
    if SUSFS_PROC_READLINK_PATCHED not in text:
        if text.count(SUSFS_PROC_READLINK_ORIGINAL) != 1:
            raise RuntimeError("fs/susfs.c proc readlink anchor mismatch")
        text = text.replace(SUSFS_PROC_READLINK_ORIGINAL, SUSFS_PROC_READLINK_PATCHED, 1)
    if SUSFS_VFS_READLINK_PATCHED not in text:
        if text.count(SUSFS_VFS_READLINK_ORIGINAL) != 1:
            raise RuntimeError("fs/susfs.c vfs readlink anchor mismatch")
        text = text.replace(SUSFS_VFS_READLINK_ORIGINAL, SUSFS_VFS_READLINK_PATCHED, 1)
    if SUSFS_PROC_READLINK_PATCHED not in text or SUSFS_VFS_READLINK_PATCHED not in text:
        raise RuntimeError("fs/susfs.c patching incomplete")
    return text, "patched"


def plan_susfs_revert(text):
    if (
        SUSFS_PROC_READLINK_PATCHED not in text
        and SUSFS_VFS_READLINK_PATCHED not in text
        and SUSFS_INCLUDE_BLOCK not in text
        and SUSFS_REVERSE_OLD not in text
    ):
        return text, "not applied"
    if SUSFS_REVERSE_OLD in text:
        text = text.replace(SUSFS_REVERSE_OLD, SUSFS_REVERSE_BASE, 1)
    if SUSFS_PROC_READLINK_PATCHED in text:
        text = text.replace(SUSFS_PROC_READLINK_PATCHED, SUSFS_PROC_READLINK_ORIGINAL, 1)
    if SUSFS_VFS_READLINK_PATCHED in text:
        text = text.replace(SUSFS_VFS_READLINK_PATCHED, SUSFS_VFS_READLINK_ORIGINAL, 1)
    if SUSFS_INCLUDE_BLOCK in text:
        text = text.replace(SUSFS_INCLUDE_BLOCK + "\n", "", 1)
    return text, "reverted"


def plan_task_mmu_apply(text):
    if TASK_MMU_SPOOF_PATCHED in text and TASK_MMU_INCLUDE_BLOCK in text:
        return text, "already applied"
    if TASK_MMU_SPOOF_PATCHED in text or TASK_MMU_INCLUDE_BLOCK in text or "lineage_hide_" in text:
        raise RuntimeError("fs/proc/task_mmu.c looks partially patched; clean or revert it first")
    if text.count(TASK_MMU_INCLUDE_ANCHOR) != 1:
        raise RuntimeError("fs/proc/task_mmu.c include anchor mismatch")
    if text.count(TASK_MMU_SPOOF_ORIGINAL) != 1:
        raise RuntimeError("fs/proc/task_mmu.c open_redirect spoof anchor mismatch")
    text = text.replace(
        TASK_MMU_INCLUDE_ANCHOR,
        TASK_MMU_INCLUDE_ANCHOR + TASK_MMU_INCLUDE_BLOCK + "\n",
        1,
    )
    text = text.replace(TASK_MMU_SPOOF_ORIGINAL, TASK_MMU_SPOOF_PATCHED, 1)
    return text, "patched"


def plan_task_mmu_revert(text):
    if TASK_MMU_SPOOF_PATCHED not in text and TASK_MMU_INCLUDE_BLOCK not in text:
        return text, "not applied"
    if TASK_MMU_SPOOF_PATCHED not in text or TASK_MMU_INCLUDE_BLOCK not in text:
        raise RuntimeError("fs/proc/task_mmu.c has partial lineage_hide patch; cannot revert cleanly")
    text = text.replace(TASK_MMU_SPOOF_PATCHED, TASK_MMU_SPOOF_ORIGINAL, 1)
    text = text.replace(TASK_MMU_INCLUDE_BLOCK + "\n", "", 1)
    return text, "reverted"


def plan_namei_apply(text):
    if "lineage_hide_" in text or NAMEI_INCLUDE_BLOCK in text:
        if namei_fully_patched(text):
            return text, "already applied"
        raise RuntimeError(
            "fs/namei.c looks partially patched; clean or revert it first"
        )

    anchor_inc = '#include "mount.h"\n'
    if text.count(anchor_inc) != 1:
        raise RuntimeError("fs/namei.c include anchor not found")
    text = text.replace(anchor_inc, anchor_inc + NAMEI_INCLUDE_BLOCK + "\n", 1)

    if text.count(NAMEI_LINK_ANCHOR) != 1:
        raise RuntimeError("fs/namei.c link_path_walk definition not found")
    text = text.replace(
        NAMEI_LINK_ANCHOR, NAMEI_HELPER_BLOCK + "\n" + NAMEI_LINK_ANCHOR, 1
    )

    for old, new, label in NAMEI_REPLACEMENTS:
        if text.count(old) != 1:
            raise RuntimeError("fs/namei.c %s anchor not found" % label)
        text = text.replace(old, new, 1)
    return text, "patched"


def plan_namei_revert(text):
    if "lineage_hide_" not in text and NAMEI_INCLUDE_BLOCK not in text:
        return text, "not applied"
    if not namei_fully_patched(text):
        raise RuntimeError(
            "fs/namei.c looks partially patched; cannot revert cleanly"
        )

    for original, patched, label in reversed(NAMEI_REPLACEMENTS):
        if text.count(patched) != 1:
            raise RuntimeError("fs/namei.c %s hunk is ambiguous" % label)
        text = text.replace(patched, original, 1)

    helper_anchor = NAMEI_HELPER_BLOCK + "\n" + NAMEI_LINK_ANCHOR
    if helper_anchor not in text:
        raise RuntimeError("fs/namei.c helper block changed; cannot revert cleanly")
    text = text.replace(helper_anchor, NAMEI_LINK_ANCHOR, 1)

    if NAMEI_INCLUDE_BLOCK + "\n" not in text:
        raise RuntimeError("fs/namei.c include missing; cannot revert cleanly")
    text = text.replace(NAMEI_INCLUDE_BLOCK + "\n", "", 1)
    if "lineage_hide_" in text:
        raise RuntimeError("fs/namei.c has unexpected leftovers; cannot revert cleanly")
    return text, "reverted"


def plan_dpath_apply(text):
    if DPATH_INCLUDE_BLOCK in text or "lineage_hide_" in text:
        if (
            DPATH_INCLUDE_BLOCK in text
            and DPATH_DNAME_PATCHED in text
            and DPATH_RETURN_PATCHED in text
            and DPATH_GETCWD_PATCHED in text
        ):
            return text, "already applied"
        raise RuntimeError(
            "fs/d_path.c looks partially patched; clean or revert it first"
        )
    anchor = "#include <linux/uaccess.h>\n"
    if text.count(anchor) != 1:
        raise RuntimeError("fs/d_path.c include anchor not found")
    text = text.replace(anchor, anchor + DPATH_INCLUDE_BLOCK + "\n", 1)

    replacements = (
        (DPATH_DNAME_ORIGINAL, DPATH_DNAME_PATCHED, "d_path d_dname"),
        (DPATH_RETURN_ORIGINAL, DPATH_RETURN_PATCHED, "d_path return"),
        (DPATH_GETCWD_ORIGINAL, DPATH_GETCWD_PATCHED, "getcwd"),
    )
    for old, new, label in replacements:
        if text.count(old) != 1:
            raise RuntimeError("fs/d_path.c %s anchor not found" % label)
        text = text.replace(old, new, 1)
    return text, "patched"


def plan_dpath_revert(text):
    if (
        DPATH_INCLUDE_BLOCK not in text
        and "lineage_hide_" not in text
        and DPATH_DNAME_PATCHED not in text
        and DPATH_RETURN_PATCHED not in text
        and DPATH_GETCWD_PATCHED not in text
    ):
        return text, "not applied"
    if not (
        DPATH_INCLUDE_BLOCK in text
        and DPATH_DNAME_PATCHED in text
        and DPATH_RETURN_PATCHED in text
        and DPATH_GETCWD_PATCHED in text
    ):
        raise RuntimeError(
            "fs/d_path.c looks partially patched; cannot revert cleanly"
        )
    text = text.replace(DPATH_DNAME_PATCHED, DPATH_DNAME_ORIGINAL, 1)
    text = text.replace(DPATH_RETURN_PATCHED, DPATH_RETURN_ORIGINAL, 1)
    text = text.replace(DPATH_GETCWD_PATCHED, DPATH_GETCWD_ORIGINAL, 1)
    if DPATH_INCLUDE_BLOCK + "\n" not in text:
        raise RuntimeError("fs/d_path.c include missing; cannot revert cleanly")
    text = text.replace(DPATH_INCLUDE_BLOCK + "\n", "", 1)
    if "lineage_hide_" in text:
        raise RuntimeError("fs/d_path.c has unexpected leftovers; cannot revert cleanly")
    return text, "reverted"


def plan_setlocalversion_apply(text):
    original = text
    git_done = replace_git_line(text, suppressed_dirty_line, suppressed_dirty_line) is not None
    if not git_done:
        for old in (dirty_line, guarded_dirty_line, legacy_dirty_line):
            updated = replace_git_line(text, old, suppressed_dirty_line)
            if updated is not None:
                text = updated
                git_done = True
                break
    if not git_done:
        raise RuntimeError(
            "scripts/setlocalversion has no dirty-suffix marker; this kernel layout is not supported"
        )
    # Linux 5.15 and later have no part for Mercurial.
    if SETLOCAL_HG_SUPPRESSED not in text:
        for old in (SETLOCAL_HG_PATCHED, SETLOCAL_HG_PATCHED_LEGACY, SETLOCAL_HG_ORIGINAL):
            if old in text:
                text = text.replace(old, SETLOCAL_HG_SUPPRESSED, 1)
                break
    return text, "already applied" if text == original else "patched"


def plan_setlocalversion_revert(text):
    original = text
    for old in (suppressed_dirty_line, guarded_dirty_line, legacy_dirty_line):
        updated = replace_git_line(text, old, dirty_line)
        if updated is not None:
            text = updated
            break
    for old in (SETLOCAL_HG_SUPPRESSED, SETLOCAL_HG_PATCHED, SETLOCAL_HG_PATCHED_LEGACY):
        if old in text:
            text = text.replace(old, SETLOCAL_HG_ORIGINAL, 1)
            break
    return text, "not applied" if text == original else "reverted"


KBUILD_DIRTY_RE = re.compile(
    r"^([ \t]*KSU_COMMIT_SHA[ \t]*:=[ \t]*)\$\(KSU_COMMIT_SHA\)-dirty([ \t]*)$"
)
KBUILD_NOOP_RE = re.compile(
    r"^([ \t]*KSU_COMMIT_SHA[ \t]*:=[ \t]*)\$\(KSU_COMMIT_SHA\)([ \t]*)$"
)
KBUILD_MARKER = "# lineage_hide: KSU_COMMIT_SHA dirty suffix suppressed"


def split_eol(line):
    if line.endswith("\r\n"):
        return line[:-2], "\r\n"
    if line.endswith("\n"):
        return line[:-1], "\n"
    return line, ""


def plan_kbuild_apply(text):
    lines = text.splitlines(keepends=True)
    marker_idx = next(
        (i for i, line in enumerate(lines) if line.strip() == KBUILD_MARKER), None
    )
    dirty_idx = None
    for i, line in enumerate(lines):
        content, _ = split_eol(line)
        if KBUILD_DIRTY_RE.match(content):
            dirty_idx = i
            break
    if dirty_idx is None:
        # Only some variants add "-dirty" to their version.
        if marker_idx is not None or "-dirty" not in text:
            return text, "already applied"
        raise RuntimeError("cannot find KSU_COMMIT_SHA dirty block in kernel/Kbuild")
    if dirty_idx > 0 and lines[dirty_idx - 1].strip() == "ifndef CONFIG_KSU_SELINUX_HIDE_EXPAND":
        if dirty_idx + 1 >= len(lines) or lines[dirty_idx + 1].strip() != "endif":
            raise RuntimeError("unexpected Kbuild layout around KSU_COMMIT_SHA dirty block")
        del lines[dirty_idx + 1]
        del lines[dirty_idx - 1]
        dirty_idx -= 1
    elif dirty_idx > 0 and lines[dirty_idx - 1].lstrip().startswith("ifneq "):
        if dirty_idx + 1 >= len(lines) or lines[dirty_idx + 1].strip() != "endif":
            raise RuntimeError("unexpected Kbuild layout around KSU_COMMIT_SHA dirty block")
    else:
        raise RuntimeError("unexpected Kbuild layout around KSU_COMMIT_SHA dirty block")
    content, eol = split_eol(lines[dirty_idx])
    match = KBUILD_DIRTY_RE.match(content)
    if not match:
        raise RuntimeError("cannot find KSU_COMMIT_SHA dirty block in kernel/Kbuild")
    marker_line = KBUILD_MARKER + eol
    noop_line = match.group(1) + "$(KSU_COMMIT_SHA)" + match.group(2) + eol
    lines[dirty_idx:dirty_idx + 1] = [marker_line, noop_line]
    return "".join(lines), "patched"


def plan_kbuild_revert(text):
    lines = text.splitlines(keepends=True)
    # Revert the old config-guarded form as well.
    for i, line in enumerate(lines):
        if line.strip() != "ifndef CONFIG_KSU_SELINUX_HIDE_EXPAND":
            continue
        if (i + 3 < len(lines) and
                KBUILD_DIRTY_RE.match(split_eol(lines[i + 1])[0]) and
                lines[i + 2].strip() == "endif" and lines[i + 3].strip() == "endif"):
            del lines[i + 3]
            del lines[i]
            return "".join(lines), "reverted"
        raise RuntimeError("Kbuild has an unexpected CONFIG_KSU_SELINUX_HIDE_EXPAND block")
    for i, line in enumerate(lines):
        if line.strip() != KBUILD_MARKER:
            continue
        if i + 1 >= len(lines):
            raise RuntimeError("Kbuild has an unexpected KSU_COMMIT_SHA marker block")
        content, _ = split_eol(lines[i + 1])
        match = KBUILD_NOOP_RE.match(content)
        if not match:
            raise RuntimeError("Kbuild has an unexpected KSU_COMMIT_SHA marker block")
        _, eol = split_eol(lines[i + 1])
        restored = match.group(1) + "$(KSU_COMMIT_SHA)-dirty" + match.group(2) + eol
        lines[i:i + 2] = [restored]
        return "".join(lines), "reverted"
    return text, "not applied"


def header_state():
    if not os.path.exists(HEADER):
        return "missing"
    return "current" if read(HEADER) == HEADER_TEXT else "different"


results = []
try:
    for path in (BASE, SEQ, READDIR, NAMEI, DPATH, READ_WRITE, SUSFS, TASK_MMU, FS_H, SETLOCALVERSION, KCONFIG, KSU_KBUILD):
        if not os.path.isfile(path):
            raise RuntimeError("%s is missing" % os.path.relpath(path, KDIR))
    base_text = read(BASE)
    seq_text = read(SEQ)
    readdir_text = read(READDIR)
    namei_text = read(NAMEI)
    dpath_text = read(DPATH)
    read_write_text = read(READ_WRITE)
    susfs_text = read(SUSFS)
    task_mmu_text = read(TASK_MMU)
    fs_h_text = read(FS_H)
    setlocalversion_text = read(SETLOCALVERSION)
    kconfig_text = read(KCONFIG)
    kbuild_text = read(KSU_KBUILD)

    if MODE == "apply":
        new_base, status_base = plan_base_apply(base_text)
        new_seq, status_seq = plan_seq_apply(seq_text)
        new_readdir, status_readdir = plan_readdir_apply(readdir_text)
        new_namei, status_namei = plan_namei_apply(namei_text)
        new_dpath, status_dpath = plan_dpath_apply(dpath_text)
        new_read_write, status_read_write = plan_read_write_apply(read_write_text)
        new_susfs, status_susfs = plan_susfs_apply(susfs_text)
        new_task_mmu, status_task_mmu = plan_task_mmu_apply(task_mmu_text)
        new_fs_h, status_fs_h = plan_fs_h_apply(fs_h_text)
        new_setlocalversion, status_setlocalversion = plan_setlocalversion_apply(
            setlocalversion_text
        )
        new_kconfig, status_kconfig = plan_kconfig_apply(kconfig_text)
        new_kbuild, status_kbuild = plan_kbuild_apply(kbuild_text)
        status_header = header_state()
        statuses = (
            status_base,
            status_seq,
            status_readdir,
            status_namei,
            status_dpath,
            status_read_write,
            status_susfs,
            status_task_mmu,
            status_fs_h,
            status_setlocalversion,
            status_kconfig,
            status_kbuild,
        )
        if all(status == "already applied" for status in statuses) and status_header == "current":
            print("already applied; nothing to do")
            sys.exit(0)
        if status_base == "patched":
            write(BASE, new_base)
        if status_seq == "patched":
            write(SEQ, new_seq)
        if status_readdir == "patched":
            write(READDIR, new_readdir)
        if status_namei == "patched":
            write(NAMEI, new_namei)
        if status_dpath == "patched":
            write(DPATH, new_dpath)
        if status_read_write == "patched":
            write(READ_WRITE, new_read_write)
        if status_susfs == "patched":
            write(SUSFS, new_susfs)
        if status_task_mmu == "patched":
            write(TASK_MMU, new_task_mmu)
        if status_fs_h == "patched":
            write(FS_H, new_fs_h)
        if status_setlocalversion == "patched":
            write(SETLOCALVERSION, new_setlocalversion)
        if status_kconfig == "patched":
            write(KCONFIG, new_kconfig)
        if status_kbuild == "patched":
            write(KSU_KBUILD, new_kbuild)
        if status_header != "current":
            write(HEADER, HEADER_TEXT)
            status_header = "written"
        results = [
            ("fs/proc/base.c", status_base),
            ("fs/seq_file.c", status_seq),
            ("fs/readdir.c", status_readdir),
            ("fs/namei.c", status_namei),
            ("fs/d_path.c", status_dpath),
            ("fs/read_write.c", status_read_write),
            ("fs/susfs.c", status_susfs),
            ("fs/proc/task_mmu.c", status_task_mmu),
            ("include/linux/fs.h", status_fs_h),
            ("scripts/setlocalversion", status_setlocalversion),
            ("KernelSU/kernel/Kconfig", status_kconfig),
            ("KernelSU/kernel/Kbuild", status_kbuild),
            ("include/linux/lineage_hide.h", status_header),
        ]
    elif MODE == "revert":
        new_base, status_base = plan_base_revert(base_text)
        new_seq, status_seq = plan_seq_revert(seq_text)
        new_readdir, status_readdir = plan_readdir_revert(readdir_text)
        new_namei, status_namei = plan_namei_revert(namei_text)
        new_dpath, status_dpath = plan_dpath_revert(dpath_text)
        new_read_write, status_read_write = plan_read_write_revert(read_write_text)
        new_susfs, status_susfs = plan_susfs_revert(susfs_text)
        new_task_mmu, status_task_mmu = plan_task_mmu_revert(task_mmu_text)
        new_fs_h, status_fs_h = plan_fs_h_revert(fs_h_text)
        new_setlocalversion, status_setlocalversion = plan_setlocalversion_revert(
            setlocalversion_text
        )
        new_kconfig, status_kconfig = plan_kconfig_revert(kconfig_text)
        new_kbuild, status_kbuild = plan_kbuild_revert(kbuild_text)
        status_header = header_state()
        statuses = (
            status_base,
            status_seq,
            status_readdir,
            status_namei,
            status_dpath,
            status_read_write,
            status_susfs,
            status_task_mmu,
            status_fs_h,
            status_setlocalversion,
            status_kconfig,
            status_kbuild,
        )
        if all(status == "not applied" for status in statuses) and status_header == "missing":
            print("not applied; nothing to do")
            sys.exit(0)
        if status_base == "reverted":
            write(BASE, new_base)
        if status_seq == "reverted":
            write(SEQ, new_seq)
        if status_readdir == "reverted":
            write(READDIR, new_readdir)
        if status_namei == "reverted":
            write(NAMEI, new_namei)
        if status_dpath == "reverted":
            write(DPATH, new_dpath)
        if status_read_write == "reverted":
            write(READ_WRITE, new_read_write)
        if status_susfs == "reverted":
            write(SUSFS, new_susfs)
        if status_task_mmu == "reverted":
            write(TASK_MMU, new_task_mmu)
        if status_fs_h == "reverted":
            write(FS_H, new_fs_h)
        if status_setlocalversion == "reverted":
            write(SETLOCALVERSION, new_setlocalversion)
        if status_kconfig == "reverted":
            write(KCONFIG, new_kconfig)
        if status_kbuild == "reverted":
            write(KSU_KBUILD, new_kbuild)
        if status_header != "missing":
            os.remove(HEADER)
        results = [
            ("fs/proc/base.c", status_base),
            ("fs/seq_file.c", status_seq),
            ("fs/readdir.c", status_readdir),
            ("fs/namei.c", status_namei),
            ("fs/d_path.c", status_dpath),
            ("fs/read_write.c", status_read_write),
            ("fs/susfs.c", status_susfs),
            ("fs/proc/task_mmu.c", status_task_mmu),
            ("include/linux/fs.h", status_fs_h),
            ("scripts/setlocalversion", status_setlocalversion),
            ("KernelSU/kernel/Kconfig", status_kconfig),
            ("KernelSU/kernel/Kbuild", status_kbuild),
            ("include/linux/lineage_hide.h", "removed" if status_header != "missing" else "missing"),
        ]
    elif MODE == "check":
        _, status_base = plan_base_apply(base_text)
        _, status_seq = plan_seq_apply(seq_text)
        _, status_readdir = plan_readdir_apply(readdir_text)
        _, status_namei = plan_namei_apply(namei_text)
        _, status_dpath = plan_dpath_apply(dpath_text)
        _, status_read_write = plan_read_write_apply(read_write_text)
        _, status_susfs = plan_susfs_apply(susfs_text)
        _, status_task_mmu = plan_task_mmu_apply(task_mmu_text)
        _, status_fs_h = plan_fs_h_apply(fs_h_text)
        _, status_setlocalversion = plan_setlocalversion_apply(setlocalversion_text)
        _, status_kconfig = plan_kconfig_apply(kconfig_text)
        _, status_kbuild = plan_kbuild_apply(kbuild_text)
        status_header = header_state()
        results = [
            ("fs/proc/base.c", status_base),
            ("fs/seq_file.c", status_seq),
            ("fs/readdir.c", status_readdir),
            ("fs/namei.c", status_namei),
            ("fs/d_path.c", status_dpath),
            ("fs/read_write.c", status_read_write),
            ("fs/susfs.c", status_susfs),
            ("fs/proc/task_mmu.c", status_task_mmu),
            ("include/linux/fs.h", status_fs_h),
            ("scripts/setlocalversion", status_setlocalversion),
            ("KernelSU/kernel/Kconfig", status_kconfig),
            ("KernelSU/kernel/Kbuild", status_kbuild),
            ("include/linux/lineage_hide.h", status_header),
        ]
        print("check %s" % KDIR)
        for name, status in results:
            print("  %-34s %s" % (name, status))
        if (
            all(status == "already applied" for _, status in results[:-1])
            and results[-1][1] == "current"
        ):
            print("result: fully applied")
            sys.exit(0)
        print("result: not fully applied")
        sys.exit(1)
    else:
        raise RuntimeError("unknown mode %s" % MODE)
except RuntimeError as exc:
    print("error: %s" % exc, file=sys.stderr)
    sys.exit(1)

print("%s %s" % (MODE, KDIR))
for name, status in results:
    print("  %-34s %s" % (name, status))
if MODE == "apply":
    print("rebuild the kernel and flash it; the lineage_hide module needs no change")
PY
