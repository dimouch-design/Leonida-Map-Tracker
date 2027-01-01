// user32 and gdi32 for the overlay window: one window over the game, the size of PengVIn's picture, whose
// messages come from PengVIn's input callbacks. "Foreground" is PengVIn's exclusive input focus: while the
// menu holds it, keys and the mouse go to the window and not to the game, and PengVIn's cursor is shown.
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <utility>

#include "pengvin.h"

namespace {

struct Window {
    std::wstring className;
    WNDPROC proc = nullptr;
    LONG_PTR userData = 0;
    LONG_PTR exStyle = 0;
    RECT rect{};
    bool visible = false;
};

std::mutex g_mtx;  // everything below
std::map<HWND, Window> g_windows;
std::map<std::wstring, WNDCLASSEXW> g_classes;
std::deque<MSG> g_queue;  // for the overlay thread
uintptr_t g_nextHwnd = 0x1000;
HWND g_overlay = nullptr;
std::atomic<bool> g_foreground{false};  // the overlay window holds PengVIn's input focus
std::atomic<bool> g_shown{false};
std::atomic<int> g_outW{0}, g_outH{0};
std::atomic<uint8_t> g_buttons{0};
std::atomic<uint8_t> g_ownedButtons{0};
std::atomic<bool> g_ownedKeys[256]{};
std::mutex g_inputStateMtx;
lmap_pv::MenuInputState g_menuInput{};
POINT g_lastPointer{-1, -1};

// The game's window, as the mod looks for it: class sgaWindowClass, the size of the picture
const HWND kGameHwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(0x0A11));

bool pointer(POINT& pt) {
    const auto* h = lmap_pv::host();
    float x = 0.0f, y = 0.0f;
    if (!h || !h->input.pointer_pos || !h->input.pointer_pos(&x, &y)) return false;
    pt.x = static_cast<LONG>(std::lround(x));
    pt.y = static_cast<LONG>(std::lround(y));
    return true;
}

LPARAM pointLParam(POINT pt) {
    return static_cast<LPARAM>((static_cast<uint32_t>(static_cast<uint16_t>(pt.y)) << 16) |
                               static_cast<uint16_t>(pt.x));
}

void post(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    MSG m{};
    m.hwnd = hwnd;
    m.message = msg;
    m.wParam = wParam;
    m.lParam = lParam;
    m.time = static_cast<DWORD>(GetTickCount64());
    std::lock_guard<std::mutex> lk(g_mtx);
    g_queue.push_back(m);
}

WNDPROC procOf(HWND hwnd) {
    std::lock_guard<std::mutex> lk(g_mtx);
    auto it = g_windows.find(hwnd);
    return it != g_windows.end() ? it->second.proc : nullptr;
}

LRESULT send(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    WNDPROC proc = procOf(hwnd);
    return proc ? proc(hwnd, msg, wParam, lParam) : 0;
}

lmap_pv::MenuInputState readMenuInput() {
    std::lock_guard<std::mutex> lk(g_inputStateMtx);
    return g_menuInput;
}

void syncWantText(const lmap_pv::MenuInputState& st, bool fg) {
    const auto* h = lmap_pv::host();
    if (h && h->size >= offsetof(pengvin_host_api_t, natives_ext) && h->input_ext.set_want_text) {
        // Collect typed text only when not passing keys through to the map, or while text input is active,
        // so map WASD navigation does not accumulate in the search box.
        const bool want = fg && (!st.passthroughMap || st.textInputActive);
        h->input_ext.set_want_text(h->input_ext.ctx, want);
    }
}

void setFocus(bool on) {
    if (g_foreground.exchange(on) == on) return;
    const auto* h = lmap_pv::host();
    if (!h) return;
    if (h->input.focus) h->input.focus(h->input.ctx, on);
    if (h->input.set_cursor_visible) h->input.set_cursor_visible(h->input.ctx, on);
    syncWantText(readMenuInput(), on);
    if (!on) {
        g_buttons.store(0);
        g_ownedButtons.store(0);
        for (auto& k : g_ownedKeys) k.store(false);
    }
}

