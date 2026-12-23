#include "parcel_codec.h"

#include <cstring>
#include <string>

namespace parcel_codec {
namespace {

constexpr std::size_t kIntSize = 4;

class Reader {
public:
    explicit Reader(const Bytes &data) : data_(data) {}

    std::size_t position() const { return position_; }
    bool at_end() const { return position_ == data_.size(); }

    bool seek(std::size_t position) {
        if (position > data_.size()) return false;
        position_ = position;
        return true;
    }

    bool read_int(std::int32_t *out) {
        if (data_.size() - position_ < kIntSize) return false;
        std::memcpy(out, data_.data() + position_, kIntSize);
        position_ += kIntSize;
        return true;
    }

    // Null strings are encoded as length -1 and yield an empty name.
    bool read_string16(std::string *out) {
        return read_string(2, out);
    }

    bool read_string8(std::string *out) {
        return read_string(1, out);
    }

private:
    bool read_string(std::size_t unit, std::string *out) {
        out->clear();
        std::int32_t length = 0;
        if (!read_int(&length)) return false;
        if (length == -1) return true;
        if (length < 0) return false;
        const std::size_t count = static_cast<std::size_t>(length);
        const std::size_t available = data_.size() - position_;
        if (count >= available / unit) return false; // the terminator must fit as well
        const std::size_t padded = ((count + 1) * unit + 3) & ~static_cast<std::size_t>(3);
        if (padded > available) return false;
        const std::uint8_t *raw = data_.data() + position_;
        for (std::size_t index = count * unit; index < (count + 1) * unit; ++index) {
            if (raw[index] != 0) return false;
        }
        out->reserve(count);
        for (std::size_t index = 0; index < count; ++index) {
            const std::uint8_t low = raw[index * unit];
            const bool ascii = low < 0x80 && (unit == 1 || raw[index * unit + 1] == 0);
            out->push_back(ascii ? static_cast<char>(low) : '?');
        }
        position_ += padded;
        return true;
    }

    const Bytes &data_;
    std::size_t position_ = 0;
};

// Copies the reply while skipping hidden elements, then rewrites the count.
class Rewriter {
public:
    Rewriter(const Bytes &data, std::size_t count_position)
        : data_(data), count_position_(count_position) {}

    void drop(std::size_t begin, std::size_t end) {
        out_.insert(out_.end(), data_.begin() + static_cast<std::ptrdiff_t>(copied_),
                    data_.begin() + static_cast<std::ptrdiff_t>(begin));
        copied_ = end;
        ++dropped_;
    }

