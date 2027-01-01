// The part of ViceHook's exports the mod looks up (vicehook_dyn.cpp), done with PengVIn: the script
// runs as a PengVIn fiber, natives go through PengVIn's natives table, keys come from on_key.
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "pengvin.h"
#include "../../src/vicehook_dyn.h"  // the types the mod reads ViceHook's exports as

namespace {

using vh::KeyboardHandler;
using vh::VhPad;

// Its address is the module handle: GetProcAddress knows it by that
char g_viceHookTag;

void (*g_script)() = nullptr;
void (*g_unload)() = nullptr;
std::atomic<uint64_t> g_fiber{0};
std::atomic<bool> g_started{false};  // once: the script returns only when the mod stops
std::atomic<bool> g_inFiber{false};
// At shutdown: the calls are built in buffers of the script's alone, and the shutdown may come on another
// thread, so the game is no longer asked anything (the blips go with the process)
std::atomic<bool> g_noNatives{false};

std::mutex g_keyMtx;
std::vector<KeyboardHandler> g_keyHandlers;
std::atomic<bool> g_overlayGraphicsReady{false};
std::mutex g_notifyMtx;
std::deque<std::string> g_notifyQueue;

bool isAsciiText(const char* utf8) {
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(utf8); *p; ++p) {
        if (*p >= 0x80 || (*p < 0x20 && *p != '\n' && *p != '\r' && *p != '\t')) return false;
    }
    return true;
}

// Native call being built: script thread only
uint64_t g_nativeHash = 0;
uint64_t g_nativeArgs[32] = {};
size_t g_nativeArgc = 0;
uint64_t g_nativeResults[16] = {};

// pengvin_mod_entry refuses a host without fibers (ABI 1.2)
bool hasFibers(const pengvin_host_api_t* h) { return h && h->fibers.spawn; }

void fiberMain(uintptr_t) {
    g_inFiber.store(true);
    if (g_script) g_script();
    g_inFiber.store(false);
    g_fiber.store(0);
}

void scriptRegister(HMODULE, void (*fn)()) { g_script = fn; }
void scriptUnregister(HMODULE) {
    const auto* h = lmap_pv::host();
    const uint64_t fiber = g_fiber.exchange(0);
    if (fiber && hasFibers(h) && h->fibers.cancel) h->fibers.cancel(h->fibers.ctx, fiber);
}

void scriptWait(DWORD ms) {
    const auto* h = lmap_pv::host();
    if (g_inFiber.load() && hasFibers(h) && h->fibers.wait && h->fibers.wait(h->fibers.ctx, static_cast<double>(ms))) return;
    Sleep(ms ? ms : 1);
}

void unloadHandlerRegister(HMODULE, void (*fn)()) { g_unload = fn; }

void nativeInit(uint64_t hash) {
    g_nativeHash = hash;
    g_nativeArgc = 0;
}

void nativePush64(uint64_t cell) {
    if (g_nativeArgc < 32) g_nativeArgs[g_nativeArgc++] = cell;
}

uint64_t* nativeCall() {
    std::memset(g_nativeResults, 0, sizeof(g_nativeResults));
    const auto* h = lmap_pv::host();
    if (g_noNatives.load()) return g_nativeResults;
    if (h && h->natives.invoke && g_nativeHash) h->natives.invoke(g_nativeHash, g_nativeArgs, g_nativeArgc, g_nativeResults, 16);
    return g_nativeResults;
}

BOOL nativeExists(uint64_t hash) {
    const auto* h = lmap_pv::host();
    return h && h->natives.exists && h->natives.exists(hash) ? TRUE : FALSE;
}

void keyboardHandlerRegister(KeyboardHandler fn) {
    std::lock_guard<std::mutex> lk(g_keyMtx);
    g_keyHandlers.push_back(fn);
}

void keyboardHandlerUnregister(KeyboardHandler fn) {
    std::lock_guard<std::mutex> lk(g_keyMtx);
    std::erase(g_keyHandlers, fn);
}

void blockGameInput(uint32_t what) {
    const auto* h = lmap_pv::host();
    if (!h || !h->input.block_title) return;
    // 暂停地图打开菜单且未输入文本时，不屏蔽游戏键盘输入。
    if (!lmap_pv::shouldBlockTitleInput()) return;
    uint32_t mask = 0;
    if (what & vh::BLOCK_KEYBOARD) mask |= PENGVIN_BLOCK_KEYBOARD;
    if (what & vh::BLOCK_PAD_NAV) mask |= PENGVIN_BLOCK_PAD_NAV;
    if (mask) h->input.block_title(h->input.ctx, mask);
}

// XInput's layout, from PengVIn's (GameInput's) buttons
BOOL getPadState(VhPad* out) {
    const auto* h = lmap_pv::host();
    pengvin_pad_t pad{};
    if (!out || !h || !h->input.pad_state || !h->input.pad_state(0, &pad)) return FALSE;
    static const struct {
        uint32_t from;
        WORD to;
    } kButtons[] = {
        {PENGVIN_PAD_DPAD_UP, 0x0001}, {PENGVIN_PAD_DPAD_DOWN, 0x0002}, {PENGVIN_PAD_DPAD_LEFT, 0x0004},
        {PENGVIN_PAD_DPAD_RIGHT, 0x0008}, {PENGVIN_PAD_MENU, 0x0010}, {PENGVIN_PAD_VIEW, 0x0020},
        {PENGVIN_PAD_LEFT_THUMB, 0x0040}, {PENGVIN_PAD_RIGHT_THUMB, 0x0080}, {PENGVIN_PAD_LEFT_SHOULDER, 0x0100},
        {PENGVIN_PAD_RIGHT_SHOULDER, 0x0200}, {PENGVIN_PAD_A, 0x1000}, {PENGVIN_PAD_B, 0x2000},
        {PENGVIN_PAD_X, 0x4000}, {PENGVIN_PAD_Y, 0x8000},
    };
    *out = VhPad{};
    for (const auto& b : kButtons) {
        if (pad.buttons & b.from) out->buttons |= b.to;
    }
    const auto trigger = [](float v) { return static_cast<BYTE>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
    const auto stick = [](float v) { return static_cast<SHORT>(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767.0f)); };
    out->leftTrigger = trigger(pad.left_trigger);
    out->rightTrigger = trigger(pad.right_trigger);
    out->thumbLX = stick(pad.left_x);
    out->thumbLY = stick(pad.left_y);
    out->thumbRX = stick(pad.right_x);
    out->thumbRY = stick(pad.right_y);
    return TRUE;
}

