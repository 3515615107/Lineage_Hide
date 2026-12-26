# Hidden Channels / 隐藏通道

Lineage Hide handles the following channels on devices running KernelSU/APatch with a compatible Zygisk and, for files, SUSFS.

Lineage Hide 在 KernelSU/APatch、兼容 Zygisk 以及（处理文件时的）SUSFS 环境下处理以下通道：

| Channel / 通道 | Mechanism / 机制 |
| --- | --- |
| ROM recognition / ROM 识别 | The installer and each boot identify ROM packages, permissions, features, providers, services, certificates, classes, properties and files from the ROM's own signing key, packages and properties. / 安装器和每次启动根据 ROM 自身签名证书、软件包与属性识别 ROM 软件包、权限、feature、provider、服务、证书、类、属性和文件。 |
| `system_server` filtering / `system_server` 过滤 | Java-level answers, native commands (`cmd package`, `pm`, `service list`) and `servicemanager` results are filtered before reaching ordinary apps. / 在到达普通应用之前过滤 Java 层结果、native 命令（`cmd package`、`pm`、`service list`）与 `servicemanager` 结果。 |
| In-app hooks / 应用内 Hook | Binder, `AssetManager`, reflection, `Build` and class loading hooks cover queries that stay inside the app process. / 通过 Binder、`AssetManager`、反射、`Build` 和类加载 hook 覆盖不会离开应用进程的查询。 |
| System properties / 系统属性 | ROM properties and property-index traces are removed; remaining properties are rewritten to stock-build values (`sync_props`, `contains_props`, `prop_fix_switch`). / 删除 ROM 属性及属性索引痕迹；其余属性改写为原厂值（`sync_props`、`contains_props`、`prop_fix_switch`）。 |
| Files and overlays / 文件与 overlay | SUSFS hides ROM paths and maps; stock files mentioning the ROM are shown as neutral copies; preinstalled apps and launcher remain visible. / SUSFS 隐藏 ROM 路径与映射；原厂存在但提到 ROM 的文件显示为中性副本；预装应用和桌面保持可见。 |
| `libstagefright.so` | LineageOS's extra symbol is removed for all processes under NoMount/Hybrid Mount, otherwise in the app-visible copy. / 在 NoMount/Hybrid Mount 下移除所有进程的 LineageOS 符号，否则改写应用可见副本。 |
| Protected broadcast / 受保护广播 | Outbound LineageOS protected broadcasts are scrubbed in the request copy. / 在请求副本中清理外发的 LineageOS 受保护广播。 |
| Reflection constants / 反射常量 | `LINEAGE_APK_PATH` is removed from reflection results. / 从反射结果中移除 `LINEAGE_APK_PATH`。 |
| Kernel probes / 内核探测 | Optional `patchs/add_sus_lineage_hide.sh` and `patchs/selinux_hide_expand.sh` scrub procfs paths and SELinux context probes. / 可选补丁 `patchs/add_sus_lineage_hide.sh` 与 `patchs/selinux_hide_expand.sh` 清理 procfs 路径和 SELinux 上下文探测。 |

> All in-process rewrites are length-preserving where possible and never write directly into Binder reply buffers. See the [README](https://github.com/3515615107/Lineage_Hide/blob/main/README.md) / [中文 README](https://github.com/3515615107/Lineage_Hide/blob/main/README.zh-CN.md) for details. / 所有进程内改写都尽量保持字符串长度不变，且不会直接写入 Binder 回复缓冲区。详见仓库 README。
