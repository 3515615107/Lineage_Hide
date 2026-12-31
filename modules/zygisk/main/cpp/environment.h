#pragma once

// Scrubs any "lineage" substring (case-insensitive) from environment variable
// values before the target app starts, replacing each occurrence with
// "unknown" (matching case) while keeping the value length unchanged.  Both the inherited
// /proc/self/environ memory and the libc environment (via setenv) are updated
// so getenv(), /proc/self/environ and child processes agree.
void scrub_environment();
