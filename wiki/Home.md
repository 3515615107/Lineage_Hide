# Lineage Hide Wiki

**Lineage Hide** is a Zygisk module that hides LineageOS and other custom-ROM fingerprints from third-party Android apps.

**Lineage Hide** 是一个用于隐藏 LineageOS / 自定义 ROM 特征的 Zygisk 模块，建议搭配 **BakaSU**（内核基于 BakaSU `main` 分支集成）与 **SUSFS** 使用，支持 `arm64-v8a` 与 `armeabi-v7a`。

## Wiki 导航 / Navigation

- [Installation / 安装](Installation)
- [Compatibility and Requirements / 兼容性与要求](Compatibility-and-Requirements)
- [BakaSU, Zygisk Next and SUSFS / BakaSU、Zygisk Next 与 SUSFS](SUSFS-and-Kernel)
- [Hidden Channels / 隐藏通道](Hidden-Channels)
- [Verification / 验证](Verification)
- [FAQ and Troubleshooting / 常见问题](FAQ)

## 项目链接 / Project links

- [Repository / 仓库](https://github.com/3515615107/Lineage_Hide)
- [中文 README](https://github.com/3515615107/Lineage_Hide/blob/main/README.zh-CN.md)
- [English README](https://github.com/3515615107/Lineage_Hide/blob/main/README.md)
- [Releases / 发布](https://github.com/3515615107/Lineage_Hide/releases)
- [Changelog / 更新日志](https://github.com/3515615107/Lineage_Hide/blob/main/changelog.md)

## 快速开始 / Quick start

1. 使用 BakaSU，并建议从 BakaSU `main` 分支集成内核以获得最大兼容性。
2. 安装 Zygisk Next 与 SUSFS，刷入最新 `Lineage_Hide.zip` 后重启。
3. 在 Zygisk Next 管理器中设置：Denylist Policy 为 `Unmount Only`，关闭 `Use anonymous memory`，开启 `Use Zygisk Next linker`。
4. 详细步骤见 [Installation](Installation) 与 [Verification](Verification)。
