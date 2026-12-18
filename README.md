# Lineage Hide

[English](README.md) | [简体中文](README.zh-CN.md) | [Wiki](https://github.com/3515615107/Lineage_Hide/wiki)

Lineage Hide is a Zygisk module that removes LineageOS and other custom-ROM
fingerprints from applications.  Every third-party app is covered.

**Search keywords / 搜索关键词**：Lineage Hide、LineageOS hide module、Zygisk module、
BakaSU、KernelSU、SUSFS、Zygisk Next、custom ROM hiding、Android 16 / 17.

> **中文简介**：Lineage Hide 是一个用于隐藏 LineageOS / 自定义 ROM 指纹的
> Zygisk 模块，对全部三方应用生效。完整中文文档见
> [README.zh-CN.md](README.zh-CN.md)。

> **BakaSU requirement**: Lineage Hide must be used together with **BakaSU**.
> When integrating the kernel, choose BakaSU's **`main`** branch for maximum
> compatibility support.

## Contents

- [Installation](#installation)
- [Compatibility](#compatibility)
- [Demo](#demo)
- [Pairing with SUSFS (important)](#pairing-with-susfs-important)
- [Important Zygisk Next settings (otherwise some apps crash)](#important-zygisk-next-settings-otherwise-some-apps-crash)
- [Hidden channels](#hidden-channels)
- [Injection scope](#injection-scope)
- [Boot integration (`service.sh`)](#boot-integration-servicesh)
- [Kernel-side path hiding](#kernel-side-path-hiding)
- [KernelSU selinux_hide hardening](#kernelsu-selinux_hide-hardening)
- [Build](#build)
- [Verification](#verification)
- [Design notes](#design-notes)
- [Directory structure](#directory-structure)
- [License](#license)

## Installation

1. Use **BakaSU** and flash `Lineage_Hide.zip` in its module manager and reboot;
2. A Zygisk implementation is required (Zygisk Next on BakaSU/KernelSU); apply
   the three settings in "Important Zygisk Next settings" below;
3. Full hiding also needs SUSFS on the kernel and, optionally, the kernel
   patch, both described below; integrate the kernel from BakaSU's **`main`**
   branch for maximum compatibility support;
4. Updates require a reboot; see [changelog.md](changelog.md) for changes.

## Compatibility

- **Requires BakaSU**: use this project together with BakaSU; when integrating
  the kernel, choose BakaSU's **`main`** branch for maximum compatibility
  support;
- Supports both **`arm64-v8a`** (64-bit ARM) and **`armeabi-v7a`** (32-bit ARM);
- Theoretically supports LineageOS 23.2 and newer;
- Tested on OnePlus 8T with LineageOS 24 (Android 17);
- **This module modifies `/system`**: it installs the `pm`/`service` wrappers
  under `/system/bin`, rewrites `userdebug` in `/system/build.prop` (also
  `/product/etc`, `/system_ext/etc` and `/system/system_dlkm/etc`) during
  installation, and overlays symbol-patched copies of
  `/system/lib64/libstagefright.so` and `/system/lib/libstagefright.so` (plus
  the `/apex/com.android.media/lib64/libstagefright.so` and
  `/apex/com.android.media/lib/libstagefright.so` copies when present).
  `post-mount.sh` registers the APEX copies through Hybrid Mount's VFS rule or
  bind-mounts them in init's mount namespace.  When using Hybrid Mount
  (`meta-hybrid_mount`), select **VFS** as its mount mode; the installer uses
  Hybrid Mount's `runtime unload/load` when available and otherwise reads the
  current original `/system/bin/service` through a private mount namespace
  without unmounting the live `/system/bin`, so Magisk and meta-overlayfs
  installs keep working;
- A device-specific property/build.prop example is in
  [docs/attribute_fixed.md](docs/attribute_fixed.md);
- If the `/system/bin/service` or `/system/bin/pm` mount point is still
  exposed after installing the module, install the MetaModule:
  <https://kernelsu.org/guide/metamodule.html>;
- On OnePlus EU models, install the official App Market or some apps' feature
  checks will be triggered:
  <https://www.oppomobile.com/m/store.html>;
- **If some applications fail to open**, switch to this Zygisk Next build:
  <https://t.me/c/2022002916/124739> — the newer Zygisk injection
  implementation has a spin issue when injecting 360-hardened apps; also apply
  "Important Zygisk Next settings" below.

## Demo

Demo video of the hiding effect of this project: <https://b23.tv/437BHCi>

<p align="center"><sub>Click any screenshot below to open the full-size image.</sub></p>

<table align="center">
  <tr>
    <td align="center">
      <a href="images/detector-native.png"><img src="images/detector-native.png" width="220" alt="Native Detector — environment normal"></a>
      <br><sub>Native Detector</sub>
    </td>
    <td align="center">
      <a href="images/detector-duck.png"><img src="images/detector-duck.png" width="220" alt="Duck Detector — no urgent findings"></a>
      <br><sub>Duck Detector</sub>
    </td>
    <td align="center">
      <a href="images/detector-chunqiu.png"><img src="images/detector-chunqiu.png" width="220" alt="Chunqiu Native Check — TEE probe result"></a>
      <br><sub>Chunqiu Native Check</sub>
    </td>
  </tr>
  <tr>
    <td align="center">
      <a href="images/detector-maple.png"><img src="images/detector-maple.png" width="220" alt="Maple Detector — 278 checks, 2 danger and 2 suspicious"></a>
      <br><sub>Maple Detector</sub>
    </td>
    <td align="center">
      <a href="images/trebuchet-1.png"><img src="images/trebuchet-1.png" width="220" alt="Trebuchet split-screen — test 1"></a>
      <br><sub>Trebuchet split-screen 1</sub>
    </td>
    <td align="center">
      <a href="images/trebuchet-2.png"><img src="images/trebuchet-2.png" width="220" alt="Trebuchet split-screen — test 2"></a>
      <br><sub>Trebuchet split-screen 2</sub>
    </td>
  </tr>
  <tr>
    <td align="center">
      <a href="images/detector-nativetest-plusplus.png"><img src="images/detector-nativetest-plusplus.png" width="220" alt="Native Test ++ — no detections"></a>
      <br><sub>Native Test ++</sub>
    </td>
  </tr>
</table>

The screenshots above are the detector and split-screen results collected on the
test OnePlus 8T. Some detectors still report TEE or root-related findings; those
results are kept here as test evidence, not as a claim that every detector
passes.

## Pairing with SUSFS (important)

The module only changes what a target *process* can observe.  What the kernel
reports — path visibility, already-open file descriptors, system properties —
is covered by SUSFS on a BakaSU/KernelSU kernel, and Lineage Hide ships the glue
for it:

- `service.sh` runs on every boot and uses the system-provided `ksu_susfs` command
  to enable `hide_sus_mnts_for_non_su_procs` and `enable_avc_log_spoofing`,
  register ROM-named files with `add_sus_path_loop`, their mappings and idmaps with
  `add_sus_map`, and to delete or scrub lineage system properties with
  `resetprop`;
- it also hides the module's own `zygisk/arm64-v8a.so`,
  `zygisk/armeabi-v7a.so` and the Zygisk library from application
  `/proc/self/maps`;
- `/proc/<pid>/fd/*` readlink targets inherited from zygote need the kernel
  patch from `scripts/patch/add_sus_lineage_hide.sh`; SUSFS alone does not rewrite them.

Without SUSFS the module still hides the five in-process channels below, but
native file and property scanners can still fingerprint the ROM.

## Important Zygisk Next settings (otherwise some apps crash)

<p align="center">
  <img src="images/zygisk-next-settings.png" width="320" alt="Zygisk Next settings: Denylist Policy set to Unmount Only, Use anonymous memory off, Use Zygisk Next linker on">
</p>

Configure Zygisk Next as shown above, or some apps — 360-hardened apps in
particular — crash on launch:

- **Denylist Policy**: `Unmount Only`, not `Enforce DenyList`;
- **Use anonymous memory**: off;
- **Use Zygisk Next linker**: on.

The module requests `FORCE_DENYLIST_UNMOUNT` to unmount mount points inside app
processes, so these three settings need to stay consistent with it. See the
compatibility note above for the recommended Zygisk Next build.

## Hidden channels

| Channel | Mechanism |
| --- | --- |
| ServiceManager services | `BinderProxy.transactNative` JNI hook; enumeration and debug replies are filtered in the Parcel layer, direct app lookups are rewritten in a private request copy. Keywords: `lineage`, `crdroid`, `aospa`, `pixelexperience`, `omnirom`, `protonaosp`, plus the exact name `profile` |
| Resource package | AssetManager name/ID lookups treat `lineageos.platform` (resource package id `0x3f`) as absent |
| System features | `hasSystemFeature` requests are rewritten and the Parcel read path returns equal-length placeholders for the nine `org.lineageos.*` names (including `org.lineageos.accessories`) |
| Protected broadcasts | the ten lineage protected actions are replaced in a private copy of outbound `IActivityManager` requests |
| Reflection constant | `AssetManager.LINEAGE_APK_PATH` is removed from `getDeclaredField`, `getField` and the `getDeclaredFields` family (AssetManager only) |

All in-process channels are always on, length-preserving, process-local and
never write into Binder reply buffers.

## Injection scope

There is no configuration.  The module injects a process when:

1. its uid is an application uid (`>= 10000`), and
2. its package is not a system package.

`service.sh` records the system packages at every boot
(`/data/adb/modules/lineage_hide/system_packages.txt`, generated from
`pm list packages -s`), so only third-party applications are touched.  In the
boot window before that list exists, a small hardcoded fallback protects
SystemUI, Settings, the permission controller, core providers, core services
and `org.lineageos.*` apps.  `FORCE_DENYLIST_UNMOUNT` is always requested.

To exclude an app, freeze it from the module by adding its package to
`system_packages.txt` (the file is regenerated on the next boot).

## Boot integration (`service.sh`)

Installation (`customize.sh`) performs the persistent file edits: it rewrites
`userdebug` in the four `build.prop` files and generates the patched
`libstagefright.so` copies. The late-start boot script handles runtime state.
At the late-start service stage (after the boot animation is no longer running;
if it is not running, the wait returns immediately), the module:

1. overrides `pm`: the module ships `system/bin/pm`, which forwards calls to
   `cmd package` and, for application processes (uid >= 10000), rewrites
   `lineage` → `unknown`, `Lineage` → `Unknown` and `LINEAGE` → `UNKNOWN`
   in the output;
2. overrides `service`: the module ships `system/bin/service`.  On a OnePlus 8T
   (`ro.product.model=KB2000`) an application's `service list` call receives a
   fixed 392-entry list; other calls delegate to the original service binary
   and apply the same length-preserving rewrite.  On every other device all
   application calls are proxied and rewritten.  The wrappers are ordinary
   module files, so the system partition is never remounted for them; the
   installer gives the wrappers standard `0755 root:shell system_file`
   metadata and snapshots the current original `service` binary as
   `service.orig` next to the wrapper.  If module/overlay mounts cover
   `/system/bin/service`, it reads the lower original inside a private mount
   namespace instead of unmounting anything in the live namespace, so OTA
   updates are picked up and no stale backup is reused;
3. scrubs any remaining `userdebug` values from runtime system properties
   that were not covered by the installer's `build.prop` rewrite;
4. spoofs bootloader and verified-boot properties: `ro.boot.flash.locked=1`,
   `ro.boot.verifiedbootstate=green`, `ro.boot.vbmeta.device_state=locked`,
   `ro.boot.vbmeta.avb_version`, `ro.boot.vbmeta.hash_alg`,
   `ro.boot.vbmeta.size`, plus `ro.debuggable=0`, `ro.force.debuggable=0`,
   `ro.secure=1`, `ro.adb.secure=1`, `ro.build.type=user`,
   `ro.build.tags=release-keys`, a recovery `ro.bootmode` and
   `init.svc.adb_root`, and sets `ro.config.ringtone` to `unknown`;
5. deletes system properties whose name contains `lineage` or `Lineage`
   and rewrites values that contain either spelling;
6. disables `org.lineageos.jelly` and records the system package list used by
   the injection scope above;
7. enables the SUSFS `hide_sus_mnts_for_non_su_procs` and
   `enable_avc_log_spoofing` switches, then walks `/data/resource-cache`,
   `/system`, `/vendor`, `/system_ext` and `/product` for `*lineage*` and
   `*gapps*` entries and registers them with `ksu_susfs add_sus_path_loop`
   (`add_sus_map` for regular files; older SUSFS builds fall back to
   `add_sus_path`);
8. registers additional paths and maps: `addon.d`, the LineageOS update
   directory, SELinux policy files, `sqlite3`, `/data/storage_area`,
   `/data/ssh`, the module's own native library and the Zygisk library.
   `/system/lib64/libstagefright.so` and `/system/lib/libstagefright.so` are
   intentionally left visible: hiding this core media library breaks streaming
   media and can make apps such as Termux:X11 unusable.  The installer patches
   the detector symbol inside both libraries instead.  Even though newer SUSFS
   provides `sus_path_uid_filter`, the module keeps these libraries visible to
   all UIDs instead of relying on per-UID exclusions.

When SUSFS is provided as a kernel module (LKM), path/map registration uses
`/proc/susfs_path` and `/proc/susfs_map` instead; the LKM path is expanded
recursively by the module helper.

> **Note:** The direct `build.prop` rewrite happens during installation and
> requires the system partitions to be unlocked (writable) at that time.  If a
> partition cannot be remounted read-write, the runtime property spoofing in
> steps 3 and 4 still covers the values applications read.

The `pm` and service wrappers only rewrite output for application processes
(uid >= 10000); root/shell still sees the original output.  They are installed
as module `system/bin` files, so the wrappers themselves never require a system
partition remount.  The installer remounts each affected filesystem read-write
during installation and restores it read-only afterwards; where the filesystem
cannot be remounted, the runtime property spoofing covers the values
applications read.  The boot steps are written to be repeatable; the installer
is also safe to run again.  Unlike the in-process hooks, the property rewrites
and SUSFS registrations are global.

## Kernel-side path hiding

`scripts/patch/add_sus_lineage_hide.sh` applies the procfs complement to a kernel source
tree: with `CONFIG_KSU_SUSFS` it follows SUSFS visibility — only processes flagged
umounted by KernelSU (non-root-granted apps with "Umount modules" enabled, plus isolated
processes) are rewritten, excluding root-granted apps such as Termux and apps selected
in `set_sus_path_uid_filter`; without SUSFS it falls back to application UIDs (>= 10000).
The path strings printed by `/proc/<pid>/fd/*`, `/proc/<pid>/map_files/*`,
`/proc/<pid>/maps`, `smaps` and `numa_maps` are rewritten so they never contain the
LineageOS identifiers.  The patcher is semantic (it locates functions, not line
numbers) and idempotent, so trees with vendor or SUSFS modifications work as well:

```bash
scripts/patch/add_sus_lineage_hide.sh /path/to/kernel          # apply
scripts/patch/add_sus_lineage_hide.sh --check /path/to/kernel  # status only
scripts/patch/add_sus_lineage_hide.sh --revert /path/to/kernel # remove
```

It writes `include/linux/lineage_hide.h`, edits `do_proc_readlink()` in
`fs/proc/base.c` and `seq_file_path()` in `fs/seq_file.c`, and backs up edited
files as `*.lineage_hide.bak`.  `lineage`/`Lineage` become
`unknown`/`Unknown`.  It also neutralizes the `-dirty` suffix in
`scripts/setlocalversion`, so a locally modified tree does not advertise that
state through `uname -r`.  Rebuild and flash the kernel afterwards; only the
displayed string changes, file access and resource loading are untouched.

## KernelSU selinux_hide hardening

`scripts/patch/selinux_hide_expand.sh` hardens KernelSU's `selinux_hide`
feature, the code that answers application selinuxfs queries from the policy
copy captured at boot instead of the running (KernelSU-modified) policy.  With
the feature enabled, the patcher adds guards to
`kernel/feature/selinux_hide/selinux_hide_auto.c` so the fallbacks return
`-EINVAL` for blocked privileged contexts when the caller is an application
(uid >= 10000), instead of validating them:

- `my_write_context()` (`/sys/fs/selinux/context`) rejects blocked contexts;
- `my_write_access()` (`/sys/fs/selinux/access`) rejects `u:r:shell:s0` +
  `u:r:su:s0`, `u:r:fsck_untrusted:s0` and blocked contexts;
- `ksu_handle_selinux_setprocattr()` (`/proc/self/attr/current`) rejects
  blocked contexts;
- `ksu_handle_selinux_inode_setxattr()` rejects blocked contexts before
  context conversion, covering the App Zygote `NETLINK_SELINUX` socket
  `security.selinux` setxattr probe.

Blocked contexts cover `ksu`/`ksu_file`, `magisk`/`magisk_file`,
`lsposed_file`, `droidspacesd`, `msd_app`/`msd_daemon`,
`xposed_data`/`xposed_file`, `adbroot`, `zygisk_file`, `yukizygisk_file` and
`kp`.  These probes are used by environment detectors to confirm privileged
domains (`su`, `adbroot`, root-hiding frameworks) behind the sanitized policy;
refusing them keeps the answer negative no matter which policy the kernel
really runs.  Root and shell processes are not affected.

The patcher applies a pinned contextual patch, also keeps the KSU commit SHA
free of the `-dirty` suffix, and is idempotent: applying it twice reports
“already applied”, and `--check`/`--revert` are available for automation:

```bash
scripts/patch/selinux_hide_expand.sh /path/to/kernel          # apply
scripts/patch/selinux_hide_expand.sh --check /path/to/kernel  # status only
scripts/patch/selinux_hide_expand.sh --revert /path/to/kernel # remove
```

`<tree>` is the kernel source root (KernelSU cloned at `KernelSU/` and
symlinked as `drivers/kernelsu`) or the KernelSU repo root itself.  Edited files
are backed up as `*.selinux_hide.bak`; rebuild and flash the kernel afterwards.

## Build

Install Gradle 8.11.1, JDK 17 and the Android SDK/NDK.  The repository's
`gradlew` delegates to Gradle on `PATH`.

```bash
./gradlew :module:assembleRelease
bash scripts/package.sh
```

`assembleRelease` builds both the Zygisk library and the `rename_symbol`
executable for `arm64-v8a` and `armeabi-v7a`; `package.sh` packs
`zygisk/arm64-v8a.so`, `zygisk/armeabi-v7a.so`, the `rename_symbol` (64-bit)
and `rename_symbol32` (32-bit) helpers, `post-mount.sh` and the module files
into the ZIP.

`v*` tags are built by GitHub Actions, which publishes `Lineage_Hide.zip` and
updates the root `update.json` on `main`, so Magisk/KernelSU managers offer
module updates from the repository's releases.

## Verification

Quick checks; the detailed checklist is in
[README.zh-CN.md](README.zh-CN.md).

- In a third-party app: `getSystemAvailableFeatures()` shows no
  `org.lineageos.*` names (including `org.lineageos.accessories`), the
  `lineageos.platform` resource id `0x3f` is absent, and
  `AssetManager.class.getDeclaredField("LINEAGE_APK_PATH")` throws
  `NoSuchFieldException`.
- In a system app (Settings, SystemUI, `org.lineageos.*`) all of the above must
  still be visible, since those processes are never injected.
- `pm list packages` in a third-party app shows no `lineage` entries (they
  appear as `unknown`), while root/shell still sees the original output;
- `service list` contains no ROM-named services (on KB2000 it returns the
  static 392-entry list), and root/shell still sees the original output.
  `getprop ro.boot.flash.locked` is `1`, `ro.boot.verifiedbootstate` is
  `green`, `ro.boot.vbmeta.device_state` is `locked`, `ro.build.type` is
  `user`, `ro.debuggable` is `0` and `ro.config.ringtone` is `unknown`.
  `getprop ro.build.fingerprint` must still contain `:user/` (not the bare
  value `user`), and `ro.build.flavor` must not be truncated to `user`;
- the `libstagefright.so` copies under `/system/lib64` and `/system/lib`
  (and the matching `/apex/com.android.media/lib64` or
  `/apex/com.android.media/lib` copies when present) no longer export
  `_ZN7android15ANetworkSession10threadLoopEv`, while media playback and the
  rest of the library keep working;
- Douyin launches normally and passes its environment checks.
- Hook logs are written to `/data/adb/modules/lineage_hide/lineage_hide.log`
  by the root Zygisk companion process; nothing is sent to logcat. The
  companion socket is closed before `preAppSpecialize` returns, so Zygisk Next
  does not report an FD-leak issue; logs emitted after specialization are not
  persisted. Root-only log example:
  `su -c 'tail -f /data/adb/modules/lineage_hide/lineage_hide.log'`.
  `service.sh` output appears in the kernel/manager log.

## Design notes

- **Never write into a Binder reply Parcel.** A reply may be a data-reference
  into the binder buffer; rewriting it in place caused `Parcel::writeInt32`
  SIGSEGV in several apps.  Feature enumeration is replaced on the read side,
  broadcasts and service lookups are rewritten in private request copies.
- **Never close fds owned by the resource system.** The overlay/platform-res
  fds inherited from zygote belong to `ZipArchive`; an external `close()`
  triggers fdsan and SIGABRT.  The kernel patch covers their path exposure
  instead.
- **A module update requires a reboot.** Zygote keeps the module `.so` mapped;
  hot-replacing a mapped file mixes old and new pages and crashes zygote.
- **Native boundary.** The in-process hooks only cover Java/framework paths;
  native libc scans, native-only Binder calls and `PendingIntent`-relayed
  broadcasts are out of scope and need SUSFS plus the kernel patch.
- **Keep the hiding surface small.** Every hook is another observable; the
  native-ineffective list0/readlink hooks were removed and only working
  channels remain.
- **Patch `libstagefright.so`, don't hide it.** The installer renames the
  detector symbol in place with `rename_symbol` / `rename_symbol32` (same
  string length, ELF layout preserved, GNU/SysV hash tables and bloom filter
  updated, replacement name seeded from `/dev/urandom` per installation, and
  unchanged libraries are not overlaid) and overlays the 64-bit and 32-bit
  system and APEX copies; `post-mount.sh` wires the APEX copies with Hybrid
  Mount VFS rules or bind mounts. The libraries stay visible to apps and SUSFS,
  avoiding the media/Termux:X11 breakage caused by hiding them.
- **Never keep the companion socket past `preAppSpecialize`.** Zygisk Next
  1.3.4+ treats a `connectCompanion()` fd still open when the callback returns
  as a module FD leak, shows `module(s) with issue` in its `module.prop` status
  and forcibly closes the fd. The module therefore calls `log_detach()` before
  returning from `preAppSpecialize`; only hook-installation logs from that
  callback are persisted.
- **The OnePlus 8T service list is a fixed snapshot.** When a ROM update
  changes the service set, the wrapper must be regenerated to match.
- **`service.orig` is a compatibility tradeoff.** The wrapper runs as the
  application uid, so it must execute the original binary with that uid; the
  backup cannot be hidden from the same uid. A detector that knows the path can
  invoke it directly. The static `service list` path and the output scrubber
  cover the normal probes; treat the raw path as residual, not as a secret.
- **Without SUSFS and the kernel patch**, native scanners can still observe ROM
  files, mappings and properties from application processes.

## Directory structure

```
module/                      Magisk/KernelSU module
  module.prop                module identity (id=lineage_hide)
  service.sh                 boot: bootloader spoofing + system package list + ksu_susfs registration
  customize.sh               installer (wrappers, build.prop scrub, libstagefright patch)
  post-mount.sh              post-mount hook: VFS-rule/bind-mount the APEX libstagefright copy
  system/bin/pm              pm wrapper (application output scrubbing)
  system/bin/service         service wrapper (OnePlus 8T static list + output scrubbing)
  src/rename_symbol.cpp      install-time ELF symbol renamer (GNU/SysV hash aware)
  src/main/cpp/              Zygisk native code
    entry.cpp                injection decision (uid + system package list) and specialization entry
    binder_hook.{h,cpp}      ServiceManager BinderProxy JNI hook and filtering
    service_filter.{h,cpp}   service name matching
    service_cache.{h,cpp}    sCache cleanup
    resource_hook.{h,cpp}    resource package hiding
    feature_filter.{h,cpp}   system features
    broadcast_filter.{h,cpp} protected broadcasts
    reflection_filter.{h,cpp} LINEAGE_APK_PATH reflection
    log.{h,cpp}              logging (root companion -> module root, no logcat)
scripts/
  package.sh                 package Lineage_Hide.zip
  patch/
    add_sus_lineage_hide.sh  kernel procfs path and dirty-suffix scrubbing patch
    selinux_hide_expand.sh   KernelSU selinux_hide privileged-context & setxattr probe guards
  verify_stealth.sh          ELF symbol and /proc maps helper checks (development)
docs/                        attribute-fixing example (docs/attribute_fixed.md)
images/                      README screenshots (demo and test results)
```

## License

Copyright (C) 2026 GitHub@3515615107.

This project is licensed under the GNU General Public License v3.0; see
[LICENSE](LICENSE).