bool pointOverPanels(const lmap_pv::MenuInputState& st, POINT pt) {
    if (st.draggingPanel) return true;
    const float x = static_cast<float>(pt.x);
    const float y = static_cast<float>(pt.y);
    for (const auto& r : st.panels) {
        if (r.contains(x, y)) return true;
    }
    return false;
}

bool isMapMenuModKey(const lmap_pv::MenuInputState& st, uint8_t vk, uint8_t modifiers) {
    if (vk == 'F' && (modifiers & PENGVIN_MOD_CTRL) != 0) return true;
    for (uint8_t i = 0; i < st.modKeyCount; ++i) {
        if (st.modKeys[i] == vk) return true;
    }
    return false;
}

void postWheel(HWND overlay, int32_t wheel, POINT pt) {
    const WPARAM delta = static_cast<uint16_t>(static_cast<int16_t>(std::clamp(wheel * WHEEL_DELTA, -32768, 32767)));
    post(overlay, WM_MOUSEWHEEL, delta << 16, pointLParam(pt));
}

bool handlePassthroughMouse(HWND overlay, const lmap_pv::MenuInputState& st, POINT pt, uint8_t buttons,
                            uint8_t before, int32_t wheel) {
    // Menu open over the pause map: consume clicks, drags, and wheel only over mod panels;
    // pass mouse input over the map area through to the game.
    const bool over = pointOverPanels(st, pt);
    const uint8_t pressed = static_cast<uint8_t>(buttons & ~before);
    uint8_t owned = g_ownedButtons.load();
    const uint8_t ownedReleased = static_cast<uint8_t>((before & ~buttons) & owned);
    bool consume = false;

    if (pressed && over) {
        owned |= pressed;
        consume = true;
        if (pressed & 1) post(overlay, WM_LBUTTONDOWN, buttons & 1, pointLParam(pt));
    }
    if (ownedReleased) {
        owned &= static_cast<uint8_t>(~ownedReleased);
        consume = true;
        if (ownedReleased & 1) post(overlay, WM_LBUTTONUP, buttons & 1, pointLParam(pt));
    }
    g_ownedButtons.store(owned);
    if ((buttons & owned) != 0) consume = true;
    if (wheel != 0 && over) {
        postWheel(overlay, wheel, pt);
        consume = true;
    }
    return consume;
}

// What the window gets while it has the focus, besides what the callbacks post: typed text, mouse moves
void pump() {
    const HWND overlay = g_overlay;
    if (!overlay || !g_foreground.load()) {
        g_lastPointer = {-1, -1};
        return;
    }
    const auto* h = lmap_pv::host();
    if (h && h->size >= offsetof(pengvin_host_api_t, natives_ext) && h->input_ext.drain_typed) {
        uint32_t typed[32];
        size_t n;
        while ((n = h->input_ext.drain_typed(h->input_ext.ctx, typed, 32)) > 0) {
            for (size_t i = 0; i < n; ++i) post(overlay, WM_CHAR, static_cast<WPARAM>(typed[i]), 1);
            if (n < 32) break;
        }
    }
    POINT pt{};
    if (pointer(pt) && (pt.x != g_lastPointer.x || pt.y != g_lastPointer.y)) {
        g_lastPointer = pt;
        post(overlay, WM_MOUSEMOVE, (g_buttons.load() & 1) ? 0x0001 : 0, pointLParam(pt));
    }
}

}  // namespace

