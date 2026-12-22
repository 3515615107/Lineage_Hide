#pragma once

// Drops ROM files from path lists in the environment that every app inherits
// from init, such as SYSTEMSERVERCLASSPATH.  The strings are edited in place, so
// /proc/self/environ and child processes agree with getenv().
void scrub_environment();

// Removes the ROM's entries from a colon-separated list in place and clears the
// bytes that become free.  Covered by tests/unit.
void scrub_path_list(char *list);
