// What the files of this folder share: PengVIn's host, text conversions, the overlay window's frames.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

#include <windows.h>

#include "pengvin_mod.h"

namespace lmap_d2d {
struct Frame;
}

namespace lmap_pv {

// PengVIn's interface, set once by pengvin_mod_entry; null in the tests, where every call falls back to nothing
const pengvin_host_api_t* host();
void setHost(const pengvin_host_api_t* api);

void log(pengvin_log_level_t level, const std::string& text);
void toast(const std::string& text, uint32_t ms);
inline pengvin_utf8_t utf8(const std::string& s) {
    return {reinterpret_cast<const uint8_t*>(s.data()), s.size()};
}

// wchar_t holds UTF-32 on Linux; a malformed sequence becomes U+FFFD (and clears `*valid`)
std::wstring widen(const char* s, size_t len, bool* valid = nullptr);
inline std::wstring widen(const std::string& s) { return widen(s.data(), s.size()); }
std::string narrow(const wchar_t* s, size_t len);
inline std::string narrow(const std::wstring& s) { return narrow(s.data(), s.size()); }

// The .asi's path as GetModuleFileNameW gives it: the mod's folder is beside it
void setModulePath(const std::filesystem::path& path);

// Starts a program found on PATH (xdg-open, curl); its output read to the end when `output` is given.
// False when PengVIn has no helper for it or refused it.
bool runProgram(const char* const* argv, bool network, std::string* output);

// ViceHook as the mod sees it (vicehook.cpp): GetModuleHandleW(L"ViceHook.dll") and GetProcAddress on it
HMODULE viceHookModule();
FARPROC viceHookProc(const char* name);
// The keyboard handler the mod registered, called for keys that go to the game
void viceHookKey(uint8_t vk, bool down, uint16_t repeats, uint8_t modifiers);
// The registered script, run as a fiber on the script thread from the first tick on; the unload handler
void startScript();
void runUnloadHandler();

// Window side (window.cpp): what PengVIn's input callbacks give, turned into the messages of the overlay window
bool onKey(uint8_t vk, bool down, uint16_t repeats, uint8_t modifiers);
bool onMouse(uint8_t buttons, int32_t dx, int32_t dy, int32_t wheel);
void onTick();  // script thread, every frame
bool overlayShown();
void setOutputSize(int w, int h);
void releaseWindowFocus();
// Output size in pixels, as the last overlay frame gave it (or the host's output size before that)
void outputSize(int& w, int& h);

// The swap chain's frame latency object (win32.cpp): a new handle to it, signalled at each overlay frame
void* frameLatencyEvent();
void signalFrame();

// Frames (frame.cpp): the last one presented is drawn on every overlay frame while the window is shown
void present(std::shared_ptr<const lmap_d2d::Frame> frame);
// The frame replaced last, when nobody holds it any more, for the recorder to fill again (nullptr when none)
std::shared_ptr<lmap_d2d::Frame> takeSpareFrame();
void drawOverlay(const pengvin_overlay_t* surface);
void dropFrames();

}  // namespace lmap_pv
