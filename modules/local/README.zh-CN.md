# Local Helper Sources & Checksums / 本地辅助二进制来源与校验值

Date / 日期：2026-12-20

- `*_arm` 文件为 32 位 ARM（ELF32）Android 可执行文件。
- `*_arm64` 文件为 64 位 ARM（AArch64 / ELF64）Android 可执行文件。

`local/bin/rename_symbol_{arm,arm64}` 与 `local/bin/patch_osversion_{arm,arm64}`
由 `assembleRelease` 从 `modules/local/src/*.cpp` 构建，不是第三方二进制。

## Bundled helper binaries / 内置辅助二进制

### `local/bin/jq_arm`

- 版本：jq 1.8.2
- 来源：https://github.com/jqlang/jq/releases/download/jq-1.8.2/jq-linux-armhf
- 官方校验文件：https://github.com/jqlang/jq/releases/download/jq-1.8.2/sha256sum.txt
- SHA-256：`78458244fb546469b4042e9e07cf78714ef6848895eb9515df76b4eb0b1dc992`
- 与官方 `jq-linux-armhf` 校验值一致

### `local/bin/jq_arm64`

- 版本：jq 1.8.2
- 来源：https://github.com/jqlang/jq/releases/download/jq-1.8.2/jq-linux-arm64
- 官方校验文件：https://github.com/jqlang/jq/releases/download/jq-1.8.2/sha256sum.txt
- SHA-256：`8b85c817833814ddca00a144c33705546355afccf0cf39b188f3cdb48b852309`
- 与官方 `jq-linux-arm64` 校验值一致

### `local/bin/yq_arm`

- 版本：yq v4.55.1
- 来源：https://github.com/mikefarah/yq/releases/download/v4.55.1/yq_linux_arm
- 官方校验文件：https://github.com/mikefarah/yq/releases/download/v4.55.1/checksums
- SHA-256：`178c3e68b015a32f4a1b90accb4cdc4fdb796bbcdc46249dcace5e661420f60e`
- 与官方 `yq_linux_arm` 校验值一致

### `local/bin/yq_arm64`

- 版本：yq v4.55.1
- 来源：https://github.com/mikefarah/yq/releases/download/v4.55.1/yq_linux_arm64
- 官方校验文件：https://github.com/mikefarah/yq/releases/download/v4.55.1/checksums
- SHA-256：`69d0349df0e6b6bcedc7261d4672c09169505fbbbce277e4a20dcec8ee7580e9`
- 与官方 `yq_linux_arm64` 校验值一致

### `local/bin/curl_arm`

- 版本：curl 8.18.0（libandroid armeabi-v7a）
- 来源发布页：https://github.com/vvb2060/curl-android/releases/tag/v8.18.0
- 来源压缩包：https://github.com/vvb2060/curl-android/releases/download/v8.18.0/tool-release.apk.xz
- 来源压缩包 SHA-256：`0aa32165eb4a9cb8a56e13053cd3bc80cccb0c761b4daf9688c3e3667522bb4b`
- 本地文件：`local/bin/curl_arm` 为解压后的 `tool-release.apk.xz/tool-release.apk/lib/armeabi-v7a/libcurl.so` 二进制重命名；SHA-256：`daf69eca37206d4c40b95a785ee7f49cd0374d284fc004be3db04229929defdf`

### `local/bin/curl_arm64`

- 版本：curl 8.18.0（libandroid arm64-v8a）
- 来源发布页：https://github.com/vvb2060/curl-android/releases/tag/v8.18.0
- 来源压缩包：https://github.com/vvb2060/curl-android/releases/download/v8.18.0/tool-release.apk.xz
- 来源压缩包 SHA-256：`0aa32165eb4a9cb8a56e13053cd3bc80cccb0c761b4daf9688c3e3667522bb4b`
- 本地文件：`local/bin/curl_arm64` 为解压后的 `tool-release.apk.xz/tool-release.apk/lib/arm64-v8a/libcurl.so` 二进制重命名；SHA-256：`c78079c0239f0a6c44aa7e9180f97d4c3d175495d1ccf565a8854abd15f68b60`
