#include "log.h"
#include "zygisk.hpp"

#include <atomic>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace {
constexpr const char *kTag = "LineageHide";
constexpr const char *kLogFileName = "lineage_hide.log";
constexpr const char *kFallbackModuleDir = "/data/adb/modules/lineage_hide";
constexpr off_t kMaxLogBytes = 1024 * 1024;

std::atomic<int> g_log_socket{-1};
pthread_mutex_t g_log_mutex = PTHREAD_MUTEX_INITIALIZER;

// Send the module directory descriptor (or a path-fallback marker) as the
// first message on the companion socket.  The companion process runs as root
// and can therefore write the log even though the injected app cannot.
bool send_handshake(int sock, int dir_fd) {
    char tag = dir_fd >= 0 ? 'D' : 'P';
    struct iovec iov {};
    iov.iov_base = &tag;
    iov.iov_len = 1;

    struct msghdr msg {};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;

    char control[CMSG_SPACE(sizeof(int))] {};
    if (dir_fd >= 0) {
        msg.msg_control = control;
        msg.msg_controllen = sizeof(control);
        struct cmsghdr *cmsg = CMSG_FIRSTHDR(&msg);
        if (!cmsg) return false;
        cmsg->cmsg_level = SOL_SOCKET;
        cmsg->cmsg_type = SCM_RIGHTS;
        cmsg->cmsg_len = CMSG_LEN(sizeof(int));
        std::memcpy(CMSG_DATA(cmsg), &dir_fd, sizeof(int));
    }

    ssize_t sent;
    do {
        sent = sendmsg(sock, &msg, MSG_NOSIGNAL);
    } while (sent < 0 && errno == EINTR);
    return sent == 1;
}

void vlog(char level, const char *fmt, va_list ap) {
    if (!fmt) return;
    if (g_log_socket.load(std::memory_order_acquire) < 0) return;

    char message[1024] {};
    std::vsnprintf(message, sizeof(message), fmt, ap);

    char timestamp[32] {};
    const std::time_t now = std::time(nullptr);
    struct tm local {};
    if (localtime_r(&now, &local)) {
        std::strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", &local);
    } else {
        std::snprintf(timestamp, sizeof(timestamp), "%lld", static_cast<long long>(now));
    }

    char line[1200] {};
    const int length = std::snprintf(line, sizeof(line), "%s %c/%s(%d): %s\n", timestamp, level,
                                     kTag, static_cast<int>(getpid()), message);
    if (length <= 0) return;
    const std::size_t total = static_cast<std::size_t>(length) < sizeof(line)
                                  ? static_cast<std::size_t>(length)
                                  : sizeof(line) - 1;

    pthread_mutex_lock(&g_log_mutex);
    const int fd = g_log_socket.load(std::memory_order_relaxed);
    if (fd >= 0) {
        std::size_t offset = 0;
        bool ok = true;
        while (offset < total) {
            const ssize_t sent =
                send(fd, line + offset, total - offset, MSG_NOSIGNAL | MSG_DONTWAIT);
            if (sent < 0) {
                if (errno == EINTR) continue;
                ok = false;
                break;
            }
            if (sent == 0) {
                ok = false;
                break;
            }
            offset += static_cast<std::size_t>(sent);
        }
        if (!ok) {
            close(fd);
            g_log_socket.store(-1, std::memory_order_release);
        }
    }
    pthread_mutex_unlock(&g_log_mutex);
}
} // namespace

void log_attach(zygisk::Api *api) {
    if (!api) return;

    const int sock = api->connectCompanion();
    if (sock < 0) return;

    const int dir_fd = api->getModuleDir();
    if (!send_handshake(sock, dir_fd)) {
        if (dir_fd >= 0) close(dir_fd);
        close(sock);
        return;
    }
    if (dir_fd >= 0) close(dir_fd);

    pthread_mutex_lock(&g_log_mutex);
    const int old_socket = g_log_socket.exchange(sock, std::memory_order_acq_rel);
    if (old_socket >= 0) close(old_socket);
    pthread_mutex_unlock(&g_log_mutex);
}

void log_detach() {
    pthread_mutex_lock(&g_log_mutex);
    const int old_socket = g_log_socket.exchange(-1, std::memory_order_acq_rel);
    if (old_socket >= 0) close(old_socket);
    pthread_mutex_unlock(&g_log_mutex);
}

void log_handle_companion(int client_fd) {
    if (client_fd < 0) return;

    int dir_fd = -1;
    char tag = 0;
    struct iovec iov {};
    iov.iov_base = &tag;
    iov.iov_len = 1;

    struct msghdr msg {};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;

    char control[CMSG_SPACE(sizeof(int)) * 2] {};
    msg.msg_control = control;
    msg.msg_controllen = sizeof(control);

    ssize_t received;
    do {
        received = recvmsg(client_fd, &msg, MSG_CMSG_CLOEXEC);
    } while (received < 0 && errno == EINTR);
    if (received <= 0) return;

    for (struct cmsghdr *cmsg = CMSG_FIRSTHDR(&msg); cmsg;
         cmsg = CMSG_NXTHDR(&msg, cmsg)) {
        if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SCM_RIGHTS &&
            cmsg->cmsg_len >= CMSG_LEN(sizeof(int))) {
            int fd = -1;
            std::memcpy(&fd, CMSG_DATA(cmsg), sizeof(int));
            if (dir_fd < 0) {
                dir_fd = fd;
            } else if (fd >= 0) {
                close(fd);
            }
        }
    }

    int log_fd = -1;
    if (dir_fd >= 0) {
        log_fd = openat(dir_fd, kLogFileName, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
        close(dir_fd);
    }
    if (log_fd < 0) {
        const int fallback_dir = open(kFallbackModuleDir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fallback_dir >= 0) {
            log_fd = openat(fallback_dir, kLogFileName, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC,
                            0600);
            close(fallback_dir);
        }
    }
    if (log_fd < 0) return;

    // Keep the module-root log bounded and private even if an older file was
    // created with wider permissions.
    if (fchmod(log_fd, 0600) != 0) {
        // best effort
    }
    struct stat log_stat {};
    if (fstat(log_fd, &log_stat) == 0 && log_stat.st_size > kMaxLogBytes) {
        if (ftruncate(log_fd, 0) != 0) {
            // best effort
        }
    }

    char buffer[4096];
    for (;;) {
        const ssize_t count = read(client_fd, buffer, sizeof(buffer));
        if (count < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (count == 0) break;

        std::size_t offset = 0;
        const std::size_t total = static_cast<std::size_t>(count);
        bool ok = true;
        while (offset < total) {
            const ssize_t written = write(log_fd, buffer + offset, total - offset);
            if (written < 0) {
                if (errno == EINTR) continue;
                ok = false;
                break;
            }
            if (written == 0) {
                ok = false;
                break;
            }
            offset += static_cast<std::size_t>(written);
        }
        if (!ok) break;
    }
    close(log_fd);
}

void log_info(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vlog('I', fmt, ap);
    va_end(ap);
}

void log_error(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vlog('E', fmt, ap);
    va_end(ap);
}
