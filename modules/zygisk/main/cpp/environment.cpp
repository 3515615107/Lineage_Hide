#include "environment.h"

#include <cctype>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

extern "C" char **environ;

namespace {
constexpr char kNeedle[] = "lineage";
constexpr std::size_t kNeedleLength = sizeof(kNeedle) - 1;
constexpr char kReplacement[] = "unknown";

bool matches_at(const char *text, std::size_t remaining) {
    if (remaining < kNeedleLength) return false;
    for (std::size_t i = 0; i < kNeedleLength; ++i) {
        if (std::tolower(static_cast<unsigned char>(text[i])) != kNeedle[i]) return false;
    }
    return true;
}

char replacement_char(char original, std::size_t index) {
    char value = kReplacement[index];
    if (original >= 'A' && original <= 'Z') value = static_cast<char>(value - 'a' + 'A');
    return value;
}

// Replaces lineage in a writable NUL-terminated string in place.
void scrub_c_string(char *value, std::size_t length) {
    if (!value || length < kNeedleLength) return;
    for (std::size_t i = 0; i + kNeedleLength <= length;) {
        if (matches_at(value + i, length - i)) {
            for (std::size_t j = 0; j < kNeedleLength; ++j)
                value[i + j] = replacement_char(value[i + j], j);
            i += kNeedleLength;
        } else {
            ++i;
        }
    }
}

bool scrub_string(std::string &value) {
    bool changed = false;
    for (std::size_t i = 0; i + kNeedleLength <= value.size();) {
        if (matches_at(value.c_str() + i, value.size() - i)) {
            for (std::size_t j = 0; j < kNeedleLength; ++j)
                value[i + j] = replacement_char(value[i + j], j);
            changed = true;
            i += kNeedleLength;
        } else {
            ++i;
        }
    }
    return changed;
}

// The initial environment lives on the stack in a range reported by
// /proc/self/stat.  setenv() alone does not modify that range, which is what
// /proc/self/environ shows.
bool find_initial_environment(char *&begin, char *&end) {
    std::FILE *file = std::fopen("/proc/self/stat", "re");
    if (!file) return false;
    char line[1024];
    const std::size_t size = std::fread(line, 1, sizeof(line) - 1, file);
    std::fclose(file);
    line[size] = '\0';
    const char *field = std::strrchr(line, ')');
    for (int i = 0; field && i < 48; ++i) field = std::strchr(field + 1, ' ');
    std::uintptr_t first = 0;
    std::uintptr_t last = 0;
    if (!field || std::sscanf(field, "%" SCNuPTR " %" SCNuPTR, &first, &last) != 2) return false;
    begin = reinterpret_cast<char *>(first);
    end = reinterpret_cast<char *>(last);
    return first != 0 && first < last;
}

std::size_t bounded_length(const char *text, std::size_t limit) {
    std::size_t length = 0;
    while (length < limit && text[length] != '\0') ++length;
    return length;
}

void scrub_initial_environment() {
    char *begin = nullptr;
    char *end = nullptr;
    if (!find_initial_environment(begin, end)) return;
    for (char *entry = begin; entry < end;) {
        const std::size_t length = bounded_length(entry, static_cast<std::size_t>(end - entry));
        if (length == 0) {
            ++entry;
            continue;
        }
        // Scrub the whole entry, including the variable name.  Replacing each
        // occurrence with the same number of characters keeps the '=' offset
        // and total /proc/self/environ size unchanged.
        scrub_c_string(entry, length);
        entry += length + 1;
    }
}
} // namespace

void scrub_environment() {
    scrub_initial_environment();

    struct Update {
        std::string old_name;
        std::string new_name;
        std::string value;
        bool rename;
    };
    std::vector<Update> updates;
    for (char **entry = environ; entry && *entry; ++entry) {
        const char *text = *entry;
        const char *equals = std::strchr(text, '=');
        if (!equals || equals == text) continue;
        std::string name(text, static_cast<std::size_t>(equals - text));
        std::string value(equals + 1);
        const bool name_changed = scrub_string(name);
        const bool value_changed = scrub_string(value);
        if (!name_changed && !value_changed) continue;
        updates.push_back(Update{std::string(text, static_cast<std::size_t>(equals - text)),
                                 std::move(name), std::move(value), name_changed});
    }

    // Apply changes through libc so getenv(), /proc/self/environ and child
    // processes agree.  A changed variable name needs unsetenv() followed by
    // setenv() under its sanitized name.
    for (const Update &update : updates) {
        if (update.rename) unsetenv(update.old_name.c_str());
        setenv(update.rename ? update.new_name.c_str() : update.old_name.c_str(),
               update.value.c_str(), 1);
    }
}
