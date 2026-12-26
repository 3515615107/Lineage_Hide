#include "cert_scrub.h"

#include <algorithm>
#include <array>
#include <bit>
#include <string_view>

namespace cert_scrub {
namespace {
constexpr std::uint8_t kInteger = 0x02;
constexpr std::uint8_t kBitString = 0x03;
constexpr std::uint8_t kOid = 0x06;
constexpr std::uint8_t kUtf8String = 0x0c;
constexpr std::uint8_t kPrintableString = 0x13;
constexpr std::uint8_t kT61String = 0x14;
constexpr std::uint8_t kIa5String = 0x16;
constexpr std::uint8_t kConstructed = 0x20;
constexpr int kMaxDepth = 12;
// Serial numbers and RSA moduli; versions and public exponents are shorter.
constexpr std::size_t kMinIdentifyingInteger = 6;

struct Tlv {
    std::uint8_t tag;
    std::size_t content;
    std::size_t length;
};

std::uint8_t lower(std::uint8_t c) {
    return c >= 'A' && c <= 'Z' ? static_cast<std::uint8_t>(c + 32) : c;
}

bool contains_signer(const Bytes &data, const Signers &signers) {
    return std::any_of(signers.begin(), signers.end(), [&](std::string_view name) {
        return std::search(data.begin(), data.end(), name.begin(), name.end(), [](std::uint8_t a, char b) {
                   return lower(a) == lower(static_cast<std::uint8_t>(b));
               }) != data.end();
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

// Whether an organization (2.5.4.10) in the certificate is one of the signers.  Parts
// of other names do not count, because the certificates of users' apps come here, too.
bool names_signer(const Bytes &in, std::size_t begin, std::size_t end, int depth, const Signers &signers) {
    constexpr std::array<std::uint8_t, 3> kOrganization = {0x55, 0x04, 0x0a};
    bool organization = false;
    while (depth <= kMaxDepth && begin < end) {
        Tlv item{};
        if (!read_tlv(in, begin, end, item)) return false;
        const auto content = in.begin() + static_cast<std::ptrdiff_t>(item.content);
        const auto content_end = content + static_cast<std::ptrdiff_t>(item.length);
        if (item.tag & kConstructed) {
            if (names_signer(in, item.content, item.content + item.length, depth + 1, signers)) return true;
        } else if (item.tag == kOid) {
            organization = std::equal(content, content_end, kOrganization.begin(), kOrganization.end());
        } else if (organization && std::find(signers.begin(), signers.end(),
                                             std::string(content, content_end)) != signers.end()) {
            return true;
        }
    }
    return false;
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
    Rewriter(const Bytes &in, const Signers &signers, const std::string &manufacturer)
        : in_(in), signers_(signers), organization_(manufacturer == "Google" ? "Google Inc." : manufacturer) {}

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
            } else if (item.tag == kUtf8String || item.tag == kPrintableString || item.tag == kT61String ||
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
        constexpr std::uint8_t kCountry = 6, kLocality = 7, kState = 8, kOrganization = 10;
        std::string replacement;
        if (contains_signer(content, signers_)) {
            replacement = attribute == kOrganization ? organization_ : "Android";
        } else if (attribute == kCountry) {
            replacement = "US";
        } else if (attribute == kState) {
            replacement = "California";
        } else if (attribute == kLocality) {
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
    const Signers &signers_;
    const std::string organization_;
};
} // namespace

std::optional<Bytes> scrub_certificate(const Bytes &certificate, const Signers &signers,
                                       const std::string &manufacturer) {
    if (!names_signer(certificate, 0, certificate.size(), 0, signers)) return std::nullopt;
    Bytes out;
    out.reserve(certificate.size() + 32);
    if (!Rewriter(certificate, signers, manufacturer).rewrite(0, certificate.size(), 0, out)) {
        return std::nullopt;
    }
    return out;
}

Digest sha256(const Bytes &data) {
    // The first bits of the fractional parts of the cube roots and square roots of primes.
    constexpr std::uint32_t kRound[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    std::array<std::uint32_t, 8> state = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                          0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    Bytes padded = data;
    padded.push_back(0x80);
    while (padded.size() % 64 != 56) padded.push_back(0);
    for (int shift = 56; shift >= 0; shift -= 8) {
        padded.push_back(static_cast<std::uint8_t>(static_cast<std::uint64_t>(data.size()) * 8 >> shift));
    }
    for (std::size_t block = 0; block < padded.size(); block += 64) {
        std::uint32_t w[64];
        for (std::size_t i = 0; i < 64; ++i) {
            if (i < 16) {
                const std::uint8_t *word = &padded[block + 4 * i];
                w[i] = static_cast<std::uint32_t>(word[0]) << 24 | static_cast<std::uint32_t>(word[1]) << 16 |
                       static_cast<std::uint32_t>(word[2]) << 8 | word[3];
                continue;
            }
            const std::uint32_t a = w[i - 15], b = w[i - 2];
            w[i] = w[i - 16] + (std::rotr(a, 7) ^ std::rotr(a, 18) ^ a >> 3) + w[i - 7] +
                   (std::rotr(b, 17) ^ std::rotr(b, 19) ^ b >> 10);
        }
        auto [a, b, c, d, e, f, g, h] = state;
        for (std::size_t i = 0; i < 64; ++i) {
            const std::uint32_t first = h + (std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25)) +
                                        ((e & f) ^ (~e & g)) + kRound[i] + w[i];
            const std::uint32_t second =
                (std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            h = g;
            g = f;
            f = e;
            e = d + first;
            d = c;
            c = b;
            b = a;
            a = first + second;
        }
        const std::uint32_t sums[] = {a, b, c, d, e, f, g, h};
        for (std::size_t i = 0; i < state.size(); ++i) state[i] += sums[i];
    }
    Digest digest;
    for (std::size_t i = 0; i < digest.size(); ++i) {
        digest[i] = static_cast<std::uint8_t>(state[i / 4] >> (24 - 8 * (i % 4)));
    }
    return digest;
}

std::optional<Digest> exchange_digest(const Digest &asked, const std::vector<Bytes> &certificates,
                                      const Signers &signers, const std::string &manufacturer) {
    for (const Bytes &certificate : certificates) {
        const auto scrubbed = scrub_certificate(certificate, signers, manufacturer);
        if (!scrubbed) continue;
        const Digest original = sha256(certificate), visible = sha256(*scrubbed);
        if (asked == visible) return original;
        if (asked == original) return visible;
    }
    return std::nullopt;
}

} // namespace cert_scrub
