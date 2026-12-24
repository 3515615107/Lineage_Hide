#pragma once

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

} // namespace cert_scrub
