#include "start_guard.h"

#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <sstream>
#include <sys/socket.h>
#include <sys/time.h>
#include <thread>
#include <unistd.h>
#include <utility>

namespace start_guard {
namespace {
using Status = State::Status;

constexpr std::string_view kRequest = "?start ";
constexpr int kMaxFailures = 2;
// A confirmed system_server that dies earlier than this has failed, too.  A
// mistake may need hours to show, and one death alone changes nothing.
constexpr long kStableSeconds = 24 * 60 * 60;
// The companion only has to write a short file.
constexpr timeval kAnswerTimeout = {10, 0};
constexpr std::array<std::pair<Status, std::string_view>, 5> kNames = {{
    {Status::kNew, "new"},
    {Status::kStarting, "starting"},
    {Status::kOn, "on"},
    {Status::kOff, "off"},
    {Status::kUnsupported, "unsupported"},
}};

State load(const char *path) {
    char text[128];
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return {};
    const ssize_t size = read(fd, text, sizeof(text));
    close(fd);
    return size > 0 ? parse({text, static_cast<std::size_t>(size)}) : State{};
}

bool sync_directory_of(const std::string &path) {
    const int fd = open(path.substr(0, path.rfind('/')).c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return false;
    const bool synced = fsync(fd) == 0;
    close(fd);
    return synced;
}

// The next start must find it even if the device loses power, so the file and
// its name are synced.  Without space no record is better than an old one.
bool store(const std::string &path, const State &state) {
    const std::string temporary = path + ".new";
    const std::string text = format(state);
    const int fd = open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    bool stored = false;
    if (fd >= 0) {
        stored = write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size()) &&
                 fsync(fd) == 0;
        close(fd);
        stored = stored && std::rename(temporary.c_str(), path.c_str()) == 0 && sync_directory_of(path);
    }
    if (!stored) {
        unlink(temporary.c_str());
        unlink(path.c_str());
    }
    return stored;
}

// Returns 0 if the other side has gone away or does not answer in time.
char read_byte(int fd) {
    char byte = 0;
    while (read(fd, &byte, 1) < 0 && errno == EINTR) {}
    return byte;
}

void write_byte(int fd, char byte) {
    while (send(fd, &byte, 1, MSG_NOSIGNAL) < 0 && errno == EINTR) {}
}
} // namespace

State parse(std::string_view text) {
    std::istringstream words{std::string(text)};
    std::string word;
    State state;
    words >> word >> state.failures >> state.boot >> state.started;
    for (const auto &[status, name] : kNames) {
        if (word == name) state.status = status;
    }
    return state;
}

std::string format(const State &state) {
    std::ostringstream text;
    for (const auto &[status, name] : kNames) {
        if (status == state.status) text << name;
    }
    text << ' ' << state.failures << ' ' << state.boot << ' ' << state.started << '\n';
    return text.str();
}

State next(const State &last, const std::string &boot, long uptime) {
    int failures = last.failures;
    bool allowed = true;
    switch (last.status) {
    case Status::kStarting:
        ++failures;
        allowed = false;
        break;
    case Status::kOn:
        // In the same boot, system_server has died since.
        failures = last.boot == boot && uptime - last.started < kStableSeconds ? failures + 1 : 0;
        break;
    default:
        break;
    }
    return {allowed && failures < kMaxFailures ? Status::kStarting : Status::kOff, failures, boot, uptime};
}

bool is_active(const State &state, std::string_view boot) {
    return !boot.empty() && state.boot == boot &&
           (state.status == Status::kStarting || state.status == Status::kOn);
}

void supervise(int client_fd, int pid, const char *state_path, const Device &device) {
    State state = next(load(state_path), device.boot, device.uptime());
    // Without a record nobody would notice a failure.
    const bool allowed = store(state_path, state) && state.status == Status::kStarting;
    write_byte(client_fd, allowed ? 'y' : 'n');
    if (!allowed) return;
    switch (read_byte(client_fd)) {
    case 'y':
        break;
    case 'n':
        state.status = Status::kUnsupported;
        store(state_path, state);
        return;
    default: // it has died during the setup
        return;
    }
    for (long in_use_since = -1; kill(pid, 0) == 0;) {
        if (device.in_use()) {
            const long now = device.uptime();
            if (in_use_since < 0) in_use_since = now;
            // A restart by the user is not a failure.
            const bool restart = device.shutting_down();
            if (restart || now - in_use_since >= device.confirm_after) {
                state.status = restart ? Status::kNew : Status::kOn;
                store(state_path, state);
                return;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(device.poll_ms));
    }
}

bool request_start(int companion_fd) {
    setsockopt(companion_fd, SOL_SOCKET, SO_RCVTIMEO, &kAnswerTimeout, sizeof(kAnswerTimeout));
    const std::string request = std::string(kRequest) + std::to_string(getpid()) + "\n";
    if (send(companion_fd, request.data(), request.size(), MSG_NOSIGNAL) ==
            static_cast<ssize_t>(request.size()) &&
        read_byte(companion_fd) == 'y') {
        return true;
    }
    // In case the permission arrives too late.
    report(companion_fd, false);
    return false;
}

void report(int companion_fd, bool success) { write_byte(companion_fd, success ? 'y' : 'n'); }

int requesting_process(std::string_view line) {
    if (!line.starts_with(kRequest)) return 0;
    line.remove_prefix(kRequest.size());
    return std::atoi(std::string(line).c_str());
}

} // namespace start_guard
