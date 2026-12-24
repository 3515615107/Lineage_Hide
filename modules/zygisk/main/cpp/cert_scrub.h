#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// The certificates of a ROM often name it as their subject, and lists of their
// digests are public.
//
// scrub_certificate() returns a well-formed certificate that names the device
// manufacturer instead and has a different key, serial number and digest, or
// nullopt when the certificate names none of the signers.  The result depends only on
// the input, so packages that share a signer still do afterwards.
//
// This file has no Android dependency; tests/unit covers it on the host.
namespace cert_scrub {

using Bytes = std::vector<std::uint8_t>;

using Signers = std::vector<std::string>;

std::optional<Bytes> scrub_certificate(const Bytes &certificate, const Signers &signers,
                                       const std::string &manufacturer);

using Digest = std::array<std::uint8_t, 32>;

Digest sha256(const Bytes &data);

// Apps can also ask whether a package has the certificate with a certain digest.  They
// see the scrubbed certificates, but Android knows only the originals, so this returns
// the digest of the one for that of the other.  Returns nullopt if the digest belongs to
// none of the certificates or to one that stays as it is.
std::optional<Digest> exchange_digest(const Digest &asked, const std::vector<Bytes> &certificates,
                                      const Signers &signers, const std::string &manufacturer);

} // namespace cert_scrub
