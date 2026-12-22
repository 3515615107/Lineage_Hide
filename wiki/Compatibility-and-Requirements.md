# Compatibility and Requirements / 兼容性与要求

## Environment / 环境

| Item / 项目 | Requirement / 要求 |
| --- | --- |
| Root / Kernel | BakaSU (integrate from the `main` branch), with SUSFS and kernel options `CONFIG_KSU_SUSFS_LINEAGE_HIDE=y`, `CONFIG_KSU_SELINUX_HIDE_EXPAND=y` / BakaSU（推荐从 `main` 分支集成内核），需 SUSFS 与内核配置 `CONFIG_KSU_SUSFS_LINEAGE_HIDE=y`、`CONFIG_KSU_SELINUX_HIDE_EXPAND=y` |
| Zygisk | Zygisk Next: Denylist Policy = `Unmount Only`, anonymous memory off, Zygisk Next linker on / Zygisk Next：Denylist Policy = `Unmount Only`，关闭 anonymous memory，开启 Zygisk Next linker |
| Mount mode / 挂载模式 | MetaModule (`meta-hybrid_mount`) with working Hybrid Mount VFS; the installer sets `default_mode = "vfs"` / 必须安装 MetaModule（`meta-hybrid_mount`）并确保 Hybrid Mount VFS 可用；安装器会配置 `default_mode = "vfs"` |
| ABI | `arm64-v8a`, `armeabi-v7a`; bundled `_arm`/`_arm64` `curl`/`jq`/`yq` and C++ `rename_symbol`/`patch_osversion` selected by `$ARCH` / 安装器内置 `_arm` 与 `_arm64` 两套 `curl`/`jq`/`yq` 与 C++ `rename_symbol`/`patch_osversion` 工具，按 `$ARCH` 自动选择 |
| Android / ROM | Android 15 (API 35) or newer; LineageOS 23.2+ (tested: OnePlus 8T, LineageOS 24 / Android 17) / Android 15（API 35）及以上；LineageOS 23.2+（测试：OnePlus 8T，LineageOS 24 / Android 17） |

## Notes / 兼容性说明

- **Pre-install checks / 安装前置检查**: the installer aborts when SUSFS (`/data/adb/ksu/bin/ksu_susfs` or `/sys/module/susfs_guard_lkm`), `hybrid-mount vfs-doctor`, or Android API 35+ is unavailable. / 缺少 SUSFS（`/data/adb/ksu/bin/ksu_susfs` 或 `/sys/module/susfs_guard_lkm`）、`hybrid-mount vfs-doctor` 未通过或 Android API < 35 时安装器会中止。
- **`/system` modifications / 修改 `/system`**: installs `pm`/`service` wrappers and snapshots `/system/bin/service` as `service.orig`; scans `build.prop` files under `/product`, `/system`, `/system_ext`, `/vendor`, `/odm` to fix `userdebug`, `ro.product.*.model`, `*.build.fingerprint`, `ro.build.description`, and `/vendor/build.prop` security patch (device from `getprop ro.product.device`); creates symbol-patched `libstagefright.so` copies for system and APEX `lib64`/`lib` paths. / 安装 `pm`/`service` wrapper 并备份当前 `/system/bin/service` 为 `service.orig`；扫描 `/product`、`/system`、`/system_ext`、`/vendor`、`/odm` 下的 `build.prop` 修正 `userdebug`、`ro.product.*.model`、`*.build.fingerprint`、`ro.build.description` 与 `/vendor/build.prop` 安全补丁日期（设备名取自 `getprop ro.product.device`）；为 system 与 APEX（`lib64`/`lib`）下的 `libstagefright.so` 生成符号改写副本。
- **`libstagefright.so` stays visible / `libstagefright.so` 保持可见**: `rename_symbol` writes to a temporary staging tree first; only a successful non-empty output without the detector symbol is moved into the module directory, and the stale SUSFS path-loop entry is removed. On failure the SUSFS path-loop fallback is kept, avoiding broken streaming and Termux:X11. / 安装时用内置 C++ `rename_symbol` 先把改写结果写入临时目录，确认成功且输出非空后才移入模块目录（并移除该库的 SUSFS path-loop 条目）；失败时保留该库的 SUSFS path-loop 回退，避免流媒体和 Termux:X11 等功能失效。
- **Tricky Store**: if `/data/adb/modules/tricky_store/classes.dex` exists, the bundled C++ `patch_osversion` tool changes the Tag 705 `osVersion` fallback to `<Android release>0000` and keeps `.orig`. / 检测到 `/data/adb/modules/tricky_store/classes.dex` 时，安装器会用内置 C++ `patch_osversion` 工具将 Tag 705 `osVersion` 回退值改为 `<Android 大版本>0000` 并保留 `.orig` 备份。
- **OnePlus EU models / 一加欧版机型**: install the official App Market or some apps' feature checks will be triggered. / 请安装官方“软件商店”，否则部分应用的特征检查会被触发。
- **App crashes / 部分应用闪退**: use the Zygisk Next build recommended in the README and verify the three settings above. / 可参考 README 中推荐的 Zygisk Next 版本，并确认三项设置正确。
- **LineageOS 24 accessories**: since 3.1 the new `org.lineageos.accessories` feature is filtered so Chunqiu Native check cannot detect it via the feature list. / 3.1 起会过滤新增的 `org.lineageos.accessories` feature，避免春秋 Native check 通过系统 feature 列表检出。
