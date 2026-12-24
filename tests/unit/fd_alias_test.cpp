// Host unit test for fd_alias.  Run through tests/run.sh, which passes a
// scratch directory.
#include "fd_alias.h"

#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <string>
#include <unistd.h>

namespace {

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #condition); \
            std::exit(1);                                                       \
        }                                                                       \
    } while (0)

void write_file(const std::string &path, const std::string &content) {
    FILE *file = std::fopen(path.c_str(), "w");
    CHECK(file && std::fwrite(content.data(), 1, content.size(), file) == content.size());
    std::fclose(file);
}

std::string link_of(int fd) {
    char buffer[4096];
    const ssize_t length =
        readlink(("/proc/self/fd/" + std::to_string(fd)).c_str(), buffer, sizeof(buffer));
    return length > 0 ? std::string(buffer, static_cast<std::size_t>(length)) : std::string();
}

} // namespace

int main(int argc, char **argv) {
    CHECK(argc == 2);
    char resolved[4096];
    CHECK(realpath(argv[1], resolved));
    const std::string dir = resolved;
    write_file(dir + "/lineage.apk", "0123456789");
    write_file(dir + "/neutral", "0123456789");
    write_file(dir + "/lineage-stale.apk", "0123456789");
    write_file(dir + "/stale", "0123");
    write_file(dir + "/lineage-gone.apk", "x");
    write_file(dir + "/other.apk", "0123456789");
    write_file(dir + "/map", dir + "/lineage.apk\t" + dir + "/neutral\n" +
                                 "malformed line\n\t\n" +
                                 dir + "/lineage-stale.apk\t" + dir + "/stale\n" +
                                 dir + "/lineage-gone.apk\t" + dir + "/missing\n");

    const auto open_ro = [&](const char *name) {
        return open((dir + name).c_str(), O_RDONLY | O_CLOEXEC);
    };
    const int fd = open_ro("/lineage.apk");
    const int inheritable = open((dir + "/lineage.apk").c_str(), O_RDONLY);
    const int writable = open((dir + "/lineage.apk").c_str(), O_RDWR | O_CLOEXEC);
    const int stale = open_ro("/lineage-stale.apk");
    const int gone = open_ro("/lineage-gone.apk");
    const int other = open_ro("/other.apk");
    CHECK(lseek(fd, 4, SEEK_SET) == 4);

    const AliasResult result = alias_inherited_fds(open_ro("/map"));
    CHECK(result.replaced == 2 && result.failed == 3);

    // Same number, flags, offset and content; only the name differs.
    char byte = 0;
    CHECK(link_of(fd) == dir + "/neutral");
    CHECK(read(fd, &byte, 1) == 1 && byte == '4');
    CHECK(fcntl(fd, F_GETFD) == FD_CLOEXEC);
    CHECK(link_of(inheritable) == dir + "/neutral" && fcntl(inheritable, F_GETFD) == 0);
    // Anything doubtful keeps the original descriptor.
    CHECK(link_of(writable) == dir + "/lineage.apk");
    CHECK(link_of(stale) == dir + "/lineage-stale.apk");
    CHECK(link_of(gone) == dir + "/lineage-gone.apk");
    CHECK(link_of(other) == dir + "/other.apk");

    CHECK(alias_inherited_fds(-1).replaced == 0);
    std::puts("fd_alias: ok");
}
