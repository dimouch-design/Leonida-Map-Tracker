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

// The same rules for a raw input packet, which says with flags what the window messages say one by one
inline bool takeRawMouse(MenuClicks& clicks, USHORT flags, bool over) {
    static constexpr struct { USHORT flag; UINT msg; } kEvents[] = {
        {RI_MOUSE_LEFT_BUTTON_DOWN, WM_LBUTTONDOWN},     {RI_MOUSE_LEFT_BUTTON_UP, WM_LBUTTONUP},
        {RI_MOUSE_RIGHT_BUTTON_DOWN, WM_RBUTTONDOWN},    {RI_MOUSE_RIGHT_BUTTON_UP, WM_RBUTTONUP},
        {RI_MOUSE_MIDDLE_BUTTON_DOWN, WM_MBUTTONDOWN},   {RI_MOUSE_MIDDLE_BUTTON_UP, WM_MBUTTONUP},
        {RI_MOUSE_WHEEL, WM_MOUSEWHEEL},
    };
    bool ours = false;
    for (const auto& event : kEvents) {
        if (flags & event.flag) ours |= clicks.take(event.msg, over);  // each one told, even after a first is ours
    }
    return ours;
}

// Raw input does not go through the mouse hook: a click the hook kept still reached a program that reads the mouse
// that way (#42, a mod for the keyboard and mouse). So its packets are taken out of the queue of the window they are
// sent to, as that window's thread reads them. A program that calls GetRawInputBuffer instead is out of reach.
class RawMouseFilter {
public:
    using OverMenu = bool (*)();

    // Follows the window the process gets its raw mouse input on: it can change while the menu is open
    void follow(OverMenu over) {
        const HWND target = targetWindow();
        const DWORD thread = target ? GetWindowThreadProcessId(target, nullptr) : 0;
        if (m_hook && thread == m_thread) return;
        stop();
        if (!thread) return;
        s_over.store(over);
        s_clicks = MenuClicks{};
        m_hook = SetWindowsHookExW(WH_GETMESSAGE, proc, nullptr, thread);
        m_thread = m_hook ? thread : 0;
    }

    void stop() {
        if (m_hook) UnhookWindowsHookEx(m_hook);
        m_hook = nullptr;
        m_thread = 0;
    }

    bool active() const { return m_hook != nullptr; }
    static int kept() { return s_kept.load(); }

private:
    static HWND targetWindow() {
        RAWINPUTDEVICE devices[32];
        UINT count = 32;
        const UINT got = GetRegisteredRawInputDevices(devices, &count, sizeof(RAWINPUTDEVICE));
        for (UINT i = 0; got != static_cast<UINT>(-1) && i < got; ++i) {
            if (devices[i].usUsagePage == 1 && devices[i].usUsage == 2) return devices[i].hwndTarget;
        }
        return nullptr;
    }

