#pragma once

#include <string>
#include <string_view>
#include <vector>

// The sorted lines of a list; takes ownership of list_fd, which may be invalid.
// Skips comments and empty lines.
std::vector<std::string> read_list(int list_fd);

// Packages that exist only on a custom ROM.  The list is written at boot from
// the installed system packages (hidden_packages.txt), so a third-party app is
// never on it: "lineage" alone also matches popular games.
void load_hidden_packages(int list_fd);
// Where these packages live (hidden_paths.txt).  Many overlays have no ROM name
// in their path, for example ApertureFrameworksBaseOverlay.apk.
void load_hidden_paths(int list_fd);

bool hide_package(std::string_view package);
// Overlay and resource files of the ROM, e.g. in ApplicationInfo.overlayPaths.
bool hide_system_path(std::string_view path);
// The path that a stock build would have in its place.
std::string neutral_system_path(std::string_view path);
// Values of framework resources that name the ROM's apps.
bool hide_framework_string(std::string_view value);
// Classes the ROM added to the boot class path, and arrays of them.
bool hide_boot_class(std::string_view class_name);
// "a.B" for "a.B" and "[[La.B;"; empty for arrays of primitive types.
std::string_view element_class(std::string_view class_name);
// Authorities and permissions of the ROM's apps.
bool hide_rom_authority(std::string_view authority);
bool hide_rom_permission(std::string_view permission);
// Components the ROM added to an AOSP package, for example
// com.android.launcher3.lineage.trust.TrustAppsActivity.
bool hide_system_class(std::string_view class_name);
// Quick check of a marshalled request, in UTF-8 or UTF-16: does it name a hidden
// package, or an action, scheme or type that only a ROM has?
bool mentions_hidden_package(std::string_view bytes);
// Any argument of a PackageManager call: package, permission or component.
bool hide_package_query(std::string_view name);