namespace lmap_pv {

void setMenuInputState(const MenuInputState& state) {
    {
        std::lock_guard<std::mutex> lk(g_inputStateMtx);
        g_menuInput = state;
    }
    if (g_foreground.load()) syncWantText(state, true);
}

bool shouldBlockTitleInput() {
    if (!g_foreground.load()) return true;
    const MenuInputState st = readMenuInput();
    return !st.passthroughMap || st.textInputActive;
}

bool onKey(uint8_t vk, bool down, uint16_t repeats, uint8_t modifiers) {
    const HWND overlay = g_overlay;
    if (overlay && g_foreground.load()) {
        const MenuInputState st = readMenuInput();
        if (st.passthroughMap && !st.textInputActive) {
            // Menu open over the pause map without active text input: keep only mod shortcuts
            // and let other keys pass through to the game's map.
            if (!down) {
                if (!g_ownedKeys[vk].exchange(false)) return false;
                const LPARAM lParam = 1 | (LPARAM{1} << 30) | (LPARAM{1} << 31);
                post(overlay, WM_KEYUP, vk, lParam);
                return true;
            }
            if (!isMapMenuModKey(st, vk, modifiers)) return false;
            g_ownedKeys[vk].store(true);
            LPARAM lParam = 1;
            if (repeats > 0) lParam |= LPARAM{1} << 30;
            post(overlay, WM_KEYDOWN, vk, lParam);
            return true;
        }
        g_ownedKeys[vk].store(down);
        LPARAM lParam = 1;
        if (down && repeats > 0) lParam |= LPARAM{1} << 30;
        if (!down) lParam |= (LPARAM{1} << 30) | (LPARAM{1} << 31);
        post(overlay, down ? WM_KEYDOWN : WM_KEYUP, vk, lParam);
        return true;
    }
    viceHookKey(vk, down, repeats, modifiers);
    return false;
}

bool onMouse(uint8_t buttons, int32_t, int32_t, int32_t wheel) {
    const uint8_t before = g_buttons.exchange(buttons);
    const HWND overlay = g_overlay;
    if (!overlay || !g_foreground.load()) return false;
    POINT pt{};
    pointer(pt);
    const MenuInputState st = readMenuInput();
    if (st.passthroughMap) return handlePassthroughMouse(overlay, st, pt, buttons, before, wheel);
    if ((buttons ^ before) & 1) post(overlay, (buttons & 1) ? WM_LBUTTONDOWN : WM_LBUTTONUP, buttons & 1, pointLParam(pt));
    if (wheel != 0) postWheel(overlay, wheel, pt);
    return true;
}

void onTick() {
    const auto* h = lmap_pv::host();
    // PengVIn's blocks last one frame: renewed while the menu holds the focus
    if (h && h->input.block_title && g_foreground.load()) {
        const MenuInputState st = readMenuInput();
        if (!st.passthroughMap) {
            h->input.block_title(h->input.ctx, PENGVIN_BLOCK_KEYBOARD | PENGVIN_BLOCK_MOUSE | PENGVIN_BLOCK_PAD_NAV);
        } else if (st.textInputActive) {
            // While typing, rebinding, or editing notes on the pause map, block keyboard and pad
            // navigation so input does not trigger map shortcuts.
            h->input.block_title(h->input.ctx, PENGVIN_BLOCK_KEYBOARD | PENGVIN_BLOCK_PAD_NAV);
        }
    }
}

bool overlayShown() { return g_shown.load(); }

void outputSize(int& w, int& h) {
    w = g_outW.load();
    h = g_outH.load();
    if (w > 0 && h > 0) return;
    const auto* api = lmap_pv::host();
    uint32_t ow = 0, oh = 0;
    if (api && api->memory_ext.output_size) api->memory_ext.output_size(api->memory_ext.ctx, &ow, &oh);
    w = ow > 0 ? static_cast<int>(ow) : 1920;
    h = oh > 0 ? static_cast<int>(oh) : 1080;
}

void setOutputSize(int w, int h) {
    g_outW.store(w);
    g_outH.store(h);
}

void releaseWindowFocus() { setFocus(false); }

}  // namespace lmap_pv

// ---------------------------------------------------------------- windows

