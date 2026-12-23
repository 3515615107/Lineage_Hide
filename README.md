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

1. Use **BakaSU** with **SUSFS** enabled and a metamodule that redirects paths
   inside the kernel: Hybrid Mount (`meta-hybrid_mount`) or NoMount; without one,
   `libstagefright.so` keeps a symbol of the ROM; installer output is shown in a single
   language selected from system properties, and a localized Chinese or English
   `module.prop` description is written;
2. Flash `Lineage_Hide.zip` in the BakaSU module manager and reboot.  The module
   requires **Android 15 (API 35) or newer**; the installer also checks the
   kernel options `CONFIG_KSU_SUSFS_LINEAGE_HIDE=y` (informational) and
   `CONFIG_KSU_SELINUX_HIDE_EXPAND=y`, and offers a volume-key shortcut to the
   patcher page when the latter is missing.  Prompts are skipped after 30
   seconds;
3. A Zygisk implementation is required (Zygisk Next on BakaSU/KernelSU); apply
   the three settings in "Important Zygisk Next settings" below;
4. Full hiding also needs the two kernel patches under `scripts/kernel_patch/`,
   described below; integrate the kernel from BakaSU's **`main`** branch for
   maximum compatibility support;
5. Updates are checked during installation and require a reboot; see
   [changelog.md](changelog.md) for changes.

## Compatibility

- **Requires BakaSU + SUSFS + Hybrid Mount (VFS) or NoMount**:
  - KernelSU, APatch and their forks work, Magisk does not.  The installer aborts
    if there is no SUSFS at all, and warns if it does not answer: some root managers
    have a switch for it.  `ksud susfs` serves if there is no `ksu_susfs`;
  - Hybrid Mount 6.2.1 or newer must pass `hybrid-mount vfs-doctor`; the installer
    configures the module's rule in `/data/adb/hybrid-mount/config.toml` with
    `default_mode = "vfs"`.  NoMount needs no configuration.  If neither works, the
    installer warns and leaves out what needs it;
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
  - it scans every `build.prop` under `/product`, `/system`, `/system_ext`,
    `/vendor` and `/odm` during installation: `userdebug` becomes `user`,
    `ro.product.*.model` values are normalized (except the stock value
    `mainline`), `*.build.fingerprint` is set to the vendor's fingerprint
    shipped with the ROM, `ro.build.description` is made to match it,
    `ro.product.product.device` is set from `ro.lineage.device`, and
    `ro.vendor.build.security_patch` gets the current security patch date.  Only
    when the ROM ships no stock fingerprint is one generated as
    `<brand>/<name>/<device>:<release>/<id>/<incremental>:user/release-keys`.
    The originals are kept in `/data/adb/lineage_hide/backup`.  Read-only files
    stay as they are; the properties are corrected at boot in any case;
  - it patches `libstagefright.so` into a temporary staging tree first; only a
    successful, non-empty `rename_symbol` output (without the detector symbol)
    is moved into the module directory.  `post-mount.sh` registers the APEX
    copies as VFS rules.  The library is never hidden, even if patching fails.
    After an OTA the copies no longer match the system, so `post-fs-data.sh`
    removes them, and `boot-completed.sh` patches the new library for the next
    start;
  - if `/data/adb/modules/tricky_store/classes.dex` exists, the installer
    patches TEESimulator-RS's Tag 705 `osVersion` fallback to
    `<Android release>0000` with the bundled C++ `patch_osversion` helper and
    keeps the original in `/data/adb/lineage_hide/backup`;
  - it writes the installed system packages to `config.json` in the module
    directory.  Versions up to 4.0 disabled the browser `org.lineageos.jelly`; an
    update enables it again;
  - it searches for the ROM's files, so that they are hidden from the first boot
    on;
  - removing the module restores the changed files, unless an update replaced
    them in the meantime;
- **SUSFS has a single UID filter for all modules**, and this module replaces it
  on every boot.  Add packages that another module exempts in the WebUI
  (`susfs_visible_packages` in `config.json`).  If something else replaces the
  filter in the first five minutes after the boot, the module sets its own again,
  because the ROM's own apps would lose access to their files;
