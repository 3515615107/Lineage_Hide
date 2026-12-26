# Lineage Hide

[English](README.md) | [简体中文](README.zh-CN.md) | [Wiki](https://github.com/3515615107/Lineage_Hide/wiki)

Lineage Hide is a Zygisk + SUSFS module that hides LineageOS, and other custom
ROMs, from third-party applications on rooted Android devices.

**Search keywords / 搜索关键词**：Lineage Hide、LineageOS hide module、Zygisk module、
KernelSU、APatch、SUSFS、Zygisk Next、custom ROM hiding、Android 16 / 17.

> **中文简介**：Lineage Hide 是一个用于隐藏 LineageOS / 自定义 ROM 特征的
> Zygisk 模块，对第三方应用生效。完整中文文档见
> [README.zh-CN.md](README.zh-CN.md)。

## Contents

- [Features](#features)
- [Compatibility](#compatibility)
- [Installation](#installation)
- [Hidden channels](#hidden-channels)
- [Configuration](#configuration)
- [WebUI behavior](#webui-behavior)
- [Kernel patches](#kernel-patches)
- [Demo](#demo)
- [Troubleshooting and verification](#troubleshooting-and-verification)
- [Known gaps](#known-gaps)
- [Build](#build)
- [Directory structure](#directory-structure)
- [Updating](#updating)
- [Notes](#notes)
- [License](#license)

## Features

- **Recognizes the ROM on the device** - The installer and every boot find out
  which packages, permissions, features, services, names and files belong to the
  ROM: by its signing certificate, its packages and its properties. There are no
  lists for a particular device or ROM. On a manufacturer's own system nothing is
  hidden by its signature.
- **Filtering in `system_server`** - Ordinary apps get answers without the ROM's
  packages, permissions, features, providers and services, before they reach the
  app. This covers native code and commands such as `cmd package list packages`
  and `service list`, too; see [Known gaps](#known-gaps) for the exceptions. If
  `system_server` does not survive the filter, its next start runs without it,
  and the hooks in the apps take over.
- **Filtering in the app** - Hooks for Binder, `AssetManager`, reflection,
  `Build` and class loading cover what never leaves the app. Android's own code
  in the app still finds the parts of the ROM that it needs.
- **System properties** - Removes the ROM's properties and their traces in the
  property index, and gives the others the values of a stock build
  (`sync_props`, `contains_props`, `prop_fix_switch`). System apps that need the
  original values, such as Settings, the ROM's updater and the media provider,
  get them back.
- **Files** - Hides the ROM's files from ordinary apps with SUSFS. Apps read a
  neutral copy of files that stock builds have, too, but that mention the ROM.
  Preinstalled apps and the launcher still see everything.
- **`libstagefright.so`** - Removes a symbol that LineageOS adds, for all
  processes with NoMount or Hybrid Mount, and otherwise in the file that apps
  read. Media services never load an outdated copy after an OTA.
- **Safe by default** - The module switches itself off only if several apps have
  really crashed and none survives its start.
- **WebUI** - Shows whether everything works, and edits the configuration. Monet
  dynamic color settings.
- **Kernel patches** - Optional patches for aggressive procfs path scrubbing and
  expanded SELinux context hiding.

## Compatibility

- KernelSU or APatch, or one of their forks. Magisk does not run the boot scripts
  that this module needs.
- A Zygisk implementation such as NeoZygisk, ReZygisk or Zygisk Next. It has to
  load the module into the apps, too, so turn off its "Enforce DenyList", or
  choose "Unmount only", and do not exclude apps from modules. Apps that are left
  out still find the files of a few overlays, for example, and the pages of a
  browser among them can crash.
- SUSFS for hiding files: in the kernel, together with the module of SUSFS, which
  installs the tool `ksu_susfs`, or as a loadable kernel module. Version 2.4 or
  newer hides all of them, older ones and the loadable one a part. Without SUSFS
  these files stay visible; the WebUI tells.
- NoMount or Hybrid Mount: optional, see `libstagefright.so` above.
- An `arm64-v8a` or `armeabi-v7a` device. The module was used on Android 16 and
  compared with the framework classes of Android 10 to 17. On Android 10,
  `system_server` is not filtered, only the apps.
- Python 3 only when applying the optional kernel patches.

## Installation

1. Download `Lineage_Hide.zip` from the [latest release](https://github.com/3515615107/Lineage_Hide/releases/latest)
   or a workflow artifact.
2. Install the ZIP in the module manager of KernelSU or APatch. The search for the
   ROM's files takes up to a minute.
3. Reboot the device.

Nothing else is needed: the module adapts itself after an OTA, and an update
keeps your settings. If the device does not start properly, use the safe mode of
your root manager: in KernelSU, press Volume Down more than three times after the
first boot screen.

Optionally apply the kernel patches in [`patchs/`](patchs/) for stronger hiding.

### Other modules

**Sensitive Props Mod** (tested: 6.6.0-hexpatch) also removes the ROM's properties,
by changing a part of their names in memory. Other properties with the same part,
about 300 in a test, cannot be looked up any more until the next reboot. Set
`propscleaner_cron=false` in its `config.prop`, or disable that module if the file
has no such line.

## Hidden channels

| Channel | How it is handled |
| --- | --- |
| ROM recognition | Packages, permissions, features, providers, services, signing certificates, class names, properties and files are identified on the device from the ROM's own signing key, package list and properties. |
| Packages and services | `system_server` filters Java answers, native commands and `servicemanager` results; in-process Binder hooks cover what never leaves the app. |
| Resources and reflection | `AssetManager` resource lookups and reflection results no longer expose the ROM's resource package or `LINEAGE_APK_PATH`. |
| System properties | The ROM's properties and their traces in the property index are removed; the remaining properties are given stock-build values. |
| Files and overlays | SUSFS hides the ROM's files and maps; stock files that mention the ROM are shown as neutral copies. |
| `libstagefright.so` | The LineageOS symbol is removed with NoMount/Hybrid Mount, or in the copy that apps read. |
| Kernel probes | Optional `patchs/add_sus_lineage_hide.sh` and `patchs/selinux_hide_expand.sh` scrub procfs paths and SELinux context probes. |

## Configuration

The configuration is stored on the device in `/data/adb/modules/lineage_hide/config.json`
and is editable from the WebUI.

| Key | Type | Description |
| --- | --- | --- |
| `exclude_packages` | array | Third-party packages that the module leaves alone: they see the ROM's packages and services. To see the ROM's files, they need an entry in `susfs_visible_packages`, too. The service `profile` of LineageOS stays out of reach for all of them. |
| `rom_names` | array | Names by which the ROM is recognized, in addition to those that the module finds. Only needed if the WebUI does not show your ROM. Names of fewer than four characters are ignored. |
| `prop_fix_switch` | boolean | Gives all partitions one model and one stock fingerprint, with the build ID and description that go with it, and removes `userdebug`. On by default. |
| `sync_props` | object | Maps property name to expected value; set at boot when the current value differs. The entries that come with the module do not create properties that the device lacks, except for those of the bootloader; your own entries do. |
| `contains_props` | object | Maps property name to `[match, replacement]`; sets the property to `replacement` when its value contains `match`. |
| `susfs_find_roots` | array | Root directories scanned for files matching `susfs_find_patterns`. |
| `susfs_find_patterns` | array | Filename wildcard patterns, in addition to the files that the module finds by itself. |
| `susfs_hide_paths` | array | Other paths to hide. |
| `susfs_redir_paths` | array | Pairs `[target_path, source_path]`: an ordinary app that opens the target reads the source. Needs SUSFS 2.4 or newer. |
| `susfs_visible_packages` | array | Apps from which SUSFS hides nothing. They also see what other modules hide, such as traces of root. |

Preinstalled packages and the launcher are never filtered, and SUSFS hides no
files from them, those of other modules included. The module finds them at boot
and lists them in `system_packages` in its directory.

### WebUI behavior

- Edits mark the configuration as modified. When the page is hidden, closed, or
  unloaded, the current JSON is written atomically to `config.json`.
- New hidden and redirected paths apply at once. Everything else takes effect
  after a reboot.
- Theme settings are stored locally in the WebView (`localStorage`). System Monet
  colors are read from `cmd overlay dump --user 0 com.android.systemui:dynamic`.

## Kernel patches

The [`patchs/`](patchs/) directory contains optional semantic kernel patchers.
They are not flashed as part of the Magisk module; they modify a kernel source
tree before you rebuild and flash your kernel. Both scripts are idempotent,
support `--check` and `--revert`, and write `*.bak` backups next to modified
files.

### `patchs/add_sus_lineage_hide.sh`

Adds `CONFIG_KSU_SUSFS_LINEAGE_HIDE` under the KernelSU/SUSFS configuration menu.
When enabled, procfs path output shown to hidden application processes is
scrubbed (`lineage` becomes equal-length underscores), and the `-dirty` suffix
in `uname -r` is suppressed. From Linux 6.12 on, `/proc/PID/maps` prints its paths
in another way, which the patch does not cover.

```sh
sh patchs/add_sus_lineage_hide.sh /path/to/kernel
sh patchs/add_sus_lineage_hide.sh --check /path/to/kernel
sh patchs/add_sus_lineage_hide.sh --revert /path/to/kernel
```

### `patchs/selinux_hide_expand.sh`

Adds `CONFIG_KSU_SELINUX_HIDE_EXPAND` to KernelSU's `selinux_hide` feature. It
blocks privileged SELinux context probes from application UIDs, including socket
`setxattr` paths hidden contexts such as `ksu_file`, `magisk_file`,
`lsposed_file`, `zygisk_file`, and the types of LineageOS.

```sh
sh patchs/selinux_hide_expand.sh /path/to/kernel
sh patchs/selinux_hide_expand.sh --check /path/to/kernel
sh patchs/selinux_hide_expand.sh --revert /path/to/kernel
```

Rebuild and flash the kernel after applying either patch.

## Demo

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
</table>

The screenshots above are the detector and split-screen results collected on the
test device. Some detectors still report TEE or root-related findings; those
results are kept as test evidence, not as a claim that every detector passes.

## Troubleshooting and verification

The status at the top of the WebUI shows what does not work. Messages of the
module:

```sh
su -c 'logcat -d -s lineage_hide'
```

If an app does not start, exclude it in the WebUI, reboot, and open an issue with
the output of this command and of `su -c 'logcat -d -b crash'`.

SUSFS writes to the kernel log which files it hides or redirects for an app, and
the app can read these lines. The module therefore switches this log off at every
boot, also if "SUSFS Logs" is on in the module of SUSFS. To look into a problem,
switch it on again until the next boot with
`su -c '/data/adb/ksu/bin/ksu_susfs enable_log 1'`.

### Quick checks

- Open the WebUI and confirm that the top status shows every component as working.
- In a third-party app, check that `hasSystemFeature()` and `AssetManager`
  lookups for LineageOS features/resources return absent, and that
  `Build.PRODUCT` does not contain the ROM name.
- Confirm that `pm list packages` and `service list` in an ordinary app do not
  list the ROM's packages or services.
- Check that files with `lineage` in their names are hidden from ordinary apps
  when SUSFS is active.

## Known gaps

- Without the kernel patches, native code can still find the SELinux types of the
  ROM and the text of the kernel version.
- In `/proc/self/environ`, zeros at the end take the place of the ROM's entry.
  Zygote would need another SELinux rule to avoid that, which apps could find.
- A newly chosen launcher shows the ROM's own apps after the second reboot.
- After a change of one of the ROM's own settings, a property such as
  `sys.lineage_settings_system_version` exists until the next reboot.
- An app that starts `app_process` itself, as Termux does for some of its tools,
  cannot load Android's resources there ("Failed to create system AssetManager"):
  LineageOS opens a file by its name that is hidden from the app. Add such an app
  to `susfs_visible_packages`.
- Some of the ROM's overlays stay visible as files before Android 15, and with a
  Zygisk that does not run modules in `webview_zygote`, until an app with an App
  Zygote has run, such as Chrome. Pages of a browser would crash otherwise.
- Since Android 17, apps can have native services, which start without Zygisk.
  The environment of these processes still names the ROM.
- An app can find out which app IDs have a certain permission, and which have a
  running process (`getpriority()`), unless SUSFS has `set_priority_uid_filter`.
  If the ROM's apps have such an ID, no package belongs to it, which on stock
  builds is only the case for instant apps. This does not tell which ROM it is.
- Since Android 12, native code can ask `servicemanager` for the names of all
  services with `getServiceDebugInfo()`, and whether an interface of the ROM's
  vendor services is declared. Java code gets a filtered answer.
- The system's own APKs and libraries still contain the ROM's certificate and
  some of its texts, for example `framework-res.apk` and `Settings.apk`. An app
  that opens these files itself can find them. Changed copies would no longer
  match their signatures.
- LineageOS translates Android into a few languages that Google does not, such as
  Asturian, and adds files with ordinary names, such as `/system_ext/bin/htop`.
  Nothing on the device tells that they come from the ROM. Add such files to
  `susfs_hide_paths` if a detector looks for them.
- The directories of the ROM's apps for a new user or work profile are visible to
  a few old apps until the next reboot.
- On Android 10 to 12, the texts of some errors of the notification service tell
  whether a package exists.
- An app that searches its whole memory can find names of the ROM, for example in
  what system libraries have copied before the app was started.
- Without a UID filter in SUSFS, the files of the ROM's apps stay visible, because
  these apps could not start otherwise.
- `/system/etc/security/otacerts.zip` still holds the key of the ROM, although
  without its name: the ROM's updater checks its updates with it.

## Build

The workflow in `.github/workflows/build.yml` builds on Ubuntu with Android NDK
`27.2.12479018`, Android SDK CMake `3.22.1`, platform 36 and build tools 35.

It builds:

- `liblineage_hide.so` for `arm64-v8a` and `armeabi-v7a`
- `rename_symbol_arm64` / `rename_symbol_arm`
- `patch_osversion_arm64` / `patch_osversion_arm`
- `classes.dex`, which `system_server` loads

It runs `tests/run.sh` and downloads `jq` for both ABIs from the latest
[jqlang/jq](https://github.com/jqlang/jq/releases) release. The workflow packages
`out/Lineage_Hide.zip` and uploads it as an Actions artifact. Pushing a tag
starting with `v` also publishes a GitHub Release with the ZIP attached.

To build locally with the Android SDK, NDK and CMake:

```sh
for abi in arm64-v8a armeabi-v7a; do
  cmake -S modules/zygisk/main/cpp -B "build/$abi" \
    -G "Unix Makefiles" \
    -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI="$abi" \
    -DANDROID_PLATFORM=android-26 \
    -DANDROID_STL=c++_static \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_LIBRARY_OUTPUT_DIRECTORY="$PWD/build/$abi/out"
  cmake --build "build/$abi" --parallel
done
```

Fetch `jq-linux-arm64` and `jq-linux-armhf` as `modules/bin/jq_arm64` and
`modules/bin/jq_arm` (the workflow shows the exact download command), then run:

```sh
sh scripts/build_dex.sh
sh scripts/package.sh
```

The tests need BusyBox, `jq`, `xxd` and a C++ compiler:

```sh
bash tests/run.sh
```

The resulting module ZIP is written to `out/Lineage_Hide.zip`.

## Directory structure

```text
.
|-- .github/workflows/build.yml   # GitHub Actions build and release workflow
|-- locales/                      # Language manifest and 15 translation packs
|   |-- languages.json
|   `-- strings/*.xml
|-- patchs/                       # Optional kernel source patchers
|-- images/                       # Example effect screenshots
|-- modules/                      # Flashable module source tree
|   |-- bin/                      # C++ sources of the install-time helpers
|   |-- common.sh                 # Functions of the installer and the boot scripts
|   |-- webroot/index.html        # WebUI
|   `-- zygisk/main/              # Sources of the Zygisk library (cpp) and its part for system_server (java)
|-- scripts/                      # build_dex.sh and package.sh, which builds out/Lineage_Hide.zip
|-- tests/run.sh                  # Tests for the build host
|-- changelog.md
|-- update.json
`-- LICENSE
```

## Updating

`update.json` points module managers to the latest release ZIP and changelog:

```json
{
  "version": "4.1",
  "versionCode": 22,
  "zipUrl": "https://github.com/3515615107/Lineage_Hide/releases/download/v4.1/Lineage_Hide.zip",
  "changelog": "https://raw.githubusercontent.com/3515615107/Lineage_Hide/main/changelog.md"
}
```

`versionCode` has to grow with every release. Version 4.0 used 21, and 4.1 uses
22.

## Notes

- Hiding behavior depends on the Android version, vendor framework modifications,
  root manager, Zygisk implementation, and SUSFS support in the kernel. Test on
  your own device before relying on it.
- Always keep a recovery method available when modifying boot images, kernels, or
  system properties.
- The module is intended for devices you own and for privacy/customization use
  cases.

## License

This project is licensed under the GNU General Public License v3.0. See
[`LICENSE`](LICENSE) for the full text. The kernel patch scripts in [`patchs/`](patchs/)
retain their SPDX `GPL-2.0` headers.