ATOM RegisterClassExW(const WNDCLASSEXW* wc) {
    if (!wc || !wc->lpszClassName) return 0;
    std::lock_guard<std::mutex> lk(g_mtx);
    if (!g_classes.emplace(wc->lpszClassName, *wc).second) {
        SetLastError(ERROR_CLASS_ALREADY_EXISTS);
        return 0;
    }
    return static_cast<ATOM>(g_classes.size());
}

BOOL UnregisterClassW(LPCWSTR name, HINSTANCE) {
    std::lock_guard<std::mutex> lk(g_mtx);
    return name && g_classes.erase(name) ? TRUE : FALSE;
}

HWND CreateWindowExW(DWORD exStyle, LPCWSTR className, LPCWSTR title, DWORD style, int x, int y, int w, int h,
                     HWND, HMENU, HINSTANCE instance, LPVOID param) {
    HWND hwnd;
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        auto cls = className ? g_classes.find(className) : g_classes.end();
        if (cls == g_classes.end()) {
            SetLastError(1407);  // ERROR_CANNOT_FIND_WND_CLASS
            return nullptr;
        }
        hwnd = reinterpret_cast<HWND>(g_nextHwnd);
        g_nextHwnd += 0x10;
        Window win;
        win.className = className;
        win.proc = cls->second.lpfnWndProc;
        win.exStyle = static_cast<LONG_PTR>(exStyle);
        win.rect = {x, y, x + w, y + h};
        g_windows.emplace(hwnd, std::move(win));
        g_overlay = hwnd;
    }
    CREATESTRUCTW cs{};
    cs.lpCreateParams = param;
    cs.hInstance = instance;
    cs.cx = w;
    cs.cy = h;
    cs.x = x;
    cs.y = y;
    cs.style = static_cast<LONG>(style);
    cs.lpszName = title;
    cs.lpszClass = className;
    cs.dwExStyle = exStyle;
    send(hwnd, WM_NCCREATE, 0, reinterpret_cast<LPARAM>(&cs));
    send(hwnd, WM_CREATE, 0, reinterpret_cast<LPARAM>(&cs));
    return hwnd;
}

BOOL DestroyWindow(HWND hwnd) {
    if (!procOf(hwnd)) return FALSE;
    if (hwnd == g_overlay) {
        setFocus(false);
        g_shown.store(false);
        lmap_pv::dropFrames();
    }
    send(hwnd, WM_DESTROY, 0, 0);
    std::lock_guard<std::mutex> lk(g_mtx);
    g_windows.erase(hwnd);
    if (hwnd == g_overlay) g_overlay = nullptr;
    std::erase_if(g_queue, [hwnd](const MSG& m) { return m.hwnd == hwnd && m.message != WM_QUIT; });
    return TRUE;
}

LRESULT DefWindowProcW(HWND, UINT msg, WPARAM, LPARAM) { return msg == WM_NCCREATE ? TRUE : 0; }

LONG_PTR SetWindowLongPtrW(HWND hwnd, int index, LONG_PTR value) {
    std::lock_guard<std::mutex> lk(g_mtx);
    auto it = g_windows.find(hwnd);
    if (it == g_windows.end()) return 0;
    LONG_PTR& slot = index == GWLP_USERDATA ? it->second.userData : it->second.exStyle;
    return std::exchange(slot, value);
}

LONG_PTR GetWindowLongPtrW(HWND hwnd, int index) {
    std::lock_guard<std::mutex> lk(g_mtx);
    auto it = g_windows.find(hwnd);
    if (it == g_windows.end()) return 0;
    return index == GWLP_USERDATA ? it->second.userData : it->second.exStyle;
}

BOOL SetLayeredWindowAttributes(HWND, DWORD, BYTE, DWORD) { return TRUE; }

BOOL ShowWindow(HWND hwnd, int cmd) {
    std::lock_guard<std::mutex> lk(g_mtx);
    auto it = g_windows.find(hwnd);
    if (it == g_windows.end()) return FALSE;
    const bool was = it->second.visible;
    it->second.visible = cmd != SW_HIDE;
    if (hwnd == g_overlay) g_shown.store(it->second.visible);
    return was ? TRUE : FALSE;
}