- **Sensitive Props Mod (`sensitive_props`) clashes with this module.**  Tested with
  v6.6.0-hexpatch, whose `service.sh` "deletes" the properties of known ROMs after the
  unlock and then once an hour, by changing a part of their name in memory.  All
  properties below that part go with it: in a test, deleting `ro.boottime.adb_root` and
  `init.svc_debug_pid.adb_root` that way left about 300 others that nothing can look up,
  though they are still listed, which is a trace in itself.
  - This module removes the ROM's properties first, so that nothing is left to delete,
    and copes with what the other one has left behind.  It cannot repair the damaged
    properties; the next restart does.
  - Better avoid the overlap.  Newer sources have a switch for that cleaner,
    `propscleaner_cron=false` in `/data/adb/modules/sensitive_props/config.prop`.  The
    version number is the same; if the file has no such line, disable the module in the
    root manager.
  - Expect the same from other tools that "hexpatch" or "stealth delete" properties;
- If the module mount or `/system/bin/service` / `/system/bin/pm` path is still
  exposed after installing the module, install the MetaModule:
  <https://kernelsu.org/guide/metamodule.html>;
- On OnePlus EU models, install the official App Market or some apps' feature
  checks will be triggered:
  <https://www.oppomobile.com/m/store.html>;
- **If some applications fail to open**, switch to this Zygisk Next build:
  <https://t.me/c/2022002916/124739> (members of that channel only) — the newer Zygisk injection
  implementation has a spin issue when injecting 360-hardened apps; also apply
  "Important Zygisk Next settings" below.

## Recovery

If no app survives its start with the module, which also means that there is no
keyboard to unlock the device with, the module switches itself off for the next
start and says so in the module manager.  Restarting the device, however often,
does not switch it off.  If Zygisk has not loaded the module, the module manager
says so, too.

If the device does not start or an app misbehaves after an installation:

- Press Volume Down more than three times after the first boot screen.
  KernelSU then starts in safe mode, with all modules disabled.
- With a root shell, for example over adb, run
  `ksud module disable lineage_hide` and reboot.
- The **Logs** tab of the WebUI, or `logcat -d -s lineage_hide` as root, shows what
  the boot scripts skipped and why.

Nothing on the system partitions keeps the device from starting without the
module.  Uninstalling it restores the files it changed.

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
  properties with `resetprop`.  If no tool answers, but an LKM offers
  `/proc/susfs_path` and `/proc/susfs_map`, it writes to these;
- what the version of SUSFS can do is tested, not assumed.  Early tools report
  success for commands that they do not know, so the UID filter counts only once a
  file is hidden from ordinary apps and not from the ROM's own.  Files are redirected
  with SUSFS from 2.4.0 on, because earlier versions redirect every process or
  have errors that can crash the kernel, and otherwise with NoMount;
- it also hides the module's own `zygisk/arm64-v8a.so`,
  `zygisk/armeabi-v7a.so` and the Zygisk library from application
  `/proc/self/maps`.  Some Zygisk implementations copy the library to anonymous
  memory; it then maps its code from the hidden file, so that no executable
  memory without a file is left;
- `/proc/<pid>/fd/*` readlink targets inherited from zygote are replaced by the
  Zygisk part, see "Inherited descriptors" below.  The kernel patch from
  `scripts/kernel_patch/add_sus_lineage_hide.sh` additionally covers `maps` and
  processes the module does not run in; SUSFS alone does not rewrite them.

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
| ServiceManager services | `BinderProxy.transactNative` JNI hook; enumeration and debug replies are replaced by a filtered copy, direct app lookups are rewritten in a private request copy. Covers the services that are named after the ROM or whose interface is, such as `profile` |
| Resource package | AssetManager name/ID lookups by the app treat the resource packages of the ROM, such as `lineageos.platform`, as absent |
| System features and libraries | `hasSystemFeature` requests, of native code as well, are rewritten; the features and the shared libraries of the ROM are removed from the lists |
| Installed packages | the ROM's packages are missing from the replies of PackageManager, LauncherApps, AppWidget, input method, spell checker, accessibility, device idle, backup, usage statistics and WebView services. Requests that name one, also to start or bind a component, are rewritten, so the server answers as for an unknown package. Overlay paths, ROM permissions and components that the ROM added are removed from the packages that stay visible. If only a hidden app handles an intent, for example the camera, the system's app chooser takes its place, so the intent still works |
| Signing certificate | certificates with a ROM as their subject are replaced by a well-formed one of the device manufacturer with another key and digest |
| Framework resources and classes | strings and asset paths that name the ROM's apps, classes that the ROM added, and the ROM's jar in `SYSTEMSERVERCLASSPATH` |
| Files | SUSFS hides them from ordinary apps; files that stock builds have, too, are redirected to a neutral copy of the same size |
| Native code and commands | `system_server` applies the same rules to its answers (packages, features, permissions, `cmd package`, `cmd settings`), so native code gets no other answer than Java code |
| Lists of services | the ROM's services are not on the lists of `service`, `cmd` and `dumpsys`; they still work |
| Property index | `/dev/__properties__/property_info` and its counterpart in `appcompat_override` no longer list the properties of the ROM, nor the SELinux types that it has added; the names of deleted properties are gone from the areas, too |
| Permissions and settings provider | `getPermissionInfo` for ROM permissions, and whatever tells whether a provider such as `lineagesettings` exists (looking it up, observing it, asking for a type or a permission, granting access to it in an intent), behave as on a device without them |
| Inherited descriptors | ROM-named APKs that zygote keeps open are replaced by copies with a random name |
| `android.os.Build` | fields that zygote cached before the properties were corrected are updated |
| Protected broadcasts | actions of the ROM are replaced in a private copy of outbound `IActivityManager` requests |
| Reflection constant | constants of `AssetManager` that name the ROM, such as `LINEAGE_APK_PATH`, are removed from `getDeclaredField`, `getField` and the `getDeclaredFields` family (AssetManager only) |
| `Build.HARDWARE` | when `build_hardware` is non-empty in `config.json`, injected app processes override `android.os.Build.HARDWARE` with that value |

