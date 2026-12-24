#pragma once

// Drops ROM files from path lists in the environment that every app inherits
// from init, such as SYSTEMSERVERCLASSPATH.  /proc/self/environ, getenv() and
// child processes agree afterwards.
void scrub_environment();

// Removes the ROM's entries from a colon-separated list in place and clears the
// bytes that become free.  Covered by tests/unit.
void scrub_path_list(char *list);

// Does this for the values of all strings from begin to end, and moves the
// strings together.  table is a list of pointers to them, like environ.  Returns
// the new end; the bytes from there on are clear.  Covered by tests/unit.
char *scrub_strings(char *begin, char *end, char **table);
