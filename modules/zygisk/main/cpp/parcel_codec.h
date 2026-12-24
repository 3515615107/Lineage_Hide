#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Pure, bounds-checked editing of marshalled Binder replies.
//
// Replies delivered by the kernel live in a read-only mapping, so they must
// never be edited in place.  These helpers take the marshalled bytes, drop the
// hidden entries, fix the element count and return a new buffer for
// Parcel.unmarshall().  They return nullopt when there is nothing to hide or
// when the buffer does not match the expected layout exactly, in which case
// the caller leaves the reply untouched.
//
// This file has no Android dependency; tests/unit covers it on the host.
namespace parcel_codec {

using NamePredicate = bool (*)(std::string_view);
using Bytes = std::vector<std::uint8_t>;

// String[], as from IServiceManager.listServices():  int exception, int count,
// String16[count].
std::optional<Bytes> filter_string_list(const Bytes &reply, NamePredicate hide);

// Map<String, String>:  int exception, int count, then String16 key, String16 value.
std::optional<Bytes> filter_string_map(const Bytes &reply, NamePredicate hide);

// IServiceManager.getServiceDebugInfo():  int exception, int count, then for
// every element int present, int size, String16 name, int pid.
std::optional<Bytes> filter_service_debug_info(const Bytes &reply, NamePredicate hide);

// IPackageManager.getSystemAvailableFeatures():  int exception, int present,
// ParceledListSlice<FeatureInfo>.
std::optional<Bytes> filter_feature_list(const Bytes &reply, NamePredicate hide);

// A request gets underscores in place of a hidden name, and the reply may repeat
// them.  restore_placeholders() puts the name back wherever as many underscores
// follow each other; before and after are the request without and with them.
bool has_placeholder(std::string_view parcel);
bool restore_placeholders(std::string_view before, std::string_view after, std::string &reply);

} // namespace parcel_codec