BOOL SetWindowPos(HWND hwnd, HWND, int x, int y, int w, int h, UINT flags) {
    std::lock_guard<std::mutex> lk(g_mtx);
    auto it = g_windows.find(hwnd);
    if (it == g_windows.end()) return FALSE;
    RECT& r = it->second.rect;
    if (!(flags & SWP_NOMOVE)) {
        const LONG width = r.right - r.left, height = r.bottom - r.top;
        r = {x, y, x + width, y + height};
    }
    if (!(flags & SWP_NOSIZE)) {
        r.right = r.left + w;
        r.bottom = r.top + h;
    }
    return TRUE;
}

BOOL IsWindow(HWND hwnd) {
    if (hwnd == kGameHwnd) return TRUE;
    std::lock_guard<std::mutex> lk(g_mtx);
    return g_windows.count(hwnd) ? TRUE : FALSE;
}

BOOL IsWindowVisible(HWND hwnd) {
    if (hwnd == kGameHwnd) return TRUE;
    std::lock_guard<std::mutex> lk(g_mtx);
    auto it = g_windows.find(hwnd);
    return it != g_windows.end() && it->second.visible ? TRUE : FALSE;
}

BOOL IsIconic(HWND) { return FALSE; }

BOOL EnumWindows(WNDENUMPROC proc, LPARAM param) {
    if (!proc(kGameHwnd, param)) return TRUE;
    HWND overlay;
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        overlay = g_overlay;
    }
    if (overlay) proc(overlay, param);
    return TRUE;
}

// Only this copy of the mod runs in PengVIn: no other window of the class to find
HWND FindWindowExW(HWND, HWND after, LPCWSTR className, LPCWSTR) {
    std::lock_guard<std::mutex> lk(g_mtx);
    if (after || !g_overlay || !className) return nullptr;
    auto it = g_windows.find(g_overlay);
    return it != g_windows.end() && it->second.className == className ? g_overlay : nullptr;
}

DWORD GetWindowThreadProcessId(HWND hwnd, DWORD* pid) {
    if (pid) *pid = hwnd ? GetCurrentProcessId() : 0;
    return hwnd ? GetCurrentThreadId() : 0;
}

int GetClassNameW(HWND hwnd, LPWSTR out, int size) {
    std::wstring name;
    if (hwnd == kGameHwnd) {
        name = L"sgaWindowClass";
    } else {
        std::lock_guard<std::mutex> lk(g_mtx);
        auto it = g_windows.find(hwnd);
        if (it == g_windows.end()) return 0;
        name = it->second.className;
    }
    if (!out || size <= 0) return 0;
    const size_t n = std::min(name.size(), static_cast<size_t>(size - 1));
    std::wmemcpy(out, name.c_str(), n);
    out[n] = 0;
    return static_cast<int>(n);
}

BOOL GetClientRect(HWND hwnd, RECT* out) {
    if (!out) return FALSE;
    if (hwnd == kGameHwnd) {
        int w, h;
        lmap_pv::outputSize(w, h);
        *out = {0, 0, w, h};
        return TRUE;
    }
    std::lock_guard<std::mutex> lk(g_mtx);
    auto it = g_windows.find(hwnd);
    if (it == g_windows.end()) return FALSE;
    *out = {0, 0, it->second.rect.right - it->second.rect.left, it->second.rect.bottom - it->second.rect.top};
    return TRUE;
}

BOOL GetWindowRect(HWND hwnd, RECT* out) {
    if (!out) return FALSE;
    if (hwnd == kGameHwnd) return GetClientRect(hwnd, out);
    std::lock_guard<std::mutex> lk(g_mtx);
    auto it = g_windows.find(hwnd);
    if (it == g_windows.end()) return FALSE;
    *out = it->second.rect;
    return TRUE;
}

