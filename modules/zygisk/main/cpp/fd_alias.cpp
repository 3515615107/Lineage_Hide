#include "fd_alias.h"

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <dirent.h>
#include <fcntl.h>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {
constexpr std::size_t kMaxMapBytes = 64 * 1024;

std::string read_all(int fd) {
    std::string out;
    char buffer[4096];
    while (out.size() < kMaxMapBytes) {
        const ssize_t count = read(fd, buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        out.append(buffer, static_cast<std::size_t>(count));
    }
    return out;
}

using AliasMap = std::vector<std::pair<std::string, std::string>>;

AliasMap parse_map(const std::string &text) {
    AliasMap map;
    std::size_t begin = 0;
    while (begin < text.size()) {
        std::size_t end = text.find('\n', begin);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(begin, end - begin);
        begin = end + 1;
        const std::size_t tab = line.find('\t');
        if (tab == std::string::npos || line[0] != '/' || line[tab + 1] != '/') continue;
        map.emplace_back(line.substr(0, tab), line.substr(tab + 1));
    }
    return map;
}

std::vector<int> open_descriptors() {
    std::vector<int> fds;
    DIR *dir = opendir("/proc/self/fd");
    if (!dir) return fds;
    while (const dirent *entry = readdir(dir)) {
        char *end = nullptr;
        const long fd = std::strtol(entry->d_name, &end, 10);
        if (end == entry->d_name || *end != '\0' || fd == dirfd(dir)) continue;
        fds.push_back(static_cast<int>(fd));
    }
    closedir(dir);
    return fds;
}

bool redirect(int fd, const std::string &copy_path) {
    struct stat original {};
    const int status_flags = fcntl(fd, F_GETFL);
    const int descriptor_flags = fcntl(fd, F_GETFD);
    if (status_flags < 0 || descriptor_flags < 0 || (status_flags & O_ACCMODE) != O_RDONLY ||
        fstat(fd, &original) != 0 || !S_ISREG(original.st_mode)) {
        return false;
    }
    const int copy = open(copy_path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (copy < 0) return false;

    struct stat replacement {};
    const off_t offset = lseek(fd, 0, SEEK_CUR);
    // AssetManager keeps reading through this descriptor, so never install a
    // copy that went stale; the boot scripts compare the full contents.
    const bool ok = fstat(copy, &replacement) == 0 && S_ISREG(replacement.st_mode) &&
                    replacement.st_size == original.st_size && offset >= 0 &&
                    lseek(copy, offset, SEEK_SET) == offset &&
                    dup3(copy, fd, (descriptor_flags & FD_CLOEXEC) ? O_CLOEXEC : 0) == fd;
    close(copy);
    return ok;
}
} // namespace

AliasResult alias_inherited_fds(int map_fd) {
    AliasResult result;
    if (map_fd < 0) return result;
    const AliasMap map = parse_map(read_all(map_fd));
    close(map_fd);
    if (map.empty()) return result;

    char target[PATH_MAX];
    for (const int fd : open_descriptors()) {
        const std::string link = "/proc/self/fd/" + std::to_string(fd);
        const ssize_t length = readlink(link.c_str(), target, sizeof(target));
        if (length <= 0 || length == static_cast<ssize_t>(sizeof(target))) continue;
        const std::string_view path(target, static_cast<std::size_t>(length));
        for (const auto &[original, copy] : map) {
            if (path != original) continue;
            ++(redirect(fd, copy) ? result.replaced : result.failed);
            break;
        }
    }
    return result;
}
