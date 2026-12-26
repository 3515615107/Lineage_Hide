#include "log.h"
#include "server_filter.h"
#include "start_guard.h"
#include "zygisk.hpp"
#include "zygisk_record.h"

#include <android/log.h>

#include <atomic>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <pthread.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

namespace {
constexpr const char *kTag = "lineage_hide";
constexpr const char *kSystemFilterState = "/data/adb/modules/lineage_hide/system_filter";

std::atomic<int> g_log_socket{-1};
pthread_mutex_t g_log_mutex = PTHREAD_MUTEX_INITIALIZER;

bool send_all(int fd, const char *data, std::size_t total, bool nonblocking) {
    std::size_t offset = 0;
    while (offset < total) {
        const int flags = MSG_NOSIGNAL | (nonblocking ? MSG_DONTWAIT : 0);
        const ssize_t sent = send(fd, data + offset, total - offset, flags);
        if (sent < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (sent == 0) return false;
        offset += static_cast<std::size_t>(sent);
    }
    return true;
}

void vlog(char level, const char *fmt, va_list ap) {
    if (!fmt) return;
    if (g_log_socket.load(std::memory_order_acquire) < 0) return;

    char message[1024] {};
    std::vsnprintf(message, sizeof(message), fmt, ap);

    char line[1200] {};
    const int length = std::snprintf(line, sizeof(line), "%c [%d] %s\n", level,
                                     static_cast<int>(getpid()), message);
    if (length <= 0) return;
    std::size_t total = static_cast<std::size_t>(length);
    if (total >= sizeof(line)) {
        total = sizeof(line) - 1;
        // Keep the framing newline even when the line was truncated.
        line[total - 1] = '\n';
    }

    pthread_mutex_lock(&g_log_mutex);
    const int fd = g_log_socket.load(std::memory_order_relaxed);
    if (fd >= 0) {
        if (!send_all(fd, line, total, true)) {
            close(fd);
            g_log_socket.store(-1, std::memory_order_release);
        }
    }
    pthread_mutex_unlock(&g_log_mutex);
}

void emit_log_line(const std::string &line) {
    if (line.empty()) return;
    int priority = ANDROID_LOG_INFO;
    const char *payload = line.c_str();
    if (line.size() >= 2 && line[1] == ' ') {
        if (line[0] == 'E') {
            priority = ANDROID_LOG_ERROR;
        } else if (line[0] == 'I') {
            priority = ANDROID_LOG_INFO;
        } else {
            priority = ANDROID_LOG_DEBUG;
        }
        payload = line.c_str() + 2;
    }
    __android_log_print(priority, kTag, "%s", payload);
}
} // namespace

void log_attach(zygisk::Api *api) {
    if (!api) return;

    const int sock = api->connectCompanion();
    if (sock < 0) return;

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

void log_report_child_zygote() {
    const std::string line = std::string(zygisk_record::kChildZygoteReport) + "\n";
    pthread_mutex_lock(&g_log_mutex);
    const int fd = g_log_socket.load(std::memory_order_relaxed);
    if (fd >= 0) send_all(fd, line.data(), line.size(), true);
    pthread_mutex_unlock(&g_log_mutex);
}

void log_handle_companion(int client_fd) {
    if (client_fd < 0) return;
    static std::atomic<bool> noted{false};
    if (!noted.exchange(true)) zygisk_record::note_running();

    std::string pending;
    pending.reserve(4096);
    char buffer[4096];
    for (;;) {
        const ssize_t count = read(client_fd, buffer, sizeof(buffer));
        if (count < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (count == 0) break;

        pending.append(buffer, static_cast<std::size_t>(count));
        std::size_t start = 0;
        for (;;) {
            const std::size_t newline = pending.find('\n', start);
            if (newline == std::string::npos) break;
            const std::string line = pending.substr(start, newline - start);
            if (const int process = start_guard::requesting_process(line)) {
                serve_start_request(client_fd, process, kSystemFilterState);
                close(client_fd);
                return;
            }
            if (line == zygisk_record::kChildZygoteReport) {
                zygisk_record::note_child_zygote();
            } else {
                emit_log_line(line);
            }
            start = newline + 1;
        }
        if (start > 0) pending.erase(0, start);
        // Drop unterminated oversized data instead of growing without bound.
        if (pending.size() > 4096) pending.clear();
    }
    if (!pending.empty()) emit_log_line(pending);
    close(client_fd);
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
