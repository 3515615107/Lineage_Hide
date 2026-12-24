#pragma once

#include <jni.h>

#include "zygisk.hpp"

// Hides the resources that the ROM adds to every app, such as the package
// lineageos.platform with the ID 0x3f, and names in the framework's resources.
// Looking them up behaves as if they did not exist, unless the framework itself
// does it.
//
// Call this in preAppSpecialize for target processes only.  It returns false
// when neither name nor value lookup could be hooked; partial hookups still take
// effect and are reported in the module log.
bool install_resource_hook(JNIEnv *env, zygisk::Api *api);
// Finds out which resources these are.  For postAppSpecialize; see
// prepare_binder_hook().
void prepare_resource_hook(JNIEnv *env);