All in-process channels are process-local and never write into Binder reply
buffers.  Replaced request names keep their length.  While `system_server`
filters, apps leave its answers alone, so nothing is filtered twice.

The packages are determined at boot and stored in `hidden_packages.txt` in the
module directory.  Only system packages can be on that list, so no app that a
user installed is hidden because of its name.  The output of `cmd package` is
text: it lists such an app, but drops other lines that mention a package starting
like those of the ROM, for example with `org.lineageos.`.

### What belongs to the ROM

The module has no list of packages, services or files of a certain ROM.  The
installer and, on every boot, `boot-completed.sh` ask the device
(`RomPackages.java`):

- **Its name** comes from the certificate of the package `android`, from
  `ro.build.flavor` and from the packages that share a name with properties of the
  build.  It counts if packages of the device use it and Android itself does
  not.  A name that is also an ordinary word, such as "evolution", counts only as a whole
  word in other names, and never in those of the manufacturer's properties:
  `org.evolution.settings`, but not `vendor.battery.voltage`.  `rom_names` in
  `config.json` adds names that cannot be found this way: parts that LineageOS
  took over from other projects, such as Seedvault, and names of related ROMs.
- **Its packages** are the system packages with such a name, and those that were
  signed with the keys of the ROM although their name is neither one of Android's
  nor one that the vendor partition, which comes from the manufacturer, uses.
  On a device with the manufacturer's own system, nothing has these signs.
- **Hidden** are these packages, services and features with such a name, and the
  resource packages, broadcasts, permissions and property types that go with
  them.
- **The ROM's own apps** are those with its signature and the parts of Android in
  APEX modules.  They keep seeing everything.
- **A file that another app cannot start without**, such as a shared library,
  stays visible, whatever its name.
- **A file that stock builds have, too**, is never missing: apps get a neutral
  copy, whose checksums are right if it is a JAR.  A configuration file is hidden only if it
  is about nothing but the ROM.

Only the app's own code is kept from finding classes, services, providers and
resources of the ROM.  Android's code in the same process still finds them,
because a ROM may depend on them wherever an app runs.

### The filter in system_server

The hook in an app's process only covers the framework's Java classes; native
code can ask `system_server` without them.  The Zygisk part therefore also runs
in `system_server`: when a service such as `package` is registered at Android's
service manager, a wrapper takes its place.  It passes the calls of the system,
of root and of the ROM's own apps on unchanged, and applies the same rules as
the hook to those of all other apps.

Code in `system_server`, Android's own and that of modules such as HMA-OSS, relies
on the class of a service, so it must never get a wrapper.  Service and wrapper
are therefore exchanged where a Binder object leaves or enters the process.  This
takes four JNI methods of the framework: those that write and read a Binder
object, the one for outgoing Binder calls, which registers services, and that of
`ServiceManager.waitForService()`.  No method of a service is hooked.

