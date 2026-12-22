#include "environment.h"

#include <cstring>
#include <string_view>

extern "C" char **environ;

void scrub_path_list(char *list) {
    const std::size_t length = std::strlen(list);
    char *out = list;
    for (char *item = list; item <= list + length;) {
        char *end = std::strchr(item, ':');
        if (!end) end = list + length;
        const auto size = static_cast<std::size_t>(end - item);
        if (std::string_view(item, size).find("lineageos") == std::string_view::npos) {
            if (out != list) *out++ = ':';
            std::memmove(out, item, size);
            out += size;
        }
        item = end + 1;
    }
    std::memset(out, 0, static_cast<std::size_t>(list + length - out));
}

void scrub_environment() {
    for (char **entry = environ; entry && *entry; ++entry) {
        char *value = std::strchr(*entry, '=');
        if (value && std::strstr(value, "lineageos")) scrub_path_list(value + 1);
    }
}
