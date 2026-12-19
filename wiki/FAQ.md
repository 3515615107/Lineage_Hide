# FAQ and Troubleshooting / 常见问题

## 为什么必须搭配 BakaSU？
本项目针对 BakaSU + SUSFS 环境设计；建议从 BakaSU 的 **`main`** 分支集成内核以获得最大兼容性支持。

## 为什么 Zygisk Next 提示 module(s) with issue: lineage_hide？
旧版本为运行期日志长期保留了 `connectCompanion()` socket，Zygisk Next 1.3.4+ 会把它识别为 FD 泄漏。3.0 起模块在 `preAppSpecialize` 返回前关闭 companion socket，正常安装新版后不应再报警。

## 日志里的 `E/LineageHide: field hook Class.getDeclaredFields0 unavailable` 是什么？
这是可选反射 hook 的兼容诊断；3.0 起降级为 info，只有所有字段 hook 都不可用时才记录 error。旧日志可清空：
```sh
su -c ': > /data/adb/modules/lineage_hide/lineage_hide.log'
```

## 为什么 `libstagefright.so` 仍然可见？
隐藏核心媒体库会破坏流媒体播放和 Termux:X11 等应用，因此模块改为安装时由内置 Python 运行时与 `scripts/rename_symbol.py` 原地等长重命名特征符号；库本身保持可见，只有改写失败时才回退到 SUSFS path-loop 隐藏。

## 为什么内存扫描仍可能搜到 `lineage`？
系统框架本身（`framework.jar`、`libandroidfw.so`、overlay 资源等）以及 Zygisk Next 的匿名分配器区域可能保留 `lineage`/`org.lineageos` 字符串；模块 hook 不会清除已映射的系统框架内容。SUSFS 主要隐藏 procfs 路径与映射条目。

## 网页搜索为什么找不到项目？
请确认使用精确关键词 `Lineage Hide`、`Lineage_Hide`、`3515615107/Lineage_Hide`、`Zygisk SUSFS`；搜索引擎收录需要时间和外部链接。项目已补充描述、topics 与 Wiki；也可以把项目链接分享到相关社区，并向 Google/Bing 提交索引。

## 更新后没有生效？
模块 `.so` 会被 zygote 映射，更新模块后必须重启设备。
