# Hidden Channels / 隐藏通道

Lineage Hide handles the following channels in third-party app processes (all in-process channels apply only to third-party apps with `uid >= 10000` that are not listed in `config.json`'s `system_packages` / `exclude_packages`).

Lineage Hide 在第三方应用进程中处理以下通道（所有进程内通道只对 `uid >= 10000`、不在 `config.json` 的 `system_packages` / `exclude_packages` 中的第三方应用生效）：

| Channel / 通道 | Mechanism / 机制 |
| --- | --- |
| ServiceManager services / ServiceManager 服务 | `BinderProxy.transactNative` JNI hook; enumeration/debug replies are replaced by a filtered copy, direct lookups are rewritten in a private request copy. Keywords: `lineage`, `crdroid`, `aospa`, `pixelexperience`, `omnirom`, `protonaosp` (case-insensitive), exact name `profile`. / `BinderProxy.transactNative` JNI hook；枚举/调试回复替换为过滤后的副本；直接 lookup 在私有请求副本中等长改写。关键词：`lineage`、`crdroid`、`aospa`、`pixelexperience`、`omnirom`、`protonaosp`（大小写不敏感），精确匹配 `profile` |
| Resource package / 资源包 | `AssetManager` name/ID lookups treat `lineageos.platform` (package ID `0x3f`) as absent. / `AssetManager` 资源名/ID 查询把 `lineageos.platform`（资源包 ID `0x3f`）按不存在处理 |
| System features / 系统 feature | Rewrites `hasSystemFeature` requests and removes every `org.lineageos.*` entry from the feature list. / 改写 `hasSystemFeature` 请求；从 feature 列表中移除所有 `org.lineageos.*` 条目 |
| Installed packages and signatures / 已安装软件包与签名 | The replies of the system services leave out the ROM's packages, and signing certificates with the ROM as their subject are replaced. / 各系统服务的回复中移除 ROM 自带软件包，并替换主体为 ROM 的签名证书 |
| Framework resources and classes / 框架资源与类 | Strings and paths that name the ROM's apps are gone; `android.adbroot.*` counts as absent. / 移除指向 ROM 应用的字符串与路径，`android.adbroot.*` 按不存在处理 |
| Files / 文件 | SUSFS hides the ROM's files from ordinary apps, or redirects them to a neutral copy of the same size. / SUSFS 对普通应用隐藏 ROM 文件，或重定向到大小相同的中性副本 |
| Permissions and settings provider / 权限与设置提供者 | Queries for ROM permissions and `lineagesettings` behave as if they did not exist. / ROM 权限与 `lineagesettings` 的查询表现与不存在时一致 |
| Inherited descriptors / 继承的描述符 | ROM-named APKs that zygote keeps open are replaced by copies with a random name. / 把 zygote 持有的带 ROM 名称的 APK 换成随机名称的副本 |
| `android.os.Build` | Fields that zygote cached before the properties were corrected are updated. / 更新 zygote 在属性修正之前缓存的字段 |
| Protected broadcasts / 受保护广播 | Copies outbound `IActivityManager` broadcast requests and replaces the ten LineageOS Actions with equal-length `_`. / 复制外发 `IActivityManager` 广播请求，把 10 个 LineageOS Action 等长替换为 `_` |
| Reflection constant / 反射常量 | Removes `LINEAGE_APK_PATH` from `AssetManager` reflection results. / 从 `AssetManager` 的反射结果中移除 `LINEAGE_APK_PATH` |
| System properties / 系统属性 | Property spoofing and cleaning of `lineage` names/values; see [SUSFS and Kernel](SUSFS-and-Kernel). / 属性伪装与 `lineage` 名称/值清理，见 [SUSFS and Kernel](SUSFS-and-Kernel) |
| `Build.HARDWARE` | When `build_hardware` in `config.json` is non-empty, injected app processes override `android.os.Build.HARDWARE` with the configured value. / 当 `config.json` 的 `build_hardware` 非空时，被注入的应用进程把 `android.os.Build.HARDWARE` 覆盖为配置值。 |
| `libstagefright.so` | At install time, bundled C++ `rename_symbol` renames `_ZN7android15ANetworkSession10threadLoopEv` in place with equal length and maintains GNU/SysV hash tables. / 安装时由内置 C++ `rename_symbol` 工具原地等长重命名 `_ZN7android15ANetworkSession10threadLoopEv` 并维护 GNU/SysV 哈希表 |
| Native code and commands / native 代码与命令 | `system_server` applies the same rules before it answers; the ROM's services are not on the lists of `service`, `cmd` and `dumpsys`. / `system_server` 在回复之前应用相同规则；`service`、`cmd`、`dumpsys` 的列表中不含 ROM 服务 |

> Names replaced in requests keep their length, and nothing is ever written into a Binder reply buffer. See the [README](https://github.com/3515615107/Lineage_Hide/blob/main/README.md) / [中文 README](https://github.com/3515615107/Lineage_Hide/blob/main/README.zh-CN.md) for details. / 请求中被替换的名称保持长度不变；模块不会直接写入 Binder 回复缓冲区。详见仓库 README。
