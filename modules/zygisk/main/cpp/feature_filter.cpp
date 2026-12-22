#include "feature_filter.h"

// Every feature declared by vendor/lineage/config/permissions uses this
// prefix.  Matching the prefix instead of a fixed list also covers names added
// by later releases (org.lineageos.accessories appeared in LineageOS 24).
bool hide_feature(std::string_view feature_name) {
    return feature_name.starts_with("org.lineageos.");
}

// lineageos.permission.* is declared by the platform resource package and
// getPermissionInfo() answers for it without any permission.  Permissions of the
// ROM's apps start with the package name; see hide_rom_permission().
bool hide_permission(std::string_view permission_name) {
    return permission_name.starts_with("lineageos.permission.");
}

// Only the settings provider is hidden.  Other org.lineageos.* authorities are
// file providers of the bundled apps; hiding them would break sharing a file
// from those apps into a third-party one.
bool hide_authority(std::string_view authority) {
    return authority == "lineagesettings";
}
