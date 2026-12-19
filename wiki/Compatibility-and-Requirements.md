# Compatibility and Requirements / 兼容性与要求

## Environment / 环境

| 项目 | 要求 |
| --- | --- |
| Root / Kernel | BakaSU（推荐从 `main` 分支集成内核），需 SUSFS 与内核配置 `CONFIG_KSU_SUSFS_LINEAGE_HIDE=y`、`CONFIG_KSU_SELINUX_HIDE_EXPAND=y` |
| Zygisk | Zygisk Next，Denylist Policy = `Unmount Only`，关闭 anonymous memory，开启 Zygisk Next linker |
| 挂载模式 | 必须安装 MetaModule（`meta-hybrid_mount`）并确保 Hybrid Mount VFS 可用；安装器会配置 `default_mode = "vfs"` |
| ABI | `arm64-v8a`、`armeabi-v7a`；安装器内置 `_arm` 与 `_arm64` 两套 `curl`/`jq`/`yq` 与 Python 3.14 运行时，按 `$ARCH` 自动选择 |
| Android / ROM | Android 15（API 35）及以上；LineageOS 23.2+（测试：OnePlus 8T，LineageOS 24 / Android 17） |

## Notes / 兼容性说明

- **安装前置检查**：缺少 SUSFS（`/data/adb/ksu/bin/ksu_susfs` 或 `/sys/module/susfs_guard_lkm`）、`hybrid-mount vfs-doctor` 未通过或 Android API < 35 时安装器会中止。
- **会修改 `/system`**：安装 `pm`/`service` wrapper 并备份当前 `/system/bin/service` 为 `service.orig`；改写四个分区 `build.prop` 中的 `userdebug`、`ro.product.*.model`、`*.build.fingerprint` 与 `ro.product.product.device`；覆盖 `libstagefright.so` 的符号改写副本（system 与 APEX 的 `lib64`/`lib` 路径）。
- **libstagefright.so 保持可见**：模块不会通过 SUSFS 隐藏该核心流媒体库，而是安装时用内置 Python 运行时与 `scripts/rename_symbol.py` 原地等长重命名检测特征符号并更新哈希表，避免流媒体和 Termux:X11 等功能失效；若改写失败则保留该库的 SUSFS path-loop 回退。
- **Tricky Store**：检测到 `/data/adb/modules/tricky_store/classes.dex` 时，安装器会用 `scripts/patch_osversion.py` 将 Tag 705 `osVersion` 回退值改为 `<Android 大版本>0000` 并保留 `.orig` 备份。
- **OnePlus EU 机型**：请安装官方“软件商店”，否则部分应用的特征检查会被触发。
- **部分应用闪退**：可参考 README 中推荐的 Zygisk Next 版本，并确认三项设置正确。
- **LineageOS 24 accessories**：3.1 起会过滤新增的 `org.lineageos.accessories` feature，避免春秋 Native check 通过系统 feature 列表检出。
- 设备属性 / `build.prop` 修复示例见 [`docs/prop_fixed.md`](../docs/prop_fixed.md)。
