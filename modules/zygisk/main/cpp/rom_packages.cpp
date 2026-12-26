#include "rom_packages.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>

namespace {
std::vector<std::string> g_names;
std::vector<std::string> g_words;
std::vector<std::string> g_packages;
std::vector<std::string> g_paths;
std::vector<std::string> g_services;
std::vector<std::string> g_signers;
std::vector<std::string> g_certificates;
std::vector<std::string> g_hidden_app_ids;
std::vector<std::string> g_framework_names;
// "org.lineageos." for the package org.lineageos.etar.
std::vector<std::string> g_namespaces;

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c; }

std::size_t find_name(std::string_view text, std::string_view name) {
    const auto at = std::search(text.begin(), text.end(), name.begin(), name.end(),
                                [](char a, char b) { return lower(a) == b; });
    return at == text.end() ? std::string_view::npos : static_cast<std::size_t>(at - text.begin());
}

bool is_letter(char c) { return lower(c) >= 'a' && lower(c) <= 'z'; }

bool contains_word(std::string_view text, std::string_view word) {
    for (std::size_t at = text.find(word); at != std::string_view::npos; at = text.find(word, at + 1)) {
        const std::size_t end = at + word.size();
        if ((at == 0 || !is_letter(text[at - 1])) && (end == text.size() || !is_letter(text[end]))) return true;
    }
    return false;
}

// The part of a package name up to the first label with a name of the ROM.
void add_namespace(std::string_view package) {
    for (std::size_t begin = 0; begin < package.size();) {
        const std::size_t end = std::min(package.find('.', begin), package.size());
        if (contains_rom_name(package.substr(begin, end - begin))) {
            std::string prefix = std::string(package.substr(0, end)) + '.';
            // Android's own packages may name the ROM at the end only.
            if (!prefix.starts_with("com.android.") && !prefix.starts_with("android.") &&
                std::find(g_namespaces.begin(), g_namespaces.end(), prefix) == g_namespaces.end()) {
                g_namespaces.push_back(std::move(prefix));
            }
            return;
        }
        begin = end + 1;
    }
}

void find_namespaces() {
    g_namespaces.clear();
    for (const std::string &package : g_packages) add_namespace(package);
}
} // namespace

std::vector<std::string> read_list(int list_fd) {
    std::vector<std::string> list;
    if (list_fd < 0) return list;
    FILE *file = fdopen(list_fd, "r");
    if (!file) {
        close(list_fd);
        return list;
    }
    char *line = nullptr;
    std::size_t capacity = 0;
    for (ssize_t length; (length = getline(&line, &capacity, file)) > 0;) {
        std::string_view name(line, static_cast<std::size_t>(length));
        while (!name.empty() && (name.back() == '\n' || name.back() == '\r')) name.remove_suffix(1);
        if (!name.empty() && name.front() != '#') list.emplace_back(name);
    }
    std::free(line);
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

// The URI scheme and the MIME type of LineageParts, "lineage:" and
// "lineage/profile".  The dot leaves out addresses such as
// content://com.example.lineage/.
bool names_rom_scheme(std::string_view text) {
    for (const std::string &name : g_names) {
        for (std::size_t at = text.find(name); at != std::string_view::npos; at = text.find(name, at + 1)) {
            const std::string_view rest = text.substr(at + name.size());
            if (!rest.starts_with(':') && !rest.starts_with("/profile")) continue;
            if (at == 0 || (text[at - 1] != '.' && text[at - 1] != '_' && text[at - 1] != '-')) return true;
        }
    }
    return false;
}

InstalledCheck g_is_installed = nullptr;

// An app can put anything into a request.
bool may_be_package(std::string_view name) {
    constexpr std::size_t kMaxLength = 255;
    return name.size() <= kMaxLength && std::all_of(name.begin(), name.end(), [](char c) {
        return is_letter(c) || (c >= '0' && c <= '9') || c == '_' || c == '.';
    });
}

// "org.lineageos.jelly 10181"
std::vector<std::string> g_uids;

// By convention the names of authorities and permissions start with the name of
// their package.  The longest one counts.
bool is_named_after_package(std::string_view name) {
    std::size_t length = 0;
    for (const std::string &package : g_packages) {
        if (package.size() > length && name.starts_with(package) &&
            (name.size() == package.size() || name[package.size()] == '.')) {
            length = package.size();
        }
    }
    if (length == 0) return false;
    while (g_is_installed && length < name.size()) {
        length = std::min(name.find('.', length + 1), name.size());
        if (!may_be_package(name.substr(0, length))) break;
        if (g_is_installed(name.substr(0, length))) return false;
    }
    return true;
}
} // namespace

void load_rom_names(int list_fd, int word_list_fd) {
    g_names = read_list(list_fd);
    g_words = read_list(word_list_fd);
    find_namespaces();
}

void load_hidden_packages(int list_fd) {
    g_packages = read_list(list_fd);
    find_namespaces();
}

void load_hidden_uids(int list_fd) { g_uids = read_list(list_fd); }

void load_hidden_app_ids(int list_fd) { g_hidden_app_ids = read_list(list_fd); }

void set_installed_check(InstalledCheck check) { g_is_installed = check; }

void load_hidden_paths(int list_fd) { g_paths = read_list(list_fd); }

void load_rom_signers(int list_fd) { g_signers = read_list(list_fd); }

