#pragma once

#include <jni.h>
#include <string>

// android.os.Build caches its properties in static fields when zygote starts,
// long before the boot script normalizes them, so an app could read
// Build.TYPE == "userdebug" next to ro.build.type == "user".  Makes the cached
// identity fields agree with the current property values, and sets HARDWARE
// unless hardware is empty.
//
// Doing this per process keeps system_server on the original values: LineageOS
// detects an OTA from ro.build.version.incremental, and changing it before
// PackageManager starts would suppress the post-update rescan.
void sync_build_fields(JNIEnv *env, const std::string &hardware);
