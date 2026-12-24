// Host unit test for parcel_codec.  Run through tests/run.sh.
#include "parcel_codec.h"

#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>

using parcel_codec::Bytes;

namespace {

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #condition); \
            std::exit(1);                                                       \
        }                                                                       \
    } while (0)

void put_int(Bytes &out, std::int32_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
        out.push_back(static_cast<std::uint8_t>(static_cast<std::uint32_t>(value) >> shift));
    }
}

void put_string(Bytes &out, const std::string &value, std::size_t unit) {
    put_int(out, static_cast<std::int32_t>(value.size()));
    for (std::size_t index = 0; index <= value.size(); ++index) {
        out.push_back(index < value.size() ? static_cast<std::uint8_t>(value[index]) : 0);
        if (unit == 2) out.push_back(0);
    }
    while (out.size() % 4) out.push_back(0);
}

bool hide(std::string_view name) { return name.find("lineage") != std::string_view::npos; }

Bytes service_list(const std::vector<std::string> &names) {
    Bytes out;
    put_int(out, 0);
    put_int(out, static_cast<std::int32_t>(names.size()));
    for (const auto &name : names) put_string(out, name, 2);
    return out;
}

// The count is that of the pairs.
Bytes string_map(const std::vector<std::string> &pairs) {
    Bytes out = service_list(pairs);
    out[4] = static_cast<std::uint8_t>(pairs.size() / 2);
    return out;
}

Bytes debug_info(const std::vector<std::string> &names) {
    Bytes out;
    put_int(out, 0);
    put_int(out, static_cast<std::int32_t>(names.size()));
    for (const auto &name : names) {
        Bytes body;
        put_string(body, name, 2);
        put_int(body, 1234);
        put_int(out, 1);
        put_int(out, static_cast<std::int32_t>(body.size() + 4));
        out.insert(out.end(), body.begin(), body.end());
    }
    return out;
}

// A null name is how FeatureInfo reports the OpenGL ES version entry.
Bytes feature_list(const std::vector<const char *> &names, int trailing_ints = 3) {
    Bytes out;
    put_int(out, 0);
    put_int(out, 1);
    put_int(out, static_cast<std::int32_t>(names.size()));
    put_string(out, "android.content.pm.FeatureInfo", 2);
    for (const char *name : names) {
        put_int(out, 1);
        if (name) {
            put_string(out, name, 1);
        } else {
            put_int(out, -1);
        }
        for (int index = 0; index < trailing_ints; ++index) put_int(out, index);
    }
    return out;
}

void test_filters() {
    const auto services = parcel_codec::filter_string_list(
        service_list({"lineagehardware", "activity", "vendor.lineage.IX/default", "window", ""}),
        hide);
    CHECK(services && *services == service_list({"activity", "window", ""}));

    // The pairs of a map have the layout of a list.
    const auto map = parcel_codec::filter_string_map(
        string_map({"org.lineageos.platform", "/system/a.jar", "android.test.base", "/system/b.jar"}), hide);
    CHECK(map && *map == string_map({"android.test.base", "/system/b.jar"}));
    CHECK(!parcel_codec::filter_string_map(service_list({"lineage"}), hide));

    const auto debug =
        parcel_codec::filter_service_debug_info(debug_info({"a", "lineagetrust", "bcd"}), hide);
    CHECK(debug && *debug == debug_info({"a", "bcd"}));

    const auto features = parcel_codec::filter_feature_list(
        feature_list({"android.hardware.wifi", "org.lineageos.trust", nullptr}), hide);
    CHECK(features && *features == feature_list({"android.hardware.wifi", nullptr}));

    // An element that grew by one int still parses.
    const auto grown = parcel_codec::filter_feature_list(
        feature_list({"org.lineageos.trust", "android.hardware.nfc"}, 4), hide);
    CHECK(grown && *grown == feature_list({"android.hardware.nfc"}, 4));

    // Everything hidden leaves an empty, well-formed list.
    const auto empty = parcel_codec::filter_string_list(service_list({"lineagehealth"}), hide);
    CHECK(empty && *empty == service_list({}));
}

