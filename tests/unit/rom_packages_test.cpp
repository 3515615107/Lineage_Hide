// Host unit test for the package list and the environment cleanup.
// Run through tests/run.sh with a scratch directory as the argument.
#include "environment.h"
#include "rom_packages.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <string_view>
#include <unistd.h>
#include <vector>

namespace {

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #condition); \
            std::exit(1);                                                       \
        }                                                                       \
    } while (0)

std::string scrubbed(const std::string &list) {
    std::vector<char> buffer(list.begin(), list.end());
    buffer.push_back('\0');
    scrub_path_list(buffer.data());
    // Nothing of a removed entry may remain behind the terminator.
    CHECK(std::string_view(buffer.data(), list.size()).find("lineageos") == std::string_view::npos);
    return buffer.data();
}

// The strings of an environment, with "|" for the end of each one.
std::string scrubbed_strings(std::string block, std::vector<std::size_t> starts) {
    const std::size_t size = block.size();
    for (char &c : block) if (c == '|') c = '\0';
    std::vector<char *> table;
    for (std::size_t start : starts) table.push_back(block.data() + start);
    table.push_back(nullptr);
    const std::string first = table.front();
    char *end = scrub_strings(block.data(), block.data() + size, table.data());
    const auto left = static_cast<std::size_t>(end - block.data());
    CHECK(block.find_first_not_of('\0', left) == std::string::npos);
    // Every pointer still leads to the start of its string.
    for (std::size_t i = 0; i < starts.size(); ++i) {
        CHECK(table[i] == block.data() || table[i][-1] == '\0');
        CHECK(std::strchr(table[i], '=') != nullptr);
    }
    CHECK(first.substr(0, 2) == std::string(table.front()).substr(0, 2));
    block.resize(left);
    for (char &c : block) if (c == '\0') c = '|';
    return block;
}

std::string utf16(std::string_view text) {
    std::string out;
    for (char c : text) {
        out.push_back(c);
        out.push_back('\0');
    }
    return out;
}

} // namespace

