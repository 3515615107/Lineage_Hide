# Compatibility and Requirements / 兼容性与要求

## 环境 / Environment

| 项目 | 要求 |
| --- | --- |
| Root / Kernel | BakaSU（推荐从 `main` 分支集成内核） |
| Zygisk | Zygisk Next，Denylist Policy = `Unmount Only`，关闭 anonymous memory，开启 Zygisk Next linker |
| SUSFS | 建议启用并配合内核补丁 |
| ABI | `arm64-v8a`、`armeabi-v7a` |
| ROM | LineageOS 23.2+（测试：OnePlus 8T，LineageOS 24 / Android 17） |
| 挂载模式 | Hybrid Mount 建议使用 VFS；需要 MetaModule 环境 |

## 兼容性说明 / Notes

- **会修改 `/system`**：安装 `pm`/`service` wrapper，改写 `build.prop` 中的 `userdebug`，并覆盖 `libstagefright.so` 的符号改写副本（system 与 APEX 的 `lib64`/`lib` 路径）。
- **libstagefright.so 保持可见**：模块不会通过 SUSFS 隐藏该核心流媒体库，而是安装时用 `rename_symbol` / `rename_symbol32` 原地等长重命名检测特征符号并更新哈希表，避免流媒体和 Termux:X11 等功能失效。
- **OnePlus EU 机型**：请安装官方“软件商店”，否则部分应用的特征检查会被触发。
- **部分应用闪退**：可参考 README 中推荐的 Zygisk Next 版本，并确认三项设置正确。
- **LineageOS 24 accessories**：3.1 起会过滤新增的 `org.lineageos.accessories` feature，避免春秋 Native check 通过系统 feature 列表检出。
