# Compatibility and Requirements / 兼容性与要求

## Environment / 环境

| Item / 项目 | Requirement / 要求 |
| --- | --- |
| Root / Kernel | KernelSU, APatch or a fork; Magisk is not supported / KernelSU、APatch 或其分支；不支持 Magisk |
| Zygisk | NeoZygisk, ReZygisk, Zygisk Next or compatible; must load modules into apps / NeoZygisk、ReZygisk、Zygisk Next 或兼容实现，并必须向应用加载模块 |
| SUSFS | SUSFS 2.4+ hides all files; older/LKM versions hide part; without SUSFS files stay visible and the WebUI reports it / SUSFS 2.4+ 可隐藏全部文件；旧版本/LKM 只能部分隐藏；无 SUSFS 时文件保持可见且 WebUI 会提示 |
| NoMount / Hybrid Mount | Optional; needed to update `libstagefright.so` for all processes / 可选；用于让所有进程使用修改后的 `libstagefright.so` |
| ABI | `arm64-v8a`, `armeabi-v7a`; dual-ABI `jq` and C++ `rename_symbol` / `patch_osversion` helpers / `arm64-v8a`、`armeabi-v7a`；内置双 ABI `jq` 与 C++ `rename_symbol` / `patch_osversion` 工具 |
| Android / ROM | Android 16 used in testing, framework compared with Android 10–17; Android 10 filters apps only / 测试使用 Android 16，并与 Android 10–17 framework 对比；Android 10 仅在应用内过滤 |
| Python / Python | Python 3 only for the optional kernel patches / 仅可选内核补丁需要 Python 3 |

## Notes / 兼容性说明

- **Before Android 15 / Android 15 之前**: some ROM overlays stay visible as files until an app with an App Zygote has run. / 在某个带 App Zygote 的应用运行前，部分 ROM overlay 文件会保持可见。
- **Android 10 / Android 10**: `system_server` is not filtered; only in-app hooks run. / 不过滤 `system_server`，仅运行应用内 hook。
- **16 KiB kernels / 16 KiB 页内核**: supported since 4.1. / 4.1 起支持。
- **Zygisk skips apps / Zygisk 跳过应用**: those apps still find a few overlay files and may expose the ROM product name in some cases; check WebUI/logs for the module description. / 被跳过的应用仍可能发现少量 overlay 文件，并可能在某些情况下看到 ROM 产品名；请查看 WebUI/日志中的模块说明。
- **SELinux probes / SELinux 探测**: without the optional kernel patches native code can still find ROM SELinux types and kernel version text. / 未应用可选内核补丁时，native 代码仍可发现 ROM 的 SELinux 类型和内核版本文本。
