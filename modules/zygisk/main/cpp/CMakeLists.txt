cmake_minimum_required(VERSION 3.22.1)
project(lineage_hide)

# Kernels with pages of 16 KiB cannot load segments that are aligned to 4 KiB, which is
# what NDK r27 does by default.
add_link_options("-Wl,-z,max-page-size=16384")

add_library(lineage_hide SHARED
    entry.cpp
    config.cpp
    service_cache.cpp
    binder_hook.cpp
    resource_hook.cpp
    reflection_filter.cpp
    parcel_codec.cpp
    fd_alias.cpp
    build_fields.cpp
    caller.cpp
    cert_scrub.cpp
    code_mapping.cpp
    environment.cpp
    package_filter.cpp
    property_restore.cpp
    rom_packages.cpp
    server_filter.cpp
    shell_filter.cpp
    start_guard.cpp
    zygisk_record.cpp
    log.cpp
)

target_include_directories(lineage_hide PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_compile_features(lineage_hide PRIVATE cxx_std_20)

target_compile_options(lineage_hide PRIVATE
    -ffunction-sections
    -fdata-sections
    -fvisibility=hidden
    # Other threads of an app that calls exit() still use the lists.
    -fno-c++-static-destructors
)

target_link_libraries(lineage_hide
    dl
    log
)

# Keep only the Zygisk entry point in .dynsym and remove the regular ELF
# symbol table from release artifacts so helper names cannot be enumerated.
target_link_options(lineage_hide PRIVATE
    "-Wl,--gc-sections"
    "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/exports.map"
)

if (CMAKE_STRIP)
    add_custom_command(TARGET lineage_hide POST_BUILD
        COMMAND ${CMAKE_STRIP} --strip-unneeded $<TARGET_FILE:lineage_hide>
        COMMENT "Stripping private lineage_hide symbols"
    )
endif()

set_target_properties(lineage_hide PROPERTIES
    OUTPUT_NAME "lineage_hide"
)

# Install-time helpers built for both Android ABIs.
set(TOOL_SUFFIX "")
if (ANDROID_ABI STREQUAL "armeabi-v7a")
    set(TOOL_SUFFIX "arm")
elseif (ANDROID_ABI STREQUAL "arm64-v8a")
    set(TOOL_SUFFIX "arm64")
endif()

if (TOOL_SUFFIX)
    set(TOOLS_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../bin")
    add_executable(rename_symbol "${TOOLS_SRC_DIR}/rename_symbol.cpp")
    add_executable(patch_osversion "${TOOLS_SRC_DIR}/patch_osversion.cpp")

    foreach (tool rename_symbol patch_osversion)
        target_compile_features(${tool} PRIVATE cxx_std_17)
        target_compile_options(${tool} PRIVATE
            -ffunction-sections
            -fdata-sections
        )
        target_link_options(${tool} PRIVATE
            "-Wl,--gc-sections"
        )
        if (CMAKE_LIBRARY_OUTPUT_DIRECTORY)
            set_target_properties(${tool} PROPERTIES
                RUNTIME_OUTPUT_DIRECTORY "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}"
            )
        endif()
        set_target_properties(${tool} PROPERTIES
            OUTPUT_NAME "${tool}_${TOOL_SUFFIX}"
        )
        if (CMAKE_STRIP)
            add_custom_command(TARGET ${tool} POST_BUILD
                COMMAND ${CMAKE_STRIP} --strip-unneeded $<TARGET_FILE:${tool}>
                COMMENT "Stripping ${tool}_${TOOL_SUFFIX}"
            )
        endif()
    endforeach()
endif()
