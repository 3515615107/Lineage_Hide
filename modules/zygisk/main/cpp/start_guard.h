#pragma once

#include <string>
#include <string_view>

// Keeps a mistake in system_server from stopping the device.
//
// The root companion records in a file that system_server is about to start with
// the filter, and confirms it once the device has been in use for a while.  If
// system_server dies before that, its next start does without the filter, and the
// hook in the apps filters what it can.  After two failures without a stable run
// in between it stays off for a few boots, and longer after every further one.
//
// Once Android has started, only a crash of system_server counts.  Users restart
// the device from the lock screen, and tools for root users restart zygote.
namespace start_guard {

// In the module directory.
inline constexpr const char *kStateName = "system_filter";

struct State {
    enum class Status {
        kNew,
        kStarting,
        kBooted,  // Android has started
        kOn,
        kOff,
        kUnsupported,  // the setup failed without doing harm
    };
    Status status = Status::kNew;
    int failures = 0;
    // The boot and the uptime in seconds of the start that it describes.
    std::string boot;
    long started = 0;
    // Boots without the filter since the last failure.
    int paused = 0;
    int pid = 0;
};

State parse(std::string_view text);
std::string format(const State &state);
// The next start, with the status kStarting or kOff.  crashed tells how the last
// one ended, if that was in the same boot.
State next(const State &last, const std::string &boot, long uptime, bool crashed);
// Whether system_server filters its answers in this boot, so that apps need not.
bool is_active(const State &state, std::string_view boot);

// What the companion has to know about the device.
struct Device {
    std::string boot;
    long (*uptime)();
    bool (*booted)();
    // This start is complete, and the user has unlocked the device.
    bool (*in_use)();
    bool (*shutting_down)();
    int poll_ms;
    long confirm_after;  // seconds in use
    // Whether system_server has crashed, as opposed to being stopped.
    bool (*crashed)(int pid);
};

// True for a line of "logcat -v brief" that reports the end of system_server.
bool reports_crash(std::string_view line, int pid);

// In the companion: serves one start of system_server, the process pid.  Returns
// when the start is confirmed or has failed.
void supervise(int client_fd, int pid, const char *state_path, const Device &device);

// In system_server: asks for permission; companion_fd stays open.
bool request_start(int companion_fd);
void report(int companion_fd, bool success);
// Extracts the process from the line that request_start() sends; 0 if it is none.
int requesting_process(std::string_view line);

} // namespace start_guard
