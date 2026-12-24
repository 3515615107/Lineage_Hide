#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// What belongs to the ROM.  Nothing here knows a ROM by itself: the scripts of
// the module write these lists from the packages, certificates and properties of
// the device; see RomPackages.java.

// The sorted lines of a list; takes ownership of list_fd, which may be invalid.
// Skips comments and empty lines.
std::vector<std::string> read_list(int list_fd);

// Names of the ROM in lower case, such as "lineage" (rom_names), and those that are
// also ordinary words, such as "evolution" (rom_words).
void load_rom_names(int list_fd, int word_list_fd = -1);
const std::vector<std::string> &rom_names();
// The ROM's packages (hidden_packages.txt).  A third-party app is never on this
// list: "lineage" alone also matches popular games.
void load_hidden_packages(int list_fd);
// Where these packages live (hidden_paths.txt).  Many overlays have no ROM name
// in their path, for example ApertureFrameworksBaseOverlay.apk.
void load_hidden_paths(int list_fd);
// The organizations in the ROM's certificates, such as "LineageOS" (rom_signers).
void load_rom_signers(int list_fd);
const std::vector<std::string> &rom_signers();
// These certificates themselves, in hexadecimal digits (rom_certificates).
void load_rom_certificates(int list_fd);
std::vector<std::vector<std::uint8_t>> rom_certificates();
// The ROM's services without its name, such as "profile" (hidden_services).
void load_hidden_services(int list_fd);
// What the framework that runs in every app mentions of the ROM (framework_names).
void load_framework_names(int list_fd);

// Whether text contains one of the names, in any case, or one of the words between
// dots or other separators, in lower case: "org.evolution.x", but not "Evolution".
bool contains_rom_name(std::string_view text);
// Whether a dotted name starts like the ROM's packages: "org.lineageos.x" does if
// there is a package org.lineageos.y, but com.example.lineage never does.  A
// user's app may have such a name, too.
bool in_rom_namespace(std::string_view name);

// Tells whether there is an app of this name; org.lineageos.etar.debug is not one
// of the ROM's.  Without it, names like that count as parts of org.lineageos.etar.
using InstalledCheck = bool (*)(std::string_view package);
void set_installed_check(InstalledCheck check);

bool hide_package(std::string_view package);
// Whether the app with this UID, of any user, is that hidden package (hidden_uids).
void load_hidden_uids(int list_fd);
bool is_hidden_app(std::string_view package, int uid);
// Whether all packages with this UID, of any user, are hidden (hidden_app_ids).
void load_hidden_app_ids(int list_fd);
bool is_hidden_uid(int uid);
bool hide_service(std::string_view service);
bool hide_feature(std::string_view feature);
// Shared libraries, such as org.lineageos.platform.
bool hide_library(std::string_view library);
// The ROM's settings provider.  Other providers of the ROM are those of its
// apps; hiding them would break sharing a file from those apps.
bool hide_authority(std::string_view authority);
// The same, unless the framework uses it inside the apps.
bool hide_unused_authority(std::string_view authority);
// Authorities and permissions of the ROM and its apps.
bool hide_rom_authority(std::string_view authority);
bool hide_rom_permission(std::string_view permission);
// Sending a protected broadcast of the ROM raises a SecurityException, and
// intents with other actions of the ROM find a component.
bool hide_action(std::string_view action);
// Overlay and resource files of the ROM, e.g. in ApplicationInfo.overlayPaths.
bool hide_system_path(std::string_view path);
// The path that a stock build would have in its place.
std::string neutral_system_path(std::string_view path);
// Values of framework resources that name the ROM's apps.
bool hide_framework_string(std::string_view value);
// "a.B" for "a.B" and "[[La.B;"; empty for arrays of primitive types.
std::string_view element_class(std::string_view class_name);
// Components the ROM added to an AOSP package, for example
// com.android.launcher3.lineage.trust.TrustAppsActivity.
bool hide_system_class(std::string_view class_name);
// Quick check of a marshalled request, in UTF-8 or UTF-16: does it name a hidden
// package, or an action, scheme or type that only a ROM has?
bool mentions_hidden_package(std::string_view bytes);
// Any argument of a PackageManager call: package, permission or component.
bool hide_package_query(std::string_view name);
