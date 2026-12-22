#pragma once

#include <jni.h>

// android.os.Build caches its properties in static fields when zygote starts,
// long before the boot script normalizes them, so an app could read
// Build.TYPE == "userdebug" next to ro.build.type == "user".  Makes the cached
// identity fields agree with the current property values.
//
// Doing this per process keeps system_server on the original values: LineageOS
// detects an OTA from ro.build.version.incremental, and changing it before
// PackageManager starts would suppress the post-update rescan.
//
// Must run in preAppSpecialize, before the app's target SDK is applied; later
// releases reject writes to static final fields for apps that target them.
void sync_build_fields(JNIEnv *env);
