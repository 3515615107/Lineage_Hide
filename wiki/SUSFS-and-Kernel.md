# BakaSU, Zygisk Next and SUSFS / BakaSU、Zygisk Next 与 SUSFS

## 推荐组合 / Recommended stack

- **BakaSU**：建议使用 BakaSU `main` 分支集成内核以获得最大兼容性支持。
- **Zygisk Next**：`Denylist Policy = Unmount Only`、关闭 `Use anonymous memory`、开启 `Use Zygisk Next linker`。
- **SUSFS**：`service.sh` 每次开机调用 `ksu_susfs`：
  - 开启 `hide_sus_mnts_for_non_su_procs` 与 `enable_avc_log_spoofing`；
  - 用 `add_sus_path_loop` 隐藏带 `*lineage*` / `*gapps*` 的路径；
  - 用 `add_sus_map` 隐藏文件映射与 idmap；
  - 隐藏模块自身的 `zygisk/arm64-v8a.so`、`zygisk/armeabi-v7a.so` 与 Zygisk Next 库；
  - 清理名称或值中含 `lineage`/`Lineage` 的系统属性。
- **属性伪装**：`ro.boot.flash.locked=1`、`ro.boot.verifiedbootstate=green`、`ro.boot.vbmeta.device_state=locked`、`ro.debuggable=0`、`ro.build.type=user` 等。

## 内核补丁 / Kernel patches

1. **`scripts/patch/add_sus_lineage_hide.sh`**
   - 以下判定跟随 SUSFS 可见性：仅对 KernelSU 标记为已卸载模块的应用（未授予 root 且开启“卸载模块”，含隔离进程）改写 procfs 路径输出中的 `lineage`/`Lineage` 为 `unknown`/`Unknown`，并排除 `set_sus_path_uid_filter` 选中的应用；无 SUSFS 时回退为应用 UID ≥ 10000；
   - 清理 `scripts/setlocalversion` 的 `-dirty` 后缀；
   - 支持 `--check` / `--revert`，幂等。
2. **`scripts/patch/selinux_hide_expand.sh`**
   - 加固 KernelSU/BakaSU `selinux_hide`：拦截 `adbroot`、`su`、`magisk`、`ksu`、`lsposed_file`、`xposed_*`、`zygisk_*` 等特权上下文探针；
   - 覆盖 `/sys/fs/selinux/context`、`/sys/fs/selinux/access`、`/proc/self/attr/current` 以及 App Zygote `NETLINK_SELINUX` socket `security.selinux` setxattr 探针；
   - 支持 `--check` / `--revert`，幂等。

```bash
scripts/patch/add_sus_lineage_hide.sh /path/to/kernel
scripts/patch/selinux_hide_expand.sh /path/to/kernel
```

> 补丁应用后需要重新编译并刷入内核。详见仓库 README。
