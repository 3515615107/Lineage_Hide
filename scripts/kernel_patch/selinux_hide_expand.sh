#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0
#
# selinux_hide_expand.sh - block privileged SELinux context probes from
# application UIDs in KernelSU's selinux_hide feature.
#
# The patch adds guards that make the backup-policy fallback refuse to answer
# for privileged domains, so an app (uid >= 10000) cannot deduce the hidden
# SELinux state through /sys/fs/selinux, /proc/self/attr/current, or the
# App Zygote NETLINK_SELINUX socket security.selinux setxattr path:
#   - my_write_context(): reject blocked privileged contexts
#   - my_write_access():  reject "u:r:shell:s0" + "u:r:su:s0",
#                         "u:r:fsck_untrusted:s0", and blocked contexts
#   - ksu_handle_selinux_setprocattr(): reject blocked contexts
#   - ksu_handle_selinux_inode_setxattr(): reject blocked contexts before
#     context conversion (covers the socket setxattr probe added by
#     DuckDetector commit 51972c08354ef977e0f5423a97ebeafa441be58c)
#
# Blocked contexts: ksu/ksu_file, magisk/magisk_file, lsposed_file,
# droidspacesd, msd_app/msd_daemon, xposed_data/xposed_file, adbroot,
# zygisk_file, yukizygisk_file, kp.
#
# The feature is controlled by CONFIG_KSU_SELINUX_HIDE_EXPAND, added
# under the "KernelSU" menu in KernelSU/kernel/Kconfig (depends on
# KSU, default y).  It is a KernelSU selinux_hide feature and does not
# depend on SUSFS.
#
# It also keeps the KSU commit SHA free of the "-dirty" suffix when the option
# is enabled.
#
# Usage:
#   selinux_hide_expand.sh [--check|--revert] <tree>
#
# <tree> is either the kernel source root (KernelSU is cloned at
# <tree>/KernelSU and symlinked as drivers/kernelsu) or the KernelSU repo
# root itself.
set -euo pipefail

