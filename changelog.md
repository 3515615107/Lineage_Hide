# Changelog

## 1.1

### New

- What belongs to the ROM is found out on the device, by its certificate, packages, services and properties. This also covers other ROMs, without lists for a device.
- Hidden from ordinary apps: the ROM's packages, permissions, features, providers, services, signing certificate, classes and files.
- `system_server` filters its answers itself, so native code and commands such as `cmd package`, `pm` and `service list` get them, too. The wrappers for `cmd` and `service` and the recorded list for the OnePlus 8T are gone.
- Files that stock builds have, too, but that mention the ROM are shown as a neutral copy instead of being missing.
- The WebUI shows whether everything works. `rom_names` and `susfs_visible_packages` are new settings, and `prop_fix_switch` is on by default.
- Helpers for 32-bit devices.

### Fixed

- `boot-completed.sh` waited forever, with one CPU core busy, on devices without a 32-bit `zygote`, and never hid the library of the module.
- Any app could find `/data/system/lineage_hide`. The folder is no longer used and gets removed.
- `/proc/self/environ` and `getenv()` named `org.lineageos.platform.jar`, which every app inherits in `SYSTEMSERVERCLASSPATH`.
- `hasSigningCertificate()` told every app whether the system has the certificate of a certain ROM.
- An app that asked by app ID learned the permissions and flags of the ROM's apps. `Context.checkPermission()` and `PermissionManager.checkPermissionForPreflight()` told whether a permission of the ROM exists.
- LineageOS lets every app find its service `profile`, and native code got it. A generated rule for SELinux takes that right back.
- The compiled code and, before Android 11 or for apps made for it, the data directories of the ROM's apps were visible as files.
- With SUSFS 2.4, `getpriority()` no longer tells that the ROM's apps are running.
- With official KernelSU and an overlay of another module, files below that overlay could stay visible.
- Deleted properties left gaps in the memory of the properties, which apps can read. Entries that share an area with others now get another name and no value instead.
- An app could read in the kernel log which files SUSFS redirects for it, with their real paths. The module switches this log off at boot.
- On Android 17, the native services of all apps crashed on ROMs with an entry of their own in `seapp_contexts`. Files that ordinary apps cannot open are left alone now.
- Before Android 15, App Zygotes are not allowed to open the copies of the ROM's overlays, so isolated services such as the pages of Chrome could not start.
- The ROM's overlays stayed visible in the first boot after the installation, until an app with an App Zygote had run.
- `Build.PRODUCT` kept the name of the ROM's product, such as `lineage_tegu`, in apps that Zygisk leaves out. Zygote gets the clean name now.
- With NyaZygisk, the module did not recognize App Zygotes, so the files of the ROM's overlays stayed visible.
- If Zygisk leaves out apps, the description of the module tells so. Before, only the log did.
- An app that was opened right after the unlock found some of the ROM's services and properties for a few seconds.
- The library could not be loaded on kernels with pages of 16 KiB.
- `patchs/add_sus_lineage_hide.sh` stopped on Linux 5.15 and later.
- `patchs/selinux_hide_expand.sh` only fitted ReSukiSU. It now also patches KernelSU, KernelSU Next and SukiSU.
- An update from 4.0 emptied the lists of properties.
- `ro.vendor.build.security_patch` is left alone. No app can read it, but the keystore does, and could refuse keys after a restart.
- New users and work profiles got no default ringtone, because Android itself saw the changed `ro.config.ringtone`, too.
- The Settings app no longer showed the version of the ROM, and the ROM's updater lacked the properties for its search.
- `libstagefright.so` from before an OTA is no longer used. With NoMount or Hybrid Mount all processes get the changed library, so memory and file agree.
- `ro.boot.vbmeta.avb_version`, `hash_alg` and `size` replaced the real values of the device, and properties that a stock build lacks were created.
- Placeholders such as `_______` in lists of services and features gave the ROM away; the entries are now missing.
- Rebuilding all property areas could make running processes read wrong values. Only empty areas are rebuilt.
- Users of versions 2.0 to 4.0 were not offered the update, because the version code had started again at 1.
- `org.lineageos.jelly` is no longer disabled. If 1.0 or 4.0 has done so, the installation enables it again, also after 1.0 was removed. If you have disabled it yourself, it stays disabled.

### Contributors

- [@ciroprogamer](https://github.com/ciroprogamer) for pull requests [#6](https://github.com/3515615107/Lineage_Hide/pull/6) and [#7](https://github.com/3515615107/Lineage_Hide/pull/7).

## 1.0

Initial public release of Lineage Hide.

### Highlights

- Zygisk native library with Binder service filtering, AssetManager resource hiding, system feature filtering, protected broadcast scrubbing, and reflection hiding.
- Boot scripts for system property spoofing, package detection, command wrapping, and install-time library patching.
- SUSFS integration for path scanning, hidden paths, UID filters, and open redirects.
- Built-in WebUI with configuration editor, automatic save/apply on page leave, and Monet dynamic theme support.
- Optional kernel patchers for procfs path scrubbing (`add_sus_lineage_hide.sh`) and expanded SELinux context hiding (`selinux_hide_expand.sh`).
- GitHub Actions workflow that builds both Zygisk ABIs, fetches `jq-linux-arm64` from the upstream release, and packages `Lineage_Hide.zip`.