    std::optional<Bytes> finish(std::int32_t count) {
        if (dropped_ == 0) return std::nullopt;
        out_.insert(out_.end(), data_.begin() + static_cast<std::ptrdiff_t>(copied_), data_.end());
        const std::int32_t remaining = count - dropped_;
        std::memcpy(out_.data() + count_position_, &remaining, kIntSize);
        return std::move(out_);
    }

private:
    const Bytes &data_;
    std::size_t count_position_;
    std::size_t copied_ = 0;
    std::int32_t dropped_ = 0;
    Bytes out_;
};

// Reads the leading exception code.  Fat headers (strict mode, app-ops) and
// real exceptions are not list replies and are left alone.
bool read_success(Reader &reader) {
    std::int32_t exception = -1;
    return reader.read_int(&exception) && exception == 0;
}

bool plausible_count(std::int32_t count, const Bytes &reply) {
    return count >= 0 && static_cast<std::size_t>(count) <= reply.size() / kIntSize;
}

std::optional<Bytes> filter_features_with_tail(const Bytes &reply, NamePredicate hide,
                                               int trailing_ints) {
    Reader reader(reply);
    std::int32_t present = 0;
    if (!read_success(reader) || !reader.read_int(&present) || present != 1) return std::nullopt;
    const std::size_t count_position = reader.position();
    std::int32_t count = 0;
    if (!reader.read_int(&count) || count == 0 || !plausible_count(count, reply)) {
        return std::nullopt;
    }
    std::string name;
    if (!reader.read_string16(&name)) return std::nullopt; // element class name

    Rewriter rewriter(reply, count_position);
    for (std::int32_t index = 0; index < count; ++index) {
        const std::size_t begin = reader.position();
        std::int32_t inlined = 0;
        // Zero announces a retriever Binder for the rest of the list.  Its
        // indices refer to the unfiltered list, so elements cannot be dropped.
        if (!reader.read_int(&inlined) || inlined != 1) return std::nullopt;
        if (!reader.read_string8(&name)) return std::nullopt;
        if (!reader.seek(reader.position() + static_cast<std::size_t>(trailing_ints) * kIntSize)) {
            return std::nullopt;
        }
        if (hide(name)) rewriter.drop(begin, reader.position());
    }
    if (!reader.at_end()) return std::nullopt;
    return rewriter.finish(count);
}

} // namespace

namespace {
std::optional<Bytes> filter_strings(const Bytes &reply, NamePredicate hide, bool with_values) {
    Reader reader(reply);
    if (!read_success(reader)) return std::nullopt;
    const std::size_t count_position = reader.position();
    std::int32_t count = 0;
    if (!reader.read_int(&count) || !plausible_count(count, reply)) return std::nullopt;

    Rewriter rewriter(reply, count_position);
    std::string name, value;
    for (std::int32_t index = 0; index < count; ++index) {
        const std::size_t begin = reader.position();
        if (!reader.read_string16(&name) || (with_values && !reader.read_string16(&value))) {
            return std::nullopt;
        }
        if (hide(name)) rewriter.drop(begin, reader.position());
    }
    if (!reader.at_end()) return std::nullopt;
    return rewriter.finish(count);
}
} // namespace

std::optional<Bytes> filter_string_list(const Bytes &reply, NamePredicate hide) {
    return filter_strings(reply, hide, false);
}

std::optional<Bytes> filter_string_map(const Bytes &reply, NamePredicate hide) {
    return filter_strings(reply, hide, true);
}

std::optional<Bytes> filter_service_debug_info(const Bytes &reply, NamePredicate hide) {
    Reader reader(reply);
    if (!read_success(reader)) return std::nullopt;
    const std::size_t count_position = reader.position();
    std::int32_t count = 0;
    if (!reader.read_int(&count) || !plausible_count(count, reply)) return std::nullopt;

    Rewriter rewriter(reply, count_position);
    std::string name;
    for (std::int32_t index = 0; index < count; ++index) {
        const std::size_t begin = reader.position();
        std::int32_t present = 0;
        if (!reader.read_int(&present)) return std::nullopt;
        if (present == 0) continue;
        if (present != 1) return std::nullopt;
        const std::size_t object = reader.position();
        std::int32_t size = 0; // includes the size field itself
        if (!reader.read_int(&size) || size < static_cast<std::int32_t>(kIntSize) ||
            static_cast<std::size_t>(size) > reply.size() - object) {
            return std::nullopt;
        }
        const std::size_t end = object + static_cast<std::size_t>(size);
        if (!reader.read_string16(&name) || reader.position() > end || !reader.seek(end)) {
            return std::nullopt;
        }
        if (hide(name)) rewriter.drop(begin, end);
    }
    if (!reader.at_end()) return std::nullopt;
    return rewriter.finish(count);
}

std::optional<Bytes> filter_feature_list(const Bytes &reply, NamePredicate hide) {
    // FeatureInfo is name + version + reqGlEsVersion + flags.  Accept a few
    // more trailing ints so a field added by a later release does not disable
    // the filter; only the layout that consumes the reply exactly can match.
    for (int trailing_ints = 3; trailing_ints <= 6; ++trailing_ints) {
        if (auto filtered = filter_features_with_tail(reply, hide, trailing_ints)) return filtered;
    }
    return std::nullopt;
}

namespace {
constexpr std::size_t kUnit = 2; // UTF-16

// The number of underscores at a position.
std::size_t underscores(std::string_view parcel, std::size_t at, std::size_t unit) {
    std::size_t count = 0;
    while (at + unit <= parcel.size() && parcel[at] == '_' && (unit == 1 || parcel[at + 1] == '\0')) {
        at += unit;
        ++count;
    }
    return count;
}
} // namespace

bool has_placeholder(std::string_view parcel) {
    constexpr std::size_t kShortest = 4;
    for (std::size_t at = 0; at < parcel.size(); at += kUnit) {
        const std::size_t length = underscores(parcel, at, kUnit);
        if (length >= kShortest) return true;
        at += length * kUnit;
    }
    return false;
}

bool restore_placeholders(std::string_view before, std::string_view after, std::string &reply) {
    if (before.size() != after.size()) return false;
    std::vector<std::string> names; // in UTF-16
    for (std::size_t at = 0; at < after.size(); ++at) {
        if (after[at] != '_') continue;
        // The name may be only a part of its string, as in a URI.
        for (std::size_t unit : {kUnit, std::size_t{1}}) {
            const std::size_t length = underscores(after, at, unit);
            const std::string_view name = before.substr(at, length * unit);
            if (length <= 1 || name == after.substr(at, length * unit)) continue;
            std::string wide(name);
            if (unit == 1) {
                wide.clear();
                for (char c : name) (wide += c) += '\0';
            }
            names.push_back(std::move(wide));
            at += length * unit - 1;
            break;
        }
    }
    bool changed = false;
    for (std::size_t at = 0; at < reply.size(); at += kUnit) {
        const std::size_t size = underscores(reply, at, kUnit) * kUnit;
        if (size == 0) continue;
        for (const std::string &name : names) {
            if (name.size() != size) continue;
            reply.replace(at, size, name);
            changed = true;
            break;
        }
        at += size;
    }
    return changed;
}

} // namespace parcel_codec
