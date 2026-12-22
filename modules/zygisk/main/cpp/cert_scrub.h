#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// Every package of the ROM is signed with a certificate that names the ROM as
// its subject, and lists of the certificates' digests are public.
//
// scrub_certificate() returns a well-formed certificate that names the device
// manufacturer instead and has a different key, serial number and digest, or
// nullopt when the certificate does not name a ROM.  The result depends only on
// the input, so packages that share a signer still do afterwards.
//
// This file has no Android dependency; tests/unit covers it on the host.
namespace cert_scrub {

using Bytes = std::vector<std::uint8_t>;

bool names_rom(const Bytes &certificate);
std::optional<Bytes> scrub_certificate(const Bytes &certificate, const std::string &manufacturer);

} // namespace cert_scrub
