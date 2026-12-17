cmake_minimum_required(VERSION 3.22.1)
project(LineageHide)

add_library(lineage_hide SHARED
    entry.cpp
    service_filter.cpp
    service_cache.cpp
    binder_hook.cpp
    resource_hook.cpp
    reflection_filter.cpp
    feature_filter.cpp
    broadcast_filter.cpp
    log.cpp
)

target_include_directories(lineage_hide PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_compile_options(lineage_hide PRIVATE
    -ffunction-sections
    -fdata-sections
    -fvisibility=hidden
)

target_link_libraries(lineage_hide
    dl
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
        COMMENT "Stripping private Lineage Hide symbols"
    )
endif()

set_target_properties(lineage_hide PROPERTIES
    OUTPUT_NAME "lineage_hide"
)

# Install-time ELF symbol renamer used by customize.sh to patch
# libstagefright.so without rewriting its layout or hiding the library.
add_executable(rename_symbol ../../rename_symbol.cpp)

target_compile_options(rename_symbol PRIVATE
    -ffunction-sections
    -fdata-sections
)

target_link_options(rename_symbol PRIVATE
    "-Wl,--gc-sections"
)

if (CMAKE_LIBRARY_OUTPUT_DIRECTORY)
    set_target_properties(rename_symbol PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}"
    )
endif()

if (CMAKE_STRIP)
    add_custom_command(TARGET rename_symbol POST_BUILD
        COMMAND ${CMAKE_STRIP} --strip-unneeded $<TARGET_FILE:rename_symbol>
        COMMENT "Stripping rename_symbol"
    )
endif()
