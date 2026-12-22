#include "broadcast_filter.h"

namespace {
// Protected broadcasts declared in android_lineage-sdk/lineage/res/AndroidManifest.xml.
// Sending any of these from an app on LineageOS raises SecurityException while
// other ROMs accept it silently, which is a permissionless ROM fingerprint.
constexpr const char *kActions[] = {
    "lineageos.intent.action.SCREEN_CAMERA_GESTURE",
    "lineageos.intent.action.INITIALIZE_LINEAGE_HARDWARE",
    "lineageos.intent.action.INITIALIZE_LIVEDISPLAY",
    "lineageos.intent.action.UPDATE_PREFERENCE",
    "lineageos.intent.action.REFRESH_PREFERENCE",
    "lineageos.platform.intent.action.PROFILE_SELECTED",
    "lineageos.platform.intent.action.PROFILE_UPDATED",
    "lineageos.platform.intent.action.INTENT_ACTION_PROFILE_TRIGGER_STATE_CHANGED",
    "lineageos.platform.intent.action.UPDATE_TWILIGHT_STATE",
    "lineageos.platform.intent.action.CHARGING_CONTROL_CANCEL_ONCE",
};
} // namespace

bool hide_broadcast_action(std::string_view action) {
    for (const char *candidate : kActions) {
        if (action == candidate) return true;
    }
    return false;
}

bool hide_component_action(std::string_view action) {
    return action.starts_with("lineageos.") || action.starts_with("org.lineageos.");
}
