#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <thread>
#include "vicehook_dyn.h"

namespace lmap {

// The clicks and the wheel of the mod's menu, kept from the game (#42). The layer that runs the game can read the
// mouse without looking at which window is in front: a click on a setting also put a destination on the map behind.
// ViceHook's own block is of no use here: it stops with the game's scripts, in pause, and would take the click from
// the menu as well.

// Posted to the menu's window for each one taken: wParam as the message's own, lParam the message
constexpr UINT kMsgMenuMouse = WM_APP + 2;

#ifdef _WIN32
// Which button events are the menu's. The game always gets the release of a press it got, and never one of a press
// it did not see.
class MenuClicks {
public:
    // over: the menu's window is under the pointer, and the game or the menu has the focus
    bool take(UINT msg, bool over) {
        uint32_t bit = 0;
        bool down = false;
        switch (msg) {
            case WM_LBUTTONDOWN: down = true; [[fallthrough]];
            case WM_LBUTTONUP: bit = 1; break;
            case WM_RBUTTONDOWN: down = true; [[fallthrough]];
            case WM_RBUTTONUP: bit = 2; break;
            case WM_MBUTTONDOWN: down = true; [[fallthrough]];
            case WM_MBUTTONUP: bit = 4; break;
            case WM_MOUSEWHEEL: return over;
            default: return false;  // moves above all: the pointer must follow
        }
        if (!down) {
            const bool ours = (m_held & bit) != 0;
            m_held &= ~bit;
            return ours;
        }
        if (over) m_held |= bit;
        return over;
    }

private:
    uint32_t m_held = 0;  // pressed over the menu, not released yet
};

// There only while the menu is open. A thread of its own: Windows waits for its answer before the pointer moves, and
// the overlay's thread is busy drawing.
class MenuMouse {
public:
    ~MenuMouse() { stop(); }

    void start(HWND menu) {
        stop();
        s_menu.store(menu);
        const HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!ready) return;
        m_thread = std::thread([this, ready] {
            MSG msg;
            PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);  // its message queue, for stop()
            m_threadId = GetCurrentThreadId();
            s_clicks = MenuClicks{};
            const HHOOK hook = SetWindowsHookExW(WH_MOUSE_LL, proc, GetModuleHandleW(nullptr), 0);
            const DWORD error = hook ? 0 : GetLastError();
            SetEvent(ready);
            if (!hook) {
                vh::log("Menu: its clicks cannot be kept from the game (error %lu)", error);
                return;
            }
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {}
            UnhookWindowsHookEx(hook);
        });
        WaitForSingleObject(ready, INFINITE);
        CloseHandle(ready);
    }

    void stop() {
        if (!m_thread.joinable()) return;
        PostThreadMessageW(m_threadId, WM_QUIT, 0, 0);
        m_thread.join();
        s_menu.store(nullptr);
    }

private:
    static LRESULT CALLBACK proc(int code, WPARAM msg, LPARAM lParam) {
        if (code == HC_ACTION && msg != WM_MOUSEMOVE) {
            const auto& event = *reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
            const HWND menu = s_menu.load();
            DWORD inFront = 0;
            GetWindowThreadProcessId(GetForegroundWindow(), &inFront);
            const bool over = menu && inFront == GetCurrentProcessId() && WindowFromPoint(event.pt) == menu;
            if (s_clicks.take(static_cast<UINT>(msg), over)) {
                const WPARAM wheel = msg == WM_MOUSEWHEEL ? event.mouseData & 0xFFFF0000u : 0;
                PostMessageW(menu, kMsgMenuMouse, wheel, static_cast<LPARAM>(msg));
                return 1;
            }
        }
        return CallNextHookEx(nullptr, code, msg, lParam);
    }

    static inline std::atomic<HWND> s_menu{nullptr};
    static inline MenuClicks s_clicks;  // the hook's thread only
    std::thread m_thread;
    DWORD m_threadId = 0;  // written before start() returns
};
#else
// PengVIn keeps the mouse to itself while the menu is open
class MenuMouse {
public:
    void start(HWND) {}
    void stop() {}
};
#endif

}  // namespace lmap