BOOL gameInView() {
    const auto* h = lmap_pv::host();
    return !h || !h->input.window_focused || h->input.window_focused() ? TRUE : FALSE;
}

void showNotification(const char* utf8) {
    if (!utf8 || !*utf8) return;
    lmap_pv::log(PENGVIN_LOG_INFO, std::string("Notice: ") + utf8);
    // 模组覆盖层已就绪时交由 FreeType 中文字体 Toast 渲染，避免 PengVIn 宿主拉丁字体将非 ASCII 渲染为问号。
    if (g_overlayGraphicsReady.load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> lk(g_notifyMtx);
        if (g_notifyQueue.size() >= 8) g_notifyQueue.pop_front();
        g_notifyQueue.emplace_back(utf8);
        return;
    }
    if (isAsciiText(utf8)) lmap_pv::toast(utf8, 4000);
}

void logLine(const char* utf8) {
    if (utf8) lmap_pv::log(PENGVIN_LOG_INFO, utf8);
}

// ViceHook's version as the mod knows it (0.10.0 has unloadHandlerRegister): MAJOR << 16 | MINOR << 8 | PATCH
uint32_t getHookVersion() { return 0x000A00; }

uint32_t getGameVersion() {
    const auto* h = lmap_pv::host();
    return h ? h->title_timestamp : 0;
}

void* getGameBase() {
    const auto* h = lmap_pv::host();
    return h ? reinterpret_cast<void*>(h->title_base) : nullptr;
}

// `fn` must have the type the mod reads it as (vh::Api's member): F is deduced from both
template <typename F>
FARPROC proc(F vh::Api::*, F fn) {
    return reinterpret_cast<FARPROC>(fn);
}
#define VH_PROC(name) {#name, proc(&vh::Api::name, name)}

}  // namespace

namespace lmap_pv {

HMODULE viceHookModule() { return reinterpret_cast<HMODULE>(&g_viceHookTag); }

FARPROC viceHookProc(const char* name) {
    static const struct {
        const char* name;
        FARPROC fn;
    } kProcs[] = {
        VH_PROC(scriptRegister),
        VH_PROC(scriptUnregister),
        VH_PROC(scriptWait),
        VH_PROC(unloadHandlerRegister),
        VH_PROC(nativeInit),
        VH_PROC(nativePush64),
        VH_PROC(nativeCall),
        VH_PROC(nativeExists),
        VH_PROC(keyboardHandlerRegister),
        VH_PROC(keyboardHandlerUnregister),
        VH_PROC(blockGameInput),
        VH_PROC(getPadState),
        VH_PROC(gameInView),
        VH_PROC(showNotification),
        VH_PROC(logLine),
        VH_PROC(getHookVersion),
        VH_PROC(getGameVersion),
        VH_PROC(getGameBase),
    };
    for (const auto& p : kProcs) {
        if (std::strcmp(p.name, name) == 0) return p.fn;
    }
    return nullptr;
}

void viceHookKey(uint8_t vk, bool down, uint16_t repeats, uint8_t modifiers) {
    std::vector<KeyboardHandler> handlers;
    {
        std::lock_guard<std::mutex> lk(g_keyMtx);
        handlers = g_keyHandlers;
    }
    const BOOL alt = (modifiers & PENGVIN_MOD_ALT) ? TRUE : FALSE;
    const BOOL wasDown = (!down || repeats > 0) ? TRUE : FALSE;
    for (KeyboardHandler fn : handlers) {
        fn(vk, static_cast<WORD>(repeats ? repeats : 1), static_cast<BYTE>(vk), FALSE, alt, wasDown, down ? FALSE : TRUE);
    }
}

void startScript() {
    const auto* h = lmap_pv::host();
    if (!g_script || !hasFibers(h) || g_started.exchange(true)) return;
    const uint64_t fiber = h->fibers.spawn(h->fibers.ctx, fiberMain, 0);
    if (fiber) g_fiber.store(fiber);
    else g_started.store(false);  // tried again at the next tick
}

void runUnloadHandler() {
    g_noNatives.store(true);
    if (auto fn = std::exchange(g_unload, nullptr)) fn();
}

void setOverlayGraphicsReady(bool ready) {
    g_overlayGraphicsReady.store(ready, std::memory_order_release);
    if (!ready) {
        std::lock_guard<std::mutex> lk(g_notifyMtx);
        g_notifyQueue.clear();
    }
}

bool overlayGraphicsReady() {
    return g_overlayGraphicsReady.load(std::memory_order_acquire);
}

bool takeOverlayNotification(std::string& out) {
    std::lock_guard<std::mutex> lk(g_notifyMtx);
    if (g_notifyQueue.empty()) return false;
    out = std::move(g_notifyQueue.front());
    g_notifyQueue.pop_front();
    return true;
}

}  // namespace lmap_pv
