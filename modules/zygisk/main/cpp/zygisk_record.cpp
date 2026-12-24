#include "zygisk_record.h"

#include <climits>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace zygisk_record {
namespace {
std::string read_all(int fd) {
    char text[4096];
    const ssize_t size = pread(fd, text, sizeof(text), 0);
    return {text, size > 0 ? static_cast<std::size_t>(size) : 0};
}

std::string read_file(const std::string &path) {
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return {};
    std::string content = read_all(fd);
    close(fd);
    return content;
}

bool has_line(const std::string &content, const std::string &line) {
    return ('\n' + content).find('\n' + line + '\n') != std::string::npos;
}

// Adds a line and keeps the others that may_stay() accepts.  hide-files.sh waits until
// the file is closed after writing, so it is opened for that only if the line is new.
template <typename Predicate>
void store(const std::string &path, const std::string &line, Predicate may_stay) {
    if (has_line(read_file(path), line)) return;
    const int fd = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) return;
    // The companion of the other programs may be at it as well.
    if (flock(fd, LOCK_EX) == 0) {
        const std::string old = read_all(fd);
        std::string content = line + '\n';
        for (std::size_t begin = 0, end; (end = old.find('\n', begin)) != std::string::npos; begin = end + 1) {
            const std::string other = old.substr(begin, end - begin);
            if (!other.empty() && other != line && may_stay(other)) content += other + '\n';
        }
        if (pwrite(fd, content.data(), content.size(), 0) != static_cast<ssize_t>(content.size()) ||
            ftruncate(fd, static_cast<off_t>(content.size())) != 0) {
            // Half a line would match nothing, but it need not stay.
            unlink(path.c_str());
        }
    }
    close(fd);
}

struct Program {
    std::string path;
    std::string version; // size and time
};

Program program() {
    char path[PATH_MAX];
    const ssize_t length = readlink("/proc/self/exe", path, sizeof(path));
    struct stat info {};
    if (length <= 0 || stat("/proc/self/exe", &info) != 0) return {};
    return {{path, static_cast<std::size_t>(length)},
            std::to_string(info.st_size) + ' ' + std::to_string(info.st_mtime)};
}
} // namespace

void note_running(const Paths &paths) {
    std::string boot = read_file("/proc/sys/kernel/random/boot_id");
    boot = boot.substr(0, boot.find('\n'));
    const Program zygisk = program();
    if (boot.empty() || zygisk.path.empty()) return;
    store(paths.in_use, boot + ' ' + zygisk.path + ' ' + zygisk.version,
          [&](const std::string &other) { return other.starts_with(boot + ' '); });
}

void note_child_zygote(const Paths &paths) {
    const Program zygisk = program();
    if (zygisk.path.empty()) return;
    store(paths.app_zygotes, zygisk.path + ' ' + zygisk.version,
          [&](const std::string &other) { return !other.starts_with(zygisk.path + ' '); });
}

} // namespace zygisk_record
