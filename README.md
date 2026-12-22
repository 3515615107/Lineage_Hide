# Lineage Hide

[English](README.md) | [简体中文](README.zh-CN.md) | [Wiki](https://github.com/3515615107/Lineage_Hide/wiki)

Lineage Hide is a Zygisk module that removes LineageOS / custom-ROM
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
- [Injection scope and configuration](#injection-scope-and-configuration)
- [Installation and boot integration](#installation-and-boot-integration)
- [Kernel-side path hiding](#kernel-side-path-hiding)
- [KernelSU selinux_hide hardening](#kernelsu-selinux_hide-hardening)
- [Build](#build)
- [Verification](#verification)
- [Design notes](#design-notes)
- [Directory structure](#directory-structure)
- [License](#license)

## Installation

1. Use **BakaSU** with **SUSFS** enabled and the **MetaModule** with Hybrid Mount
   (`meta-hybrid_mount`) installed; the installer verifies SUSFS and Hybrid
   Mount's VFS support before continuing; installer output is shown in a single
   language selected from system properties, and a localized Chinese or English
   `module.prop` description ending with an OTA reinstall reminder is written;
2. Flash `Lineage_Hide.zip` in the BakaSU module manager and reboot.  The module
   requires **Android 15 (API 35) or newer**; the installer also checks the
   kernel options `CONFIG_KSU_SUSFS_LINEAGE_HIDE=y` and
   `CONFIG_KSU_SELINUX_HIDE_EXPAND=y` and offers volume-key shortcuts to the
   patcher pages when a patch is missing;
3. A Zygisk implementation is required (Zygisk Next on BakaSU/KernelSU); apply
   the three settings in "Important Zygisk Next settings" below;
4. Full hiding also needs the two kernel patches under `scripts/kernel_patch/`,
   described below; integrate the kernel from BakaSU's **`main`** branch for
   maximum compatibility support;
5. Updates are checked during installation and require a reboot; see
   [changelog.md](changelog.md) for changes.

## Compatibility

- **Requires BakaSU + SUSFS + MetaModule Hybrid Mount (VFS)**:
  - the installer aborts when neither `/data/adb/ksu/bin/ksu_susfs` nor the
    SUSFS LKM marker exists;
  - Hybrid Mount is required and must pass `hybrid-mount vfs-doctor`; the
    installer configures the module's rule in
    `/data/adb/hybrid-mount/config.toml` with `default_mode = "vfs"`;
  - when integrating the kernel, choose BakaSU's **`main`** branch for maximum
    compatibility support;
- Supports both **`arm64-v8a`** (64-bit ARM) and **`armeabi-v7a`** (32-bit ARM).
  The installer selects the matching helper set by `$ARCH`: `local/bin/curl_arm`,
  `local/bin/jq_arm`, `local/bin/yq_arm`, `local/bin/rename_symbol_arm`, `local/bin/patch_osversion_arm`
  for `arm`, or the corresponding `*_arm64` binaries for `arm64`; external
  binary sources and checksums are recorded in
  [modules/local/README.md](modules/local/README.md), and the C++ helpers are
  built from `modules/local/src/*.cpp` by `assembleRelease`;
- Requires **Android 15 (API 35) or newer**; theoretically supports LineageOS
  23.2 and newer; tested on OnePlus 8T with LineageOS 24 (Android 17);
- **The installer edits system files and configures VFS**:
  - it installs the `pm`/`service` wrappers under the module's `system/bin`
    and snapshots the current `/system/bin/service` as `service.orig`;
  - it scans every `build.prop` under `/product`, `/system`, `/system_ext`,
    `/vendor` and `/odm` during installation: `userdebug` becomes `user`,
    `ro.product.*.model` values are normalized, `*.build.fingerprint` values
    are rebuilt as
    `<brand>/<name>/<device>:<release>/<id>/<incremental>:user/release-keys`
    (using `getprop ro.product.device` for the device), `ro.build.description`
    is rewritten in every `build.prop`, and `/vendor/build.prop` gets the
    current security patch date;
  - patches `libstagefright.so` into a temporary staging tree first; only a
    successful, non-empty `rename_symbol` output (without the detector symbol)
    is moved into the module directory and registered by `post-mount.sh`
    through Hybrid Mount VFS rules for APEX copies;
  - the installer removes the patched libraries from `boot-completed.sh`'s
    SUSFS path list so they stay visible; if patching fails it keeps the SUSFS
    path-loop fallback for that library;
  - if `/data/adb/modules/tricky_store/classes.dex` exists, the installer
    patches TEESimulator-RS's Tag 705 `osVersion` fallback to
    `<Android release>0000` in place with the bundled C++ `patch_osversion`
    helper (`classes.dex.orig` is kept as backup);
  - it disables `org.lineageos.jelly`;
- If the module mount or `/system/bin/service` / `/system/bin/pm` path is still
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

- `boot-completed.sh` runs on every boot and uses the system-provided
  `ksu_susfs` command to register ROM-named files with `add_sus_path_loop`,
  their mappings with `add_sus_map`, and to delete or scrub lineage system
  properties with `resetprop`.  When SUSFS is provided as an LKM
  (`/sys/module/susfs_guard_lkm`), `add_sus_path*` and `add_sus_map` are
  redirected to `/proc/susfs_path` and `/proc/susfs_map`;
- it also hides the module's own `zygisk/arm64-v8a.so`,
  `zygisk/armeabi-v7a.so` and the Zygisk library from application
  `/proc/self/maps`;
- `/proc/<pid>/fd/*` readlink targets inherited from zygote need the kernel
  patch from `scripts/kernel_patch/add_sus_lineage_hide.sh`; SUSFS alone does
  not rewrite them.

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
| ServiceManager services | `BinderProxy.transactNative` JNI hook; enumeration and debug replies are filtered in the Parcel layer, direct app lookups are rewritten in a private request copy. Keyword: `lineage`, plus the exact name `profile` |
| Resource package | AssetManager name/ID lookups treat `lineageos.platform` (resource package id `0x3f`) as absent |
| System features | `hasSystemFeature` requests are rewritten and the Parcel read path returns equal-length `_` placeholders for the nine `org.lineageos.*` names (including `org.lineageos.accessories`) |
| Protected broadcasts | the ten lineage protected actions are replaced with equal-length `_` in a private copy of outbound `IActivityManager` requests |
| Reflection constant | `AssetManager.LINEAGE_APK_PATH` is removed from `getDeclaredField`, `getField` and the `getDeclaredFields` family (AssetManager only) |
| `Build.HARDWARE` | when `build_hardware` is non-empty in `config.json`, injected app processes override `android.os.Build.HARDWARE` with that value |

All in-process channels are always on, length-preserving, process-local and
never write into Binder reply buffers.

## Injection scope and configuration

The module injects a process when:

1. its uid is an application uid (`>= 10000`), and
2. its package is not a system package or excluded by `config.json`.

System packages and user exclusions are stored in `config.json` in the module
root:

- `system_packages`: generated by `customize.sh` from `pm list packages -s` and
  refreshed automatically by `boot-completed.sh` on every boot; packages in
  this list are treated as system apps;
- `exclude_packages`: additional third-party packages to skip injection;
- `build_hardware`: optional `Build.HARDWARE` override for injected app
  processes (empty keeps the original value);
- `susfs_find_roots`, `susfs_find_patterns`, `susfs_hide_paths`: SUSFS path
  scanning and hiding configuration consumed by `boot-completed.sh`.

If `config.json` is missing or invalid, or `system_packages` is empty, a small
hardcoded fallback protects SystemUI, Settings, the permission controller, core
providers, core services and `org.lineageos.*` apps.
`FORCE_DENYLIST_UNMOUNT` is always requested.

The module includes a WebUI (`webroot/index.html`) with four bottom tabs:

- **Overview**: system information, installer/runtime results, the five Zygisk
  Hidden channels and SUSFS information;
- **Config**: a scrollable three-row list of third-party apps whose checkboxes
  immediately save `exclude_packages` (restart the target app to apply), a
  `Build.HARDWARE` override field, plus the SUSFS scan roots/patterns and
  hide-path editors.  Each SUSFS card has a circular save button that writes
  the config and runs `boot-completed.sh --susfs-only` to re-register hiding
  immediately;
- **Logs**: automatic `boot-completed.sh` rule verification and a live,
  cumulative `lineage_hide` logcat view;
- **Theme**: full Material theme controls (system/light/dark mode, system Monet
  or custom seed color, contrast, corner radius scaling and palette preview).

`system_packages` is refreshed automatically at boot and is not managed by the
WebUI.  The WebUI follows the system language: Chinese locales use Chinese and
all non-Chinese locales use English uniformly.  The runtime `jq` binary is
installed into the module directory for `boot-completed.sh` and WebUI support.

## Installation and boot integration

Installation (`customize.sh`) performs the persistent work: it verifies
SUSFS/Hybrid Mount VFS and the kernel config options, checks for module updates,
unloads old mount rules, extracts the wrappers/tools/Zygisk libraries,
snapshots `/system/bin/service` as `service.orig`, patches
`libstagefright.so`, sets the module's Hybrid Mount rule to `vfs`, updates the
`build.prop` files under `/product`, `/system`, `/system_ext`, `/vendor` and
`/odm`, optionally patches Tricky Store's `classes.dex`, installs
`config.json` / WebUI assets and the runtime `jq` binary, and disables
`org.lineageos.jelly`.  At boot, `boot-completed.sh` refreshes
`system_packages` from `pm list packages -s` and handles the runtime state:

1. overrides `pm`: the module ships `system/bin/pm`, which forwards calls to
   `cmd package` and, for application processes (uid >= 10000), rewrites
   `lineage` (case-insensitive) to equal-length `_______` underscores in the
   output;
2. overrides `service`: the module ships `system/bin/service`.  On a OnePlus
   8T (`ro.product.model=KB2000`) an application's `service list` call receives
   a fixed 392-entry list; other calls delegate to the original service binary
   (`service.orig`) and apply the same length-preserving rewrite to
   `_______` underscores.  On every other device all application calls are
   proxied and rewritten;
3. waits for CE storage (`sys.user.0.ce_available`) and synchronizes the
   runtime property spoofing: `ro.boot.flash.locked=1`,
   `ro.boot.verifiedbootstate=green`, `ro.boot.vbmeta.device_state=locked`,
   `ro.boot.vbmeta.avb_version=1.4`, `ro.boot.vbmeta.hash_alg=sha256`,
   `ro.boot.vbmeta.size=4096`, `ro.debuggable=0`, `ro.force.debuggable=0`,
   `ro.secure=1`, `ro.adb.secure=1`, `ro.build.type=user`,
   `ro.build.tags=release-keys`, `ro.config.ringtone=unknown`, clears
   `init.svc.adb_root` (sets it empty), and rewrites `ro.bootmode` containing
   `recovery` to `unknown`;
4. deletes runtime system properties whose name contains `lineage`/`Lineage`
   and removes `lineage`/`lineage_` fragments from property values;
5. enables the SUSFS registrations by walking `/data/resource-cache`,
   `/system`, `/system_ext`, `/vendor` and `/product` for `*lineage*` and
   `*gapps*` entries and registering them with `ksu_susfs add_sus_path_loop`
   (`add_sus_map` for regular files), then registers `addon.d`, the LineageOS
   update directory, SELinux policy files, `sqlite3`, `/data/storage_area`,
   `/data/ssh`, the module's native libraries, the Zygisk libraries and the
   module's `libstagefright.so` paths that were not patched; the LKM fallback
   writes to `/proc/susfs_path` and `/proc/susfs_map`.  `/system/lib64`,
   `/system/lib` and the matching APEX `libstagefright.so` copies are removed
   from this list by the installer when their symbol patch succeeds, because
   hiding the core media library breaks streaming media and can make apps such
   as Termux:X11 unusable; they stay visible and are patched instead;
6. `post-mount.sh` registers every patched file under the module's `apex/`
   tree with `/data/adb/metamodule/hybrid-mount vfs rule add`.

When SUSFS is provided as a kernel module (LKM), path/map registration uses
`/proc/susfs_path` and `/proc/susfs_map`.

> **Note:** The direct `build.prop` rewrite happens during installation and
> requires the system partitions to be unlocked (writable) at that time.  If a
> partition cannot be remounted read-write, the installation skips those file
> edits; `boot-completed.sh` still applies the fixed runtime property spoofing
> and lineage property cleanup listed above, while `build.prop` model,
> fingerprint and security-patch fixes require the installation-time rewrite.

The `pm` and `service` wrappers only rewrite output for application processes
(uid >= 10000); root/shell still sees the original output.  The boot steps are
written to be repeatable; the installer is also safe to run again.  Unlike the
in-process hooks, the property rewrites and SUSFS registrations are global.

## Kernel-side path hiding

`scripts/kernel_patch/add_sus_lineage_hide.sh` applies the procfs complement to
a kernel source tree: with `CONFIG_KSU_SUSFS` it follows SUSFS visibility — only
processes flagged umounted by KernelSU (non-root-granted apps with "Umount
modules" enabled, plus isolated processes) are rewritten, excluding root-granted
apps such as Termux and apps selected in `set_sus_path_uid_filter`; without
SUSFS it falls back to application UIDs (>= 10000).  The path strings printed by
`/proc/<pid>/fd/*`, `/proc/<pid>/map_files/*`, `/proc/<pid>/maps`, `smaps` and
`numa_maps` are rewritten so they never contain the LineageOS identifiers.  The
patcher is semantic (it locates functions, not line numbers) and idempotent, so
trees with vendor or SUSFS modifications work as well.  It adds the
`CONFIG_KSU_SUSFS_LINEAGE_HIDE` switch in KernelSU's Kconfig (default y):

```bash
scripts/kernel_patch/add_sus_lineage_hide.sh /path/to/kernel          # apply
scripts/kernel_patch/add_sus_lineage_hide.sh --check /path/to/kernel  # status only
scripts/kernel_patch/add_sus_lineage_hide.sh --revert /path/to/kernel # remove
```

It writes `include/linux/lineage_hide.h`, edits `do_proc_readlink()` in
`fs/proc/base.c` and `seq_file_path()` in `fs/seq_file.c`, and backs up edited
files as `*.lineage_hide.bak`.  `lineage` (case-insensitive) becomes an
equal-length `_______` underscore string.  It also neutralizes the `-dirty` suffix in
`scripts/setlocalversion`, so a locally modified tree does not advertise that
state through `uname -r`.  Rebuild and flash the kernel afterwards; only the
displayed string changes, file access and resource loading are untouched.

## KernelSU selinux_hide hardening

`scripts/kernel_patch/selinux_hide_expand.sh` hardens KernelSU's `selinux_hide`
feature, the code that answers application selinuxfs queries from the policy
copy captured at boot instead of the running (KernelSU-modified) policy.  With
the feature enabled (`CONFIG_KSU_SELINUX_HIDE_EXPAND`), the patcher adds guards
to `kernel/feature/selinux_hide/selinux_hide_auto.c` so the fallbacks return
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
`kp`.  These probes are used by environment detectors to confirm
privileged domains (`su`, `adbroot`, root-hiding frameworks) behind the
sanitized policy; refusing them keeps the answer negative no matter which
policy the kernel really runs.  Root and shell processes are not affected.

The patcher applies a pinned contextual patch, also keeps the KSU commit SHA
free of the `-dirty` suffix, and is idempotent: applying it twice reports
“already applied”, and `--check`/`--revert` are available for automation:

```bash
scripts/kernel_patch/selinux_hide_expand.sh /path/to/kernel          # apply
scripts/kernel_patch/selinux_hide_expand.sh --check /path/to/kernel  # status only
scripts/kernel_patch/selinux_hide_expand.sh --revert /path/to/kernel # remove
```

`<tree>` is the kernel source root (KernelSU cloned at `KernelSU/` and
symlinked as `drivers/kernelsu`) or the KernelSU repo root itself.  Edited files
are backed up as `*.selinux_hide.bak`; rebuild and flash the kernel afterwards.

## Build

Install Gradle 8.11.1, JDK 17 and the Android SDK/NDK.  The repository's
`gradlew` delegates to Gradle on `PATH`.

```sh
./gradlew :modules:assembleRelease
sh scripts/package.sh
```

`assembleRelease` builds the Zygisk library for `arm64-v8a` and `armeabi-v7a`
from `modules/zygisk/main/cpp` (manifest at
`modules/zygisk/main/AndroidManifest.xml`).  `package.sh` packs the whole
`modules/` tree together with `LICENSE`, `README.md`, `README.zh-CN.md`,
`changelog.md` and `scripts/` copied from the repository root into the ZIP
with the built `zygisk/arm64-v8a.so`, `zygisk/armeabi-v7a.so` and the C++
helper binaries `local/bin/rename_symbol_{arm,arm64}` and
`local/bin/patch_osversion_{arm,arm64}`, excluding `build.gradle.kts`, generated
build directories (`build/`, `.cxx/`, `.gradle/`) and the development-only
sources/scripts `modules/local/src/rename_symbol.cpp`, `modules/local/src/patch_osversion.cpp`,
`scripts/package.sh` and `scripts/verify_stealth.sh`.  Every packaged file has
a sibling `<file>.sha256` containing its SHA-256 hex digest (no trailing
newline); `customize.sh` extracts the matching checksum from the ZIP and
verifies every file with `sha256sum` before use, aborting on missing checksums
or mismatches.  The bundled binary sources and checksums are listed in
[modules/local/README.md](modules/local/README.md).

`v*` tags are built by GitHub Actions, which publishes `Lineage_Hide.zip` and
updates the root `update.json` on `main`, so Magisk/KernelSU managers offer
module updates from the repository's releases.

## Verification

1. **Module loading**: after a third-party app launches, root logcat (tag `lineage_hide`) should show `enabled uid=<uid> process=<process>` (hook logs come from the root companion to logcat, with no module-root log file); system apps (Settings, SystemUI, `org.lineageos.*`) must not show this line;
2. **ServiceManager**: service enumeration in a third-party app must not contain keyword services; Settings and other system apps still see them;
3. **Resource package**: in a third-party app, `getIdentifier("config_enableLiveDisplay", "bool", "lineageos.platform")` returns `0`; system apps still return the real ID;
4. **Features**: in a third-party app, `hasSystemFeature("org.lineageos.livedisplay")` and `hasSystemFeature("org.lineageos.accessories")` are both `false`, and `getSystemAvailableFeatures()` contains no real `org.lineageos.*` names;
5. **Broadcasts**: sending `lineageos.intent.action.REFRESH_PREFERENCE` from a third-party app does not throw, and the received broadcast action has been replaced with an equal-length value (it no longer matches `lineageos.*`);
6. **Reflection constant**: in a third-party app, `AssetManager.class.getDeclaredField("LINEAGE_APK_PATH")` throws `NoSuchFieldException`; system apps still see it;
7. **SUSFS registration**: `ksu_susfs` registration status is available in the manager/SUSFS state; app `/proc/self/maps` must not show module `.so` files or lineage paths;
8. **Kernel patch**: procfs path output for `/proc/self/fd/*` and related paths containing keywords is rewritten to equal-length underscores (`_______`); root processes are unaffected;
9. **Service list**: third-party app `service list` contains no `lineage` service names (matching substrings become `_______`; OnePlus 8T returns the static 392-entry list); root/shell still sees the original output;
10. **pm command**: third-party app `pm list packages` output contains no `lineage` (shown as equal-length `_______` underscores); root/shell still sees the original output;
11. **Bootloader properties**: `getprop ro.boot.flash.locked` is `1`, `ro.boot.verifiedbootstate` is `green`, `ro.boot.vbmeta.device_state` is `locked`, `ro.boot.vbmeta.avb_version` is `1.4`, `ro.boot.vbmeta.hash_alg` is `sha256`, `ro.boot.vbmeta.size` is `4096`, `ro.build.type` is `user`, `ro.build.tags` is `release-keys`, `ro.debuggable` is `0`, `ro.force.debuggable` is `0`, `ro.secure` is `1`, `ro.adb.secure` is `1`, `ro.config.ringtone` is `unknown`, `init.svc.adb_root` is empty, and `ro.bootmode` must not contain `recovery`; `getprop ro.build.fingerprint` must still contain `:user/` (not the bare value `user`), and `ro.build.flavor` must not be truncated to `user`;
12. **libstagefright symbols**: after successful patching, `/system/lib64/libstagefright.so`, `/system/lib/libstagefright.so` and the matching APEX copies no longer export `_ZN7android15ANetworkSession10threadLoopEv`, while media playback and the rest of the library keep working; if patching fails, the original library keeps its SUSFS path-loop fallback;
13. **Tricky Store**: if installed, `classes.dex` no longer contains the `160000` fallback and Tag 705 `osVersion` reports `<Android release>0000` (the patcher keeps `classes.dex.orig`);
14. **KSU privileged probes**: after enabling `selinux_hide`, app probes for blocked contexts such as `u:r:adbroot:s0`, `u:r:su:s0`, `u:r:magisk:s0`, and `u:r:ksu:s0` through `/sys/fs/selinux/context`, `/sys/fs/selinux/access`, setprocattr or the App Zygote `NETLINK_SELINUX` socket `security.selinux` setxattr path all return `EINVAL`; root/shell processes are unaffected;
15. **Douyin**: Douyin launches normally and passes its environment checks (see the screenshots above);
16. **Build.HARDWARE**: when `build_hardware` is set in `config.json`, a restarted third-party app reports the configured value for `android.os.Build.HARDWARE`; an empty value keeps the original.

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
- **Patch `libstagefright.so`, don't hide it.** The installer uses the bundled
  C++ `rename_symbol` helper (source `modules/local/src/rename_symbol.cpp`) and renames
  the detector symbol in place (same string length, ELF layout preserved, GNU/SysV
  hash tables and bloom filter updated, replacement name seeded from
  `/dev/urandom` per installation, mode/xattrs/timestamps preserved, and
  unchanged libraries are not overlaid).  Patched system and APEX copies stay
  visible; `post-mount.sh` wires the APEX copies with Hybrid Mount VFS rules.
  If patching fails, the installer leaves that library's SUSFS path-loop entry
  in `boot-completed.sh` as a fallback.
- **Hybrid Mount VFS is mandatory.** The installer checks
  `hybrid-mount vfs-doctor`, unloads the previous module mount/rules before
  extracting, and writes `default_mode = "vfs"` for the module rule with the
  bundled `yq`.
- **Never keep the companion socket past `preAppSpecialize`.** Zygisk Next
  1.3.4+ treats a `connectCompanion()` fd still open when the callback returns
  as a module FD leak, shows `module(s) with issue` in its `module.prop` status
  and forcibly closes the fd. The module therefore calls `log_detach()` before
  returning from `preAppSpecialize`; only hook-installation logs from that
  callback are emitted to logcat.
- **The OnePlus 8T service list is a fixed snapshot.** When a ROM update
  changes the service set, the wrapper must be regenerated to match.
- **`service.orig` is a compatibility tradeoff.** The wrapper runs as the
  application uid, so it must execute the original binary with that uid; the
  backup cannot be hidden from the same uid. A detector that knows the path can
  invoke it directly. The static `service list` path and the output scrubber
  cover the normal probes; treat the raw path as residual, not as a secret.
- **Bundled helpers stay offline.** `curl`, `jq`, `yq` and the C++ build
  helpers (`rename_symbol`, `patch_osversion`) are shipped in the module ZIP
  for both ARM variants (`_arm` / `_arm64`), and the installer picks the pair
  matching `$ARCH`, so installation and patching work without device-side
  tools; external binary provenance and checksums live in
  `modules/local/README.md`.
- **Without the kernel patches**, native scanners can still observe ROM files,
  mappings and properties from application processes.

## Directory structure

```
modules/                     Magisk/KernelSU module source
  module.prop                module identity (id=lineage_hide)
  config.json                installer/boot/WebUI-managed settings (packages, build_hardware, SUSFS arrays)
  webroot/index.html         Module WebUI (overview/config/logs/theme tabs)
  build.gradle.kts           Gradle build; points to zygisk/main/cpp
  customize.sh               installer (checks, VFS setup, wrappers, build.prop, staged stagefright, Tricky Store)
  post-mount.sh              post-mount hook: registers patched APEX copies with Hybrid Mount VFS
  boot-completed.sh          boot-completed stage: system_packages refresh, property spoofing, ksu_susfs registration
  system/bin/pm              pm wrapper (application output scrubbing)
  system/bin/service         service wrapper (OnePlus 8T static list + output scrubbing)
  local/README.md            helper binary provenance and checksums (English)
  local/README.zh-CN.md      helper binary provenance and checksums (Chinese)
  local/bin/{curl,jq,yq}_{arm,arm64}  bundled ARM/ARM64 external helper binaries for the installer
  local/src/
    rename_symbol.cpp        C++ source for the install-time ELF symbol renamer (built as local/bin/rename_symbol_{arm,arm64})
    patch_osversion.cpp      C++ source for the Tricky Store classes.dex osVersion patcher (built as local/bin/patch_osversion_{arm,arm64})
  zygisk/main/
    AndroidManifest.xml      manifest used by the Gradle module
    cpp/                     Zygisk native code
      entry.cpp              injection decision (uid + config.json package lists) and specialization entry
      config.{h,cpp}         minimal config.json parser for package lists and build_hardware
      build_hook.{h,cpp}     optional Build.HARDWARE override for injected apps
      binder_hook.{h,cpp}    ServiceManager BinderProxy JNI hook and filtering
      service_filter.{h,cpp} service name matching
      service_cache.{h,cpp}  sCache cleanup
      resource_hook.{h,cpp}  resource package hiding
      feature_filter.{h,cpp} system features
      broadcast_filter.{h,cpp} protected broadcasts
      reflection_filter.{h,cpp} LINEAGE_APK_PATH reflection
      log.{h,cpp}            logging (root companion -> logcat tag lineage_hide)
scripts/
  package.sh                 package Lineage_Hide.zip (development only, not packaged)
  verify_stealth.sh          ELF symbol and /proc maps helper checks (development only, not packaged)
  kernel_patch/
    add_sus_lineage_hide.sh  kernel procfs path and dirty-suffix scrubbing patch
    selinux_hide_expand.sh   KernelSU selinux_hide privileged-context & setxattr probe guards
images/                      README screenshots (demo and test results)
```

## License

Copyright (C) 2026 GitHub@3515615107.

This project is licensed under the GNU General Public License v3.0; see
[LICENSE](LICENSE).
