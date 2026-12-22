# Hidden Channels / 隐藏通道

Lineage Hide handles the following channels in third-party app processes (all in-process channels apply only to third-party apps with `uid >= 10000` that are not listed in `config.json`'s `system_packages` / `exclude_packages`).

Lineage Hide 在第三方应用进程中处理以下通道（所有进程内通道只对 `uid >= 10000`、不在 `config.json` 的 `system_packages` / `exclude_packages` 中的第三方应用生效）：

| Channel / 通道 | Mechanism / 机制 |
| --- | --- |
| ServiceManager services / ServiceManager 服务 | `BinderProxy.transactNative` JNI hook; enumeration/debug replies are filtered in the Parcel layer, direct lookups are rewritten in a private request copy. Keyword: `lineage` (case-insensitive), exact name `profile`; matches become equal-length `_`. / `BinderProxy.transactNative` JNI hook；枚举/调试回复在 Parcel 层过滤；直接 lookup 在私有请求副本中等长改写。关键词：`lineage`（大小写不敏感），精确匹配 `profile`；匹配项替换为等长 `_` |
| Resource package / 资源包 | `AssetManager` name/ID lookups treat `lineageos.platform` (package ID `0x3f`) as absent. / `AssetManager` 资源名/ID 查询把 `lineageos.platform`（资源包 ID `0x3f`）按不存在处理 |
| System features / 系统 feature | Rewrites `hasSystemFeature` requests; the Parcel read side replaces the nine `org.lineageos.*` names (including `org.lineageos.accessories`) with equal-length `_` placeholders. / 改写 `hasSystemFeature` 请求；`Parcel` 读取侧把 9 个 `org.lineageos.*` 名称（含 `org.lineageos.accessories`）替换为等长 `_` 占位串 |
| Protected broadcasts / 受保护广播 | Copies outbound `IActivityManager` broadcast requests and replaces the ten LineageOS Actions with equal-length `_`. / 复制外发 `IActivityManager` 广播请求，把 10 个 LineageOS Action 等长替换为 `_` |
| Reflection constant / 反射常量 | Removes `LINEAGE_APK_PATH` from `AssetManager` reflection results. / 从 `AssetManager` 的反射结果中移除 `LINEAGE_APK_PATH` |
| System properties / 系统属性 | Property spoofing and cleaning of `lineage` names/values; see [SUSFS and Kernel](SUSFS-and-Kernel). / 属性伪装与 `lineage` 名称/值清理，见 [SUSFS and Kernel](SUSFS-and-Kernel) |
| `Build.HARDWARE` | When `build_hardware` in `config.json` is non-empty, injected app processes override `android.os.Build.HARDWARE` with the configured value. / 当 `config.json` 的 `build_hardware` 非空时，被注入的应用进程把 `android.os.Build.HARDWARE` 覆盖为配置值。 |
| `libstagefright.so` | At install time, bundled C++ `rename_symbol` renames `_ZN7android15ANetworkSession10threadLoopEv` in place with equal length and maintains GNU/SysV hash tables. / 安装时由内置 C++ `rename_symbol` 工具原地等长重命名 `_ZN7android15ANetworkSession10threadLoopEv` 并维护 GNU/SysV 哈希表 |
| `pm` / `service` wrappers / 系统包与服务 wrapper | The `pm` / `service` wrappers rewrite app-process output case-insensitively to equal-length `lineage` → `_______`. / `pm` / `service` wrapper 对应用进程输出做大小写不敏感的等长 `lineage` → `_______` 改写 |

> All in-process rewrites are length-preserving where possible and never write directly into Binder reply buffers. See the [README](https://github.com/3515615107/Lineage_Hide/blob/main/README.md) / [中文 README](https://github.com/3515615107/Lineage_Hide/blob/main/README.zh-CN.md) for details. / 所有进程内改写都尽量保持字符串长度不变，且不会直接写入 Binder 回复缓冲区。详见仓库 README。
