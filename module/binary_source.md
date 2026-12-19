# Sources & Checksums / 来源与校验值

Saved / 保存日期: 2026-12-20

- `*_arm` files are 32-bit ARM (ELF32) Android executables/runtimes.
- `*_arm64` files are 64-bit ARM (AArch64 / ELF64) Android executables/runtimes.
- `*_arm` 文件为 32 位 ARM（ELF32）Android 可执行文件/运行时。
- `*_arm64` 文件为 64 位 ARM（AArch64 / ELF64）Android 可执行文件/运行时。

## Top-level binaries / 顶层二进制

### `bin/jq_arm`

- Version / 版本: jq 1.8.2
- Source / 来源: https://github.com/jqlang/jq/releases/download/jq-1.8.2/jq-linux-armhf
- Official checksums / 官方校验文件: https://github.com/jqlang/jq/releases/download/jq-1.8.2/sha256sum.txt
- SHA-256: `78458244fb546469b4042e9e07cf78714ef6848895eb9515df76b4eb0b1dc992`
- Matches the official `jq-linux-armhf` checksum / 与官方 `jq-linux-armhf` 校验值一致

### `bin/jq_arm64`

- Version / 版本: jq 1.8.2
- Source / 来源: https://github.com/jqlang/jq/releases/download/jq-1.8.2/jq-linux-arm64
- Official checksums / 官方校验文件: https://github.com/jqlang/jq/releases/download/jq-1.8.2/sha256sum.txt
- SHA-256: `8b85c817833814ddca00a144c33705546355afccf0cf39b188f3cdb48b852309`
- Matches the official `jq-linux-arm64` checksum / 与官方 `jq-linux-arm64` 校验值一致

### `bin/yq_arm`

- Version / 版本: yq v4.55.1
- Source / 来源: https://github.com/mikefarah/yq/releases/download/v4.55.1/yq_linux_arm
- Official checksums / 官方校验文件: https://github.com/mikefarah/yq/releases/download/v4.55.1/checksums
- SHA-256: `178c3e68b015a32f4a1b90accb4cdc4fdb796bbcdc46249dcace5e661420f60e`
- Matches the official `yq_linux_arm` checksum / 与官方 `yq_linux_arm` 校验值一致

### `bin/yq_arm64`

- Version / 版本: yq v4.55.1
- Source / 来源: https://github.com/mikefarah/yq/releases/download/v4.55.1/yq_linux_arm64
- Official checksums / 官方校验文件: https://github.com/mikefarah/yq/releases/download/v4.55.1/checksums
- SHA-256: `69d0349df0e6b6bcedc7261d4672c09169505fbbbce277e4a20dcec8ee7580e9`
- Matches the official `yq_linux_arm64` checksum / 与官方 `yq_linux_arm64` 校验值一致

### `bin/curl_arm`

- Version / 版本: curl 8.18.0（libandroid armeabi-v7a / libandroid armeabi-v7a）
- Release page / 来源发布页: https://github.com/vvb2060/curl-android/releases/tag/v8.18.0
- Source archive / 来源压缩包: https://github.com/vvb2060/curl-android/releases/download/v8.18.0/tool-release.apk.xz
- Source archive SHA-256 / 来源压缩包 SHA-256: `0aa32165eb4a9cb8a56e13053cd3bc80cccb0c761b4daf9688c3e3667522bb4b`
- Local file / 本地文件: `bin/curl_arm` is the renamed `tool-release.apk.xz/tool-release.apk/lib/armeabi-v7a/libcurl.so` binary; SHA-256: `daf69eca37206d4c40b95a785ee7f49cd0374d284fc004be3db04229929defdf`
- 本地文件：`bin/curl_arm` 为解压后的 `tool-release.apk.xz/tool-release.apk/lib/armeabi-v7a/libcurl.so` 二进制重命名；SHA-256：`daf69eca37206d4c40b95a785ee7f49cd0374d284fc004be3db04229929defdf`

### `bin/curl_arm64`

- Version / 版本: curl 8.18.0（libandroid arm64-v8a / libandroid arm64-v8a）
- Release page / 来源发布页: https://github.com/vvb2060/curl-android/releases/tag/v8.18.0
- Source archive / 来源压缩包: https://github.com/vvb2060/curl-android/releases/download/v8.18.0/tool-release.apk.xz
- Source archive SHA-256 / 来源压缩包 SHA-256: `0aa32165eb4a9cb8a56e13053cd3bc80cccb0c761b4daf9688c3e3667522bb4b`
- Local file / 本地文件: `bin/curl_arm64` is the renamed `tool-release.apk.xz/tool-release.apk/lib/arm64-v8a/libcurl.so` binary; SHA-256: `c78079c0239f0a6c44aa7e9180f97d4c3d175495d1ccf565a8854abd15f68b60`
- 本地文件：`bin/curl_arm64` 为解压后的 `tool-release.apk.xz/tool-release.apk/lib/arm64-v8a/libcurl.so` 二进制重命名；SHA-256：`c78079c0239f0a6c44aa7e9180f97d4c3d175495d1ccf565a8854abd15f68b60`

