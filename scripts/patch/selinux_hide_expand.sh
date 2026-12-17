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
# It also keeps the KSU commit SHA free of the "-dirty" suffix.
#
# Usage:
#   scripts/patch/selinux_hide_expand.sh [--check|--revert] <tree>
#
# <tree> is either the kernel source root (KernelSU is cloned at
# <tree>/KernelSU and symlinked as drivers/kernelsu) or the KernelSU repo
# root itself.
set -euo pipefail

usage() {
    cat <<'EOF'
Usage: selinux_hide_expand.sh [--check|--revert] <tree>

  (no option)  apply the SELinux context guards
  --check      report whether the guards are fully in place; no changes
  --revert     remove the guards again

<tree> is the kernel source root (contains KernelSU/) or the KernelSU repo
root (contains kernel/Kbuild).

Examples:
  scripts/patch/selinux_hide_expand.sh /path/to/kernel
  scripts/patch/selinux_hide_expand.sh --check /path/to/kernel/KernelSU
  scripts/patch/selinux_hide_expand.sh --revert /path/to/kernel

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
index b637cd8e..08b27cdb 100644
--- a/kernel/Kbuild
+++ b/kernel/Kbuild
@@ -82,7 +82,7 @@ KSU_VERSION := $(shell expr 30000 + $(KSU_LOCAL_VERSION) + 700)
 KSU_TAG_NAME    := $(shell cd $(KSU_SRC); $(GIT_BIN) describe --abbrev=0 --tags 2>/dev/null || echo "v4.1.0")
 KSU_COMMIT_SHA  := $(shell cd $(KSU_SRC); $(GIT_BIN) rev-parse --short=8 HEAD 2>/dev/null || echo "unknown")
 ifneq ($(shell cd $(KSU_SRC); $(GIT_BIN) diff-index --quiet HEAD; echo $$?),0)
-KSU_COMMIT_SHA  := $(KSU_COMMIT_SHA)-dirty
+KSU_COMMIT_SHA  := $(KSU_COMMIT_SHA)
 endif
 KSU_BRANCH_NAME := $(shell cd $(KSU_SRC); $(GIT_BIN) branch --show-current 2>/dev/null || echo "unknown")
 
diff --git a/kernel/feature/selinux_hide/selinux_hide_auto.c b/kernel/feature/selinux_hide/selinux_hide_auto.c
index a37b1d0c..e571f2b4 100644
--- a/kernel/feature/selinux_hide/selinux_hide_auto.c
+++ b/kernel/feature/selinux_hide/selinux_hide_auto.c
@@ -188,6 +188,57 @@ static write_op_fn orig_context_write, orig_access_write;
     #endif
 // clang-format on
 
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
+
 static ssize_t my_write_context(struct file *file, char *buf, size_t size)
 {
     // apply to all app uids
@@ -208,6 +259,10 @@ static ssize_t my_write_context(struct file *file, char *buf, size_t size)
     if (length) {
         goto out;
     }
+    if (ksu_selinux_hide_blocked_context_text(buf, size)) {
+        length = -EINVAL;
+        goto out;
+    }
 
     length = security_sid_to_context_with_policy(backup_sepolicy, sid, &canon, &len);
     if (length)
@@ -217,6 +272,10 @@ static ssize_t my_write_context(struct file *file, char *buf, size_t size)
                                          NULL);
     if (length)
         goto out;
+    if (ksu_selinux_hide_blocked_context_text(buf, size)) {
+        length = -EINVAL;
+        goto out;
+    }
 
     length = ksu_security_sid_to_context(backup_policydb, backup_sidtab, sid, &canon, &len);
     if (length)
@@ -250,6 +309,12 @@ static ssize_t my_write_access(struct file *file, char *buf, size_t size)
     struct av_decision avd;
     ssize_t length;
 
+    if ((strnstr(buf, "u:r:shell:s0", size) && strnstr(buf, "u:r:su:s0", size)) ||
+        strnstr(buf, "u:r:fsck_untrusted:s0", size) || ksu_selinux_hide_blocked_context_text(buf, size)) {
+        length = -EINVAL;
+        goto out;
+    }
+
     length = ksu_avc_has_perm_compat(current_sid(), SECINITSID_SECURITY, SECCLASS_SECURITY, SECURITY__COMPUTE_AV, NULL);
     if (length)
         goto out;
@@ -381,6 +446,11 @@ int __nocfi ksu_handle_selinux_setprocattr(struct task_struct *p, char *name, vo
         if (error) {
             return error;
         }
+        // Reject hidden privileged contexts only after the same backup-policy
+        // parse an invalid context takes, so rejection timing stays symmetric.
+        if (ksu_selinux_hide_blocked_context(str, size)) {
+            return -EINVAL;
+        }
     }
 
     new = prepare_creds();
@@ -484,6 +554,14 @@ int __nocfi ksu_handle_selinux_inode_setxattr(struct dentry *dentry, const char
 #endif
         goto call_orig;
 
+    // App Zygote NETLINK_SELINUX socket context probes reach this hook via
+    // setxattr("/proc/self/fd/<fd>", "security.selinux", ...). Hide privileged
+    // contexts as nonexistent before validating against the backup policy,
+    // otherwise contexts present in the original ROM policy (e.g. adbroot)
+    // still yield EACCES and disclose their existence.
+    if (ksu_selinux_hide_blocked_context(value, size))
+        return -EINVAL;
+
     sbsec = ksu_selinux_superblock(inode->i_sb);
 #ifdef SBLABEL_MNT
     if (!(sbsec->flags & SBLABEL_MNT))
EOF

dry_run() {
    local direction=$1
    if [ "$direction" = reverse ]; then
        patch -R -p1 -d "$KSU_ROOT" --batch --fuzz=0 --forward --dry-run < "$PATCH_FILE" >/dev/null 2>&1
    else
        patch -p1 -d "$KSU_ROOT" --batch --fuzz=0 --forward --dry-run < "$PATCH_FILE" >/dev/null 2>&1
    fi
}

backup_opts=(-b -z .selinux_hide.bak)
if [ "$MODE" = check ]; then
    if dry_run reverse; then
        echo "check: guards are fully applied in $KSU_ROOT"
        exit 0
    fi
    if dry_run forward; then
        echo "check: guards are not applied in $KSU_ROOT"
        exit 1
    fi
    echo "check: tree does not match the expected patched or unpatched state" >&2
    exit 1
fi

if [ "$MODE" = apply ]; then
    if dry_run reverse; then
        echo "already applied; nothing to do"
        exit 0
    fi
    if ! dry_run forward; then
        echo "error: patch does not apply cleanly; the tree may already be partially patched" >&2
        exit 1
    fi
    patch -p1 -d "$KSU_ROOT" --batch --fuzz=0 --forward "${backup_opts[@]}" < "$PATCH_FILE"
    echo "applied; rebuild the kernel and flash it"
    exit 0
fi

if dry_run reverse; then
    patch -R -p1 -d "$KSU_ROOT" --batch --fuzz=0 --forward "${backup_opts[@]}" < "$PATCH_FILE"
    echo "reverted; rebuild the kernel and flash it"
    exit 0
fi
if dry_run forward; then
    echo "not applied; nothing to do"
    exit 0
fi
echo "error: patch cannot be reverted cleanly; the tree may have local changes" >&2
exit 1
