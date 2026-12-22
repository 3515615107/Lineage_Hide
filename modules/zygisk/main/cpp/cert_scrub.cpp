#include "cert_scrub.h"

#include <algorithm>
#include <array>
#include <string_view>

namespace cert_scrub {
namespace {
constexpr std::uint8_t kInteger = 0x02;
constexpr std::uint8_t kBitString = 0x03;
constexpr std::uint8_t kOid = 0x06;
constexpr std::uint8_t kUtf8String = 0x0c;
constexpr std::uint8_t kPrintableString = 0x13;
constexpr std::uint8_t kIa5String = 0x16;
constexpr std::uint8_t kConstructed = 0x20;
constexpr int kMaxDepth = 12;
// Serial numbers and RSA moduli; versions and public exponents are shorter.
constexpr std::size_t kMinIdentifyingInteger = 6;

constexpr std::array<std::string_view, 6> kRomNames = {
    "lineageos", "crdroid", "aospa", "pixelexperience", "omnirom", "protonaosp",
};

struct Tlv {
    std::uint8_t tag;
    std::size_t content;
    std::size_t length;
};

std::uint8_t lower(std::uint8_t c) {
    return c >= 'A' && c <= 'Z' ? static_cast<std::uint8_t>(c + 32) : c;
}

bool contains_rom_name(const std::uint8_t *begin, const std::uint8_t *end) {
    return std::any_of(kRomNames.begin(), kRomNames.end(), [&](std::string_view name) {
        return std::search(begin, end, name.begin(), name.end(), [](std::uint8_t a, char b) {
                   return lower(a) == static_cast<std::uint8_t>(b);
               }) != end;
    });
}

bool read_tlv(const Bytes &in, std::size_t &position, std::size_t end, Tlv &out) {
    if (end - position < 2) return false;
    out.tag = in[position++];
    if ((out.tag & 0x1f) == 0x1f) return false;
    std::size_t length = in[position++];
    if (length & 0x80) {
        const std::size_t count = length & 0x7f;
        if (count == 0 || count > 4 || end - position < count) return false;
        length = 0;
        for (std::size_t i = 0; i < count; ++i) length = length << 8 | in[position++];
    }
    if (length > end - position) return false;
    out.content = position;
    out.length = length;
    position += length;
    return true;
}

void write_tlv(Bytes &out, std::uint8_t tag, const Bytes &content) {
    out.push_back(tag);
    const std::size_t length = content.size();
    if (length < 0x80) {
        out.push_back(static_cast<std::uint8_t>(length));
    } else {
        std::array<std::uint8_t, sizeof(std::size_t)> digits{};
        std::size_t count = 0;
        for (std::size_t rest = length; rest; rest >>= 8) {
            digits[count++] = static_cast<std::uint8_t>(rest);
        }
        out.push_back(static_cast<std::uint8_t>(0x80 | count));
        while (count) out.push_back(digits[--count]);
    }
    out.insert(out.end(), content.begin(), content.end());
}

// Keeps the first bytes and the last one: sign, magnitude and oddness of an
// integer survive, and so does the unused-bits prefix of a bit string.
void perturb(Bytes &value) {
    for (std::size_t i = 2; i + 1 < value.size(); ++i) {
        value[i] ^= static_cast<std::uint8_t>(0x5a + 31 * i);
    }
}

class Rewriter {
public:
    Rewriter(const Bytes &in, const std::string &manufacturer)
        : in_(in), organization_(manufacturer == "Google" ? "Google Inc." : manufacturer) {}

    bool rewrite(std::size_t begin, std::size_t end, int depth, Bytes &out) {
        if (depth > kMaxDepth) return false;
        // X.520 attribute type of the string that follows (2.5.4.x).
        std::uint8_t attribute = 0;
        for (std::size_t position = begin; position < end;) {
            Tlv item{};
            if (!read_tlv(in_, position, end, item)) return false;
            Bytes content(in_.begin() + static_cast<std::ptrdiff_t>(item.content),
                          in_.begin() + static_cast<std::ptrdiff_t>(item.content + item.length));
            if (item.tag & kConstructed) {
                Bytes inner;
                if (!rewrite(item.content, item.content + item.length, depth + 1, inner)) {
                    return false;
                }
                content = std::move(inner);
            } else if (item.tag == kOid) {
                attribute = content.size() == 3 && content[0] == 0x55 && content[1] == 0x04
                                ? content[2]
                                : 0;
            } else if (item.tag == kUtf8String || item.tag == kPrintableString ||
                       item.tag == kIa5String) {
                replace_name(attribute, content);
            } else if (item.tag == kInteger && content.size() >= kMinIdentifyingInteger) {
                perturb(content);
            } else if (item.tag == kBitString) {
                if (!rewrite_bit_string(item, depth, content)) return false;
            }
            write_tlv(out, item.tag, content);
        }
        return true;
    }

private:
    void replace_name(std::uint8_t attribute, Bytes &content) const {
        std::string_view value(reinterpret_cast<const char *>(content.data()), content.size());
        std::string replacement;
        if (contains_rom_name(content.data(), content.data() + content.size())) {
            constexpr std::uint8_t kOrganization = 10;
            replacement = attribute == kOrganization ? organization_ : "Android";
        } else if (value == "Washington") {
            replacement = "California";
        } else if (value == "Seattle") {
            replacement = "Mountain View";
        } else {
            return;
        }
        content.assign(replacement.begin(), replacement.end());
    }

    // The subject's public key is a SEQUENCE inside a bit string; the signature
    // is opaque.
    bool rewrite_bit_string(const Tlv &item, int depth, Bytes &content) {
        std::size_t position = item.content + 1;
        const std::size_t end = item.content + item.length;
        Tlv key{};
        if (item.length > 2 && in_[item.content] == 0 && in_[position] == 0x30 &&
            read_tlv(in_, position, end, key) && position == end) {
            Bytes inner;
            if (!rewrite(item.content + 1, end, depth + 1, inner)) return false;
            content.assign(1, 0);
            content.insert(content.end(), inner.begin(), inner.end());
            return true;
        }
        perturb(content);
        return true;
    }

    const Bytes &in_;
    const std::string organization_;
};
} // namespace

bool names_rom(const Bytes &certificate) {
    return contains_rom_name(certificate.data(), certificate.data() + certificate.size());
}

std::optional<Bytes> scrub_certificate(const Bytes &certificate, const std::string &manufacturer) {
    if (!names_rom(certificate)) return std::nullopt;
    Bytes out;
    out.reserve(certificate.size() + 32);
    if (!Rewriter(certificate, manufacturer).rewrite(0, certificate.size(), 0, out)) {
        return std::nullopt;
    }
    return out;
}

} // namespace cert_scrub