const std::vector<std::string> &rom_names() { return g_names; }
const std::vector<std::string> &rom_signers() { return g_signers; }

void load_rom_certificates(int list_fd) { g_certificates = read_list(list_fd); }

std::vector<std::vector<std::uint8_t>> rom_certificates() {
    const auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    std::vector<std::vector<std::uint8_t>> certificates;
    for (const std::string &line : g_certificates) {
        auto &certificate = certificates.emplace_back();
        for (std::size_t i = 0; i + 1 < line.size(); i += 2) {
            certificate.push_back(static_cast<std::uint8_t>(digit(line[i]) << 4 | digit(line[i + 1])));
        }
    }
    return certificates;
}

void load_hidden_services(int list_fd) { g_services = read_list(list_fd); }

void load_framework_names(int list_fd) { g_framework_names = read_list(list_fd); }

bool contains_rom_name(std::string_view text) {
    return std::any_of(g_names.begin(), g_names.end(), [&](const std::string &name) {
        return find_name(text, name) != std::string_view::npos;
    }) || std::any_of(g_words.begin(), g_words.end(), [&](const std::string &word) {
        return contains_word(text, word);
    });
}

bool in_rom_namespace(std::string_view name) {
    return std::any_of(g_namespaces.begin(), g_namespaces.end(),
                       [&](const std::string &prefix) { return name.starts_with(prefix); });
}

namespace {
// "lineageos.x", which no app can be called: that takes a domain.
bool in_platform_namespace(std::string_view name) {
    const std::size_t dot = name.find('.');
    return dot != std::string_view::npos && in_rom_namespace(name) && contains_rom_name(name.substr(0, dot));
}
} // namespace

bool hide_service(std::string_view service) {
    return contains_rom_name(service) ||
           std::binary_search(g_services.begin(), g_services.end(), service, std::less<>());
}

bool hide_feature(std::string_view feature) { return in_rom_namespace(feature); }

bool hide_library(std::string_view library) { return hide_package(library) || in_rom_namespace(library); }

bool hide_authority(std::string_view authority) {
    return authority.find('.') == std::string_view::npos && contains_rom_name(authority);
}

bool hide_unused_authority(std::string_view authority) {
    return hide_authority(authority) &&
           !std::binary_search(g_framework_names.begin(), g_framework_names.end(), authority, std::less<>());
}

bool hide_action(std::string_view action) {
    return in_platform_namespace(action) || is_named_after_package(action);
}

bool hide_package(std::string_view package) {
    return std::binary_search(g_packages.begin(), g_packages.end(), package, std::less<>());
}

constexpr int kUidsPerUser = 100000;

bool is_hidden_app(std::string_view package, int uid) {
    const std::string entry = std::string(package) + ' ' + std::to_string(uid % kUidsPerUser);
    return hide_package(package) && std::find(g_uids.begin(), g_uids.end(), entry) != g_uids.end();
}

bool is_hidden_uid(int uid) {
    const int app_id = uid % kUidsPerUser;
    // Those of Android itself are no secret, nor are those of isolated processes.
    return app_id >= 10000 && app_id < 20000 &&
           std::binary_search(g_hidden_app_ids.begin(), g_hidden_app_ids.end(), std::to_string(app_id));
}

bool hide_system_path(std::string_view path) {
    // The path of a user's app never starts with one of these directories.
    constexpr std::string_view kRoots[] = {"/system", "/product", "/vendor", "/odm",
                                           "/data/resource-cache"};
    return std::any_of(std::begin(kRoots), std::end(kRoots),
                       [&](std::string_view root) { return path.starts_with(root); }) &&
           (contains_rom_name(path) || is_listed_path(path));
}

std::string neutral_system_path(std::string_view path) {
    if (path.find("platform-res") != std::string_view::npos) return "/system/framework/framework-res.apk";
    std::string out(path);
    for (const std::string &name : g_names) {
        for (std::size_t at; (at = find_name(out, name)) != std::string_view::npos;) {
            std::size_t size = name.size();
            for (std::string_view tail : {"os.", "_"}) {
                if (std::string_view(out).substr(at + size).starts_with(tail)) {
                    size += tail.size();
                    break;
                }
            }
            out.erase(at, size);
        }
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

bool hide_rom_authority(std::string_view authority) {
    return hide_authority(authority) || is_named_after_package(authority);
}

bool hide_rom_permission(std::string_view permission) {
    return in_platform_namespace(permission) || is_named_after_package(permission);
}

bool hide_system_class(std::string_view class_name) {
    return class_name.starts_with("com.android.") && contains_rom_name(class_name);
}

bool mentions_hidden_package(std::string_view bytes) {
    // Dropping the zero bytes turns UTF-16 names into ASCII.
    std::string text;
    text.reserve(bytes.size());
    for (char c : bytes) {
        if (c != '\0') text.push_back(c);
    }
    return names_rom_scheme(text) ||
           std::any_of(g_namespaces.begin(), g_namespaces.end(), [&](const std::string &prefix) {
               return text.find(prefix) != std::string::npos;
           }) ||
           std::any_of(g_packages.begin(), g_packages.end(), [&](const std::string &package) {
               return text.find(package) != std::string::npos;
           });
}

bool hide_package_query(std::string_view name) {
    return hide_package(name) || hide_rom_permission(name) || hide_system_class(name);
}
