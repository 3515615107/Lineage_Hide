#include "rom_packages.h"

#include "feature_filter.h"
#include "service_filter.h"

#include <algorithm>
#include <cstdio>
#include <unistd.h>

namespace {
std::vector<std::string> g_packages;
std::vector<std::string> g_paths;
} // namespace

std::vector<std::string> read_list(int list_fd) {
    std::vector<std::string> list;
    if (list_fd < 0) return list;
    FILE *file = fdopen(list_fd, "r");
    if (!file) {
        close(list_fd);
        return list;
    }
    char line[512];
    while (std::fgets(line, sizeof(line), file)) {
        std::string_view name(line);
        while (!name.empty() && (name.back() == '\n' || name.back() == '\r')) name.remove_suffix(1);
        if (!name.empty() && name.front() != '#') list.emplace_back(name);
    }
    std::fclose(file);
    std::sort(list.begin(), list.end());
    return list;
}

namespace {
bool is_listed_path(std::string_view path) {
    // An idmap is named after its overlay: "/" becomes "@".
    constexpr std::string_view kIdmapDir = "/data/resource-cache/";
    std::string overlay;
    if (path.starts_with(kIdmapDir)) {
        overlay.assign(path.substr(kIdmapDir.size() - 1));
        std::replace(overlay.begin(), overlay.end(), '@', '/');
        path = overlay;
    }
    return std::any_of(g_paths.begin(), g_paths.end(), [&](const std::string &listed) {
        return path.starts_with(listed) &&
               (path.size() == listed.size() || path[listed.size()] == '/');
    });
}

// The URI scheme and the MIME type of LineageParts.  The dot leaves out addresses
// such as content://com.example.lineage/.
bool names_rom_scheme(std::string_view text) {
    for (std::string_view name : {"lineage:", "lineage/profile"}) {
        for (std::size_t at = text.find(name); at != std::string_view::npos;
             at = text.find(name, at + 1)) {
            if (at == 0 || (text[at - 1] != '.' && text[at - 1] != '_' && text[at - 1] != '-')) return true;
        }
    }
    return false;
}

// By convention the names of authorities and permissions start with the name of
// their package.
bool is_named_after_package(std::string_view name) {
    return std::any_of(g_packages.begin(), g_packages.end(), [&](const std::string &package) {
        return name.starts_with(package) &&
               (name.size() == package.size() || name[package.size()] == '.');
    });
}
} // namespace

void load_hidden_packages(int list_fd) { g_packages = read_list(list_fd); }

void load_hidden_paths(int list_fd) { g_paths = read_list(list_fd); }

bool hide_package(std::string_view package) {
    return std::binary_search(g_packages.begin(), g_packages.end(), package, std::less<>());
}

bool hide_system_path(std::string_view path) {
    // Every ROM keyword of the service filter also marks its files; the name of
    // a user's app never starts with one of these directories.
    constexpr std::string_view kRoots[] = {"/system", "/product", "/vendor", "/odm",
                                           "/data/resource-cache"};
    return std::any_of(std::begin(kRoots), std::end(kRoots),
                       [&](std::string_view root) { return path.starts_with(root); }) &&
           (contains_rom_keyword(path) || is_listed_path(path));
}

std::string neutral_system_path(std::string_view path) {
    std::string out(path);
    if (out.find("platform-res") != std::string::npos) return "/system/framework/framework-res.apk";
    for (std::string_view name : {"lineageos.", "lineage_", "lineage", "Lineage"}) {
        for (std::size_t at; (at = out.find(name)) != std::string::npos;) out.erase(at, name.size());
    }
    // No part to drop: a generic name in the same directory.
    if (hide_system_path(out)) out = out.substr(0, out.find('/', 1)) + "/overlay/FrameworksBaseOverlay.apk";
    return out;
}

bool hide_framework_string(std::string_view value) {
    const std::size_t slash = value.find('/');
    return hide_package(value.substr(0, slash));
}

std::string_view element_class(std::string_view class_name) {
    const std::size_t dimensions = class_name.find_first_not_of('[');
    if (dimensions == 0 || dimensions == std::string_view::npos) return class_name;
    class_name.remove_prefix(dimensions);
    if (class_name.size() < 2 || class_name.front() != 'L' || class_name.back() != ';') return {};
    return class_name.substr(1, class_name.size() - 2);
}

bool hide_boot_class(std::string_view class_name) {
    class_name = element_class(class_name);
    constexpr std::string_view kPrefixes[] = {
        "android.adb.ADBRootService", "android.adbroot.", "lineageos.", "org.lineageos.",
        "vendor.lineage.",
    };
    return std::any_of(std::begin(kPrefixes), std::end(kPrefixes),
                       [&](std::string_view prefix) { return class_name.starts_with(prefix); });
}

bool hide_rom_authority(std::string_view authority) {
    return hide_authority(authority) || is_named_after_package(authority);
}

bool hide_rom_permission(std::string_view permission) {
    return hide_permission(permission) || is_named_after_package(permission);
}

bool hide_system_class(std::string_view class_name) {
    return class_name.starts_with("com.android.") && contains_rom_keyword(class_name);
}

bool mentions_hidden_package(std::string_view bytes) {
    // Dropping the zero bytes turns UTF-16 names into ASCII.
    std::string text;
    text.reserve(bytes.size());
    for (char c : bytes) {
        if (c != '\0') text.push_back(c);
    }
    return text.find("lineageos.") != std::string::npos || names_rom_scheme(text) ||
           std::any_of(g_packages.begin(), g_packages.end(), [&](const std::string &package) {
               return text.find(package) != std::string::npos;
           });
}

bool hide_package_query(std::string_view name) {
    return hide_package(name) || hide_rom_permission(name) || hide_system_class(name);
}
