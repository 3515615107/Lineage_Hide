# Installation / 安装

## Requirements / 前置条件

- **BakaSU**: required; integrate the kernel from BakaSU's **`main`** branch for maximum compatibility. / 本项目需搭配 BakaSU 使用；集成内核时建议选择 BakaSU 的 **`main`** 分支，以获得最大兼容性支持。
- **SUSFS**: SUSFS is required and the kernel must enable `CONFIG_KSU_SUSFS_LINEAGE_HIDE=y` and `CONFIG_KSU_SELINUX_HIDE_EXPAND=y` (when missing, the installer offers volume-key shortcuts to the patch pages, see [SUSFS and Kernel](SUSFS-and-Kernel)). / 完整隐藏需要内核侧 SUSFS，安装器缺少 SUSFS 时会中止；内核配置需包含 `CONFIG_KSU_SUSFS_LINEAGE_HIDE=y` 与 `CONFIG_KSU_SELINUX_HIDE_EXPAND=y`（缺失时安装器会提示按音量上打开对应补丁页面，音量下跳过，见 [SUSFS and Kernel](SUSFS-and-Kernel)）。
- **MetaModule / Hybrid Mount**: install MetaModule (`meta-hybrid_mount`) and ensure `hybrid-mount vfs-doctor` passes; the installer sets the module rule to `default_mode = "vfs"`. / 需安装 MetaModule（`meta-hybrid_mount`），且 `hybrid-mount vfs-doctor` 检查通过；安装器会把模块挂载规则设置为 `default_mode = "vfs"`。
- **Zygisk Next**: required on KernelSU/BakaSU; configure the settings below. / KernelSU/BakaSU 环境需要安装 Zygisk Next，并按下方设置配置。
- **Architecture / 架构**: `arm64-v8a` and `armeabi-v7a`; the installer selects the `_arm` / `_arm64` helpers and C++ `rename_symbol` / `patch_osversion` by `$ARCH`. / 安装器按 `$ARCH` 选择 `_arm` / `_arm64` 辅助工具与 C++ 构建的 `rename_symbol` / `patch_osversion`。
- **Android / ROM**: Android 15 (API 35) or newer; LineageOS 23.2+; tested on OnePlus 8T with LineageOS 24 (Android 17). / Android 15（API 35）及以上；LineageOS 23.2+；已在 OnePlus 8T、LineageOS 24（Android 17）测试。

## Steps / 安装步骤

1. Flash the latest `Lineage_Hide.zip` in BakaSU and reboot. / 在 BakaSU 管理器中刷入最新 `Lineage_Hide.zip` 并重启设备。
2. Configure Zygisk Next:
   - **Denylist Policy**: `Unmount Only`
   - **Use anonymous memory**: off / 关闭
   - **Use Zygisk Next linker**: on / 开启
3. The installer runs during installation:
   - verifies SUSFS, Hybrid Mount VFS, Android API, kernel config options and checks for updates; / 校验 SUSFS、Hybrid Mount VFS、Android API 与内核配置项，并检查模块更新；
   - localizes `module.prop` `description` (English/Chinese) with an OTA reinstall reminder; / 按系统语言动态设置 `module.prop` 的中/英文 `description`，末尾附加 OTA 后需重新安装模块的提示；
   - unloads old module mounts/APEX VFS rules and installs the `pm` / `service` wrappers plus the `service.orig` backup; / 卸载旧模块挂载/APEX VFS 规则，释放 `pm` / `service` wrapper 与 `service.orig` 备份；
   - runs the bundled C++ `rename_symbol` on `/system/lib*` and `/apex/com.android.media/lib*` `libstagefright.so` into a temporary staging tree, deploys only successful outputs, and removes the stale SUSFS path-loop entries; / 用内置 C++ `rename_symbol` 将 `/system/lib*` 与 `/apex/com.android.media/lib*` 下的 `libstagefright.so` 先改写至临时目录，成功后才移入模块目录并移除该库的 SUSFS path-loop 条目；失败时保留 path-loop 回退；
   - writes the Hybrid Mount VFS config with bundled `yq` and fixes `build.prop` files under `/product`, `/system`, `/system_ext`, `/vendor`, `/odm`; / 用内置 `yq` 写入 Hybrid Mount VFS 配置，修正 `/product`、`/system`、`/system_ext`、`/vendor`、`/odm` 下的 `build.prop`；
   - if Tricky Store is present, patches its `classes.dex` Tag 705 `osVersion` fallback with bundled C++ `patch_osversion`; / 如存在 Tricky Store，则用内置 C++ `patch_osversion` 工具修补其 `classes.dex` 的 Tag 705 `osVersion` 回退值；
   - disables `org.lineageos.jelly` and installs `config.json`, WebUI assets and runtime `jq`; `post-mount.sh` registers APEX `libstagefright.so` copies through Hybrid Mount VFS; / 禁用 `org.lineageos.jelly`，安装 `config.json`、WebUI 资源与运行时 `jq`；`post-mount.sh` 会通过 Hybrid Mount VFS 注册改写成功的 APEX `libstagefright.so` 副本；
   - the module WebUI supports overview, rule checks/logs, theme controls, third-party app exclusion checks and SUSFS editing, and follows the system language (Chinese for Chinese locales, English otherwise); `system_packages` is refreshed automatically by `boot-completed.sh` on every boot. / 安装后可在模块 WebUI 中查看概览/规则复查/日志、调整主题、勾选排除应用并编辑 SUSFS 配置；WebUI 跟随系统语言（中文环境显示中文，非中文统一英文），`system_packages` 由 `boot-completed.sh` 每次开机自动刷新。
4. Reboot and verify each item in [Verification](Verification). / 重启后按 [Verification](Verification) 逐项检查。

> **Note / 注意**: the module modifies `/system`; a writable system partition is required during installation, and Hybrid Mount must use a VFS-capable MetaModule environment. Reboot after updating. / 模块会修改 `/system`，安装阶段需 system 分区可写；Hybrid Mount 必须使用支持 VFS 的 MetaModule 环境。更新模块后必须重启。

## Updating / 更新

- Download from [Releases](https://github.com/3515615107/Lineage_Hide/releases) or use the manager updater; the installer also checks `update.json` with bundled `curl`/`jq`. / 从 [Releases](https://github.com/3515615107/Lineage_Hide/releases) 下载新版本或通过管理器检查更新；安装器也会用内置 `curl`/`jq` 读取 `update.json` 检查版本。
- Reboot after updating so Zygote does not keep the old `.so` mapped. / 更新后重启，避免 Zygote 仍映射旧版 `.so`。
- See [changelog.md](https://github.com/3515615107/Lineage_Hide/blob/main/changelog.md) for changes. / 更新日志见 [changelog.md](https://github.com/3515615107/Lineage_Hide/blob/main/changelog.md)。
