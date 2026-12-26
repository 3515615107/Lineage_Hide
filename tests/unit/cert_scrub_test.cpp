// Host unit test for cert_scrub.  Run through tests/run.sh.
#include "cert_scrub.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <string_view>

using cert_scrub::Bytes;

const std::vector<std::string> kSigners = {"LineageOS"};

std::optional<Bytes> scrub_certificate(const Bytes &certificate, const std::string &manufacturer) {
    return cert_scrub::scrub_certificate(certificate, kSigners, manufacturer);
}

namespace {

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #condition); \
            std::exit(1);                                                       \
        }                                                                       \
    } while (0)

// A self-signed RSA 2048 certificate with the subject of the ROM's keys and
// made-up key material.
constexpr std::string_view kCertificate =
    "308203b33082029ba003020102020900d94a816d624a0050300d06092a864886f70d010105050030"
    "70310b30090603550406130255533113301106035504080c0a57617368696e67746f6e3110300e06"
    "035504070c0753656174746c6531123010060355040a0c094c696e656167654f5331123010060355"
    "040b0c094c696e656167654f533112301006035504030c094c696e656167654f53301e170d313730"
    "3130373034323132365a170d3434303532353034323132365a3070310b3009060355040613025553"
    "3113301106035504080c0a57617368696e67746f6e3110300e06035504070c0753656174746c6531"
    "123010060355040a0c094c696e656167654f5331123010060355040b0c094c696e656167654f5331"
    "12301006035504030c094c696e656167654f5330820122300d06092a864886f70d01010105000382"
    "010f003082010a02820101009a41d7719bc0e50a2f54799ec3e80d32577ca1c6eb10355a7fa4c9ee"
    "13385d82a7ccf1163b6085aacff4193e6388add2f71c41668bb0d5fa1f44698eb3d8fd22476c91b6"
    "db00254a6f94b9de03284d7297bce1062b50759abfe4092e53789dc2e70c31567ba0c5ea0f34597e"
    "a3c8ed12375c81a6cbf0153a5f84a9cef3183d6287acd1f61b40658aafd4f91e43688db2d7fc2146"
    "6b90b5daff24496e93b8dd02274c7196bbe0052a4f7499bee3082d52779cc1e60b30557a9fc4e90e"
    "33587da2c7ec11365b80a5caef14395e83a8cdf2173c6186abd0f51a3f6489aed3f81d42678cb1d6"
    "fb20456a8fb4d9fe23486d92b7dc01264b7095badf04294e7398bda50203010001a350304e301d06"
    "03551d0e04160414609957d0ee9881d4d84690e80386c723b738d223301f0603551d230418301680"
    "14609957d0ee9881d4d84690e80386c723b738d223300c0603551d13040530030101ff300d06092a"
    "864886f70d0101050500038201010063e903bdcb6e285d92c7fc31669bd0053a6fa4d90e4378ade2"
    "174c81b6eb20558abff4295e93c8fd32679cd1063b70a5da0f4479aee3184d82b7ec21568bc0f52a"
    "5f94c9fe33689dd2073c71a6db10457aafe4194e83b8ed22578cc1f62b6095caff34699ed3083d72"
    "a7dc11467bb0e51a4f84b9ee23588dc2f72c6196cb00356a9fd4093e73a8dd12477cb1e61b5085ba"
    "ef24598ec3f82d6297cc01366ba0d50a3f74a9de13487db2e71c5186bbf0255a8fc4f92e6398cd02"
    "376ca1d60b4075aadf14497eb3e81d5287bcf1265b90c5fa2f6499ce03386da2d70c4176abe0154a"
    "7fb4e91e5388bdf2275c91c6fb30659acf04396ea3d80d4277ace1164b80b2";

Bytes decode(std::string_view hex) {
    const auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    Bytes out;
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
        out.push_back(static_cast<std::uint8_t>(digit(hex[i]) << 4 | digit(hex[i + 1])));
    }
    return out;
}

bool contains(const Bytes &haystack, std::string_view needle) {
    return std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(),
                       [](std::uint8_t a, char b) { return a == static_cast<std::uint8_t>(b); }) !=
           haystack.end();
}

// Walks the DER structure; true when every length adds up.
bool well_formed(const Bytes &in, std::size_t begin, std::size_t end) {
    while (begin < end) {
        if (end - begin < 2) return false;
        const std::uint8_t tag = in[begin++];
        std::size_t length = in[begin++];
        if (length & 0x80) {
            std::size_t count = length & 0x7f;
            if (count > 4 || end - begin < count) return false;
            for (length = 0; count; --count) length = length << 8 | in[begin++];
        }
        if (length > end - begin) return false;
        if ((tag & 0x20) && !well_formed(in, begin, begin + length)) return false;
        begin += length;
    }
    return true;
}

} // namespace

