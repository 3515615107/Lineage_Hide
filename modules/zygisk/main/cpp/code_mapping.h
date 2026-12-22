#pragma once

// Zygisk implementations that load modules with a linker of their own copy the
// code to anonymous memory.  Executable memory without a file does not occur in
// ordinary apps, so detectors look for it.
//
// Replaces the code of this library by a mapping of the same bytes in the file.
// The kernel must hide that file from the maps of apps (SUS_MAP of SUSFS), or
// its path would tell even more.  Changes nothing unless the bytes are the same.
//
// Takes ownership of fd.
bool map_code_from_file(int fd);
