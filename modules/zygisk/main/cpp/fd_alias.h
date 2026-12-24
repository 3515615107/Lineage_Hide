#pragma once

// Zygote keeps the ROM's resource APKs open and every app inherits the
// descriptors, which exposes two problems:
//
//  - /proc/self/fd shows names such as org.lineageos.platform-res.apk;
//  - an App Zygote reopens each inherited descriptor by path before it forks.
//    If SUSFS hides that path the open fails with ENOENT and the child aborts
//    ("Failed open(/system/framework/org.lineageos.platform-res.apk)").
//
// The boot scripts keep byte-identical copies under random names and list
// them in a map file, one "<original>\t<copy>" pair per line.  The copies are
// named /data/resource-cache/*.apk@idmap because zygote's own descriptor
// allowlist accepts that pattern (frameworks/base/core/jni/fd_utils.cpp).
//
// Points every inherited descriptor of a listed original at its copy, keeping
// the descriptor number, flags and offset.  Must run before specialization so
// zygote's descriptor table records the copy.  Takes ownership of map_fd.
//
// Not for App Zygotes before Android 15: the SELinux policy does not let them open
// files in that directory.  They keep the originals, and hide-files.sh does not hide
// these.
struct AliasResult {
    int replaced = 0;
    int failed = 0; // still points at a listed original
};
AliasResult alias_inherited_fds(int map_fd);
