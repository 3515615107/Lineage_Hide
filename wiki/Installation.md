# Installation / 安装

## 前置条件 / Requirements

- **BakaSU**：本项目需搭配 BakaSU 使用；集成内核时建议选择 BakaSU 的 **`main`** 分支，以获得最大兼容性支持。
- **Zygisk Next**：KernelSU/BakaSU 环境需要安装 Zygisk Next，并按下方设置配置。
- **SUSFS**：完整隐藏需要内核侧 SUSFS（以及可选的内核补丁，见 [SUSFS and Kernel](SUSFS-and-Kernel)）。
- **Architecture**：`arm64-v8a` 与 `armeabi-v7a`。
- **Android / ROM**：LineageOS 23.2+；已在 OnePlus 8T、LineageOS 24（Android 17）测试。

## 安装步骤 / Steps

1. 在 BakaSU 管理器中刷入最新 `Lineage_Hide.zip` 并重启设备。
2. 在 Zygisk Next 中设置：
   - **Denylist Policy**：`Unmount Only`
   - **Use anonymous memory**：关闭
   - **Use Zygisk Next linker**：开启
3. 安装器会在安装阶段处理：
   - `build.prop` 中残留的 `userdebug`；
   - `/system/lib64` / `/system/lib` 及对应 APEX 目录下的 `libstagefright.so` 特征符号；
   - `pm` / `service` wrapper 与原始 `service` 备份。
4. 重启后按 [Verification](Verification) 逐项检查。

> **注意**：模块会修改 `/system`，安装阶段需 system 分区可写；Hybrid Mount（`meta-hybrid_mount`）建议使用 **VFS** 模式。更新模块后必须重启。

## 更新 / Updating

- 从 [Releases](https://github.com/3515615107/Lineage_Hide/releases) 下载新版本或通过管理器检查更新。
- 更新后重启，避免 Zygote 仍映射旧版 `.so`。
- 更新日志见 [changelog.md](https://github.com/3515615107/Lineage_Hide/blob/main/changelog.md)。