int main(int argc, char **argv) {
    CHECK(argc == 2);
    const std::string path = std::string(argv[1]) + "/packages.txt";
    std::FILE *file = std::fopen(path.c_str(), "w");
    CHECK(file);
    std::fputs("# comment\n\norg.lineageos.etar\ncom.stevesoltys.seedvault\r\nlineageos.platform", file);
    std::fclose(file);

    CHECK(!hide_package("org.lineageos.etar")); // no list, nothing hidden
    load_hidden_packages(open(path.c_str(), O_RDONLY));
    CHECK(hide_package("org.lineageos.etar"));
    CHECK(hide_package("com.stevesoltys.seedvault"));
    CHECK(hide_package("lineageos.platform"));
    CHECK(!hide_package(""));
    CHECK(!hide_package("# comment"));
    CHECK(!hide_package("org.lineageos.eta"));
    // A user's app is never on the list, whatever its name.
    CHECK(!hide_package("com.ncsoft.lineage"));

    // The names come from the device, so without them nothing belongs to a ROM.
    CHECK(!contains_rom_name("lineage"));
    file = std::fopen(path.c_str(), "w");
    CHECK(file);
    std::fputs("adbroot\nlineage\nseedvault\n", file);
    std::fclose(file);
    load_rom_names(open(path.c_str(), O_RDONLY));
    CHECK(contains_rom_name("x LineageOS y"));
    CHECK(contains_rom_name("ADBRootService"));
    CHECK(!contains_rom_name("linea.ge"));
    // The strings move together, and pointers to them follow.
    const std::string jars = "CP=/a.jar:/system/framework/org.lineageos.platform.jar:/b.jar|";
    CHECK(scrubbed_strings("A=1|" + jars + "B=2|C=3|", {0, 4, 4 + jars.size(), 8 + jars.size()}) ==
          "A=1|CP=/a.jar:/b.jar|B=2|C=3|");
    // unsetenv() has forgotten the first one, but it is still there.
    CHECK(scrubbed_strings(jars + jars + "B=2|", {jars.size(), 2 * jars.size()}) ==
          "CP=/a.jar:/b.jar|CP=/a.jar:/b.jar|B=2|");
    CHECK(scrubbed_strings("A=/x/lineage.jar|B=2|", {0, 17}) == "A=|B=2|");
    CHECK(scrubbed_strings("A=1|EMPTY=||B=2|", {0, 4, 12}) == "A=1|EMPTY=||B=2|");
    char open_end[] = {'A', '=', 'l', 'i', 'n', 'e', 'a', 'g', 'e'};
    CHECK(scrub_strings(open_end, open_end + sizeof(open_end), nullptr) == open_end + sizeof(open_end));
    CHECK(open_end[2] == 'l');
    // An ordinary word counts between separators and in lower case only.
    const std::string words = std::string(argv[1]) + "/words.txt";
    file = std::fopen(words.c_str(), "w");
    CHECK(file);
    std::fputs("evolution\n", file);
    std::fclose(file);
    load_rom_names(open(path.c_str(), O_RDONLY), open(words.c_str(), O_RDONLY));
    CHECK(contains_rom_name("org.evolution.settings"));
    CHECK(contains_rom_name("evolution"));
    CHECK(contains_rom_name("evolution_tegu"));
    CHECK(!contains_rom_name("com.example.revolution"));
    CHECK(!contains_rom_name("evolutionary"));
    CHECK(!contains_rom_name("android.view.Evolution"));
    CHECK(contains_rom_name("LineageOS"));
    load_rom_names(open(path.c_str(), O_RDONLY));
    CHECK(!contains_rom_name("org.evolution.settings"));
    file = std::fopen(path.c_str(), "w");
    CHECK(file);
    std::fputs("# comment\n\norg.lineageos.etar\ncom.stevesoltys.seedvault\r\nlineageos.platform\n"
               "com.android.settings.lineage\n", file);
    std::fclose(file);
    load_hidden_packages(open(path.c_str(), O_RDONLY));

    const std::vector<std::string> list = read_list(open(path.c_str(), O_RDONLY));
    CHECK(list.size() == 4 && list[1] == "com.stevesoltys.seedvault");
    CHECK(read_list(-1).empty());

    CHECK(in_rom_namespace("org.lineageos.x"));
    CHECK(in_rom_namespace("lineageos.x"));
    CHECK(!in_rom_namespace("com.android.settings.lineage.x"));
    CHECK(!in_rom_namespace("com.ncsoft.lineage.x"));
    CHECK(hide_feature("org.lineageos.trust"));
    CHECK(!hide_feature("android.hardware.camera"));
    CHECK(hide_action("lineageos.intent.action.UPDATE_PREFERENCE"));
    CHECK(hide_action("org.lineageos.etar.VIEW"));
    CHECK(!hide_action("org.lineageos.unofficial.VIEW"));
    CHECK(hide_authority("lineagesettings"));
    CHECK(!hide_authority("com.ncsoft.lineage"));

    CHECK(hide_service("lineagehardware"));
    CHECK(!hide_service("profile"));
    file = std::fopen(path.c_str(), "w");
    CHECK(file);
    std::fputs("lineagesettings\nprofile\n", file);
    std::fclose(file);
    load_hidden_services(open(path.c_str(), O_RDONLY));
    CHECK(hide_service("profile"));
    CHECK(!hide_service("profiles"));
    CHECK(hide_unused_authority("lineagesettings"));
    load_framework_names(open(path.c_str(), O_RDONLY));
    CHECK(!hide_unused_authority("lineagesettings"));

    CHECK(hide_rom_authority("org.lineageos.etar"));
    CHECK(hide_rom_authority("org.lineageos.etar.fileprovider"));
    CHECK(!hide_rom_authority("com.ncsoft.lineage.fileprovider"));
    CHECK(!hide_rom_authority("settings"));

    CHECK(mentions_hidden_package("xx org.lineageos.etar yy"));
    CHECK(mentions_hidden_package(utf16("com.stevesoltys.seedvault")));
    CHECK(!mentions_hidden_package(utf16("com.example.app")));
    CHECK(mentions_hidden_package(utf16("com.stevesoltys.seedvault.RESTORE_BACKUP")));
    CHECK(mentions_hidden_package("\x07lineage:x"));
    CHECK(mentions_hidden_package(utf16("lineage/profile")));
    CHECK(!mentions_hidden_package("content://com.ncsoft.lineage/profile"));
    CHECK(!mentions_hidden_package("com.ncsoft.lineage"));

    CHECK(hide_rom_permission("lineageos.permission.TRUST_INTERFACE"));
    CHECK(hide_rom_permission("com.stevesoltys.seedvault.OPEN_SETTINGS"));
    CHECK(!hide_rom_permission("com.stevesoltys.seedvaults.OPEN_SETTINGS"));
    // An app that a user installed keeps its name and its permissions, even with
    // the prefix of the ROM's apps.
    CHECK(!hide_package_query("org.lineageos.unofficial"));
    CHECK(!hide_package_query("org.lineageos.unofficial.DYNAMIC_RECEIVER_NOT_EXPORTED_PERMISSION"));
    CHECK(!hide_rom_authority("org.lineageos.unofficial.provider"));
    file = std::fopen(path.c_str(), "w");
    CHECK(file);
    std::fputs("org.lineageos.etar 10171\nlineageos.platform 1000\n", file);
    std::fclose(file);
    CHECK(!is_hidden_app("org.lineageos.etar", 10171));
    load_hidden_uids(open(path.c_str(), O_RDONLY));
    CHECK(is_hidden_app("org.lineageos.etar", 10171));
    CHECK(is_hidden_app("org.lineageos.etar", 1010171));
    CHECK(!is_hidden_app("org.lineageos.etar", 10172));
    CHECK(!is_hidden_app("com.example.app", 10171));
    file = std::fopen(path.c_str(), "w");
    CHECK(file);
    std::fputs("9999\n10171\n10022\n", file);
    std::fclose(file);
    CHECK(!is_hidden_uid(10171));
    load_hidden_app_ids(open(path.c_str(), O_RDONLY));
    CHECK(is_hidden_uid(10171));
    CHECK(is_hidden_uid(1010022));
    CHECK(!is_hidden_uid(10172));
    CHECK(!is_hidden_uid(9999));
    CHECK(!is_hidden_uid(-1));
    file = std::fopen(path.c_str(), "w");
    CHECK(file);
    // A certificate is longer than any other line.
    std::fputs(("3082ff" + std::string(4000, '1') + "\n00\n").c_str(), file);
    std::fclose(file);
    load_rom_certificates(open(path.c_str(), O_RDONLY));
    const auto certificates = rom_certificates();
    CHECK(certificates.size() == 2 && certificates[0] == std::vector<std::uint8_t>{0x00});
    CHECK(certificates[1].size() == 2003 && certificates[1][2] == 0xff && certificates[1][2002] == 0x11);
    // Neither does one with the name of a hidden app as its prefix.
    CHECK(hide_package_query("org.lineageos.etar.debug"));
    set_installed_check([](std::string_view name) { return name == "org.lineageos.etar.debug"; });
    CHECK(!hide_package_query("org.lineageos.etar.debug"));
    CHECK(!hide_rom_authority("org.lineageos.etar.debug.fileprovider"));
    CHECK(!hide_action("org.lineageos.etar.debug.VIEW"));
    CHECK(hide_rom_authority("org.lineageos.etar.debugger.fileprovider"));
    CHECK(hide_rom_authority("org.lineageos.etar.fileprovider"));
    CHECK(hide_action("org.lineageos.etar.VIEW"));
    // Only what may be a name is looked up.
    static int lookups;
    set_installed_check([](std::string_view) { return ++lookups < 0; });
    CHECK(hide_package_query("org.lineageos.etar.\xe9.x"));
    CHECK(hide_package_query("org.lineageos.etar.x y"));
    CHECK(lookups == 0);
    std::string dots = "org.lineageos.etar";
    for (int i = 0; i < 30000; ++i) dots += ".a";
    CHECK(hide_package_query(dots));
    CHECK(lookups == (255 - 18) / 2);
    // The ROM's own name is out of the question.
    set_installed_check([](std::string_view) { return true; });
    CHECK(hide_package_query("org.lineageos.etar"));
    CHECK(hide_rom_authority("org.lineageos.etar"));
    set_installed_check(nullptr);
    CHECK(hide_package_query("org.lineageos.etar"));
    CHECK(hide_package_query("com.android.launcher3.lineage.trust.TrustAppsActivity"));
    CHECK(!hide_package_query("com.android.launcher3.uioverrides.QuickstepLauncher"));
    CHECK(!hide_system_class("com.ncsoft.lineage.MainActivity"));

    CHECK(hide_system_path("/product/overlay/Dialer__lineage_tegu__auto_generated_rro_product.apk"));
    CHECK(hide_system_path("/data/resource-cache/vendor@overlay@LineageSdkOverlay.apk@idmap"));
    CHECK(!hide_system_path("/data/app/~~x==/com.ncsoft.lineage-y==/base.apk"));
    CHECK(!hide_system_path("/system/framework/framework-res.apk"));
    CHECK(!hide_system_path(neutral_system_path("/system/framework/org.lineageos.platform-res.apk")));
    CHECK(!hide_system_path(neutral_system_path("/vendor/overlay/LineageSdkOverlayZumapro.apk")));

    CHECK(!hide_system_path("/product/overlay/ApertureFrameworksBaseOverlay.apk"));
    file = std::fopen(path.c_str(), "w");
    CHECK(file);
    std::fputs("/product/overlay/ApertureFrameworksBaseOverlay.apk\n/product/app/Etar\n", file);
    std::fclose(file);
    load_hidden_paths(open(path.c_str(), O_RDONLY));
    CHECK(hide_system_path("/product/overlay/ApertureFrameworksBaseOverlay.apk"));
    CHECK(hide_system_path("/data/resource-cache/product@overlay@ApertureFrameworksBaseOverlay.apk@idmap"));
    CHECK(hide_system_path("/product/app/Etar/Etar.apk"));
    CHECK(!hide_system_path("/product/app/EtarOther/x.apk"));
    CHECK(!hide_system_path("/product/overlay/PixelConfigOverlayCommon.apk"));
    CHECK(neutral_system_path("/product/overlay/ApertureFrameworksBaseOverlay.apk") ==
          "/product/overlay/FrameworksBaseOverlay.apk");

    CHECK(hide_framework_string("org.lineageos.etar/.QrScannerActivity"));
    CHECK(hide_framework_string("org.lineageos.etar"));
    CHECK(!hide_framework_string("com.android.settings/.Settings"));

    CHECK(element_class("[[La.B;") == "a.B");
    CHECK(element_class("a.B") == "a.B");
    CHECK(element_class("[I").empty());

    CHECK(scrubbed("/a/services.jar:/system/framework/org.lineageos.platform.jar:/b.jar") ==
          "/a/services.jar:/b.jar");
    CHECK(scrubbed("/system/framework/org.lineageos.platform.jar:/b.jar") == "/b.jar");
    CHECK(scrubbed("/b.jar:/system/framework/org.lineageos.platform.jar") == "/b.jar");
    CHECK(scrubbed("/x/org.lineageos.platform.jar").empty());
    CHECK(scrubbed("/a.jar:/b.jar") == "/a.jar:/b.jar");
    CHECK(scrubbed("").empty());
    return 0;
}
