@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 exit /b 1
cd /d "%~dp0"
set "SRC=..\native-overlay\src"
rem LMAP_RESEARCH: the research levels cursor_probe=3 and 4 (LISEZMOI-FR.md), left out of the published build
set "LEONIDA_FLAGS=/nologo /std:c++20 /utf-8 /EHsc /MT /O2 /W4 /wd4100 /wd4244 /wd4267 /wd4996 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /DLMAP_RESEARCH"
set "LEONIDA_LIBS=user32.lib gdi32.lib d3d11.lib dxgi.lib d2d1.lib dwrite.lib dcomp.lib windowscodecs.lib winmm.lib winhttp.lib shell32.lib ole32.lib oleaut32.lib runtimeobject.lib delayimp.lib /DELAYLOAD:api-ms-win-core-winrt-l1-1-0.dll /DELAYLOAD:api-ms-win-core-winrt-error-l1-1-0.dll /DELAYLOAD:api-ms-win-core-winrt-error-l1-1-1.dll /DELAYLOAD:api-ms-win-core-winrt-string-l1-1-0.dll /DELAYLOAD:OLEAUT32.dll /IGNORE:4199"
cl /MP %LEONIDA_FLAGS% /LD "%SRC%\dllmain.cpp" "%SRC%\vicehook_dyn.cpp" "%SRC%\native_map_cam.cpp" "%SRC%\minimap_cam.cpp" "%SRC%\family_cooldowns.cpp" "%SRC%\object_pool_scan.cpp" "%SRC%\config.cpp" "%SRC%\map_data.cpp" "%SRC%\game_sync.cpp" "%SRC%\ui_strings.cpp" "%SRC%\tile_manager.cpp" "%SRC%\input_controller.cpp" "%SRC%\ui_renderer.cpp" "%SRC%\menu_pages.cpp" "%SRC%\overlay_window.cpp" "%SRC%\update_check.cpp" "%SRC%\marker_edits.cpp" "%SRC%\survey_index.cpp" "%SRC%\photo_view.cpp" "%SRC%\survey_store.cpp" "%SRC%\stats_store.cpp" "%SRC%\achievements.cpp" "%SRC%\survey_recorder.cpp" "%SRC%\survey_desk.cpp" "%SRC%\game_capture.cpp" /link /OUT:LeonidaNativeMap.asi %LEONIDA_LIBS%
if errorlevel 1 exit /b 1
cl /MP %LEONIDA_FLAGS% "..\native-overlay\tests\test_verify.cpp" vicehook_dyn.obj native_map_cam.obj minimap_cam.obj family_cooldowns.obj object_pool_scan.obj config.obj map_data.obj game_sync.obj ui_strings.obj tile_manager.obj ui_renderer.obj menu_pages.obj input_controller.obj marker_edits.obj survey_index.obj photo_view.obj game_capture.obj survey_store.obj stats_store.obj /Fe:leonida_native_verify.exe /link /STACK:8388608 %LEONIDA_LIBS%
if errorlevel 1 exit /b 1
cl /MP %LEONIDA_FLAGS% "..\native-overlay\tests\test_no_graphics.cpp" vicehook_dyn.obj native_map_cam.obj minimap_cam.obj family_cooldowns.obj object_pool_scan.obj config.obj map_data.obj game_sync.obj ui_strings.obj tile_manager.obj ui_renderer.obj menu_pages.obj input_controller.obj overlay_window.obj achievements.obj update_check.obj marker_edits.obj survey_index.obj photo_view.obj survey_store.obj stats_store.obj survey_recorder.obj survey_desk.obj game_capture.obj /Fe:leonida_no_graphics_verify.exe /link %LEONIDA_LIBS%
if errorlevel 1 exit /b 1
cl /MP %LEONIDA_FLAGS% "..\native-overlay\tests\test_blips.cpp" /Fe:leonida_test_blips.exe
if errorlevel 1 exit /b 1
cl /MP %LEONIDA_FLAGS% "..\native-overlay\tests\test_map_pad.cpp" /Fe:leonida_test_map_pad.exe
if errorlevel 1 exit /b 1
cl %LEONIDA_FLAGS% "..\native-overlay\tests\test_stats.cpp" stats_store.obj achievements.obj vicehook_dyn.obj /Fe:leonida_test_stats.exe
if errorlevel 1 exit /b 1
cl %LEONIDA_FLAGS% "..\native-overlay\tests\test_surveys.cpp" vicehook_dyn.obj native_map_cam.obj minimap_cam.obj family_cooldowns.obj object_pool_scan.obj config.obj map_data.obj game_sync.obj ui_strings.obj tile_manager.obj ui_renderer.obj menu_pages.obj input_controller.obj survey_store.obj stats_store.obj survey_recorder.obj survey_desk.obj game_capture.obj marker_edits.obj survey_index.obj photo_view.obj /Fe:leonida_test_surveys.exe /link %LEONIDA_LIBS%
if errorlevel 1 exit /b 1
