# Lineage Hide

Lineage Hide is a Zygisk + SUSFS module that hides LineageOS-specific signals from third-party applications on rooted Android devices.

It combines an in-process native library (JNI/Binder/AssetManager/reflection hooks), boot-time property and command-line spoofing, SUSFS path rules, and optional kernel patches for aggressive path and SELinux isolation.

## Features

- **Zygisk process filtering** - Injects only into third-party application processes (UID >= 10000), respects `system_packages` and `exclude_packages`, and skips critical system components before the boot package list is ready.
- **Binder service filtering** - Hooks `BinderProxy.transactNative` to filter ServiceManager lookups, service listings and debug dumps for `lineage`-related names and the exact `profile` service. Application callers are classified by stack inspection so framework initialization is untouched.
- **Resource package hiding** - Hides `lineageos.platform` (resource package ID `0x3f`) from `AssetManager` resource ID, value and name lookups.
- **Feature hiding** - Intercepts `IPackageManager.hasSystemFeature` requests and replaces hidden `org.lineageos.*` feature names in Parcel string reads.
- **Protected broadcast scrubbing** - Rewrites LineageOS protected broadcast actions inside private request Parcel copies before `IActivityManager` sends them.
- **Reflection hiding** - Removes `AssetManager.LINEAGE_APK_PATH` from `getDeclaredField` / `getField` / `getDeclaredFields` results.
- **System property spoofing** - Applies `sync_props` and `contains_props` at boot and optionally performs `prop_fix_switch` build-property fixes.
- **SUSFS integration** - Registers `sus_path_loop`, `sus_map`, `set_sus_path_uid_filter`, and `open_redirect` rules from `config.json`.
- **Command and library hardening** - Replaces `cmd` and `service` with filtering wrappers, patches `libstagefright.so` symbols where possible, and patches the Tricky Store `osVersion` fallback for the detected Android release.
- **WebUI** - Built-in configuration editor and Monet dynamic color settings. Configuration changes are saved and relevant SUSFS rules are applied when leaving or closing the page.
- **Kernel patches** - Optional patches for aggressive procfs path scrubbing and expanded SELinux context hiding.

## Requirements

- KernelSU, APatch, or a compatible root manager
- Zygisk Next (or another Zygisk implementation compatible with the module API)
- SUSFS support in the kernel and root manager for path hiding and redirection features
- Python 3 only when applying the optional kernel patches
- Android device with `arm64-v8a` (the build fetches `jq-linux-arm64`; `armeabi-v7a` Zygisk libraries are also built)

## Installation

