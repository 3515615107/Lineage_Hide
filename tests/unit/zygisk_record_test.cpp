#include "zygisk_record.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(condition)                                                          \
    do {                                                                          \
        if (!(condition)) {                                                       \
            std::fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #condition); \
            std::abort();                                                         \
        }                                                                         \
    } while (0)

namespace {
std::string read_file(const std::string &path) {
    std::string content;
    FILE *file = std::fopen(path.c_str(), "r");
    for (int c; file && (c = std::fgetc(file)) != EOF;) content += static_cast<char>(c);
    if (file) std::fclose(file);
    return content;
}

void write_file(const std::string &path, const std::string &content) {
    FILE *file = std::fopen(path.c_str(), "w");
    CHECK(file && std::fwrite(content.data(), 1, content.size(), file) == content.size());
    std::fclose(file);
}
} // namespace

int main(int argc, char **argv) {
    CHECK(argc == 2);
    const std::string dir = argv[1];
    const zygisk_record::Paths paths{dir + "/in_use", dir + "/app_zygotes"};
    std::string boot = read_file("/proc/sys/kernel/random/boot_id");
    CHECK(!boot.empty() && boot.back() == '\n');
    boot.pop_back();

    zygisk_record::note_running(paths);
    zygisk_record::note_child_zygote(paths);
    const std::string zygisk = read_file(paths.app_zygotes);
    CHECK(zygisk[0] == '/' && zygisk.back() == '\n');
    // hide-files.sh compares them like this.
    CHECK(read_file(paths.in_use) == boot + " " + zygisk);

    // The program for the other apps has its own line in both.
    write_file(paths.app_zygotes, "/data/adb/zygiskd32 1 2\n");
    zygisk_record::note_child_zygote(paths);
    CHECK(read_file(paths.app_zygotes) == zygisk + "/data/adb/zygiskd32 1 2\n");
    write_file(paths.in_use, boot + " /data/adb/zygiskd32 1 2\n");
    zygisk_record::note_running(paths);
    CHECK(read_file(paths.in_use) == boot + " " + zygisk + boot + " /data/adb/zygiskd32 1 2\n");

    // An earlier boot, and this Zygisk before its update, do not count any more.
    write_file(paths.in_use, "0-1-2 " + zygisk);
    zygisk_record::note_running(paths);
    CHECK(read_file(paths.in_use) == boot + " " + zygisk);
    write_file(paths.app_zygotes, zygisk.substr(0, zygisk.find(' ')) + " 1 2\nhalf a line");
    zygisk_record::note_child_zygote(paths);
    CHECK(read_file(paths.app_zygotes) == zygisk);

    // Unchanged contents are not written again; that would start the script again.
    struct stat before {}, after {};
    CHECK(chmod(paths.app_zygotes.c_str(), 0600) == 0 && stat(paths.app_zygotes.c_str(), &before) == 0);
    usleep(20000);
    zygisk_record::note_child_zygote(paths);
    CHECK(stat(paths.app_zygotes.c_str(), &after) == 0);
    CHECK(before.st_mtime == after.st_mtime && before.st_mtim.tv_nsec == after.st_mtim.tv_nsec);

    zygisk_record::note_running({dir + "/missing/in_use", ""}); // must not fail
    std::puts("zygisk_record: ok");
}
