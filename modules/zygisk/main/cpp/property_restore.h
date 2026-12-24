#pragma once

#include <jni.h>

#include "zygisk.hpp"

// boot-completed.sh deletes the ROM's properties and changes a few others.  Some
// apps of the system still need the real values: the Updater, for example, builds
// the address of its server from ro.lineage.device, the Settings app shows the
// version, and the media provider looks for the default ringtone of a new user.
//
// Makes the getters of SystemProperties return the values from a list with one
// "<name>=<value>" per line (written by post-fs-data.sh).  Takes ownership of
// list_fd.  Returns false, and changes nothing, if the list is empty or no
// getter can be hooked.
bool restore_properties(JNIEnv *env, zygisk::Api *api, int list_fd);
