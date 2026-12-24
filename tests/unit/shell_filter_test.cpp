// Host unit test for shell_filter.  Run through tests/run.sh with a scratch directory.
#include "rom_packages.h"
#include "shell_filter.h"

#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <string>

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #condition); \
            std::exit(1);                                                       \
        }                                                                       \
    } while (0)

namespace {
std::string filtered(std::string_view output) {
    shell_filter::OutputFilter filter;
    std::string visible;
    while (!output.empty()) {
        const std::string_view line = output.substr(0, output.find('\n') + 1);
        visible += filter.add(line.empty() ? output : line);
        output.remove_prefix(line.empty() ? output.size() : line.size());
    }
    return visible + filter.finish();
}
bool stays(std::string_view output) { return filtered(output) == output; }
bool dropped(std::string_view output) { return filtered(output).empty(); }
} // namespace

int main(int argc, char **argv) {
    CHECK(argc == 2);
    const std::string path = std::string(argv[1]) + "/shell_packages.txt";
    std::FILE *file = std::fopen(path.c_str(), "w");
    CHECK(file);
    std::fputs("org.lineageos.jelly\ncom.mtg.gms\n", file);
    std::fclose(file);
    load_hidden_packages(open(path.c_str(), O_RDONLY));
    file = std::fopen(path.c_str(), "w");
    CHECK(file);
    std::fputs("adbroot\ncalyxos\ncrdroid\nlineage\nseedvault\n", file);
    std::fclose(file);
    load_rom_names(open(path.c_str(), O_RDONLY));

    using shell_filter::placeholder_for;
    CHECK(placeholder_for("org.lineageos.jelly") == "zzz.zzzzzzzzz.zzzzz");
    CHECK(placeholder_for("com.mtg.gms/.Main") == "zzz.zzz.zzz/.zzzz");
    CHECK(placeholder_for("--lineage") == "--zzzzzzz");
    CHECK(placeholder_for("package=com.%6Dtg.gms;end"));
    CHECK(placeholder_for("org.%6cineageos.x"));
    CHECK(!placeholder_for("100%"));
    CHECK(!placeholder_for("com.example.lineage2"));
    CHECK(!placeholder_for("--user"));
    CHECK(!placeholder_for(""));

    // Packages: a user's app is listed whatever its name or path.
    CHECK(stays("package:com.a"));
    CHECK(stays("package:com.ncsoft.lineage"));
    CHECK(stays("package:/data/app/~~lineage==/base.apk=com.a uid:10001"));
    CHECK(dropped("package:org.lineageos.jelly"));
    CHECK(dropped("package:/product/app/Gms/Gms.apk=com.mtg.gms"));
    CHECK(dropped("package:/data/app/j==/base.apk=org.lineageos.jelly uid:10001"));
    CHECK(dropped("feature:org.lineageos.android"));
    CHECK(stays("feature:android.hardware.wifi"));
    CHECK(dropped("permission:com.mtg.gms.OPEN"));
    CHECK(stays("permission:com.mtg.gmsx.OPEN"));

    CHECK(dropped("  resourcePath=/product/overlay/X__lineage_tegu.apk"));
    CHECK(dropped("    com.android.launcher3/.lineage.trust.TrustAppsActivity"));
    CHECK(stays("  com.ncsoft.lineage/.Main"));
    CHECK(stays(""));

    // The help text of "cmd settings" keeps its commands.
    CHECK(filtered("  get [--user <USER_ID> | current] [--lineage] NAMESPACE KEY") ==
          "  get [--user <USER_ID> | current] NAMESPACE KEY");

    // Everything that belongs to a hidden entry goes with it.
    CHECK(filtered("+ permission:a.B\n  package:android\n"
                   "+ permission:org.lineageos.C\n  package:x\n  protectionLevel:normal\n"
                   "+ permission:a.D\n  protectionLevel:normal\n") ==
          "+ permission:a.B\n  package:android\n+ permission:a.D\n  protectionLevel:normal\n");

    // Results are counted and numbered.
    const std::string first = "    priority=0\n    ActivityInfo:\n      name=com.a.Main\n      packageName=com.a\n";
    const std::string rom = "    priority=0\n    ActivityInfo:\n      name=x.Main\n      packageName=com.mtg.gms\n";
    CHECK(filtered("3 activities found:\n  Activity #0:\n" + rom + "  Activity #1:\n" + first +
                   "        overlayPaths=[/product/overlay/X__lineage_tegu.apk]\n  Activity #2:\n" + first) ==
          "2 activities found:\n  Activity #0:\n" + first + "  Activity #1:\n" + first);
    CHECK(filtered("1 services found:\n  Service #0:\n    priority=0\n    com.mtg.gms/.S\n") == "No services found\n");
    CHECK(filtered("priority=0 match=0x1\nActivityInfo:\n  name=org.lineageos.jelly.Main\n") == "No activity found\n");
    CHECK(filtered("priority=0 match=0x1\norg.lineageos.jelly/.Main\n") == "No activity found\n");
    CHECK(stays("priority=0 match=0x1\ncom.a/.Main\n"));
    CHECK(stays("2 activities found:\n  Activity #0:\n" + first + "  Activity #1:\n" + first + "done\n"));
    CHECK(stays("0 activities found:"));

    // Stack traces look as if there were no wrapper.
    CHECK(dropped("\tat com.lineage_hide.module.FilteredService.forward(Unknown Source:10)"));
    CHECK(dropped("\tat android.os.Binder.transact(Binder.java:1300)"));
    CHECK(stays("\tat android.os.Binder.execTransact(Binder.java:1418)"));

    std::puts("shell_filter: ok");
}
