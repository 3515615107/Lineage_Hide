# Hidden Channels / 隐藏通道

Lineage Hide 在第三方应用进程中处理以下通道（所有进程内通道只对 `uid >= 10000`、不在 `config.json` 的 `system_packages` / `exclude_packages` 中的第三方应用生效）：

| 通道 | 机制 |
| --- | --- |
| ServiceManager 服务 | `BinderProxy.transactNative` JNI hook；枚举/调试回复在 Parcel 层过滤；直接 lookup 在私有请求副本中等长改写。关键词：`lineage`、`crdroid`、`aospa`、`pixelexperience`、`omnirom`、`protonaosp`，精确匹配 `profile` |
| 资源包 | `AssetManager` 资源名/ID 查询把 `lineageos.platform`（资源包 ID `0x3f`）按不存在处理 |
| 系统 feature | 改写 `hasSystemFeature` 请求；`Parcel` 读取侧把 9 个 `org.lineageos.*` 名称（含 `org.lineageos.accessories`）替换为等长占位串 |
| 受保护广播 | 复制外发 `IActivityManager` 广播请求，等长替换 10 个 LineageOS Action |
| 反射常量 | 从 `AssetManager` 的反射结果中移除 `LINEAGE_APK_PATH` |
| 系统属性 | 属性伪装与 `lineage` 名称/值清理，见 [SUSFS and Kernel](SUSFS-and-Kernel) |
| `libstagefright.so` | 安装时由内置 C++ `rename_symbol` 工具原地等长重命名 `_ZN7android15ANetworkSession10threadLoopEv` 并维护 GNU/SysV 哈希表 |
| 系统包 / 服务 wrapper | `pm` / `service` wrapper 对应用进程输出做等长改写 |

> 所有进程内改写都尽量保持字符串长度不变，且不会直接写入 Binder 回复缓冲区。详见仓库 [README](https://github.com/3515615107/Lineage_Hide/blob/main/README.zh-CN.md)。