// The game's window and the overlay both start at the corner of PengVIn's picture
BOOL ClientToScreen(HWND, POINT*) { return TRUE; }
BOOL ScreenToClient(HWND, POINT*) { return TRUE; }

// As Windows' scaling would be on a screen of that height: 96 at 1080 rows, 192 at 2160
UINT GetDpiForWindow(HWND) {
    int w, h;
    lmap_pv::outputSize(w, h);
    return static_cast<UINT>(std::clamp(static_cast<int>(std::lround(96.0 * h / 1080.0)), 96, 384));
}

DPI_AWARENESS_CONTEXT SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT context) { return context; }

HWND GetForegroundWindow() {
    if (g_foreground.load() && g_overlay) return g_overlay;
    const auto* h = lmap_pv::host();
    return !h || !h->input.window_focused || h->input.window_focused() ? kGameHwnd : nullptr;
}

BOOL SetForegroundWindow(HWND hwnd) {
    setFocus(hwnd && hwnd == g_overlay);
    return TRUE;
}

HWND SetFocus(HWND hwnd) { return hwnd; }
HWND SetCapture(HWND hwnd) { return hwnd; }
BOOL ReleaseCapture() { return TRUE; }

BOOL PostMessageW(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    post(hwnd, msg, wParam, lParam);
    return TRUE;
}

void PostQuitMessage(int code) { post(nullptr, WM_QUIT, static_cast<WPARAM>(code), 0); }

BOOL PeekMessageW(MSG* msg, HWND, UINT, UINT, UINT remove) {
    pump();
    std::lock_guard<std::mutex> lk(g_mtx);
    if (g_queue.empty()) return FALSE;
    *msg = g_queue.front();
    if (remove & PM_REMOVE) g_queue.pop_front();
    return TRUE;
}

BOOL TranslateMessage(const MSG*) { return TRUE; }

LRESULT DispatchMessageW(const MSG* msg) {
    if (!msg || !msg->hwnd) return 0;
    return send(msg->hwnd, msg->message, msg->wParam, msg->lParam);
}

// ---------------------------------------------------------------- cursor and keys

HCURSOR LoadCursorW(HINSTANCE, LPCWSTR) { return reinterpret_cast<HCURSOR>(static_cast<uintptr_t>(1)); }
HCURSOR SetCursor(HCURSOR cursor) { return cursor; }

BOOL GetCursorPos(POINT* pt) { return pt && pointer(*pt) ? TRUE : FALSE; }

// PengVIn shows its cursor only for the menu: on the map the game's own cursor is the one to follow
BOOL GetCursorInfo(CURSORINFO* info) {
    if (!info) return FALSE;
    const bool shown = g_foreground.load();
    info->flags = shown ? CURSOR_SHOWING : 0;
    info->hCursor = shown ? LoadCursorW(nullptr, IDC_ARROW) : nullptr;
    pointer(info->ptScreenPos);
    return TRUE;
}

BOOL GetClipCursor(RECT* rect) {
    if (!rect) return FALSE;
    int w, h;
    lmap_pv::outputSize(w, h);
    *rect = {0, 0, w, h};
    return TRUE;
}

SHORT GetAsyncKeyState(int vk) {
    bool down = false;
    if (vk == VK_LBUTTON) down = (g_buttons.load() & 1) != 0;
    else if (vk == VK_RBUTTON) down = (g_buttons.load() & 2) != 0;
    else if (vk == VK_MBUTTON) down = (g_buttons.load() & 4) != 0;
    else if (const auto* h = lmap_pv::host(); h && h->input.is_key_down && vk > 0 && vk < 256) down = h->input.is_key_down(static_cast<uint8_t>(vk));
    return down ? static_cast<SHORT>(0x8000) : 0;
}
SHORT GetKeyState(int vk) { return GetAsyncKeyState(vk); }

// The scan code is the virtual key itself: GetKeyNameTextW turns it back into a name
UINT MapVirtualKeyW(UINT code, UINT) { return code & 0xFF; }

