cmake_minimum_required(VERSION 3.25)
project(doax2 LANGUAGES C CXX)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "DOAX2 Linux-only build requires Linux.")
endif()

include(CTest)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

function(doax2_stage_runtime target)
    set_target_properties(${target} PROPERTIES
        INSTALL_RPATH "$ORIGIN"
        BUILD_WITH_INSTALL_RPATH ON
    )
    if(TARGET rex::runtime)
        get_target_property(_rex_runtime_type rex::runtime TYPE)
        if(_rex_runtime_type STREQUAL "SHARED_LIBRARY")
            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:rex::runtime>
                    $<TARGET_FILE_DIR:${target}>
                VERBATIM
            )
        endif()
    endif()
endfunction()

set(DOAX2_HAS_GENERATED OFF)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/generated/rexglue.cmake")
    set(DOAX2_HAS_GENERATED ON)
    include(generated/rexglue.cmake)
else()
    find_package(rexglue QUIET)
endif()

option(DOAX2_ENABLE_LUA_MODS "Enable sandboxed Lua 5.4 mod scripts" ON)
if(DOAX2_ENABLE_LUA_MODS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/lua-5.4/src/lua.h")
    file(GLOB DOAX2_LUA_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/lua-5.4/src/*.c"
    )
    list(FILTER DOAX2_LUA_SOURCES EXCLUDE REGEX "(lua|luac|onelua)\\.c$")
    add_library(doax2_lua54 STATIC ${DOAX2_LUA_SOURCES})
    target_include_directories(doax2_lua54 PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/lua-5.4/src"
    )
    target_compile_options(doax2_lua54 PRIVATE -O2 -fPIC -mcmodel=large)
endif()

if(DOAX2_HAS_GENERATED)
    set(DOAX2_SOURCES
        src/main.cpp
        src/doax2_60fps.cpp
        src/doax2_afs_catalog.cpp
        src/doax2_census.cpp
        src/doax2_d3d_trace.cpp
        src/doax2_fmv_skip.cpp
        src/doax2_gimbal_fix.cpp
        src/doax2_girl_icons.cpp
        src/doax2_hires_photos.cpp
        src/doax2_mod_lua.cpp
        src/doax2_mod_overlay.cpp
        src/doax2_mod_renderer.cpp
        src/doax2_mod_runtime.cpp
        src/doax2_mod_vfs.cpp
        src/doax2_money.cpp
        src/doax2_music_bridge.cpp
        src/doax2_virtual_afs.cpp
    )

    add_executable(doax2 ${DOAX2_SOURCES})
    rexglue_setup_target(doax2 GPU_PLUGINS xenos)

    foreach(target doax2 doax2_recomp)
        if(TARGET ${target})
            get_target_property(target_includes ${target} INCLUDE_DIRECTORIES)
            if(target_includes)
                list(REMOVE_ITEM target_includes "${CMAKE_CURRENT_SOURCE_DIR}")
                set_target_properties(${target} PROPERTIES INCLUDE_DIRECTORIES "${target_includes}")
            endif()
            target_compile_options(${target} PRIVATE "-iquote${CMAKE_CURRENT_SOURCE_DIR}")
            if(TARGET imgui)
                target_include_directories(${target} PRIVATE
                    $<TARGET_PROPERTY:imgui,INTERFACE_INCLUDE_DIRECTORIES>)
            endif()
        endif()
    endforeach()

    if(TARGET SDL3::SDL3)
        target_link_libraries(doax2 PRIVATE SDL3::SDL3)
    elseif(TARGET SDL3::SDL3-static)
        target_link_libraries(doax2 PRIVATE SDL3::SDL3-static)
    endif()
    if(TARGET doax2_lua54)
        target_link_libraries(doax2 PRIVATE doax2_lua54)
        target_compile_definitions(doax2 PRIVATE DOAX2_HAS_LUA_MODS=1)
    endif()
    target_link_libraries(doax2 PRIVATE ${CMAKE_DL_LIBS})
    target_compile_options(doax2 PRIVATE -g1)
    target_link_options(doax2 PRIVATE
        -rdynamic
        "-Wl,-Map,$<TARGET_FILE:doax2>.map"
        -Wl,--gc-sections
    )
    doax2_stage_runtime(doax2)

    option(DOAX2_FUNC_CENSUS "Count every recompiled guest function call" OFF)
    if(DOAX2_FUNC_CENSUS)
        target_compile_definitions(doax2 PRIVATE DOAX2_FUNC_CENSUS)
        if(TARGET doax2_recomp)
            target_compile_definitions(doax2_recomp PRIVATE DOAX2_FUNC_CENSUS)
            target_compile_options(doax2_recomp PRIVATE
                -include "${CMAKE_CURRENT_SOURCE_DIR}/src/doax2_census.h")
        endif()
    endif()
endif()

add_library(doax2_launcher_core STATIC
    src/doax2_afs_catalog.cpp
    src/doax2_girl_icons.cpp
    src/launcher/host.cpp
    src/launcher/config.cpp
    src/launcher/mod_core.cpp
    src/launcher/save_core.cpp
)
target_include_directories(doax2_launcher_core
    PUBLIC "${CMAKE_SOURCE_DIR}/src"
    PRIVATE "${CMAKE_SOURCE_DIR}/sdk/rexglue-sdk/thirdparty/tomlplusplus/include"
)
target_link_libraries(doax2_launcher_core PUBLIC ${CMAKE_DL_LIBS})

find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)
pkg_check_modules(GTK3 REQUIRED IMPORTED_TARGET gtk+-3.0)
pkg_check_modules(SDL3_LAUNCHER REQUIRED IMPORTED_TARGET sdl3)
set(LAUNCHER_ASSETS_HEADER "${CMAKE_BINARY_DIR}/generated_launcher/launcher_assets_data.h")
add_custom_command(
    OUTPUT "${LAUNCHER_ASSETS_HEADER}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/scripts/embed-launcher-assets.py"
        "${LAUNCHER_ASSETS_HEADER}" "${CMAKE_SOURCE_DIR}/resources/launcher" "${CMAKE_SOURCE_DIR}/VERSION"
    DEPENDS
        "${CMAKE_SOURCE_DIR}/scripts/embed-launcher-assets.py"
        "${CMAKE_SOURCE_DIR}/VERSION"
        "${CMAKE_SOURCE_DIR}/resources/launcher/icon.png"
        "${CMAKE_SOURCE_DIR}/resources/launcher/backgrounds/tina.jpg"
        "${CMAKE_SOURCE_DIR}/resources/launcher/backgrounds/kasumi.jpg"
        "${CMAKE_SOURCE_DIR}/resources/launcher/backgrounds/helena.jpg"
        "${CMAKE_SOURCE_DIR}/resources/launcher/backgrounds/leifang.jpg"
        "${CMAKE_SOURCE_DIR}/resources/launcher/backgrounds/ayane.jpg"
        "${CMAKE_SOURCE_DIR}/resources/launcher/backgrounds/hitomi.jpg"
        "${CMAKE_SOURCE_DIR}/resources/launcher/backgrounds/lisa.jpg"
        "${CMAKE_SOURCE_DIR}/resources/launcher/backgrounds/christie.jpg"
        "${CMAKE_SOURCE_DIR}/resources/launcher/backgrounds/kokoro.jpg"
        "${CMAKE_SOURCE_DIR}/resources/launcher/preview_morning.jpg"
        "${CMAKE_SOURCE_DIR}/resources/launcher/preview_evening.jpg"
        "${CMAKE_SOURCE_DIR}/resources/launcher/preview_night.jpg"
        "${CMAKE_SOURCE_DIR}/resources/launcher/controller.png"
        "${CMAKE_SOURCE_DIR}/resources/launcher/photo_supersample_example.jpg"
        "${CMAKE_SOURCE_DIR}/resources/launcher/photo_fxaa_example.jpg"
)
add_executable(doax2_public_launcher
    src/launcher/draw.cpp
    src/launcher/input_controller.cpp
    src/launcher/mod_manager_ui.cpp
    src/launcher/mod_tools_ui.cpp
    src/launcher/pages.cpp
    src/launcher/save_editor_ui.cpp
    src/launcher/main.cpp
    "${LAUNCHER_ASSETS_HEADER}"
)
target_include_directories(doax2_public_launcher PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_BINARY_DIR}/generated_launcher"
)
target_link_libraries(doax2_public_launcher PRIVATE
    doax2_launcher_core
    PkgConfig::GTK3
    PkgConfig::SDL3_LAUNCHER
    Threads::Threads
)
set_target_properties(doax2_public_launcher PROPERTIES
    OUTPUT_NAME "CCs-DOAX2-Linux-Recomp-Launcher"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/public"
)

if(TARGET rex::runtime)
    add_executable(stfs_extract tools/stfs_extract.cpp)
    target_link_libraries(stfs_extract PRIVATE rex::runtime)
    if(COMMAND rexglue_apply_target_settings)
        rexglue_apply_target_settings(stfs_extract)
    endif()
    doax2_stage_runtime(stfs_extract)
endif()

set(DOAX2_TEST_TARGETS "")
add_executable(doax2_native60_phase_test EXCLUDE_FROM_ALL tests/native60_phase_test.cpp)
add_test(NAME doax2_native60_phase COMMAND doax2_native60_phase_test)
list(APPEND DOAX2_TEST_TARGETS doax2_native60_phase_test)

add_executable(doax2_core_logic_test EXCLUDE_FROM_ALL tests/doax2_core_logic_test.cpp)
add_test(NAME doax2_core_logic COMMAND doax2_core_logic_test)
list(APPEND DOAX2_TEST_TARGETS doax2_core_logic_test)

add_executable(doax2_launcher_core_test EXCLUDE_FROM_ALL tests/launcher_core_test.cpp)
target_link_libraries(doax2_launcher_core_test PRIVATE doax2_launcher_core)
add_test(NAME doax2_launcher_core COMMAND doax2_launcher_core_test)
list(APPEND DOAX2_TEST_TARGETS doax2_launcher_core_test)

add_executable(doax2_virtual_afs_test EXCLUDE_FROM_ALL
    tests/virtual_afs_test.cpp
    src/doax2_afs_catalog.cpp
    src/doax2_virtual_afs.cpp
)
target_include_directories(doax2_virtual_afs_test PRIVATE "${CMAKE_SOURCE_DIR}/src")
add_test(NAME doax2_virtual_afs COMMAND doax2_virtual_afs_test)
list(APPEND DOAX2_TEST_TARGETS doax2_virtual_afs_test)

add_executable(doax2_mod_runtime_test EXCLUDE_FROM_ALL
    tests/mod_runtime_test.cpp
    src/doax2_girl_icons.cpp
    src/doax2_mod_runtime.cpp
    src/doax2_mod_lua.cpp
)
target_include_directories(doax2_mod_runtime_test PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/sdk/rexglue-sdk/thirdparty/tomlplusplus/include"
)
target_compile_definitions(doax2_mod_runtime_test PRIVATE DOAX2_MOD_STANDALONE_TEST)
target_link_libraries(doax2_mod_runtime_test PRIVATE ${CMAKE_DL_LIBS} m)
if(TARGET doax2_lua54)
    target_link_libraries(doax2_mod_runtime_test PRIVATE doax2_lua54)
    target_compile_definitions(doax2_mod_runtime_test PRIVATE DOAX2_HAS_LUA_MODS=1)
endif()
add_test(NAME doax2_mod_runtime COMMAND doax2_mod_runtime_test)
list(APPEND DOAX2_TEST_TARGETS doax2_mod_runtime_test)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/sdk/rexglue-sdk/include/rex/graphics/frame_bank.h")
    add_executable(doax2_render_history_test EXCLUDE_FROM_ALL tests/render_history_test.cpp)
    add_test(NAME doax2_render_history COMMAND doax2_render_history_test)
    add_executable(doax2_render_operation_sequence_test EXCLUDE_FROM_ALL tests/render_operation_sequence_test.cpp)
    add_test(NAME doax2_render_operation_sequence COMMAND doax2_render_operation_sequence_test)
    add_executable(doax2_render_region_versions_test EXCLUDE_FROM_ALL tests/render_region_versions_test.cpp)
    add_test(NAME doax2_render_region_versions COMMAND doax2_render_region_versions_test)
    add_executable(doax2_render_owner_lineage_test EXCLUDE_FROM_ALL tests/render_owner_lineage_test.cpp)
    add_test(NAME doax2_render_owner_lineage COMMAND doax2_render_owner_lineage_test)
    list(APPEND DOAX2_TEST_TARGETS
        doax2_render_history_test
        doax2_render_operation_sequence_test
        doax2_render_region_versions_test
        doax2_render_owner_lineage_test
    )
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/sdk/rexglue-sdk/include/rex/graphics/occlusion_query_ring.h")
    add_executable(doax2_occlusion_query_ring_test EXCLUDE_FROM_ALL tests/occlusion_query_ring_test.cpp)
    add_test(NAME doax2_occlusion_query_ring COMMAND doax2_occlusion_query_ring_test)
    list(APPEND DOAX2_TEST_TARGETS doax2_occlusion_query_ring_test)
endif()

if(TARGET rex::runtime)
    add_executable(doax2_title_playlist_test EXCLUDE_FROM_ALL tests/title_playlist_test.cpp)
    target_link_libraries(doax2_title_playlist_test PRIVATE rex::runtime)
    doax2_stage_runtime(doax2_title_playlist_test)
    add_test(NAME doax2_title_playlist COMMAND doax2_title_playlist_test)
    set_tests_properties(doax2_title_playlist PROPERTIES
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    )
    list(APPEND DOAX2_TEST_TARGETS doax2_title_playlist_test)

    add_executable(doax2_mod_vfs_test EXCLUDE_FROM_ALL
        tests/mod_vfs_test.cpp
        src/doax2_afs_catalog.cpp
        src/doax2_virtual_afs.cpp
        src/doax2_mod_vfs.cpp
    )
    target_include_directories(doax2_mod_vfs_test PRIVATE "${CMAKE_SOURCE_DIR}/src")
    target_link_libraries(doax2_mod_vfs_test PRIVATE rex::runtime)
    doax2_stage_runtime(doax2_mod_vfs_test)
    add_test(NAME doax2_mod_vfs COMMAND doax2_mod_vfs_test)
    list(APPEND DOAX2_TEST_TARGETS doax2_mod_vfs_test)

    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/sdk/rexglue-sdk/src/graphics/vulkan/mod_texture_io.cpp")
        add_executable(doax2_mod_renderer_test EXCLUDE_FROM_ALL
            tests/mod_renderer_test.cpp
            sdk/rexglue-sdk/src/graphics/vulkan/mod_texture_io.cpp
            sdk/rexglue-sdk/src/graphics/pipeline/texture/info_formats.cpp
        )
        target_include_directories(doax2_mod_renderer_test PRIVATE
            "${CMAKE_SOURCE_DIR}/sdk/rexglue-sdk/include"
            "${CMAKE_SOURCE_DIR}/sdk/rexglue-sdk/thirdparty/vulkan-headers/include"
            "${CMAKE_SOURCE_DIR}/sdk/rexglue-sdk/thirdparty/xxHash"
            "${CMAKE_SOURCE_DIR}/sdk/rexglue-sdk/thirdparty/fmt/include"
            "${CMAKE_SOURCE_DIR}/sdk/rexglue-sdk/thirdparty/spdlog/include"
        )
        target_compile_definitions(doax2_mod_renderer_test PRIVATE XXH_INLINE_ALL)
        target_link_libraries(doax2_mod_renderer_test PRIVATE rex::runtime)
        doax2_stage_runtime(doax2_mod_renderer_test)
        add_test(NAME doax2_mod_renderer COMMAND doax2_mod_renderer_test)
        list(APPEND DOAX2_TEST_TARGETS doax2_mod_renderer_test)
    endif()
endif()

add_custom_target(doax2_tests DEPENDS ${DOAX2_TEST_TARGETS})
