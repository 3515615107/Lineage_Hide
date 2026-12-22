#pragma once

#include <jni.h>
#include <string>

// Override android.os.Build.HARDWARE in the current process with the
// configured value.  An empty value leaves the field untouched.
bool apply_build_hardware_override(JNIEnv *env, const std::string &hardware);
