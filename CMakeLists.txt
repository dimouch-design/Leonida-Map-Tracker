cmake_minimum_required(VERSION 3.20)
project(LeonidaInteractiveMap LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if (MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# ==============================================================================
# Edition 1: Native Game Map Direct Overlay (LeonidaNativeMap.asi)
# ==============================================================================
add_library(LeonidaNativeMap SHARED
    native-overlay/src/dllmain.cpp
    native-overlay/src/vicehook_dyn.cpp
    native-overlay/src/native_map_cam.cpp
    native-overlay/src/minimap_cam.cpp
    native-overlay/src/family_cooldowns.cpp
    native-overlay/src/object_pool_scan.cpp
    native-overlay/src/config.cpp
    native-overlay/src/map_data.cpp
    native-overlay/src/game_sync.cpp
    native-overlay/src/ui_strings.cpp
    native-overlay/src/tile_manager.cpp
    native-overlay/src/input_controller.cpp
    native-overlay/src/ui_renderer.cpp
    native-overlay/src/menu_pages.cpp
    native-overlay/src/overlay_window.cpp
    native-overlay/src/update_check.cpp
    native-overlay/src/marker_edits.cpp
    native-overlay/src/survey_index.cpp
    native-overlay/src/photo_view.cpp
    native-overlay/src/survey_store.cpp
    native-overlay/src/stats_store.cpp
    native-overlay/src/achievements.cpp
    native-overlay/src/survey_recorder.cpp
    native-overlay/src/survey_desk.cpp
    native-overlay/src/game_capture.cpp
)
set_target_properties(LeonidaNativeMap PROPERTIES
    PREFIX ""
    OUTPUT_NAME "LeonidaNativeMap"
    SUFFIX ".asi"
)
target_compile_definitions(LeonidaNativeMap PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS
)
if (MSVC)
    target_compile_options(LeonidaNativeMap PRIVATE
        /utf-8 /W4 /wd4100 /wd4244 /wd4267 /wd4996 /EHsc
        $<$<CONFIG:Release>:/O2 /GL /MT>
    )
    target_link_options(LeonidaNativeMap PRIVATE
        $<$<CONFIG:Release>:/LTCG /OPT:REF /OPT:ICF>
    )
endif()
# Only the surveys' pictures need them (game_capture.cpp): a system without them still loads the mod
if (MSVC)
    target_link_libraries(LeonidaNativeMap PRIVATE delayimp)
    target_link_options(LeonidaNativeMap PRIVATE /IGNORE:4199
        /DELAYLOAD:api-ms-win-core-winrt-l1-1-0.dll /DELAYLOAD:api-ms-win-core-winrt-error-l1-1-0.dll
        /DELAYLOAD:api-ms-win-core-winrt-error-l1-1-1.dll /DELAYLOAD:api-ms-win-core-winrt-string-l1-1-0.dll
        /DELAYLOAD:OLEAUT32.dll)
endif()
target_link_libraries(LeonidaNativeMap PRIVATE
    user32 gdi32 d3d11 dxgi d2d1 dwrite dcomp windowscodecs winmm winhttp shell32 ole32 oleaut32 runtimeobject
)

add_executable(leonida_native_verify
    native-overlay/tests/test_verify.cpp
    native-overlay/src/vicehook_dyn.cpp
    native-overlay/src/native_map_cam.cpp
    native-overlay/src/minimap_cam.cpp
    native-overlay/src/family_cooldowns.cpp
    native-overlay/src/object_pool_scan.cpp
    native-overlay/src/config.cpp
    native-overlay/src/map_data.cpp
    native-overlay/src/game_sync.cpp
    native-overlay/src/ui_strings.cpp
    native-overlay/src/tile_manager.cpp
    native-overlay/src/input_controller.cpp
    native-overlay/src/ui_renderer.cpp
    native-overlay/src/menu_pages.cpp
    native-overlay/src/marker_edits.cpp
    native-overlay/src/survey_index.cpp
    native-overlay/src/photo_view.cpp
    native-overlay/src/game_capture.cpp
    native-overlay/src/survey_store.cpp
    native-overlay/src/stats_store.cpp
)
target_compile_definitions(leonida_native_verify PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS
    LEONIDA_ASSETS_DIR="${CMAKE_SOURCE_DIR}/assets"
)
if (MSVC)
    target_compile_options(leonida_native_verify PRIVATE /utf-8 /W4 /wd4100 /wd4244 /wd4267 /wd4996 /EHsc)
    target_link_options(leonida_native_verify PRIVATE /STACK:8388608)  # its main holds every test
endif()
target_link_libraries(leonida_native_verify PRIVATE
    user32 gdi32 d3d11 dxgi d2d1 dwrite windowscodecs winmm shell32 ole32 oleaut32 runtimeobject
)

# Standalone tests with mock game and controller APIs.
if (WIN32)
    enable_testing()
    foreach(check IN ITEMS blips map_pad)
        add_executable(leonida_test_${check} native-overlay/tests/test_${check}.cpp)
        target_compile_definitions(leonida_test_${check} PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
        if (MSVC)
            target_compile_options(leonida_test_${check} PRIVATE /utf-8)
        endif()
        add_test(NAME ${check} COMMAND leonida_test_${check})
    endforeach()
    add_executable(leonida_test_stats native-overlay/tests/test_stats.cpp native-overlay/src/stats_store.cpp
        native-overlay/src/achievements.cpp native-overlay/src/vicehook_dyn.cpp)
    target_compile_definitions(leonida_test_stats PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
    if (MSVC)
        target_compile_options(leonida_test_stats PRIVATE /utf-8)
    endif()
    add_test(NAME stats COMMAND leonida_test_stats)
    if (MSVC)
        add_executable(leonida_test_surveys
            native-overlay/tests/test_surveys.cpp
            native-overlay/src/vicehook_dyn.cpp
            native-overlay/src/native_map_cam.cpp
            native-overlay/src/minimap_cam.cpp
            native-overlay/src/family_cooldowns.cpp
            native-overlay/src/object_pool_scan.cpp
            native-overlay/src/config.cpp
            native-overlay/src/map_data.cpp
            native-overlay/src/game_sync.cpp
            native-overlay/src/ui_strings.cpp
            native-overlay/src/tile_manager.cpp
            native-overlay/src/ui_renderer.cpp
            native-overlay/src/menu_pages.cpp
            native-overlay/src/input_controller.cpp
            native-overlay/src/survey_store.cpp
            native-overlay/src/stats_store.cpp
            native-overlay/src/survey_recorder.cpp
            native-overlay/src/survey_desk.cpp
            native-overlay/src/game_capture.cpp
            native-overlay/src/marker_edits.cpp
            native-overlay/src/survey_index.cpp
            native-overlay/src/photo_view.cpp
        )
        target_compile_definitions(leonida_test_surveys PRIVATE
            UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS
            LEONIDA_ASSETS_DIR="${CMAKE_SOURCE_DIR}/assets")
        target_compile_options(leonida_test_surveys PRIVATE /utf-8 /W4 /wd4100 /wd4244 /wd4267 /wd4996 /EHsc)
        target_link_libraries(leonida_test_surveys PRIVATE
            user32 gdi32 d3d11 dxgi d2d1 dwrite windowscodecs winmm shell32 ole32 oleaut32 runtimeobject)
        add_test(NAME surveys COMMAND leonida_test_surveys)

        add_executable(leonida_no_graphics_verify
            native-overlay/tests/test_no_graphics.cpp
            native-overlay/src/vicehook_dyn.cpp
            native-overlay/src/native_map_cam.cpp
            native-overlay/src/minimap_cam.cpp
            native-overlay/src/family_cooldowns.cpp
            native-overlay/src/object_pool_scan.cpp
            native-overlay/src/config.cpp
            native-overlay/src/map_data.cpp
            native-overlay/src/game_sync.cpp
            native-overlay/src/ui_strings.cpp
            native-overlay/src/tile_manager.cpp
            native-overlay/src/ui_renderer.cpp
            native-overlay/src/menu_pages.cpp
            native-overlay/src/input_controller.cpp
            native-overlay/src/overlay_window.cpp
            native-overlay/src/update_check.cpp
            native-overlay/src/marker_edits.cpp
            native-overlay/src/survey_index.cpp
            native-overlay/src/photo_view.cpp
            native-overlay/src/survey_store.cpp
            native-overlay/src/stats_store.cpp
            native-overlay/src/achievements.cpp
            native-overlay/src/survey_recorder.cpp
            native-overlay/src/survey_desk.cpp
            native-overlay/src/game_capture.cpp
        )
        target_compile_definitions(leonida_no_graphics_verify PRIVATE
            UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
        target_compile_options(leonida_no_graphics_verify PRIVATE /utf-8 /W4 /wd4100 /wd4244 /wd4267 /wd4996 /EHsc)
        target_link_libraries(leonida_no_graphics_verify PRIVATE delayimp
            user32 gdi32 d3d11 dxgi d2d1 dwrite dcomp windowscodecs winmm winhttp shell32 ole32 oleaut32 runtimeobject)
        target_link_options(leonida_no_graphics_verify PRIVATE /IGNORE:4199
            /DELAYLOAD:api-ms-win-core-winrt-l1-1-0.dll /DELAYLOAD:api-ms-win-core-winrt-error-l1-1-0.dll
            /DELAYLOAD:api-ms-win-core-winrt-error-l1-1-1.dll /DELAYLOAD:api-ms-win-core-winrt-string-l1-1-0.dll
            /DELAYLOAD:OLEAUT32.dll)
        add_test(NAME no_graphics COMMAND leonida_no_graphics_verify "${CMAKE_SOURCE_DIR}/assets")
    endif()
endif()
