# Contributing

Contributions are welcome.

1. Fork the repository and create a topic branch.
2. Keep changes focused and write commit messages in English.
3. Build and validate the module before opening a pull request:
   - Shell scripts must pass `/system/bin/sh -n`.
   - The native library must build for both `arm64-v8a` and `armeabi-v7a`.
   - `modules/webroot/index.html` JavaScript must pass syntax checks.
4. Update `changelog.md` when adding user-visible changes.
5. Open a pull request describing the motivation and testing performed.

Please report security-sensitive issues through GitHub security advisories rather than public issues.
