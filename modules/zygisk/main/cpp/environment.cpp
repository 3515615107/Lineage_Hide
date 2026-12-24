#include "environment.h"

#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

extern "C" char **environ;

namespace {
bool names_lineage(const char *text) { return strcasestr(text, "lineage") != nullptr; }

// The strings that the kernel has put on the stack and shows as /proc/self/environ.
bool find_initial_environment(char *&begin, char *&end) {
    std::FILE *file = std::fopen("/proc/self/stat", "re");
    if (!file) return false;
    char line[1024];
    const std::size_t size = std::fread(line, 1, sizeof(line) - 1, file);
    std::fclose(file);
    line[size] = '\0';
    // The name of the process can contain spaces.  env_start is the 48th field after it.
    const char *field = std::strrchr(line, ')');
    for (int i = 0; field && i < 48; ++i) field = std::strchr(field + 1, ' ');
    std::uintptr_t first = 0;
    std::uintptr_t last = 0;
    if (!field || std::sscanf(field, "%" SCNuPTR " %" SCNuPTR, &first, &last) != 2) return false;
    begin = reinterpret_cast<char *>(first);
    end = reinterpret_cast<char *>(last);
    return first != 0 && first < last;
}

void scrub_value(char *string) {
    char *value = std::strchr(string, '=');
    if (value && names_lineage(value)) scrub_path_list(value + 1);
}
} // namespace

void scrub_path_list(char *list) {
    const std::size_t length = std::strlen(list);
    char *out = list;
    for (char *item = list; item <= list + length;) {
        char *end = std::strchr(item, ':');
        if (!end) end = list + length;
        const auto size = static_cast<std::size_t>(end - item);
        if (!names_lineage(std::string(item, size).c_str())) {
            if (out != list) *out++ = ':';
            std::memmove(out, item, size);
            out += size;
        }
        item = end + 1;
    }
    std::memset(out, 0, static_cast<std::size_t>(list + length - out));
}

char *scrub_strings(char *begin, char *end, char **table) {
    if (begin == end || end[-1] != '\0') return end; // not what we expect
    char *out = begin;
    for (char *string = begin; string < end;) {
        const std::size_t size = std::strlen(string) + 1;
        scrub_value(string);
        const std::size_t left = std::strlen(string) + 1;
        if (out != string) {
            std::memmove(out, string, left);
            for (char **entry = table; entry && *entry; ++entry) {
                if (*entry == string) *entry = out;
            }
        }
        out += left;
        string += size;
    }
    std::memset(out, 0, static_cast<std::size_t>(end - out));
    return out;
}

void scrub_environment() {
    char *begin = nullptr;
    char *end = nullptr;
    if (find_initial_environment(begin, end)) {
        // Only the kernel could forget the zeros at the end.  Zygote would need a rule for
        // that in the SELinux policy, which apps with an App Zygote can look for.
        scrub_strings(begin, end, environ);
    }
    // What setenv() has added is somewhere else.
    for (char **entry = environ; entry && *entry; ++entry) scrub_value(*entry);
}