void test_untouched() {
    CHECK(!parcel_codec::filter_string_list(service_list({"activity", "window"}), hide));
    CHECK(!parcel_codec::filter_string_list(service_list({}), hide));
    CHECK(!parcel_codec::filter_string_list({}, hide));

    Bytes exception = service_list({"lineagehardware"});
    exception[0] = 0xff; // remote exception instead of a result
    CHECK(!parcel_codec::filter_string_list(exception, hide));

    Bytes trailing = service_list({"lineagehardware"});
    put_int(trailing, 7); // unknown extra data
    CHECK(!parcel_codec::filter_string_list(trailing, hide));

    // A partially inlined slice continues through a Binder and must be kept.
    Bytes partial = feature_list({"org.lineageos.trust", "android.hardware.wifi"});
    partial[8] = 3;
    put_int(partial, 0);
    CHECK(!parcel_codec::filter_feature_list(partial, hide));
}

// Truncated or corrupted input must never read out of bounds; the sanitizers
// enabled by tests/run.sh turn any violation into a failure.
void test_malformed() {
    const struct {
        Bytes input;
        decltype(&parcel_codec::filter_string_list) filter;
    } cases[] = {
        {service_list({"lineagehardware", "activity", "profile"}),
         parcel_codec::filter_string_list},
        {string_map({"lineagehardware", "a", "b", "c"}), parcel_codec::filter_string_map},
        {debug_info({"lineagehardware", "activity"}), parcel_codec::filter_service_debug_info},
        {feature_list({"org.lineageos.trust", "android.hardware.wifi", nullptr}),
         parcel_codec::filter_feature_list},
    };
    std::mt19937 random(1);
    for (const auto &[input, filter] : cases) {
        for (std::size_t length = 0; length < input.size(); ++length) {
            const Bytes cut(input.begin(), input.begin() + static_cast<std::ptrdiff_t>(length));
            CHECK(!filter(cut, hide));
        }
        for (int round = 0; round < 20000; ++round) {
            Bytes mutated = input;
            for (int flips = 0; flips < 3; ++flips) {
                mutated[random() % mutated.size()] = static_cast<std::uint8_t>(random());
            }
            (void) parcel_codec::filter_string_list(mutated, hide);
            (void) parcel_codec::filter_string_map(mutated, hide);
            (void) parcel_codec::filter_service_debug_info(mutated, hide);
            (void) parcel_codec::filter_feature_list(mutated, hide);
        }
    }
}

void test_placeholders() {
    const auto parcel = [](std::initializer_list<std::string> strings, std::size_t unit) {
        Bytes out;
        for (const auto &text : strings) put_string(out, text, unit);
        return std::string(out.begin(), out.end());
    };
    const std::string name = "org.lineageos.aperture", mask(name.size(), '_');
    for (std::size_t unit : {1, 2}) {
        const std::string before = parcel({"android.os.IX", name, "a__b"}, unit);
        const std::string after = parcel({"android.os.IX", mask, "a__b"}, unit);
        std::string reply = parcel({"x", "Unknown package: " + mask + "/" + mask + ".", "____", mask + "_"}, 2);
        CHECK(parcel_codec::has_placeholder(reply));
        CHECK(parcel_codec::restore_placeholders(before, after, reply));
        CHECK(reply == parcel({"x", "Unknown package: " + name + "/" + name + ".", "____", mask + "_"}, 2));
        const std::string uri = parcel({"x", "content://10@" + name + "/a__b"}, unit);
        const std::string hidden_uri = parcel({"x", "content://10@" + mask + "/a__b"}, unit);
        reply = parcel({"Failed to find provider " + mask + " for user 10"}, 2);
        CHECK(parcel_codec::restore_placeholders(uri, hidden_uri, reply));
        CHECK(reply == parcel({"Failed to find provider " + name + " for user 10"}, 2));
        CHECK(!parcel_codec::restore_placeholders(before, before, reply));
        CHECK(!parcel_codec::restore_placeholders(before, after + "____", reply));
    }
    CHECK(!parcel_codec::has_placeholder(parcel({"a_b", "c__"}, 2)));
    CHECK(!parcel_codec::has_placeholder("_"));
}

} // namespace

int main() {
    test_filters();
    test_untouched();
    test_malformed();
    test_placeholders();
    std::puts("parcel_codec: ok");
}
