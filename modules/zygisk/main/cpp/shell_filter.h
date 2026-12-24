#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Arguments and output of "cmd SERVICE ..." for services that name the ROM.
namespace shell_filter {

// What to ask about instead of an argument that names a hidden package or the
// ROM; nothing if the argument may stay.  The length and the separators stay,
// so that the name remains well formed.
std::optional<std::string> placeholder_for(std::string_view argument);

// The visible part of a command's output, which arrives line by line.
class OutputFilter {
public:
    // Takes a line with its line break, and returns what to print now.
    std::string add(std::string_view line);
    // The rest, at the end of the output.
    std::string finish();

private:
    using Item = std::vector<std::string>;  // lines

    std::string end_list();

    // Lines that are indented further belong to one that is hidden.
    std::optional<std::size_t> hidden_indent_;
    // The results of a query are counted, so they are collected first: "activities"
    // of "3 activities found:", or empty for the single result of resolve-activity.
    std::optional<std::string> list_kind_;
    std::vector<Item> items_;
};

} // namespace shell_filter