## Python portable runtimes / 便携运行时

### `python_arm/`

- Version / 版本: Python 3.14.10（Android API 24 / ARM32 / ELF32）
- Build notes / 制作方式:
  - English: The `.deb` packages below were downloaded from the official Termux `termux-main` ARM repository, unpacked and merged into a self-contained directory, with these local changes:
    - Removed headers, documentation, repository metadata, `debpython`, legacy OpenSSL 3 modules and other non-runtime files
    - Set RUNPATH to `$ORIGIN` relative paths with `patchelf`
    - Rewrote the `bin/python3.14` and `bin/pydoc3.14` launchers to remove Termux path dependencies
    - Patched Termux paths in `subprocess`, `posixpath`, `tempfile`, `mimetypes` and `ctypes/util`
    - Enabled `-X frozen_modules=off` in the launcher so the stdlib patches take effect
  - 中文：从 Termux 官方 `termux-main` ARM 仓库下载下列 `.deb`，解包后合并为自包含目录，并做了以下本地修改：
    - 删除头文件、文档、仓库元数据、`debpython`、旧版 OpenSSL 3 模块等非运行必需内容
    - 用 `patchelf` 将 RUNPATH 改为 `$ORIGIN` 相对路径
    - 重写 `bin/python3.14`、`bin/pydoc3.14` 启动脚本，移除 Termux 路径依赖
    - 修补 `subprocess`、`posixpath`、`tempfile`、`mimetypes`、`ctypes/util` 中的 Termux 路径
    - 通过启动器启用 `-X frozen_modules=off` 使标准库补丁生效
- Full file checksums / 完整文件校验: `python_arm/SHA256SUMS`

### `python_arm64/`

- Version / 版本: Python 3.14.10（Android API 24 / ARM64 / ELF64）
- Build notes / 制作方式:
  - English: The corresponding `.deb` packages in the table below were downloaded from the official Termux `termux-main` aarch64 repository, unpacked and merged into a self-contained directory, with the same local changes as `python_arm/`:
    - Removed headers, documentation, repository metadata, `debpython`, legacy OpenSSL 3 modules and other non-runtime files
    - Set RUNPATH to `$ORIGIN` relative paths with `patchelf` (`bin/python3.14-real` -> `$ORIGIN/../lib`, `lib-dynload` -> `$ORIGIN/../..`, `lib/ossl-modules` -> `$ORIGIN/..`, other `lib/*.so*` -> `$ORIGIN`)
    - Rewrote the `bin/python3.14` and `bin/pydoc3.14` launchers to remove Termux path dependencies
    - Patched Termux paths in `subprocess`, `posixpath`, `tempfile`, `mimetypes` and `ctypes/util`, and fixed the shebangs of `encodings/rot_13.py` and `ctypes/macholib/fetch_macholib`
    - Enabled `-X frozen_modules=off` in the launcher so the stdlib patches take effect
  - 中文：从 Termux 官方 `termux-main` aarch64 仓库下载下表对应的 `.deb`，解包后合并为自包含目录，并做了与 `python_arm/` 相同的本地修改：
    - 删除头文件、文档、仓库元数据、`debpython`、旧版 OpenSSL 3 模块等非运行必需内容
    - 用 `patchelf` 将 RUNPATH 改为 `$ORIGIN` 相对路径（`bin/python3.14-real` 为 `$ORIGIN/../lib`，`lib-dynload` 为 `$ORIGIN/../..`，`lib/ossl-modules` 为 `$ORIGIN/..`，其余 `lib/*.so*` 为 `$ORIGIN`）
    - 重写 `bin/python3.14`、`bin/pydoc3.14` 启动脚本，移除 Termux 路径依赖
    - 修补 `subprocess`、`posixpath`、`tempfile`、`mimetypes`、`ctypes/util` 中的 Termux 路径，并同步修正 `encodings/rot_13.py`、`ctypes/macholib/fetch_macholib` 的 shebang
    - 通过启动器启用 `-X frozen_modules=off` 使标准库补丁生效
- Full file checksums / 完整文件校验: `python_arm64/SHA256SUMS`

### Source `.deb` package list / 来源 `.deb` 包清单

Repository base / 仓库基址: https://packages.termux.dev/apt/termux-main/