1. Download `Lineage_Hide.zip` from the [latest release](https://github.com/3515615107/Lineage_Hide/releases/latest) or a workflow artifact.
2. Install the ZIP in KernelSU / APatch module manager.
3. Reboot the device.
4. Open the module WebUI to configure excluded apps, property spoofing, and SUSFS paths.
5. Optionally apply the kernel patches in [`patchs/`](patchs/) for stronger hiding.

> After installing or updating the module, reboot once so the boot scripts can register all SUSFS rules and property fixes.
>
> After an OTA update, reinstall the module so install-time library patching and command wrappers can be refreshed.

## Configuration

Configuration is stored in `modules/config.json` on the device at `/data/adb/modules/lineage_hide/config.json` and is editable from the WebUI.

| Key | Type | Description |
| --- | --- | --- |
| `system_packages` | array | System package list generated at boot from `pm list packages -s`; used to avoid injecting into system packages. |
| `exclude_packages` | array | Third-party packages excluded from Zygisk filtering. Also passed to `set_sus_path_uid_filter`. |
| `prop_fix_switch` | boolean | Enables build property fixes at boot (userdebug cleanup, model/fingerprint/description consistency). |
| `sync_props` | object | Maps property name to expected value; set at boot when the current value differs. |
| `contains_props` | object | Maps property name to `[match, replacement]`; sets the property to `replacement` when its value contains `match`. |
| `susfs_find_roots` | array | Root directories scanned for files matching `susfs_find_patterns`. |
| `susfs_find_patterns` | array | Filename wildcard patterns used during SUSFS path scanning. |
| `susfs_hide_paths` | array | Paths registered directly with `add_sus_path_loop`. |
| `susfs_redir_paths` | array | Pairs `[target_path, source_path]` registered with `add_open_redirect`. |

### WebUI behavior

- Edits mark the configuration as modified.
- When the page is hidden, closed, or unloaded, the current JSON is written atomically to `config.json` and the relevant `ksu_susfs` commands for changed sections are executed in one bridge call.
- Property spoofing changes and the generated `system_packages` list take effect after the next boot.
- Theme settings are stored locally in the WebView (`localStorage`). System Monet colors are read from `cmd overlay dump --user 0 com.android.systemui:dynamic`.

## Kernel patches

The [`patchs/`](patchs/) directory contains optional semantic kernel patchers. They are not flashed as part of the Magisk module; they modify a kernel source tree before you rebuild and flash your kernel. Both scripts are idempotent, support `--check` and `--revert`, and write `*.bak` backups next to modified files.

### `patchs/add_sus_lineage_hide.sh`

Adds `CONFIG_KSU_SUSFS_LINEAGE_HIDE` under the KernelSU/SUSFS configuration menu. When enabled, procfs path output shown to hidden application processes is scrubbed (`lineage` becomes equal-length underscores), and the `-dirty` suffix in `uname -r` is suppressed.

```sh
sh patchs/add_sus_lineage_hide.sh /path/to/kernel
sh patchs/add_sus_lineage_hide.sh --check /path/to/kernel
sh patchs/add_sus_lineage_hide.sh --revert /path/to/kernel
```

### `patchs/selinux_hide_expand.sh`

Adds `CONFIG_KSU_SELINUX_HIDE_EXPAND` to KernelSU's `selinux_hide` feature. It blocks privileged SELinux context probes from application UIDs, including socket `setxattr` paths and hidden contexts such as `ksu_file`, `magisk_file`, `lsposed_file`, `zygisk_file`, and related types.

```sh
sh patchs/selinux_hide_expand.sh /path/to/kernel
sh patchs/selinux_hide_expand.sh --check /path/to/kernel
sh patchs/selinux_hide_expand.sh --revert /path/to/kernel
```

Rebuild and flash the kernel after applying either patch.

## Screenshots

The [`images/`](images/) directory contains example screenshots of detection tests and launcher behavior after the module is active.

| Detection examples | |
| --- | --- |
| ![Detector test: Duck](images/detector-duck.png) | ![Detector test: Maple](images/detector-maple.png) |
| ![Detector test: Chunqiu](images/detector-chunqiu.png) | ![Detector test: Native](images/detector-native.png) |

| Native test plus plus | |
| --- | --- |
| ![Detector native test plus plus](images/detector-nativetest-plusplus.png) | |

| Launcher examples | |
| --- | --- |
| ![Launcher example 1](images/trebuchet-1.png) | ![Launcher example 2](images/trebuchet-2.png) |

## Repository layout

```text
.
|-- .github/workflows/build.yml   # GitHub Actions build and release workflow
|-- patchs/                       # Optional kernel source patchers
|-- images/                       # Example effect screenshots
|-- modules/                      # Flashable module source tree
|   |-- bin/                      # Helpers, wrappers, and helper C++ sources
|   |-- webroot/index.html        # WebUI
|   `-- zygisk/main/cpp/          # Native Zygisk library sources
|-- scripts/package.sh            # Builds out/Lineage_Hide.zip
|-- changelog.md
|-- update.json
`-- LICENSE
```

## Build

The workflow in `.github/workflows/build.yml` builds on Ubuntu with Android NDK `27.2.12479018` and Android SDK CMake `3.22.1`.

It builds:

- `liblineage_hide.so` for `arm64-v8a` and `armeabi-v7a`
- `rename_symbol_arm64` / `rename_symbol_arm`
- `patch_osversion_arm64` / `patch_osversion_arm`

During packaging, `jq-linux-arm64` is downloaded from the latest [jqlang/jq](https://github.com/jqlang/jq/releases) release and added to `bin/jq`. The workflow packages `out/Lineage_Hide.zip` and uploads it as an Actions artifact. Pushing a tag starting with `v` also publishes a GitHub Release with the ZIP attached.

To build locally with an Android NDK and CMake:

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

Fetch `jq-linux-arm64` into `modules/bin/jq` (the workflow shows the exact download command), then run:

```sh
sh scripts/package.sh
```

The resulting module ZIP is written to `out/Lineage_Hide.zip`.

## Updating

`update.json` points module managers to the latest release ZIP and changelog:

```json
{
  "version": "1.0",
  "versionCode": 1,
  "zipUrl": "https://github.com/3515615107/Lineage_Hide/releases/download/v1.0/Lineage_Hide.zip",
  "changelog": "https://raw.githubusercontent.com/3515615107/Lineage_Hide/main/changelog.md"
}
```

## Notes

- Hiding behavior depends on the Android version, vendor framework modifications, root manager, Zygisk implementation, and SUSFS support in the kernel. Test on your own device before relying on it.
- Always keep a recovery method available when modifying boot images, kernels, or system properties.
- The module is intended for devices you own and for privacy/customization use cases.

## License

This project is licensed under the GNU General Public License v3.0. See [`LICENSE`](LICENSE) for the full text. The kernel patch scripts in [`patchs/`](patchs/) retain their SPDX `GPL-2.0` headers.
