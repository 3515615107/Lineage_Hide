#include "feature_filter.h"

namespace {
// Features declared by vendor/lineage/config/permissions/org.lineageos.*.xml.
// Names are exact and case-sensitive, matching SystemConfig parsing.
constexpr const char *kFeatures[] = {
    "org.lineageos.livedisplay",
    "org.lineageos.profiles",
    "org.lineageos.hardware",
    "org.lineageos.globalactions",
    "org.lineageos.trust",
    "org.lineageos.health",
    "org.lineageos.android",
    "org.lineageos.settings",
    "org.lineageos.accessories",
};
} // namespace

bool hide_feature(std::string_view feature_name) {
    for (const char *feature : kFeatures) {
        if (feature_name == feature) return true;
    }
    return false;
}
