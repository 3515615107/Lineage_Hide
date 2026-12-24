#include "code_mapping.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/mman.h>
#include <unistd.h>

namespace {
void check(bool condition, const char *what) {
    if (condition) return;
    std::fprintf(stderr, "failed: %s\n", what);
    std::exit(1);
}

__attribute__((noinline)) int in_code(int value) {
    return value * 3 + 1;
}

// The line of /proc/self/maps that covers the code of this program.
std::string code_mapping() {
    const auto address = reinterpret_cast<unsigned long>(&in_code);
    std::FILE *maps = std::fopen("/proc/self/maps", "r");
    char line[1024];
    std::string found;
    while (maps && std::fgets(line, sizeof(line), maps)) {
        unsigned long start = 0, end = 0;
        if (std::sscanf(line, "%lx-%lx", &start, &end) == 2 && address >= start && address < end) {
            found = line;
        }
    }
    if (maps) std::fclose(maps);
    return found;
}

bool map_from(const std::string &path) {
    return map_code_from_file(open(path.c_str(), O_RDONLY | O_CLOEXEC));
}

std::string copy_program(const std::string &path, bool change_code) {
    std::string bytes;
    std::FILE *source = std::fopen("/proc/self/exe", "r");
    char buffer[65536];
    for (std::size_t count; source && (count = std::fread(buffer, 1, sizeof(buffer), source)) > 0;) {
        bytes.append(buffer, count);
    }
    if (source) std::fclose(source);
    if (change_code) {
        const std::string code(reinterpret_cast<const char *>(&in_code), 16);
        const std::size_t at = bytes.find(code);
        check(at != std::string::npos, "the program contains its code");
        bytes[at] = static_cast<char>(bytes[at] ^ 1);
    }
    std::FILE *target = std::fopen(path.c_str(), "w");
    check(target && std::fwrite(bytes.data(), 1, bytes.size(), target) == bytes.size(), "copy");
    std::fclose(target);
    return path;
}
} // namespace

int main(int, char **argv) {
    const std::string directory = argv[1];
    const std::string before = code_mapping();

    check(!map_code_from_file(-1), "no file");
    check(!map_from("/dev/null"), "empty file");
    check(!map_from(copy_program(directory + "/other", true)), "other code");
    check(code_mapping() == before, "a refused file changes nothing");

    const std::string same = copy_program(directory + "/same", false);
    check(map_from(same), "same code");
    check(code_mapping().find(same) != std::string::npos, "the code comes from the file");
    check(code_mapping().find(" r-xp ") != std::string::npos, "protection");
    check(in_code(5) == 16, "the code still runs");
    std::puts("code_mapping: ok");
}
