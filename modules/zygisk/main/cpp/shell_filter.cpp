#include "shell_filter.h"

#include "rom_packages.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>

namespace shell_filter {
namespace {
constexpr std::array<std::string_view, 9> kKeywords = {
    "lineage", "crdroid",  "aospa",     "pixelexperience", "omnirom",
    "protonaosp", "adbroot", "seedvault", "calyxos",
};

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c; }

bool is_word(char c) {
    c = lower(c);
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '$' ||
           c == '-';
}

// Third-party apps may have such a word in their name, for example
// com.example.lineage2, so their packages do not count.
bool names_rom(std::string_view word) {
    std::string text(word);
    for (char &c : text) c = lower(c);
    if (std::none_of(kKeywords.begin(), kKeywords.end(), [&](std::string_view keyword) {
            return text.find(keyword) != std::string::npos;
        })) {
        return false;
    }
    if (text.find("lineageos.") != std::string::npos) return true;
    // Components of AOSP packages, and properties.
    for (std::string_view prefix : {"com.android.", "ro.", "sys."}) {
        if (text.starts_with(prefix)) return true;
    }
    // com, net, org, io, jp...
    const std::size_t dot = text.find('.');
    return dot == std::string::npos || dot < 2 || dot > 3 ||
           !std::all_of(text.data(), text.data() + dot, [](char c) { return c >= 'a' && c <= 'z'; });
}

bool is_hidden(std::string_view text) {
    for (std::size_t at = 0; at < text.size();) {
        std::size_t end = at;
        while (end < text.size() && is_word(text[end])) ++end;
        if (end > at) {
            const std::string_view word = text.substr(at, end - at);
            // Also true for the package itself.
            if (names_rom(word) || hide_rom_permission(word)) return true;
        }
        at = end + 1;
    }
    return false;
}

void remove(std::string &text, std::string_view part) {
    const std::size_t at = text.find(part);
    if (at != std::string::npos) text.erase(at, part.size());
}

// Intents can be written as URIs: "intent:#Intent;package=org.%6Cineageos.etar;end".
std::string decode_uri(std::string_view text) {
    const auto digit = [](char c) {
        return c >= '0' && c <= '9' ? c - '0' : lower(c) >= 'a' && lower(c) <= 'f' ? lower(c) - 'a' + 10 : -1;
    };
    std::string decoded;
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (text[at] == '%' && at + 2 < text.size() && digit(text[at + 1]) >= 0 && digit(text[at + 2]) >= 0) {
            decoded.push_back(static_cast<char>(digit(text[at + 1]) * 16 + digit(text[at + 2])));
            at += 2;
        } else {
            decoded.push_back(text[at]);
        }
    }
    return decoded;
}

std::optional<std::string> visible_line(std::string_view line) {
    // Commands print the stack trace of an exception.  Stock builds have neither
    // the wrapper of server_filter.h in it nor the call that leads to the service.
    for (std::string_view frame : {"\tat com.lineage_hide.module.", "\tat android.os.Binder.transact("}) {
        if (line.starts_with(frame)) return std::nullopt;
    }
    std::string visible(line);
    // "settings help": LineageOS adds this option to each command.
    remove(visible, " [--lineage]");
    std::string_view name = visible;
    if (name.starts_with("package:/")) {
        // "package:/path/base.apk=name"; the path of a third-party app may
        // contain anything.
        name = name.substr(name.rfind('=') + 1);
        name = name.substr(0, name.find_first_of(" \t\n"));
        if (name.find('/') == std::string_view::npos) {
            return hide_package(name) ? std::nullopt : std::optional(visible);
        }
    }
    return is_hidden(visible) ? std::nullopt : std::optional(visible);
}

std::size_t indent_of(std::string_view line) { return std::min(line.find_first_not_of(' '), line.size()); }

// The kind of "3 activities found:".
std::optional<std::string> counted_kind(std::string_view line) {
    const std::size_t digits = std::min(line.find_first_not_of("0123456789"), line.size());
    constexpr std::string_view kEnd = " found:\n";
    if (digits == 0 || !line.ends_with(kEnd) || line.size() <= digits + 1 + kEnd.size()) return std::nullopt;
    const std::string_view kind = line.substr(digits + 1, line.size() - digits - 1 - kEnd.size());
    return line[digits] == ' ' && kind.find(' ') == std::string_view::npos ? std::optional(std::string(kind))
                                                                           : std::nullopt;
}

// "  Activity #0:"
bool starts_item(std::string_view line) {
    return indent_of(line) == 2 && line.find(" #") != std::string_view::npos && line.ends_with(":\n");
}

// Whether a result is about something hidden, as opposed to a visible app with
// one of the ROM's overlays, for example.
bool is_hidden_result(const std::vector<std::string> &lines) {
    return std::any_of(lines.begin(), lines.end(), [](std::string_view line) {
        line.remove_prefix(indent_of(line));
        const bool names_it = line.starts_with("name=") || line.starts_with("packageName=") ||
                              line.find('=') == std::string_view::npos;
        return names_it && is_hidden(line);
    });
}
} // namespace

std::optional<std::string> placeholder_for(std::string_view argument) {
    if (!is_hidden(argument) && !is_hidden(decode_uri(argument))) return std::nullopt;
    std::string placeholder(argument);
    for (char &c : placeholder) {
        if (c != '.' && c != '/' && c != '-') c = 'z';
    }
    return placeholder;
}

std::string OutputFilter::add(std::string_view line) {
    std::string before;
    const bool single = line.starts_with("priority=");
    if (list_kind_) {
        const bool starts = list_kind_->empty() ? single : starts_item(line);
        if (starts) items_.emplace_back();
        if (starts || (!items_.empty() && (list_kind_->empty() || indent_of(line) > 2))) {
            items_.back().emplace_back(line);
            return {};
        }
        before = end_list();
    }
    list_kind_ = single ? std::optional(std::string()) : counted_kind(line);
    if (list_kind_) {
        if (single) items_.push_back({std::string(line)});
        return before;
    }

    if (hidden_indent_ && indent_of(line) > *hidden_indent_) return before;
    hidden_indent_.reset();
    if (const auto visible = visible_line(line)) return before + *visible;
    hidden_indent_ = indent_of(line);
    return before;
}

std::string OutputFilter::finish() { return list_kind_ ? end_list() : std::string(); }

std::string OutputFilter::end_list() {
    const std::string kind = *std::exchange(list_kind_, std::nullopt);
    std::vector<Item> items = std::exchange(items_, {});
    std::erase_if(items, is_hidden_result);
    if (items.empty()) return "No " + (kind.empty() ? "activity" : kind) + " found\n";

    std::string text;
    if (!kind.empty()) text = std::to_string(items.size()) + " " + kind + " found:\n";
    for (std::size_t i = 0; i < items.size(); ++i) {
        for (const std::string &line : items[i]) {
            if (!kind.empty() && &line == &items[i].front()) {
                text += line.substr(0, line.find('#') + 1) + std::to_string(i) + ":\n";
            } else if (const auto visible = visible_line(line)) {
                text += *visible;
            }
        }
    }
    return text;
}

} // namespace shell_filter