A mistake there could keep the device from starting.  The root companion of the
module therefore writes `starting` to `system_filter` in the module directory
before `system_server` gets the filter, and `on` once the device has been
unlocked and in use for three minutes.  If it finds `starting` on the next start,
that one runs without the filter (`off 1`), and the hook in the apps filters what
it can, as in earlier versions.  The start after that tries again.  A confirmed
`system_server` that crashes within a day, in the same boot, counts as a failure,
too.  Once Android has started (`booted`), only a crash in the log counts:
restarting the device or only Android does not, not even from the lock screen.
After two failures without a stable run in between (`off 2`) the filter pauses for
four boots and tries again; every further failure doubles the pause, up to 64
boots.  The WebUI shows the state.

The apps rely on this filter only after `boot-completed.sh` has asked for the
packages as one of the installed apps and got a filtered answer
(`system_filter_checked`).  Until then, and if the check fails for whatever
reason, they filter for themselves.  After an OTA the filter pauses for one boot,
until the module has looked at the new framework.

### What remains visible

- Native code can ask the service manager for debug information, which lists all
  services, and can look up `profile`, a service that LineageOS allows every app
  to use.  While `system_server` runs without its filter, native code and `cmd`
  see the packages as well.
- An app that the user lets read notifications or the screen sees what the ROM's
  apps show there.  On some older releases of Android, an app with usage access
  finds the ROM's apps among the usage events.
- The APKs of AOSP components are signed by the ROM.  They must stay readable, so
  an app that parses `framework-res.apk` or `framework.jar` itself still finds
  the certificate or ROM-only strings.  The same goes for `libandroidfw.so`,
  `libandroid_runtime.so` and `linker64`, which every process has in memory; a
  file that differs from memory would be easier to notice than the string.
- `sys.lineage_settings_*_version` exists again once a LineageOS setting has been
  changed after the boot.  Deleting it again would leave the ROM's apps with
  outdated settings.  The gap that a deleted property leaves in an area shared
  with others stays, because closing it would move properties that are in use.
- Native code can look up ROM classes with `FindClass`, and so can an app that gets
  Android's own code to look for one.
- `queryIntentActivities` returns the system's app chooser when only a hidden app
  can take a picture or record a sound.  Without it, apps would find no camera;
  a stock device names a camera app instead.  Installing another camera app
  avoids it.
- An app can see that a descriptor it inherited, named like the idmap of an
  overlay, holds an APK.
- A certificate with another name no longer matches its own signature.  An app that
  verifies the certificate of a system app finds out that it was changed, but not
  what it said.
- An app can open, observe and query a provider that a ROM app exports to everybody, if it
  knows the name.  Otherwise it could not open files that such an app shares.
- If a ROM is named after an ordinary word that the manufacturer's properties use as well,
  such as "voltage", the index of the properties keeps the word.
- The kernel's version string, and the host and the date of the build
  (`ro.build.host`, `ro.build.date`), if they name the ROM's author rather than the
  ROM.