int main() {
    const Bytes certificate = decode(kCertificate);
    CHECK(well_formed(certificate, 0, certificate.size()));
    CHECK(!cert_scrub::scrub_certificate(certificate, {}, "Google"));
    CHECK(!cert_scrub::scrub_certificate(certificate, {"crDroid"}, "Google"));
    // A user's app of "LineageOS Fans" is not the ROM's, nor is one from Seattle.
    CHECK(!cert_scrub::scrub_certificate(certificate, {"Lineage"}, "Google"));
    CHECK(!cert_scrub::scrub_certificate(certificate, {"Seattle"}, "Google"));

    const auto scrubbed = scrub_certificate(certificate, "Google");
    CHECK(scrubbed);
    CHECK(well_formed(*scrubbed, 0, scrubbed->size()));
    CHECK(!contains(*scrubbed, "LineageOS"));
    CHECK(contains(*scrubbed, "Google Inc."));
    CHECK(!contains(*scrubbed, "Seattle"));
    // Same input, same output: packages that share a signer still do.
    CHECK(scrub_certificate(certificate, "Google") == scrubbed);
    // The key differs, not only the name.
    const auto key = [](const Bytes &der) {
        const Bytes header = decode("3082010a0282010100");
        const auto at = std::search(der.begin(), der.end(), header.begin(), header.end());
        CHECK(at != der.end());
        return Bytes(at, at + 200);
    };
    CHECK(key(certificate) != key(*scrubbed));

    const auto digest = [](std::string_view text) {
        const cert_scrub::Digest sum = cert_scrub::sha256(Bytes(text.begin(), text.end()));
        return Bytes(sum.begin(), sum.end());
    };
    CHECK(digest("") == decode("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    CHECK(digest("abc") == decode("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    CHECK(digest(std::string(1000, 'a')) ==
          decode("41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3"));
    // Whoever asks about the certificate that an app sees has to get the answer about the
    // original, and nobody may recognize the original.
    const auto exchange = [&](const cert_scrub::Digest &asked) {
        return cert_scrub::exchange_digest(asked, {decode("3000"), certificate}, kSigners, "Google");
    };
    CHECK(exchange(cert_scrub::sha256(*scrubbed)) == cert_scrub::sha256(certificate));
    CHECK(exchange(cert_scrub::sha256(certificate)) == cert_scrub::sha256(*scrubbed));
    CHECK(!exchange(cert_scrub::sha256(decode("3000"))));
    CHECK(!exchange({}));

    const auto other = scrub_certificate(certificate, "OnePlus");
    CHECK(other && contains(*other, "OnePlus") && !contains(*other, "Google"));
    // A name that needs longer length fields.
    const auto longer = scrub_certificate(certificate, std::string(300, 'x'));
    CHECK(longer && well_formed(*longer, 0, longer->size()));

    // Old tools write names as T61 strings.
    Bytes old = certificate;
    for (std::size_t i = 0; i + 2 < old.size(); ++i) {
        if (old[i] == 0x0c && old[i + 1] == 9 && old[i + 2] == 'L') old[i] = 0x14;
    }
    CHECK(old != certificate);
    const auto from_old = scrub_certificate(old, "Google");
    CHECK(from_old && !contains(*from_old, "LineageOS") && contains(*from_old, "Google Inc."));

    // Certificates of other vendors stay untouched, and so does a scrubbed one.
    CHECK(!scrub_certificate(*scrubbed, "Google"));
    CHECK(!scrub_certificate({}, "Google"));
    const std::string text = "LineageOS";
    CHECK(!scrub_certificate(Bytes(text.begin(), text.end()), "Google"));

    // Truncated and damaged input must neither crash nor yield garbage.
    for (std::size_t size = 0; size < certificate.size(); ++size) {
        const Bytes cut(certificate.begin(),
                        certificate.begin() + static_cast<std::ptrdiff_t>(size));
        CHECK(!scrub_certificate(cut, "Google"));
    }
    std::mt19937 random(1);
    for (int round = 0; round < 20000; ++round) {
        Bytes damaged = certificate;
        for (int i = 0; i < 3; ++i) {
            damaged[random() % damaged.size()] = static_cast<std::uint8_t>(random());
        }
        const auto result = scrub_certificate(damaged, "Google");
        if (result) CHECK(!result->empty());
    }
    return 0;
}
