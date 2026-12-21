# Local Helper Sources & Checksums / 本地辅助二进制来源与校验值

Date / 日期：2026-12-20

- `*_arm` files are 32-bit ARM (ELF32) Android executables.
- `*_arm64` files are 64-bit ARM (AArch64 / ELF64) Android executables.

`local/bin/rename_symbol_{arm,arm64}` and `local/bin/patch_osversion_{arm,arm64}`
are built from `modules/local/src/*.cpp` by `assembleRelease` and are not
third-party binaries.

## Bundled helper binaries / 内置辅助二进制

### `local/bin/jq_arm`

- Version: jq 1.8.2
- Source: https://github.com/jqlang/jq/releases/download/jq-1.8.2/jq-linux-armhf
- Official checksums: https://github.com/jqlang/jq/releases/download/jq-1.8.2/sha256sum.txt
- SHA-256: `78458244fb546469b4042e9e07cf78714ef6848895eb9515df76b4eb0b1dc992`
- Matches the official `jq-linux-armhf` checksum

### `local/bin/jq_arm64`

- Version: jq 1.8.2
- Source: https://github.com/jqlang/jq/releases/download/jq-1.8.2/jq-linux-arm64
- Official checksums: https://github.com/jqlang/jq/releases/download/jq-1.8.2/sha256sum.txt
- SHA-256: `8b85c817833814ddca00a144c33705546355afccf0cf39b188f3cdb48b852309`
- Matches the official `jq-linux-arm64` checksum

### `local/bin/yq_arm`

- Version: yq v4.55.1
- Source: https://github.com/mikefarah/yq/releases/download/v4.55.1/yq_linux_arm
- Official checksums: https://github.com/mikefarah/yq/releases/download/v4.55.1/checksums
- SHA-256: `178c3e68b015a32f4a1b90accb4cdc4fdb796bbcdc46249dcace5e661420f60e`
- Matches the official `yq_linux_arm` checksum

### `local/bin/yq_arm64`

- Version: yq v4.55.1
- Source: https://github.com/mikefarah/yq/releases/download/v4.55.1/yq_linux_arm64
- Official checksums: https://github.com/mikefarah/yq/releases/download/v4.55.1/checksums
- SHA-256: `69d0349df0e6b6bcedc7261d4672c09169505fbbbce277e4a20dcec8ee7580e9`
- Matches the official `yq_linux_arm64` checksum

### `local/bin/curl_arm`

- Version: curl 8.18.0 (libandroid armeabi-v7a)
- Release page: https://github.com/vvb2060/curl-android/releases/tag/v8.18.0
- Source archive: https://github.com/vvb2060/curl-android/releases/download/v8.18.0/tool-release.apk.xz
- Source archive SHA-256: `0aa32165eb4a9cb8a56e13053cd3bc80cccb0c761b4daf9688c3e3667522bb4b`
- Local file: `local/bin/curl_arm` is the renamed `tool-release.apk.xz/tool-release.apk/lib/armeabi-v7a/libcurl.so` binary; SHA-256: `daf69eca37206d4c40b95a785ee7f49cd0374d284fc004be3db04229929defdf`

### `local/bin/curl_arm64`

- Version: curl 8.18.0 (libandroid arm64-v8a)
- Release page: https://github.com/vvb2060/curl-android/releases/tag/v8.18.0
- Source archive: https://github.com/vvb2060/curl-android/releases/download/v8.18.0/tool-release.apk.xz
- Source archive SHA-256: `0aa32165eb4a9cb8a56e13053cd3bc80cccb0c761b4daf9688c3e3667522bb4b`
- Local file: `local/bin/curl_arm64` is the renamed `tool-release.apk.xz/tool-release.apk/lib/arm64-v8a/libcurl.so` binary; SHA-256: `c78079c0239f0a6c44aa7e9180f97d4c3d175495d1ccf565a8854abd15f68b60`
