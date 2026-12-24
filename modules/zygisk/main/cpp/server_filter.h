#pragma once

#include <jni.h>

#include "zygisk.hpp"

// Filters at the source: in system_server, before an answer reaches the app.
//
// The hook in the app (binder_hook.h) covers what goes through the framework's
// Java classes.  Native code can talk to system_server without them.  Here, other
// processes get a wrapper (FilteredService.java) in place of a service, from its
// registration at Android's service manager on.  It applies the same rules to the
// calls of ordinary apps, whatever code they come from.
//
// start_guard.h switches it off if system_server does not survive it.

// Call from preServerSpecialize.  Takes ownership of the descriptors: the
// wrapper's classes, and the app ids that see everything.  Returns false if the
// module is not needed in this process.
bool install_server_filter(JNIEnv *env, zygisk::Api *api, int dex_fd, int visible_uids_fd);
// Puts it into use.  For postServerSpecialize; see prepare_binder_hook().
// Whether it works shows in what an ordinary app gets to see, which
// boot-completed.sh checks.  Until then, the apps filter for themselves.
void prepare_server_filter(JNIEnv *env);

// In the companion: serves the request that comes with the start of
// system_server, the process pid.
void serve_start_request(int client_fd, int pid, const char *state_path);
