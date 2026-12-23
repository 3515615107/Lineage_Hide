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
