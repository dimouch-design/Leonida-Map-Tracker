#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <string>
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

// Windows asks the last hook set first, and drops one that answered too late without a word. So ours is set again after
// each click and twice a second: with ViceHook alone only the first click was kept (#42, 1.52). Why is not known: the
// first clicks are told in the log, with what was under the pointer, and those that came past the hook.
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
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);  // a late answer loses the hook
            HHOOK hook = SetWindowsHookExW(WH_MOUSE_LL, proc, GetModuleHandleW(nullptr), 0);
            const DWORD error = hook ? 0 : GetLastError();
            SetEvent(ready);
            if (!hook) {
                vh::log("Menu: its clicks cannot be kept from the game (error %lu)", error);
                return;
            }
            const UINT_PTR timer = SetTimer(nullptr, 0, kAgainMs, nullptr);
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                if (msg.message == kMsgPressed) tellPress(msg.wParam != 0, reinterpret_cast<HWND>(msg.lParam));
                else if (msg.message != WM_TIMER && msg.message != kMsgAgain) continue;
                // The new one first: never a moment without. No event comes in between, this thread is the one asked
                if (const HHOOK again = SetWindowsHookExW(WH_MOUSE_LL, proc, GetModuleHandleW(nullptr), 0)) {
                    UnhookWindowsHookEx(hook);
                    hook = again;
                }
            }
            KillTimer(nullptr, timer);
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

    // A press the menu got from Windows itself: the hook did not see it, and the game may have had it too
    void missed() {
        if (!m_thread.joinable()) return;
        PostThreadMessageW(m_threadId, kMsgAgain, 0, 0);
        if (s_missedLogs.fetch_add(1) < kMostLogs) vh::log("Menu: a click came past the hook, the game may have had it too; hook set again");
    }

    // How the game's program reads the mouse: raw input does not go through the hook
    static void tellRawInput() {
        static std::atomic<bool> told{false};
        if (told.exchange(true)) return;
        RAWINPUTDEVICE devices[32];
        UINT count = 32;
        const UINT got = GetRegisteredRawInputDevices(devices, &count, sizeof(RAWINPUTDEVICE));
        for (UINT i = 0; got != static_cast<UINT>(-1) && i < got; ++i) {
            if (devices[i].usUsagePage != 1 || devices[i].usUsage != 2) continue;
            vh::log("Menu: the game's program reads the mouse as raw input (flags %lX, window %s)", devices[i].dwFlags, className(devices[i].hwndTarget).c_str());
            return;
        }
        vh::log("Menu: no raw mouse input in the game's program");
    }

private:
    static constexpr UINT kAgainMs = 500;
    static constexpr UINT kMsgPressed = WM_APP + 1;  // to the hook's thread: wParam kept from the game, lParam the window under the pointer
    static constexpr UINT kMsgAgain = WM_APP + 2;
    static constexpr int kMostLogs = 12;

    static std::string className(HWND window) {
        char name[64] = "none";
        if (window) GetClassNameA(window, name, sizeof(name));
        return name;
    }
    static void tellPress(bool kept, HWND under) {
        if (s_pressLogs.fetch_add(1) >= kMostLogs) return;
        const HWND front = GetForegroundWindow();
        DWORD pid = 0;
        GetWindowThreadProcessId(front, &pid);
        vh::log("Menu: click %s (under the pointer: %s, in front: %s%s)", kept ? "kept from the game" : "left to the game",
                under == s_menu.load() ? "the menu" : className(under).c_str(), front == s_menu.load() ? "the menu" : className(front).c_str(),
                pid == GetCurrentProcessId() ? "" : ", another program");
    }

    static LRESULT CALLBACK proc(int code, WPARAM msg, LPARAM lParam) {
        if (code == HC_ACTION && msg != WM_MOUSEMOVE) {
            const auto& event = *reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
            const HWND menu = s_menu.load();
            DWORD inFront = 0;
            GetWindowThreadProcessId(GetForegroundWindow(), &inFront);
            const HWND under = WindowFromPoint(event.pt);
            const bool over = menu && inFront == GetCurrentProcessId() && under == menu;
            const bool kept = s_clicks.take(static_cast<UINT>(msg), over);
            if (msg == WM_LBUTTONDOWN) PostThreadMessageW(GetCurrentThreadId(), kMsgPressed, kept, reinterpret_cast<LPARAM>(under));
            if (kept) {
                const WPARAM wheel = msg == WM_MOUSEWHEEL ? event.mouseData & 0xFFFF0000u : 0;
                PostMessageW(menu, kMsgMenuMouse, wheel, static_cast<LPARAM>(msg));
                return 1;
            }
        }
        return CallNextHookEx(nullptr, code, msg, lParam);
    }

    static inline std::atomic<HWND> s_menu{nullptr};
    static inline MenuClicks s_clicks;  // the hook's thread only
    static inline std::atomic<int> s_pressLogs{0}, s_missedLogs{0};
    std::thread m_thread;
    DWORD m_threadId = 0;  // written before start() returns
};
#else
// PengVIn keeps the mouse to itself while the menu is open
class MenuMouse {
public:
    void start(HWND) {}
    void stop() {}
    void missed() {}
    static void tellRawInput() {}
};
#endif

}  // namespace lmap
