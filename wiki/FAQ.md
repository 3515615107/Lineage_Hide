# FAQ and Troubleshooting / 常见问题

## Why is BakaSU required? / 为什么必须搭配 BakaSU？

The module is designed for the BakaSU + SUSFS environment; integrating the kernel from BakaSU's **`main`** branch gives maximum compatibility support.

本项目针对 BakaSU + SUSFS 环境设计；建议从 BakaSU 的 **`main`** 分支集成内核以获得最大兼容性支持。

## Why does Zygisk Next report `module(s) with issue: lineage_hide`? / 为什么 Zygisk Next 提示 module(s) with issue: lineage_hide？

Older builds kept the `connectCompanion()` socket open for runtime logging, which Zygisk Next 1.3.4+ reports as an FD leak. Since 3.0 the module closes the companion socket before `preAppSpecialize` returns; a current install should not trigger this warning.

旧版本为运行期日志长期保留了 `connectCompanion()` socket，Zygisk Next 1.3.4+ 会把它识别为 FD 泄漏。3.0 起模块在 `preAppSpecialize` 返回前关闭 companion socket，正常安装新版后不应再报警。

## What is `E/lineage_hide: field hook Class.getDeclaredFields0 unavailable`? / 日志里的这条错误是什么？

It is a compatibility diagnostic for an optional reflection hook; since 3.0 it is logged at info level, and an error is only logged when all field hooks are unavailable. Module logs go to logcat via the root companion and can be viewed live in the WebUI Logs tab, or filtered with:

这是可选反射 hook 的兼容诊断；3.0 起降级为 info，只有所有字段 hook 都不可用时才记录 error。模块日志经 root companion 输出到 logcat，可在 WebUI 的“日志”页实时查看，也可用以下命令筛选：

```sh
su -c 'logcat -s lineage_hide'
```

## Why is `libstagefright.so` still visible? / 为什么 `libstagefright.so` 仍然可见？

Hiding the core media library breaks streaming playback and apps such as Termux:X11, so the module instead renames the detector symbol in place with the bundled C++ `rename_symbol` tool at install time; the library stays visible, and only failed patches fall back to SUSFS path-loop hiding.

隐藏核心媒体库会破坏流媒体播放和 Termux:X11 等应用，因此模块改为安装时由内置 C++ `rename_symbol` 工具原地等长重命名特征符号；库本身保持可见，只有改写失败时才回退到 SUSFS path-loop 隐藏。

## Why can a memory scan still find `lineage`? / 为什么内存扫描仍可能搜到 `lineage`？

System framework files (`framework.jar`, `libandroidfw.so`, overlay resources, etc.) and Zygisk Next anonymous allocations may still contain `lineage`/`org.lineageos` strings; the hooks do not clear already-mapped framework contents. SUSFS mainly hides procfs paths and mapping entries.

系统框架本身（`framework.jar`、`libandroidfw.so`、overlay 资源等）以及 Zygisk Next 的匿名分配器区域可能保留 `lineage`/`org.lineageos` 字符串；模块 hook 不会清除已映射的系统框架内容。SUSFS 主要隐藏 procfs 路径与映射条目。

## Why can't web search find the project? / 网页搜索为什么找不到项目？

Search with exact terms such as `Lineage Hide`, `Lineage_Hide`, `3515615107/Lineage_Hide` or `Zygisk SUSFS`; indexing takes time and external links help. The project now has descriptions, topics and a Wiki, and you can share the link with relevant communities or submit it to Google/Bing.

请确认使用精确关键词 `Lineage Hide`、`Lineage_Hide`、`3515615107/Lineage_Hide`、`Zygisk SUSFS`；搜索引擎收录需要时间和外部链接。项目已补充描述、topics 与 Wiki；也可以把项目链接分享到相关社区，并向 Google/Bing 提交索引。

## Changes don't take effect after updating? / 更新后没有生效？

The module `.so` stays mapped by zygote; reboot after updating the module.

模块 `.so` 会被 zygote 映射，更新模块后必须重启设备。