| Package / 包名 | Version / 版本 | ARM URL / ARM 来源 | ARM `.deb` SHA-256 | AArch64 URL / AArch64 来源 | AArch64 `.deb` SHA-256 |
| --- | --- | --- | --- | --- | --- |
| python | 3.14.10-3 | https://packages.termux.dev/apt/termux-main/pool/main/p/python/python_3.14.10-3_arm.deb | `167c423d379ef0cca3c79279c83f2d037efbdbcb9ecef816ebd503e40c459444` | https://packages.termux.dev/apt/termux-main/pool/main/p/python/python_3.14.10-3_aarch64.deb | `ecf63afa6691dd41f7438caa6ca1aea3ec1e45b385c22ef8c2f8d54a074300b8` |
| ca-certificates | 1:2026.12.03 | https://packages.termux.dev/apt/termux-main/pool/main/c/ca-certificates/ca-certificates_1:2026.12.03_all.deb | `88f0589eed0543064cf74b3c327e5dfe17a83dd00081e285c778872fddce7540` | https://packages.termux.dev/apt/termux-main/pool/main/c/ca-certificates/ca-certificates_1:2026.12.03_all.deb | `88f0589eed0543064cf74b3c327e5dfe17a83dd00081e285c778872fddce7540` |
| gdbm | 1.26-1 | https://packages.termux.dev/apt/termux-main/pool/main/g/gdbm/gdbm_1.26-1_arm.deb | `52ce193d089b36f31432fc23b788ec25bcbf5f91427b117d6bb9b79a025a285c` | https://packages.termux.dev/apt/termux-main/pool/main/g/gdbm/gdbm_1.26-1_aarch64.deb | `c378de833aae3cf41f3028491ea11836479d9833ab653edc27d0c0e0e691d5c5` |
| libandroid-posix-semaphore | 0.1-4 | https://packages.termux.dev/apt/termux-main/pool/main/liba/libandroid-posix-semaphore/libandroid-posix-semaphore_0.1-4_arm.deb | `317f87d9a3e127bc9d694a558dccac7ff8080f36cbcc33d9c478819f029b6055` | https://packages.termux.dev/apt/termux-main/pool/main/liba/libandroid-posix-semaphore/libandroid-posix-semaphore_0.1-4_aarch64.deb | `0efa8677a0166315ba4e685863712eba0ca0a1732827492f38226e2723730c7a` |
| libandroid-support | 29-1 | https://packages.termux.dev/apt/termux-main/pool/main/liba/libandroid-support/libandroid-support_29-1_arm.deb | `67150f1cb050d4852cb21d2b138676c68920b2ec7f059795b287b75cf2cf6cb6` | https://packages.termux.dev/apt/termux-main/pool/main/liba/libandroid-support/libandroid-support_29-1_aarch64.deb | `f2f145d6135ad4843ac9670153be3e3944dc1e6f1736d46d2306c28f2b86f517` |
| libbz2 | 1.0.8-8 | https://packages.termux.dev/apt/termux-main/pool/main/libb/libbz2/libbz2_1.0.8-8_arm.deb | `e432fbc010384ebb73c7f381e6016312870152fff01a0d413a274ba6bfe9bd4c` | https://packages.termux.dev/apt/termux-main/pool/main/libb/libbz2/libbz2_1.0.8-8_aarch64.deb | `4335d7f060650b0aabef545d1334c2f9f280223d5962e13c24a00ec934b794ba` |
| libcrypt | 0.2-7 | https://packages.termux.dev/apt/termux-main/pool/main/libc/libcrypt/libcrypt_0.2-7_arm.deb | `4f42aad0e62283181007fe651f20d5976fe322616b1be7f4e1c9fbbe0a5d1e83` | https://packages.termux.dev/apt/termux-main/pool/main/libc/libcrypt/libcrypt_0.2-7_aarch64.deb | `7b682171428cf10544313500367f918a02234b1647150db4358846640f1c1e0c` |
| libexpat | 2.11.0 | https://packages.termux.dev/apt/termux-main/pool/main/libe/libexpat/libexpat_2.11.0_arm.deb | `807be744c5081330d1ca82ae47e386ae0a6e55a3f583467a61263f978e933adf` | https://packages.termux.dev/apt/termux-main/pool/main/libe/libexpat/libexpat_2.11.0_aarch64.deb | `ac744cb7cd047997da4410ca11d356ca9c952aa474b14a0032414d5677e0fbf1` |
| libffi | 3.8.3 | https://packages.termux.dev/apt/termux-main/pool/main/libf/libffi/libffi_3.8.3_arm.deb | `c1a1bf4fc6e4bc1423f04cccc0d88d2b21d8f96b8b2669288caa3ac0a9a0e2db` | https://packages.termux.dev/apt/termux-main/pool/main/libf/libffi/libffi_3.8.3_aarch64.deb | `b02d4d1ce52c70c621f2c550d4b79b465b5ab4b89a0f29719657ccef946de73b` |
| liblzma | 5.8.5 | https://packages.termux.dev/apt/termux-main/pool/main/libl/liblzma/liblzma_5.8.5_arm.deb | `7b9c58e6ce49408857323d0be7a58a5b44a5ccee47b710a4e4d1b6acf1799332` | https://packages.termux.dev/apt/termux-main/pool/main/libl/liblzma/liblzma_5.8.5_aarch64.deb | `941f2d822b81dd649ff921d14c024f7823ae55d9ddb085292634a9eb430b0de7` |
| libsqlite | 3.55.0 | https://packages.termux.dev/apt/termux-main/pool/main/libs/libsqlite/libsqlite_3.55.0_arm.deb | `0c4eb6a1530ecc1b6d7db602dd2b8ce09e1460487add26d035b53dcd961a0c5b` | https://packages.termux.dev/apt/termux-main/pool/main/libs/libsqlite/libsqlite_3.55.0_aarch64.deb | `0c8374c392f60b43eb61437dae1b30d1a45807960a6b80f356a398b6b722ea3a` |
| ncurses | 6.6.20260307+really6.5.20250830 | https://packages.termux.dev/apt/termux-main/pool/main/n/ncurses/ncurses_6.6.20260307+really6.5.20250830_arm.deb | `a729f77be4109f8123aeb59702e49bf2d30f67a213d305c276859af52e12a3bb` | https://packages.termux.dev/apt/termux-main/pool/main/n/ncurses/ncurses_6.6.20260307+really6.5.20250830_aarch64.deb | `f44bbfdc3d42ec0217bffa978309390e59cea5a48a9a83226d4a496c42ad0b99` |
| ncurses-ui-libs | 6.6.20260307+really6.5.20250830 | https://packages.termux.dev/apt/termux-main/pool/main/n/ncurses-ui-libs/ncurses-ui-libs_6.6.20260307+really6.5.20250830_arm.deb | `1379d901c39abf9a5ca1a6f408fb0ab0047a6f23e95a28573fcea05675450877` | https://packages.termux.dev/apt/termux-main/pool/main/n/ncurses-ui-libs/ncurses-ui-libs_6.6.20260307+really6.5.20250830_aarch64.deb | `7393f369009be189b3d4ec1f9b16ebd57621d6a1b22949ae07685573950d1f37` |
| openssl | 1:4.1.1 | https://packages.termux.dev/apt/termux-main/pool/main/o/openssl/openssl_1:4.1.1_arm.deb | `9ef587aa03aa07441a3508759cae89b0fe3aeb5f8c609c8d655b8c87a075eb10` | https://packages.termux.dev/apt/termux-main/pool/main/o/openssl/openssl_1:4.1.1_aarch64.deb | `7fc9cc8ce4e8212cabb70d782dbfdebffab1a42a5f9aee15b706be19e51a5368` |
| openssl3 | 3.6.5 | https://packages.termux.dev/apt/termux-main/pool/main/o/openssl3/openssl3_3.6.5_arm.deb | `21cc46f39704d2bcaf80f2a3640273e9ceb2b43af21854915fe60555cd40b880` | https://packages.termux.dev/apt/termux-main/pool/main/o/openssl3/openssl3_3.6.5_aarch64.deb | `8efc6eb4dc623d669ede8da9c05a52e263ea676d394cc6560cfade0d55ffdcf4` |
| readline | 8.3.6 | https://packages.termux.dev/apt/termux-main/pool/main/r/readline/readline_8.3.6_arm.deb | `4b3bdacdbee97503a9062a81e5e460ff5c4f3b35fed4b1cb3a612c5b8c79e64f` | https://packages.termux.dev/apt/termux-main/pool/main/r/readline/readline_8.3.6_aarch64.deb | `616cc73009bc0223f61caed8dd09455714455aa5ea5e180126e2f69c4c775136` |
| zlib | 1.4 | https://packages.termux.dev/apt/termux-main/pool/main/z/zlib/zlib_1.4_arm.deb | `a04f6ce4f36749b49a7ee0432e6fe3f235bdde95ed53f6b9f86138d58fbdc816` | https://packages.termux.dev/apt/termux-main/pool/main/z/zlib/zlib_1.4_aarch64.deb | `e3027565ae50bcd8ba5113c988b589754ae192c9cc3e6afbe3e4ed7c06b2598e` |
| zstd | 1.6.0 | https://packages.termux.dev/apt/termux-main/pool/main/z/zstd/zstd_1.6.0_arm.deb | `e74a53b61dadc85844112b401c6999f79aa3d42b970f16dcdc1085c430076251` | https://packages.termux.dev/apt/termux-main/pool/main/z/zstd/zstd_1.6.0_aarch64.deb | `c487af7d68664585cc5187330acc7a7a054614cb742fcbb1d8a62e214bb3368a` |