- SELinux types such as `adbroot` can be queried from an App Zygote.  Only the
  [kernel patch](#kernelsu-selinux_hide-hardening) can deny them.
- AOSP apps that a stock Pixel does not have, and the absence of Google's own.
- An ordinary app that starts `app_process` itself cannot load framework
  resources there, because `org.lineageos.platform-res.apk` is hidden from it.

## Injection scope and configuration

The module injects a process when:

1. its uid is an application uid (`>= 10000`), and
2. its package is neither a system package, nor the current launcher, nor
   excluded in `config.json`.

The package is taken from the app's data directory; a process name is chosen by
the app and proves nothing.  Isolated processes have a user ID of their own and always
count as ordinary apps, and so does an App Zygote without a data directory.

System packages and user exclusions are stored in `config.json` in the module
root:

- `system_packages`: generated by `customize.sh` from `pm list packages -s` plus
  the current launcher, and refreshed automatically by `boot-completed.sh` on
  every boot; packages in this list are treated as system apps;
- `exclude_packages`: additional third-party packages to skip injection.  They
  see the ROM, but not the files that SUSFS hides.  `system_server` reads the
  list when it starts, so a change needs a reboot;
- `rom_names`: names of ROMs and their parts, in lower case and with at least four
  characters, in addition to what the device tells; see "What belongs to the ROM";
- `build_hardware`: optional `Build.HARDWARE` override for injected app
  processes (empty keeps the original value);
- `susfs_find_roots`, `susfs_find_patterns`, `susfs_hide_paths`: paths to hide in
  addition to those that `boot-completed.sh` detects on its own.
  `libstagefright.so` is ignored here, because hiding it breaks apps;
- `susfs_visible_packages`: apps from which SUSFS hides nothing, for example a
  backup tool.  They also see root traces that other modules hide.

An update of the module keeps what you have added to these lists and removed from them, and
brings its new defaults, also one from 4.0.

If `config.json` is missing or invalid, or `system_packages` is empty, the module
does nothing in any app, because it could not tell the system's apps from others.
`FORCE_DENYLIST_UNMOUNT` is requested for ordinary apps, but not for those that you have
granted root, and not for App Zygotes.

The SUSFS filter is shorter, because an exempt package sees everything that any
module hides: the packages that were built with the ROM, the launcher and the
packages in `susfs_visible_packages`.  Google's own apps, such as Play services and
the Play Store, have another signature and are not exempt; they check the
integrity of the device.

The ROM's own apps are injected for one purpose: `SystemProperties.get()`
returns the values that `boot-completed.sh` deletes for everybody else.  Without
them the LineageOS Updater asks its server for a device without a name.

The module includes a WebUI (`webroot/index.html`) with four bottom tabs:

- **Overview**: system information, installer/runtime results, the five Zygisk
  Hidden channels and SUSFS information;
- **Config**: a scrollable three-row list of third-party apps whose checkboxes
  immediately save `exclude_packages` (reboot to apply), a
  `Build.HARDWARE` override field, plus editors for the SUSFS scan
  roots/patterns, hidden paths and exempt apps.  Each SUSFS card has a circular
  save button that writes the config and runs `hide-files.sh --now`
  to re-register hiding immediately;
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
SUSFS, the VFS backend and the kernel config options, checks for module updates,
unloads old mount rules, extracts the scripts/tools/Zygisk libraries, merges the
previous `config.json`, patches `libstagefright.so`,
sets the module's Hybrid Mount rule to `vfs`, creates the descriptor aliases,
updates the `build.prop` files under `/product`, `/system`, `/system_ext`,
`/vendor` and `/odm`, optionally patches Tricky Store's `classes.dex`, installs
the WebUI and the runtime `jq` binary, and searches for the ROM's files.
`post-fs-data.sh` checks the aliases and the patched
libraries against the installed ROM, before anything is mounted or, on APatch, right
after it, and lists the
apps that get unfiltered answers from `system_server`.  `boot-completed.sh` refreshes `system_packages` and handles the runtime
state; its property part is in `properties.sh`:

1. waits for CE storage (`sys.user.0.ce_available`) and refreshes the package
   lists;
2. spoofs bootloader/verified-boot state: `ro.boot.flash.locked=1`,
   `ro.boot.verifiedbootstate=green`, `ro.boot.vbmeta.device_state=locked`;
   `ro.boot.vbmeta.{avb_version,hash_alg,size}` are filled in only when missing.
   `ro.debuggable`, `ro.force.debuggable`, `ro.secure`, `ro.adb.secure`,
   `ro.build.type`, `ro.build.tags`, a recovery `ro.bootmode` and
   `ro.config.ringtone` are corrected if they exist.  `ro.rom.version`, `ro.build.version.ota` and
   `ro.build.ota.versionname` are added on OnePlus, OPPO and realme only;
3. replaces `userdebug`, `test-keys` and `dev-keys` in the remaining values, sets
   `ro.product.*.model`, every `*.build.fingerprint`,
   `ro.build.description`, `ro.product.product.device` and
   `ro.vendor.build.security_patch`, makes the
   build id and incremental agree with the fingerprint, and deletes properties
   whose name contains a name of the ROM or scrubs the value.  A property that
   already has the right value is not written.  A deletion
   leaves a gap, so an area without other properties is rebuilt.  The names are
   replaced in both property indexes and in the areas;
4. logs whether `system_server` runs without its filter, and registers the ROM's
   services of other processes again without a dump priority, which takes them
   off the lists of `service list`, `cmd -l` and `dumpsys -l`;
5. sets the SUSFS UID filter to the packages described above and hides, for
   everyone else, the directories of the ROM's packages, everything below the
   system partitions and `/data/resource-cache` that is named after the ROM, the
   matches and paths of `config.json` (by default `addon.d`, the LineageOS update
   directory, `/data/adbroot`, `sqlite3`, `/data/ssh` and update scripts), and
   configuration files that only a ROM has.
   Files that a stock build has, too, must not be missing: configuration, licence
   notices, `services.jar` and compiled system code are redirected
   (`add_open_redirect`) to a copy of the same size with neutral contents.  This
   leaves out files that name libraries of the ROM, and those that every process
   has in memory.  The copies need about 55 MB on a Pixel 9a; if storage is short,
   large files keep their contents.  The module's native libraries and the Zygisk
   libraries are hidden from memory maps.  Without a UID filter the package directories stay
   visible, because the ROM's own apps would break.  Files that zygote holds
   open are hidden only when a running process proves that the aliases are in
   use, no other one holds an original, and the module has run in an App Zygote: not every Zygisk loads
   modules there, and the tabs of a browser, for example, would crash.  The proof is kept
   until Zygisk is updated.  This is `hide-files.sh`; it searches in a mount namespace of its own,
   without what other modules have mounted over files of the ROM, because Zygisk
   removes those mounts from ordinary apps, too.  It saves what it has found, and
   `service.sh` hides the same files in the next boot before the unlock.  The
   installer creates the first list.  After an OTA the list of the old build is
   used, with new copies; files that are new are hidden after the unlock.
   `libstagefright.so` is never hidden: system libraries link against it,
   and hiding it breaks streaming media and keeps `app_process`, and with it
   Termux:X11, from starting;
6. `sepolicy.rule` removes the transition from `shell` to the `su` domain, which
   only debug builds have.  Root solutions use domains of their own;
7. `post-mount.sh` registers every patched file under the module's `apex/`
   tree with Hybrid Mount (`vfs rule add`) or NoMount (`nm rule add`).

`uninstall.sh` reverts the persistent changes when the module is removed.

### Inherited descriptors

Zygote keeps overlay APKs such as `/vendor/overlay/LineageSdkOverlay*.apk` and
`/system/framework/org.lineageos.platform-res.apk` open, and every app inherits
them.  Hiding only their paths has two problems: `readlink` on `/proc/self/fd`
still prints the name, and an App Zygote aborts because it has to reopen every
inherited file by path.

The installer therefore copies these files to `/data/resource-cache` under a
random name, and `fd_aliases` in the module directory maps the originals to the
copies.  While a process specializes, the module opens the copy and places it on
the same descriptor number with `dup3()`.  Content, offset and ownership of the
number stay the same.

Any app can test whether a path in `/data/resource-cache` exists, so no copy has
a name that another device would have.  `/data/adb/lineage_hide/copies` records
them; `post-fs-data.sh` and `uninstall.sh` remove those no longer in use.

> **Note:** The direct `build.prop` rewrite happens during installation and
> requires the system partitions to be unlocked (writable) at that time.  If a
> partition cannot be remounted read-write, the installation skips those file
> edits; `boot-completed.sh` still applies the fixed runtime property spoofing
> and lineage property cleanup listed above, while `build.prop` model,
> fingerprint and security-patch fixes require the installation-time rewrite.

The filter in `system_server` only concerns application processes (uid >= 10000,
also in other user profiles); root and shell get the original answers.  The lists
of services are the same for everybody.  The boot steps are written to be repeatable; the installer is also safe to run again.  Unlike the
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
`kp`, and every type whose name contains `lineage`, `livedisplay` or `adbroot`,
as well as `custom_version_prop`.  These probes are used by environment detectors to confirm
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
2. **ServiceManager**: service enumeration in a third-party app must not contain ROM services, and their number matches a stock build; Settings and other system apps still see them;
3. **Resource package**: in a third-party app, `getIdentifier("config_enableLiveDisplay", "bool", "lineageos.platform")` returns `0`; system apps still return the real ID;
4. **Features**: in a third-party app, `hasSystemFeature("org.lineageos.livedisplay")` and `hasSystemFeature("org.lineageos.accessories")` are both `false`, and `getSystemAvailableFeatures()` contains neither `org.lineageos.*` names nor placeholders;
5. **Broadcasts**: sending `lineageos.intent.action.REFRESH_PREFERENCE` from a third-party app does not throw, and the received broadcast action has been replaced with an equal-length value (it no longer matches `lineageos.*`);
6. **Reflection constant**: in a third-party app, `AssetManager.class.getDeclaredField("LINEAGE_APK_PATH")` throws `NoSuchFieldException`; system apps still see it;
7. **SUSFS registration**: `ksu_susfs` registration status is available in the manager/SUSFS state; app `/proc/self/maps` must not show module `.so` files or lineage paths;
8. **Kernel patch**: procfs path output for `/proc/self/fd/*` and related paths containing keywords is rewritten to equal-length underscores (`_______`); root processes are unaffected;
9. **Service list**: third-party app `service list` and `dumpsys -l` contain no ROM services, for root and shell either;
10. **cmd and pm**: third-party app `pm list packages`, `cmd package list packages` and `cmd -l` contain no ROM names; root/shell still sees all packages;
11. **Bootloader properties**: `getprop ro.boot.flash.locked` is `1`, `ro.boot.verifiedbootstate` is `green`, `ro.boot.vbmeta.device_state` is `locked`, `ro.boot.vbmeta.{avb_version,hash_alg,size}` are not empty, `ro.build.type` is `user`, `ro.build.tags` is `release-keys`, `ro.debuggable` is `0`, `ro.secure` is `1`, `ro.force.debuggable`, `ro.adb.secure` and `ro.config.ringtone` are `0`, `1` and `unknown` if they exist, `init.svc.adb_root` is empty, and `ro.bootmode` must not contain `recovery`; `getprop ro.build.fingerprint` must still contain `:user/` (not the bare value `user`), and `ro.build.flavor` must not be truncated to `user`;
12. **libstagefright symbols**: after successful patching, `/system/lib64/libstagefright.so`, `/system/lib/libstagefright.so` and the matching APEX copies no longer export `_ZN7android15ANetworkSession10threadLoopEv`, while media playback and the rest of the library keep working; if patching fails, the original library stays in place and visible;
13. **Tricky Store**: if installed, `classes.dex` no longer contains the `160000` fallback and Tag 705 `osVersion` reports `<Android release>0000` (the original is in `/data/adb/lineage_hide/backup`);
14. **KSU privileged probes**: after enabling `selinux_hide`, app probes for blocked contexts such as `u:r:adbroot:s0`, `u:r:su:s0`, `u:r:magisk:s0`, and `u:r:ksu:s0` through `/sys/fs/selinux/context`, `/sys/fs/selinux/access`, setprocattr or the App Zygote `NETLINK_SELINUX` socket `security.selinux` setxattr path all return `EINVAL`; root/shell processes are unaffected;
15. **Douyin**: Douyin launches normally and passes its environment checks (see the screenshots above);
16. **Build.HARDWARE**: when `build_hardware` is set in `config.json`, a restarted third-party app reports the configured value for `android.os.Build.HARDWARE`; an empty value keeps the original;
17. **ROM apps**: Aperture, Etar and the Updater start normally, keep their icons in the launcher, and the Updater finds updates;
18. **Camera**: a website that lets you upload a photo offers the camera in Chrome;
19. **Signature**: `getPackageInfo("android", GET_SIGNING_CERTIFICATES)` in a third-party app returns a certificate that does not name LineageOS;
20. **Descriptors**: `ls -l /proc/self/fd` in a third-party app shows no ROM names, and apps that use an App Zygote, such as Firefox, start normally.

## Design notes

- **Never write into a Binder reply Parcel.** A reply may be a data-reference
  into the binder buffer; rewriting it in place caused `Parcel::writeInt32`
  SIGSEGV in several apps, and in 3.2 still did for `listServices`.  A reply
  is marshalled, filtered and written to a parcel of our own; broadcasts and
  lookups are rewritten in private request copies.  Package replies are read
  with the framework's own classes and written back only after
  `setDataSize(0)`, which releases the binder buffer.
- **Never close fds owned by the resource system.** The overlay/platform-res
  fds inherited from zygote belong to `ZipArchive`; an external `close()`
  triggers fdsan and SIGABRT.  `dup3()` onto the same number keeps the owner.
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
  visible; `post-mount.sh` wires the APEX copies with VFS rules.
- **Do not change build properties before `boot-completed`.** LineageOS derives
  its package cache key from the partition fingerprints and
  `ro.build.version.incremental`; changing them before `system_server` starts
  looks like an OTA on every boot.
- **Never use a backend that shows a mount.** `common.sh` wraps Hybrid Mount and
  NoMount.  The installer unloads the previous rules before extracting and, for
  Hybrid Mount, writes `default_mode = "vfs"` with the bundled `yq`.
- **Never keep the companion socket past `preAppSpecialize`.** Zygisk Next
  1.3.4+ treats a `connectCompanion()` fd still open when the callback returns
  as a module FD leak, shows `module(s) with issue` in its `module.prop` status
  and forcibly closes the fd. The module therefore calls `log_detach()` before
  returning from `preAppSpecialize`; only hook-installation logs from that
  callback are emitted to logcat.
- **Nothing an app can read may explain the module.** Scripts in place of
  programs, comments and fixed file names are easier to find than the ROM.
- **Filter at the source.** What `system_server` does not say needs no filter in
  each program that an app could run.  Replaced commands were easier to notice
  than what they hid, and the originals stayed reachable.
- **Wrap services, do not patch them.** The hooks sit on JNI methods that
  have been the same for years; the methods of PackageManager change with every
  version of Android.  The wrapper exists only outside `system_server`: inside,
  Android itself casts `getService("package")` to the class of the service, and
  the launcher does not start if that fails.
- **Set the SUSFS filter before hiding package directories.** SUSFS hides a path
  from every application UID, the ROM's own apps and the launcher included.
- **Never hide a file that zygote holds open without an alias.** That is every
  static overlay of the framework, not only those with `lineage` in their name.
  One missing file stops every App Zygote, for example that of Firefox.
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
  config.json                settings: packages, build_hardware, names of ROMs, SUSFS arrays; the WebUI edits them
  defaults_4.0.json          the settings that 4.0 came with, for an update from there
  webroot/index.html         Module WebUI (overview/config/logs/theme tabs)
  build.gradle.kts           Gradle build; points to zygisk/main/cpp and zygisk/main/java
  customize.sh               installer (checks, VFS setup, build.prop, staged stagefright, Tricky Store)
  common.sh                  functions shared by the scripts (configuration, VFS backend, fingerprint, aliases, ROM files)
  post-fs-data.sh            brings aliases and patched libraries in line with the ROM
  post-mount.sh              post-mount hook: APEX libstagefright copies
  service.sh                 hides the files that the previous boot has found
  boot-completed.sh          boot-completed stage: system_packages refresh, properties and services
  hide-files.sh              finds the ROM's files and hides them with ksu_susfs
  sepolicy.rule              SELinux rule that user builds do not have
  properties.sh              property spoofing, part of boot-completed.sh
  uninstall.sh               restores build.prop and Tricky Store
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
      binder_hook.{h,cpp}    BinderProxy JNI hook and the table of filtered transactions
      parcel_codec.{h,cpp}   filtering of marshalled replies
      package_filter.{h,cpp} packages, components and certificates in replies
      rom_packages.{h,cpp}   what belongs to the ROM, by the lists that boot-completed.sh writes
      caller.{h,cpp}         whether the app or Android's own code asks
      cert_scrub.{h,cpp}     certificates that name the ROM
      code_mapping.{h,cpp}   maps the code of the library from its hidden file
      environment.{h,cpp}    environment variables
      property_restore.{h,cpp} real property values for the ROM's own apps
      server_filter.{h,cpp}  the same filter in system_server
      start_guard.{h,cpp}    switches it off after a failure
      shell_filter.{h,cpp}   arguments and output of cmd
      fd_alias.{h,cpp}       aliases for inherited descriptors
      build_fields.{h,cpp}   android.os.Build fields
      service_cache.{h,cpp}  sCache cleanup
      resource_hook.{h,cpp}  resource package, asset path and framework string hiding
      reflection_filter.{h,cpp} LINEAGE_APK_PATH reflection and ROM classes
      log.{h,cpp}            logging (root companion -> logcat tag lineage_hide)
    java/                    classes.dex: FilteredService, the wrapper, with RequestIntents; RomPackages and HideServices for boot-completed.sh
scripts/
  package.sh                 package Lineage_Hide.zip (development only, not packaged)
  verify_stealth.sh          ELF symbol and /proc maps helper checks (development only, not packaged)
  kernel_patch/
    add_sus_lineage_hide.sh  kernel procfs path and dirty-suffix scrubbing patch
    selinux_hide_expand.sh   KernelSU selinux_hide privileged-context & setxattr probe guards
tests/run.sh                 host tests for the native parsers, the start guard and the shell library
images/                      README screenshots (demo and test results)
```

## License

Copyright (C) 2026 GitHub@3515615107.

This project is licensed under the GNU General Public License v3.0; see
[LICENSE](LICENSE).