usage() {
    cat <<'EOF'
Usage: selinux_hide_expand.sh [--check|--revert] <tree>

  (no option)  apply the SELinux context guards and Kconfig switch
  --check      report whether the guards are fully in place; no changes
  --revert     remove the guards and Kconfig switch again

<tree> is the kernel source root (contains KernelSU/) or the KernelSU repo
root (contains kernel/Kbuild).

Examples:
  scripts/kernel_patch/selinux_hide_expand.sh /path/to/kernel
  scripts/kernel_patch/selinux_hide_expand.sh --check /path/to/kernel/KernelSU
  scripts/kernel_patch/selinux_hide_expand.sh --revert /path/to/kernel

Rebuild and flash the kernel after applying.  A backup of each edited file is
written next to it as *.selinux_hide.bak.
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
                echo "error: only one tree may be given" >&2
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
if [ ! -d "$KDIR" ]; then
    echo "error: '$KDIR' is not a directory" >&2
    exit 1
fi
if ! command -v patch >/dev/null 2>&1; then
    echo "error: patch is required to apply the changes" >&2
    exit 1
fi
if ! command -v python3 >/dev/null 2>&1; then
    echo "error: python3 is required to update KernelSU/kernel/Kconfig" >&2
    exit 1
fi

KDIR=$(cd "$KDIR" && pwd -P)
KSU_ROOT=
for candidate in "$KDIR" "$KDIR/KernelSU"; do
    if [ -f "$candidate/kernel/Kbuild" ] &&
       [ -f "$candidate/kernel/feature/selinux_hide/selinux_hide_auto.c" ]; then
        KSU_ROOT=$candidate
        break
    fi
done
if [ -z "$KSU_ROOT" ] && [ -e "$KDIR/drivers/kernelsu" ]; then
    # drivers/kernelsu -> KernelSU/kernel
    candidate=$(dirname "$(realpath "$KDIR/drivers/kernelsu")")
    if [ -f "$candidate/kernel/Kbuild" ] &&
       [ -f "$candidate/kernel/feature/selinux_hide/selinux_hide_auto.c" ]; then
        KSU_ROOT=$candidate
    fi
fi
if [ -z "$KSU_ROOT" ]; then
    echo "error: KernelSU tree not found under '$KDIR'" >&2
    echo "       expected kernel/feature/selinux_hide/selinux_hide_auto.c" >&2
    exit 1
fi

PATCH_FILE=$(mktemp "${TMPDIR:-/tmp}/selinux_hide_patch.XXXXXX")
trap 'rm -f "$PATCH_FILE"' EXIT

cat > "$PATCH_FILE" <<'EOF'
diff --git a/kernel/Kbuild b/kernel/Kbuild
index b637cd8e..4a954aac 100644
--- a/kernel/Kbuild
+++ b/kernel/Kbuild
@@ -82,8 +82,10 @@ KSU_VERSION := $(shell expr 30000 + $(KSU_LOCAL_VERSION) + 700)
 KSU_TAG_NAME    := $(shell cd $(KSU_SRC); $(GIT_BIN) describe --abbrev=0 --tags 2>/dev/null || echo "v4.1.0")
 KSU_COMMIT_SHA  := $(shell cd $(KSU_SRC); $(GIT_BIN) rev-parse --short=8 HEAD 2>/dev/null || echo "unknown")
 ifneq ($(shell cd $(KSU_SRC); $(GIT_BIN) diff-index --quiet HEAD; echo $$?),0)
+ifndef CONFIG_KSU_SELINUX_HIDE_EXPAND
 KSU_COMMIT_SHA  := $(KSU_COMMIT_SHA)-dirty
 endif
+endif
 KSU_BRANCH_NAME := $(shell cd $(KSU_SRC); $(GIT_BIN) branch --show-current 2>/dev/null || echo "unknown")
 
 # call subst to process placeholders
diff --git a/kernel/feature/selinux_hide/selinux_hide_auto.c b/kernel/feature/selinux_hide/selinux_hide_auto.c
index a37b1d0c..bd2f9903 100644
--- a/kernel/feature/selinux_hide/selinux_hide_auto.c
+++ b/kernel/feature/selinux_hide/selinux_hide_auto.c
@@ -188,6 +188,59 @@ static write_op_fn orig_context_write, orig_access_write;
     #endif
 // clang-format on
 
+#ifdef CONFIG_KSU_SELINUX_HIDE_EXPAND
+static const char *const ksu_selinux_hide_blocked_contexts[] = {
+    "u:r:ksu:s0",
+    "u:object_r:ksu_file:s0",
+    "u:r:magisk:s0",
+    "u:object_r:magisk_file:s0",
+    "u:object_r:lsposed_file:s0",
+    "u:r:droidspacesd:s0",
+    "u:r:msd_app:s0",
+    "u:r:msd_daemon:s0",
+    "u:object_r:xposed_data:s0",
+    "u:r:adbroot:s0",
+    "u:object_r:xposed_file:s0",
+    "u:object_r:zygisk_file:s0",
+    "u:object_r:yukizygisk_file:s0",
+    "u:r:kp:s0",
+};
+
+static bool ksu_selinux_hide_blocked_context(const void *value, size_t size)
+{
+    const char *context = (const char *)value;
+    size_t context_len, i;
+
+    if (!context || !size)
+        return false;
+
+    context_len = strnlen(context, size);
+    for (i = 0; i < sizeof(ksu_selinux_hide_blocked_contexts) / sizeof(ksu_selinux_hide_blocked_contexts[0]); i++) {
+        const char *blocked = ksu_selinux_hide_blocked_contexts[i];
+        size_t blocked_len = strlen(blocked);
+
+        if (context_len >= blocked_len && !memcmp(context, blocked, blocked_len) &&
+            (context_len == blocked_len || context[blocked_len] == ':'))
+            return true;
+    }
+    return false;
+}
+
+static bool ksu_selinux_hide_blocked_context_text(const char *text, size_t size)
+{
+    size_t i;
+
+    if (!text || !size)
+        return false;
+
+    for (i = 0; i < sizeof(ksu_selinux_hide_blocked_contexts) / sizeof(ksu_selinux_hide_blocked_contexts[0]); i++) {
+        if (strnstr(text, ksu_selinux_hide_blocked_contexts[i], size))
+            return true;
+    }
+    return false;
+}
+#endif /* CONFIG_KSU_SELINUX_HIDE_EXPAND */
+
 static ssize_t my_write_context(struct file *file, char *buf, size_t size)
 {
     // apply to all app uids
@@ -208,6 +261,12 @@ static ssize_t my_write_context(struct file *file, char *buf, size_t size)
     if (length) {
         goto out;
     }
+#ifdef CONFIG_KSU_SELINUX_HIDE_EXPAND
+    if (ksu_selinux_hide_blocked_context_text(buf, size)) {
+        length = -EINVAL;
+        goto out;
+    }
+#endif
 
     length = security_sid_to_context_with_policy(backup_sepolicy, sid, &canon, &len);
     if (length)
@@ -217,6 +276,12 @@ static ssize_t my_write_context(struct file *file, char *buf, size_t size)
                                          NULL);
     if (length)
         goto out;
+#ifdef CONFIG_KSU_SELINUX_HIDE_EXPAND
+    if (ksu_selinux_hide_blocked_context_text(buf, size)) {
+        length = -EINVAL;
+        goto out;
+    }
+#endif
 
     length = ksu_security_sid_to_context(backup_policydb, backup_sidtab, sid, &canon, &len);
     if (length)
@@ -250,6 +315,14 @@ static ssize_t my_write_access(struct file *file, char *buf, size_t size)
     struct av_decision avd;
     ssize_t length;
 
+#ifdef CONFIG_KSU_SELINUX_HIDE_EXPAND
+    if ((strnstr(buf, "u:r:shell:s0", size) && strnstr(buf, "u:r:su:s0", size)) ||
+        strnstr(buf, "u:r:fsck_untrusted:s0", size) || ksu_selinux_hide_blocked_context_text(buf, size)) {
+        length = -EINVAL;
+        goto out;
+    }
+#endif
+
     length = ksu_avc_has_perm_compat(current_sid(), SECINITSID_SECURITY, SECCLASS_SECURITY, SECURITY__COMPUTE_AV, NULL);
     if (length)
         goto out;
@@ -381,6 +454,13 @@ int __nocfi ksu_handle_selinux_setprocattr(struct task_struct *p, char *name, vo
         if (error) {
             return error;
         }
+#ifdef CONFIG_KSU_SELINUX_HIDE_EXPAND
+        // Reject hidden privileged contexts only after the same backup-policy
+        // parse an invalid context takes, so rejection timing stays symmetric.
+        if (ksu_selinux_hide_blocked_context(str, size)) {
+            return -EINVAL;
+        }
+#endif
     }
 
     new = prepare_creds();
@@ -484,6 +564,16 @@ int __nocfi ksu_handle_selinux_inode_setxattr(struct dentry *dentry, const char
 #endif
         goto call_orig;
 
+#ifdef CONFIG_KSU_SELINUX_HIDE_EXPAND
+    // App Zygote NETLINK_SELINUX socket context probes reach this hook via
+    // setxattr("/proc/self/fd/<fd>", "security.selinux", ...). Hide privileged
+    // contexts as nonexistent before validating against the backup policy,
+    // otherwise contexts present in the original ROM policy (e.g. adbroot)
+    // still yield EACCES and disclose their existence.
+    if (ksu_selinux_hide_blocked_context(value, size))
+        return -EINVAL;
+#endif
+
     sbsec = ksu_selinux_superblock(inode->i_sb);
 #ifdef SBLABEL_MNT
     if (!(sbsec->flags & SBLABEL_MNT))
EOF

KCONFIG_FILE="$KSU_ROOT/kernel/Kconfig"
KCONFIG_SYMBOL="KSU_SELINUX_HIDE_EXPAND"
KCONFIG_BLOCK='config KSU_SELINUX_HIDE_EXPAND
    bool "Enable expanded SELinux context hiding"
    depends on KSU
    default y
    help
        Block privileged SELinux context probes from application UIDs in
        KernelSU selinux_hide, rejecting hidden privileged contexts and
        shell/su/fsck_untrusted probes in the backup-policy fallback.'

kconfig_run() {
    python3 - "$1" "$KCONFIG_FILE" "$KCONFIG_SYMBOL" "$KCONFIG_BLOCK" <<'PY'
import os
import sys

action, path, symbol, block = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4].rstrip("\n")
if not os.path.isfile(path):
    print("error: KernelSU/kernel/Kconfig is missing", file=sys.stderr)
    sys.exit(1)

with open(path, "r", encoding="utf-8") as fh:
    lines = fh.read().splitlines(keepends=True)


def entry_bounds():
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


bounds = entry_bounds()
if bounds is not None:
    entry = "".join(lines[bounds[0]:bounds[1]]).strip("\n")
    state = "present" if entry == block else "different"
else:
    state = "missing"

if action == "check":
    print(state)
    sys.exit(0)

block_lines = [line + "\n" for line in block.splitlines()]
if action == "add":
    if state == "present":
        print(state)
        sys.exit(0)
    if bounds is not None:
        old = lines[bounds[0]:bounds[1]]
        trailing = []
        while old and not old[-1].strip():
            trailing.insert(0, old.pop())
        lines[bounds[0]:bounds[1]] = block_lines + (trailing or ["\n"])
    else:
        menu_idx = None
        for i, line in enumerate(lines):
            if line.strip() == 'menu "KernelSU"':
                menu_idx = i
                break
        if menu_idx is None:
            print('error: menu "KernelSU" not found in KernelSU/kernel/Kconfig', file=sys.stderr)
            sys.exit(1)
        insert_idx = None
        for i in range(menu_idx + 1, len(lines)):
            if lines[i].strip() == "choice":
                insert_idx = i
                break
        if insert_idx is None:
            print('error: choice section not found in KernelSU menu', file=sys.stderr)
            sys.exit(1)
        insertion = block_lines + ["\n"]
        if insert_idx > 0 and lines[insert_idx - 1].strip():
            insertion = ["\n"] + insertion
        lines[insert_idx:insert_idx] = insertion
    with open(path, "w", encoding="utf-8") as fh:
        fh.write("".join(lines))
    print("present")
elif action == "remove":
    if bounds is None:
        print("missing")
        sys.exit(0)
    del lines[bounds[0]:bounds[1]]
    with open(path, "w", encoding="utf-8") as fh:
        fh.write("".join(lines))
    print("missing")
else:
    print("error: unknown kconfig action: %s" % action, file=sys.stderr)
    sys.exit(1)
PY
}

kconfig_backup() {
    if [ -f "$KCONFIG_FILE" ] && [ ! -e "$KCONFIG_FILE.selinux_hide.bak" ]; then
        cp -p "$KCONFIG_FILE" "$KCONFIG_FILE.selinux_hide.bak"
    fi
}

dry_run() {
    local direction=$1
    if [ "$direction" = reverse ]; then
        patch -R -p1 -d "$KSU_ROOT" --batch --fuzz=0 --forward --dry-run < "$PATCH_FILE" >/dev/null 2>&1
    else
        patch -p1 -d "$KSU_ROOT" --batch --fuzz=0 --forward --dry-run < "$PATCH_FILE" >/dev/null 2>&1
    fi
}

backup_opts=(-b -z .selinux_hide.bak)
if [ ! -f "$KCONFIG_FILE" ]; then
    echo "error: KernelSU/kernel/Kconfig is missing" >&2
    exit 1
fi

if [ "$MODE" = check ]; then
    if dry_run reverse; then
        patch_state=applied
    elif dry_run forward; then
        patch_state=missing
    else
        patch_state=unexpected
    fi
    kconfig_state=$(kconfig_run check)
    if [ "$patch_state" = applied ] && [ "$kconfig_state" = present ]; then
        echo "check: guards are fully applied in $KSU_ROOT"
        exit 0
    fi
    if [ "$patch_state" = missing ] && [ "$kconfig_state" = missing ]; then
        echo "check: guards are not applied in $KSU_ROOT"
        exit 1
    fi
    echo "check: patch state is $patch_state, CONFIG_$KCONFIG_SYMBOL is $kconfig_state" >&2
    echo "check: tree does not match the expected patched or unpatched state" >&2
    exit 1
fi

if [ "$MODE" = apply ]; then
    if dry_run reverse; then
        patch_state=applied
    elif dry_run forward; then
        patch_state=missing
    else
        echo "error: patch does not apply cleanly; the tree may already be partially patched" >&2
        exit 1
    fi
    kconfig_state=$(kconfig_run check)
    if [ "$patch_state" = applied ] && [ "$kconfig_state" = present ]; then
        echo "already applied; nothing to do"
        exit 0
    fi
    if [ "$patch_state" = missing ]; then
        patch -p1 -d "$KSU_ROOT" --batch --fuzz=0 --forward "${backup_opts[@]}" < "$PATCH_FILE"
    fi
    if [ "$kconfig_state" != present ]; then
        kconfig_backup
        kconfig_run add >/dev/null
    fi
    echo "applied; rebuild the kernel and flash it"
    exit 0
fi

if dry_run reverse; then
    patch_state=applied
elif dry_run forward; then
    patch_state=missing
else
    echo "error: patch cannot be reverted cleanly; the tree may have local changes" >&2
    exit 1
fi
kconfig_state=$(kconfig_run check)
if [ "$patch_state" = missing ] && [ "$kconfig_state" = missing ]; then
    echo "not applied; nothing to do"
    exit 0
fi
if [ "$patch_state" = applied ]; then
    patch -R -p1 -d "$KSU_ROOT" --batch --fuzz=0 --forward "${backup_opts[@]}" < "$PATCH_FILE"
fi
if [ "$kconfig_state" != missing ]; then
    kconfig_backup
    kconfig_run remove >/dev/null
fi
echo "reverted; rebuild the kernel and flash it"
exit 0