    static LRESULT CALLBACK proc(int code, WPARAM removed, LPARAM lParam) {
        if (code == HC_ACTION && removed == PM_REMOVE) {  // only looked at: it will come again
            MSG& msg = *reinterpret_cast<MSG*>(lParam);
            if (msg.message == WM_INPUT) {
                RAWINPUT raw{};
                UINT size = sizeof(raw);
                const UINT read = GetRawInputData(reinterpret_cast<HRAWINPUT>(msg.lParam), RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER));
                const OverMenu over = s_over.load();
                if (read != static_cast<UINT>(-1) && raw.header.dwType == RIM_TYPEMOUSE && raw.data.mouse.usButtonFlags && over &&
                    takeRawMouse(s_clicks, raw.data.mouse.usButtonFlags, over())) {
                    s_kept.fetch_add(1);
                    DefWindowProcW(msg.hwnd, msg.message, msg.wParam, msg.lParam);  // Windows frees the packet there
                    msg.message = WM_NULL;
                }
            }
        }
        return CallNextHookEx(nullptr, code, removed, lParam);
    }

    static inline std::atomic<OverMenu> s_over{nullptr};
    static inline MenuClicks s_clicks;  // the window's thread only, once the hook is set
    static inline std::atomic<int> s_kept{0};
    HHOOK m_hook = nullptr;  // the menu mouse's thread only
    DWORD m_thread = 0;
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
            RawMouseFilter raw;
            raw.follow(pointerOverMenu);
            const int rawBefore = RawMouseFilter::kept(), pressesBefore = s_keptPresses.load();
            const UINT_PTR timer = SetTimer(nullptr, 0, kAgainMs, nullptr);
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                if (msg.message == kMsgPressed) tellPress(msg.wParam != 0, reinterpret_cast<HWND>(msg.lParam));
                else if (msg.message != WM_TIMER && msg.message != kMsgAgain) continue;
                // The new one first: never a moment without. No event comes in between, this thread is the one asked
                if (const HHOOK again = SetWindowsHookExW(WH_MOUSE_LL, proc, GetModuleHandleW(nullptr), 0)) {
                    UnhookWindowsHookEx(hook);
                    hook = again;
                }
                raw.follow(pointerOverMenu);
            }
            KillTimer(nullptr, timer);
            tellRawKept(raw.active(), RawMouseFilter::kept() - rawBefore, s_keptPresses.load() - pressesBefore);
            raw.stop();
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

    // How the game's program reads the mouse, for the log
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

    // Told as the menu closes, once for each answer
    static void tellRawKept(bool active, int packets, int presses) {
        static std::atomic<bool> toldKept{false}, toldNone{false};
        if (!active || (packets == 0 && presses == 0)) return;
        if (packets > 0) {
            if (!toldKept.exchange(true)) vh::log("Menu: raw mouse input kept from the game's program (%d packets, %d clicks)", packets, presses);
        } else if (!toldNone.exchange(true)) {
            vh::log("Menu: no raw mouse input seen for %d clicks, the game's program may have had them", presses);
        }
    }

    static bool overMenu(HWND under) {
        const HWND menu = s_menu.load();
        DWORD inFront = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &inFront);
        return menu && inFront == GetCurrentProcessId() && under == menu;
    }
    // Places in real pixels, as the hook gets them, whatever scaling the game's program asked for. Inside each call:
    // Windows runs a hook with the program's own scaling, not the one its thread has set.
    struct RealPixels {
        const DPI_AWARENESS_CONTEXT before = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        ~RealPixels() { if (before) SetThreadDpiAwarenessContext(before); }
    };
    static bool pointerOverMenu() {
        const RealPixels pixels;
        POINT pt{};
        return GetCursorPos(&pt) && overMenu(WindowFromPoint(pt));
    }

    static LRESULT CALLBACK proc(int code, WPARAM msg, LPARAM lParam) {
        if (code == HC_ACTION && msg != WM_MOUSEMOVE) {
            const auto& event = *reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
            const RealPixels pixels;
            const HWND under = WindowFromPoint(event.pt);
            const bool kept = s_clicks.take(static_cast<UINT>(msg), overMenu(under));
            if (kept && msg == WM_LBUTTONDOWN) s_keptPresses.fetch_add(1);
            if (msg == WM_LBUTTONDOWN) PostThreadMessageW(GetCurrentThreadId(), kMsgPressed, kept, reinterpret_cast<LPARAM>(under));
            if (kept) {
                const WPARAM wheel = msg == WM_MOUSEWHEEL ? event.mouseData & 0xFFFF0000u : 0;
                PostMessageW(s_menu.load(), kMsgMenuMouse, wheel, static_cast<LPARAM>(msg));
                return 1;
            }
        }
        return CallNextHookEx(nullptr, code, msg, lParam);
    }

    static inline std::atomic<HWND> s_menu{nullptr};
    static inline MenuClicks s_clicks;  // the hook's thread only
    static inline std::atomic<int> s_pressLogs{0}, s_missedLogs{0}, s_keptPresses{0};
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
