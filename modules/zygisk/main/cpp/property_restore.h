#pragma once

#include <jni.h>

#include "zygisk.hpp"

// boot-completed.sh deletes the ROM's properties and changes a few others.  The
// ROM's own apps still need the real values: the Updater, for example, builds
// the address of its server from ro.lineage.device.
//
// Makes SystemProperties.get() return the values from a list with one
// "<name>=<value>" per line (written by post-fs-data.sh).  Takes ownership of
// list_fd.  Returns false, and changes nothing, if the list is empty or the
// method cannot be hooked.
bool restore_properties(JNIEnv *env, zygisk::Api *api, int list_fd);
