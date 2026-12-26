#pragma once

#include <string>
#include <string_view>

// Not every Zygisk runs its modules in App Zygotes, and some leave them out of the
// apps that the user has chosen.  hide-files.sh has to know, because a process
// without the module aborts when a file is hidden that it has inherited from zygote;
// see fd_alias.h.
//
// The companion belongs to the running Zygisk, so its program tells which one that
// is.  It records
//   in_use       "BOOT_ID PROGRAM SIZE TIME" as soon as the module runs in a boot,
//   app_zygotes  "PROGRAM SIZE TIME" of the Zygisk that has run the module in a child
//                zygote: webview_zygote, which the system starts in every boot before
//                the first app, or an App Zygote in which it has replaced every
//                inherited file.  Zygote forks both by the same call.  This outlives
//                the boot and an update of the module, but not one of Zygisk.
// Each has one line per program: some have one for 32-bit and one for 64-bit apps.
namespace zygisk_record {

struct Paths {
    std::string in_use = "/data/adb/modules/lineage_hide/zygisk_in_use";
    std::string app_zygotes = "/data/adb/lineage_hide/app_zygotes";
};

// Sent to the companion by the module in a child zygote.
constexpr std::string_view kChildZygoteReport = "?child_zygote";

// In the companion.
void note_running(const Paths &paths = {});
void note_child_zygote(const Paths &paths = {});

} // namespace zygisk_record
