#pragma once

#include <string_view>

// Predicates for ROM names answered by PackageManager, PermissionManager and
// ActivityManager.
bool hide_feature(std::string_view feature_name);
bool hide_permission(std::string_view permission_name);
bool hide_authority(std::string_view authority);