int GetKeyNameTextW(LONG lParam, LPWSTR out, int size) {
    const UINT vk = (static_cast<ULONG>(lParam) >> 16) & 0xFF;
    static const struct {
        UINT vk;
        const wchar_t* name;
    } kNames[] = {
        {VK_BACK, L"Backspace"}, {VK_TAB, L"Tab"}, {VK_RETURN, L"Enter"}, {VK_SHIFT, L"Shift"}, {VK_CONTROL, L"Ctrl"},
        {VK_MENU, L"Alt"}, {VK_PAUSE, L"Pause"}, {VK_CAPITAL, L"Caps Lock"}, {VK_ESCAPE, L"Esc"}, {VK_SPACE, L"Space"},
        {VK_PRIOR, L"Page Up"}, {VK_NEXT, L"Page Down"}, {VK_END, L"End"}, {VK_HOME, L"Home"}, {VK_LEFT, L"Left"},
        {VK_UP, L"Up"}, {VK_RIGHT, L"Right"}, {VK_DOWN, L"Down"}, {VK_INSERT, L"Insert"}, {VK_DELETE, L"Delete"},
        {VK_MULTIPLY, L"Num *"}, {VK_ADD, L"Num +"}, {VK_SUBTRACT, L"Num -"}, {VK_DECIMAL, L"Num Del"},
        {VK_DIVIDE, L"Num /"}, {VK_NUMLOCK, L"Num Lock"}, {VK_SCROLL, L"Scroll Lock"}, {VK_OEM_1, L";"},
        {VK_OEM_PLUS, L"="}, {VK_OEM_COMMA, L","}, {VK_OEM_MINUS, L"-"}, {VK_OEM_PERIOD, L"."}, {VK_OEM_2, L"/"},
        {VK_OEM_3, L"`"}, {VK_OEM_4, L"["}, {VK_OEM_5, L"\\"}, {VK_OEM_6, L"]"}, {VK_OEM_7, L"'"},
    };
    wchar_t buf[16] = {};
    if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) {
        buf[0] = static_cast<wchar_t>(vk);
    } else if (vk >= VK_F1 && vk <= VK_F12) {
        std::swprintf(buf, 16, L"F%u", vk - VK_F1 + 1);
    } else if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD0 + 9) {
        std::swprintf(buf, 16, L"Num %u", vk - VK_NUMPAD0);
    } else {
        for (const auto& k : kNames) {
            if (k.vk == vk) {
                std::wcsncpy(buf, k.name, 15);
                break;
            }
        }
    }
    const size_t n = std::wcslen(buf);
    if (n == 0 || !out || size <= static_cast<int>(n)) return 0;
    std::wmemcpy(out, buf, n + 1);
    return static_cast<int>(n);
}

// No clipboard through PengVIn: pasting into the search box does nothing
BOOL OpenClipboard(HWND) { return FALSE; }
BOOL CloseClipboard() { return TRUE; }
HANDLE GetClipboardData(UINT) { return nullptr; }
LPVOID GlobalLock(HGLOBAL) { return nullptr; }
BOOL GlobalUnlock(HGLOBAL) { return TRUE; }

// ---------------------------------------------------------------- gdi32: only the copy mode uses it, never here

HDC GetDC(HWND) { return nullptr; }
int ReleaseDC(HWND, HDC) { return 1; }
HDC CreateCompatibleDC(HDC) { return nullptr; }
BOOL DeleteDC(HDC) { return TRUE; }
HBITMAP CreateDIBSection(HDC, const BITMAPINFO*, UINT, void** bits, HANDLE, DWORD) {
    if (bits) *bits = nullptr;
    return nullptr;
}
HGDIOBJ SelectObject(HDC, HGDIOBJ) { return nullptr; }
BOOL DeleteObject(HGDIOBJ) { return TRUE; }
BOOL UpdateLayeredWindow(HWND, HDC, POINT*, SIZE*, HDC, POINT*, DWORD, BLENDFUNCTION*, DWORD) { return FALSE; }
