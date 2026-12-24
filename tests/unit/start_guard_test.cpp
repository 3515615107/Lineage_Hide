// Host unit test for start_guard.  Run through tests/run.sh with a scratch directory.
#include "start_guard.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #condition); \
            std::exit(1);                                                       \
        }                                                                       \
    } while (0)

namespace {
using start_guard::State;
using Status = State::Status;

std::string path;
std::string boot = "boot-1";
// Seconds; passes with every look at it.
std::atomic<long> uptime{100};
std::atomic<bool> shutting_down{false};
std::atomic<bool> in_use{true};
std::atomic<bool> booted{true};
// How system_server has ended according to the log.
std::atomic<bool> crash_logged{true};

std::string file() {
    std::ifstream stream(path);
    return {std::istreambuf_iterator<char>(stream), {}};
}
// The status and the number of failures.
std::string state() {
    const std::string text = file();
    return text.substr(0, text.find(' ', text.find(' ') + 1));
}

enum class Start { kWorks, kCrashes, kCrashesLater, kCannotHook };

// One start of a child process in place of system_server; returns whether it was
// allowed to use the filter.
bool start(Start behaviour) {
    int sockets[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
    const pid_t child = fork();
    if (child == 0) {
        close(sockets[0]);
        const bool allowed = start_guard::request_start(sockets[1]);
        if (allowed && behaviour == Start::kCrashes) _exit(1);
        if (allowed) start_guard::report(sockets[1], behaviour == Start::kWorks || behaviour == Start::kCrashesLater);
        close(sockets[1]);
        if (allowed && behaviour == Start::kCrashesLater) _exit(1);
        usleep(200000);
        _exit(allowed ? 1 : 0);
    }
    close(sockets[1]);
    // The companion reads the request line before it hands over.
    char line[64];
    const ssize_t size = read(sockets[0], line, sizeof(line));
    CHECK(size > 0 && start_guard::requesting_process({line, static_cast<std::size_t>(size)}) == child);
    int status = 0;
    // supervise() must notice the end of the process, so somebody has to reap it.
    std::thread reaper([&] { waitpid(child, &status, 0); });
    start_guard::supervise(sockets[0], child, path.c_str(),
                           {boot, [] { return uptime.fetch_add(20) + 20; }, [] { return booted.load(); },
                            [] { return in_use.load(); }, [] { return shutting_down.load(); }, 5, 180,
                            [](int) { return crash_logged.load(); }});
    reaper.join();
    close(sockets[0]);
    return WEXITSTATUS(status) == 1;
}
void reboot() {
    boot += "x";
    uptime = 100;
}
void reinstall() { CHECK(unlink(path.c_str()) == 0); }
bool active() { return start_guard::is_active(start_guard::parse(file()), boot); }
} // namespace

int main(int, char **argv) {
    path = std::string(argv[1]) + "/system_filter";

    CHECK(start(Start::kWorks) && state() == "on 0" && active());
    reboot();
    CHECK(!active()); // until system_server has started
    CHECK(start(Start::kWorks) && state() == "on 0" && active());

    // One failure: a start without the filter, then another try.
    reboot();
    CHECK(start(Start::kCrashes) && state() == "starting 0");
    CHECK(!start(Start::kWorks) && state() == "off 1" && !active());
    reboot();
    CHECK(start(Start::kWorks) && state() == "on 1");
    reboot();
    CHECK(start(Start::kWorks) && state() == "on 0");

    // Two failures: off for a few boots, and after a third for longer.
    booted = false;
    CHECK((uptime += 25 * 3600) && start(Start::kCrashesLater) && state() == "starting 0");
    CHECK(!start(Start::kWorks));
    reboot();
    CHECK(start(Start::kCrashesLater) && state() == "starting 1");
    booted = true;
    CHECK(!start(Start::kWorks) && !start(Start::kWorks) && state() == "off 2");
    const auto pause = [] {
        int boots = 0;
        for (reboot(); !start(Start::kCrashes); reboot()) ++boots;
        return boots;
    };
    CHECK(pause() == 4 && state() == "starting 2");
    CHECK(!start(Start::kWorks) && state() == "off 3");
    CHECK(pause() == 8 && state() == "starting 3");
    CHECK(!start(Start::kWorks) && state() == "off 4");
    // It works again.
    for (int i = 0; i < 16; ++i) {
        reboot();
        CHECK(!start(Start::kWorks));
    }
    reboot();
    CHECK(start(Start::kWorks) && state() == "on 4");
    reboot();
    CHECK(start(Start::kWorks) && state() == "on 0");

    // system_server dies again and again after it has been confirmed, if only
    // every few hours.
    reinstall();
    CHECK(start(Start::kWorks) && state() == "on 0");
    CHECK((uptime += 60) && start(Start::kWorks) && state() == "on 1");
    CHECK((uptime += 6 * 3600) && !start(Start::kWorks) && state() == "off 2");
    // Now and then is not our fault.
    reinstall();
    for (int i = 0; i < 4; ++i, uptime += 25 * 3600) CHECK(start(Start::kWorks) && state() == "on 0");

    // It never gets ready: no confirmation, however long it takes.
    reboot();
    booted = false;
    CHECK(start(Start::kWorks) && state() == "starting 0");
    reboot();
    CHECK(!start(Start::kWorks) && state() == "off 1");

    // The user restarts the device from the lock screen, again and again, with
    // the menu or by force.
    reinstall();
    booted = true;
    in_use = false;
    for (int i = 0; i < 6; ++i, reboot()) {
        shutting_down = i % 2 == 0;
        CHECK(start(Start::kWorks) && state() == "booted 0" && active());
    }
    shutting_down = false;
    // Or only Android, like some tools do.
    crash_logged = false;
    for (int i = 0; i < 6; ++i) CHECK(start(Start::kWorks) && state() == "booted 0");
    in_use = true;
    for (int i = 0; i < 6; ++i) CHECK(start(Start::kWorks) && state() == "on 0");
    // A crash at the lock screen counts at once.
    in_use = false;
    CHECK(start(Start::kWorks) && state() == "booted 0");
    crash_logged = true;
    CHECK(!start(Start::kWorks) && state() == "off 1");
    in_use = true;
    reinstall();
    CHECK(start(Start::kWorks) && state() == "on 0");

    // A framework it does not know does no harm.
    reinstall();
    CHECK(start(Start::kCannotHook) && state() == "unsupported 0" && !active());
    CHECK(start(Start::kWorks) && state() == "on 0");

    // Without a place for the record there is no filter, and no old record.
    const std::string good = path;
    path = std::string(argv[1]) + "/missing/system_filter";
    CHECK(!start(Start::kWorks));
    path = good;
    CHECK(mkdir((path + ".new").c_str(), 0700) == 0);
    CHECK(!start(Start::kWorks) && file().empty() && !active());

    CHECK(!start_guard::is_active(start_guard::parse("on 0"), ""));
    CHECK(start_guard::parse("").status == Status::kNew);
    CHECK(start_guard::requesting_process("I [1] text") == 0);

    const char *const kCrashes[] = {
        "E/AndroidRuntime( 2617): *** FATAL EXCEPTION IN SYSTEM PROCESS: main",
        "W/Watchdog( 2617): *** WATCHDOG KILLING SYSTEM PROCESS: Blocked in handler on main thread",
        "F/DEBUG   ( 4000): pid: 2617, tid: 2700, name: binder:2617_3  >>> system_server <<<",
    };
    for (const char *line : kCrashes) {
        CHECK(start_guard::reports_crash(line, 2617));
        CHECK(!start_guard::reports_crash(line, 617) && !start_guard::reports_crash(line, 26170));
    }
    CHECK(start_guard::reports_crash("E/AndroidRuntime(12617): *** FATAL EXCEPTION IN SYSTEM PROCESS: x", 12617));
    CHECK(!start_guard::reports_crash("E/AndroidRuntime( 2617): FATAL EXCEPTION: main", 2617));
    CHECK(!start_guard::reports_crash("F/DEBUG   ( 4000): pid: 2617, tid: 2617, name: app  >>> com.app <<<", 2617));
    std::puts("start_guard: ok");
}
