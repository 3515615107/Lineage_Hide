#!/bin/sh
# Compiles modules/zygisk/main/java to build/classes.dex.  Needs a JDK and the Android SDK.
set -eu

ROOT_DIR=$(CDPATH= cd "$(dirname "$0")/.." && pwd)
SDK=${ANDROID_SDK_ROOT:-${ANDROID_HOME:?is not set}}
PLATFORM=${ANDROID_PLATFORM_JAR:-$SDK/platforms/android-36/android.jar}
D8=${D8:-$SDK/build-tools/35.0.0/d8}

rm -rf "$ROOT_DIR/build/classes"
mkdir -p "$ROOT_DIR/build/classes"
javac -Xlint:-options -source 8 -target 8 -bootclasspath "$PLATFORM" -d "$ROOT_DIR/build/classes" \
    "$ROOT_DIR"/modules/zygisk/main/java/com/lineage_hide/module/*.java
"$D8" --release --min-api 26 --lib "$PLATFORM" --output "$ROOT_DIR/build" \
    "$ROOT_DIR"/build/classes/com/lineage_hide/module/*.class
