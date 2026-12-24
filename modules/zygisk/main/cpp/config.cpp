#include "config.h"

#include <cctype>
#include <cstdint>
#include <utility>

namespace {

class JsonParser {
  public:
    explicit JsonParser(const std::string &text) : text_(text) {}

    bool parse(ModuleConfig &config) {
        skip_ws();
        if (!consume('{')) return false;
        skip_ws();
        if (!consume('}')) {
            for (;;) {
                skip_ws();
                std::string key;
                if (!parse_string(key)) return false;
                skip_ws();
                if (!consume(':')) return false;
                skip_ws();
                if (key == "system_packages") {
                    if (!parse_string_array(config.system_packages)) return false;
                } else if (key == "exclude_packages") {
                    if (!parse_string_array(config.exclude_packages)) return false;
                } else if (!skip_value(0)) {
                    return false;
                }
                skip_ws();
                if (consume(',')) continue;
                if (consume('}')) break;
                return false;
            }
        }
        skip_ws();
        return pos_ == text_.size();
    }

  private:
    const std::string &text_;
    std::size_t pos_ = 0;

    void skip_ws() {
        while (pos_ < text_.size()) {
            const unsigned char c = static_cast<unsigned char>(text_[pos_]);
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool consume(char expected) {
        if (pos_ < text_.size() && text_[pos_] == expected) {
            ++pos_;
            return true;
        }
        return false;
    }

    static int hex_digit(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    static void append_utf8(std::string &out, uint32_t cp) {
        if (cp <= 0x7f) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7ff) {
            out.push_back(static_cast<char>(0xc0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
        } else if (cp <= 0xffff) {
            out.push_back(static_cast<char>(0xe0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
        } else if (cp <= 0x10ffff) {
            out.push_back(static_cast<char>(0xf0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3f)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
        }
    }

    bool parse_hex4(uint32_t &value) {
        if (pos_ + 4 > text_.size()) return false;
        value = 0;
        for (int i = 0; i < 4; ++i) {
            const int d = hex_digit(text_[pos_++]);
            if (d < 0) return false;
            value = (value << 4) | static_cast<uint32_t>(d);
        }
        return true;
    }

    bool parse_string(std::string &out) {
        if (!consume('"')) return false;
        out.clear();
        while (pos_ < text_.size()) {
            const unsigned char c = static_cast<unsigned char>(text_[pos_++]);
            if (c == '"') return true;
            if (c < 0x20) return false;
            if (c != '\\') {
                out.push_back(static_cast<char>(c));
                continue;
            }
            if (pos_ >= text_.size()) return false;
            const char esc = text_[pos_++];
            switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp = 0;
                    if (!parse_hex4(cp)) return false;
                    if (cp >= 0xd800 && cp <= 0xdbff) {
                        if (pos_ + 2 > text_.size() || text_[pos_] != '\\' ||
                            text_[pos_ + 1] != 'u') {
                            return false;
                        }
                        pos_ += 2;
                        uint32_t low = 0;
                        if (!parse_hex4(low) || low < 0xdc00 || low > 0xdfff) {
                            return false;
                        }
                        cp = 0x10000 + ((cp - 0xd800) << 10) + (low - 0xdc00);
                    } else if (cp >= 0xdc00 && cp <= 0xdfff) {
                        return false;
                    }
                    append_utf8(out, cp);
                    break;
                }
                default:
                    return false;
            }
        }
        return false;
    }

    bool parse_string_array(std::unordered_set<std::string> &out) {
        if (!consume('[')) return false;
        skip_ws();
        if (consume(']')) return true;
        for (;;) {
            skip_ws();
            std::string value;
            if (!parse_string(value)) return false;
            if (!value.empty()) out.insert(std::move(value));
            skip_ws();
            if (consume(',')) continue;
            if (consume(']')) return true;
            return false;
        }
    }

    bool skip_value(int depth) {
        if (depth > 64) return false;
        skip_ws();
        if (pos_ >= text_.size()) return false;
        const char c = text_[pos_];
        if (c == '"') {
            std::string ignored;
            return parse_string(ignored);
        }
        if (c == '[') {
            ++pos_;
            skip_ws();
            if (consume(']')) return true;
            for (;;) {
                if (!skip_value(depth + 1)) return false;
                skip_ws();
                if (consume(',')) continue;
                if (consume(']')) return true;
                return false;
            }
        }
        if (c == '{') {
            ++pos_;
            skip_ws();
            if (consume('}')) return true;
            for (;;) {
                skip_ws();
                std::string key;
                if (!parse_string(key)) return false;
                skip_ws();
                if (!consume(':')) return false;
                if (!skip_value(depth + 1)) return false;
                skip_ws();
                if (consume(',')) continue;
                if (consume('}')) return true;
                return false;
            }
        }
        if (c == 't' && text_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            return true;
        }
        if (c == 'f' && text_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            return true;
        }
        if (c == 'n' && text_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) return skip_number();
        return false;
    }

    // RFC 8259 number grammar:
    //   -? (0 | [1-9][0-9]*) (\.[0-9]+)? ([eE][+-]?[0-9]+)?
    bool skip_number() {
        if (pos_ < text_.size() && text_[pos_] == '-') ++pos_;
        if (pos_ >= text_.size()) return false;
        const char first = text_[pos_];
        if (first == '0') {
            ++pos_;
        } else if (first >= '1' && first <= '9') {
            do {
                ++pos_;
            } while (pos_ < text_.size() && is_digit(text_[pos_]));
        } else {
            return false;
        }
        if (pos_ < text_.size() && text_[pos_] == '.') {
            ++pos_;
            if (pos_ >= text_.size() || !is_digit(text_[pos_])) return false;
            do {
                ++pos_;
            } while (pos_ < text_.size() && is_digit(text_[pos_]));
        }
        if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-')) ++pos_;
            if (pos_ >= text_.size() || !is_digit(text_[pos_])) return false;
            do {
                ++pos_;
            } while (pos_ < text_.size() && is_digit(text_[pos_]));
        }
        return true;
    }

    static bool is_digit(char c) {
        return c >= '0' && c <= '9';
    }
};

} // namespace

bool parse_module_config(const std::string &json, ModuleConfig &config) {
    config.system_packages.clear();
    config.exclude_packages.clear();
    JsonParser parser(json);
    return parser.parse(config);
}
