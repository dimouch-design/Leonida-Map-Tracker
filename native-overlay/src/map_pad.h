#pragma once
// The controller on the game's pause map (issue 19): a button held on the marker of the card marks it found or
// teleports there, as the keyboard's C and G do.
// The game holds the mod's script while its map is open: nothing can be switched off for it there
// (pad_menu.h). So a button is HELD, not pressed: a short press stays the game's, the mod acts only after
// kMapPadHoldSec. The pad is read by the overlay's own thread: XInput (Xbox controllers), the HID device of a
// PlayStation controller (DualShock 4, DualSense), and ViceHook's state when it has one.
#include <windows.h>
#ifdef _WIN32
#include <xinput.h>
#endif
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>
#include "vicehook_dyn.h"

namespace lmap {

// XInput's bits
enum MapPadBit : uint32_t {
    MAPPAD_LS = 0x0040, MAPPAD_RS = 0x0080, MAPPAD_LB = 0x0100, MAPPAD_RB = 0x0200,
    MAPPAD_A = 0x1000, MAPPAD_B = 0x2000, MAPPAD_X = 0x4000, MAPPAD_Y = 0x8000,
};
constexpr uint32_t kMapPadFaceAndShoulders = MAPPAD_LS | MAPPAD_RS | MAPPAD_LB | MAPPAD_RB | MAPPAD_A | MAPPAD_B |
                                             MAPPAD_X | MAPPAD_Y;
constexpr double kMapPadHoldSec = 0.5;

struct MapPadName { uint32_t bit; const char* name; const wchar_t* label; };
// The label gives the PlayStation button too
inline constexpr MapPadName kMapPadNames[] = {
    {MAPPAD_Y, "Y", L"Y / △"}, {MAPPAD_X, "X", L"X / □"}, {MAPPAD_A, "A", L"A / ✕"}, {MAPPAD_B, "B", L"B / ○"},
    {MAPPAD_LB, "LB", L"LB / L1"}, {MAPPAD_RB, "RB", L"RB / R1"}, {MAPPAD_LS, "LS", L"L3"}, {MAPPAD_RS, "RS", L"R3"},
};

// "Y", "lb", "none" (0); anything else gives the fallback
inline uint32_t mapPadButtonFromName(const std::string& text, uint32_t fallback) {
    std::string t;
    for (char c : text) {
        if (c != ' ' && c != '\t') t += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    if (t == "NONE" || t.empty()) return 0;
    for (const auto& b : kMapPadNames) {
        if (t == b.name) return b.bit;
    }
    return fallback;
}
inline const char* mapPadButtonName(uint32_t bit) {
    for (const auto& b : kMapPadNames) {
        if (b.bit == bit) return b.name;
    }
    return "none";
}
inline const wchar_t* mapPadButtonLabel(uint32_t bit) {
    for (const auto& b : kMapPadNames) {
        if (b.bit == bit) return b.label;
    }
    return L"";
}

enum class MapPadAction : int { None = 0, Collect, Teleport };

// One button held long enough, once per press. armed: there is a marker to act on; without one the press is
// dropped (it must be let go and pressed again on a marker).
class MapPadHold {
public:
    MapPadAction update(uint32_t buttons, uint32_t collectBit, uint32_t teleportBit, bool armed, double dt) {
        const bool c = collectBit != 0 && (buttons & collectBit);
        const bool t = teleportBit != 0 && (buttons & teleportBit) && teleportBit != collectBit;
        const MapPadAction now = (c && !t) ? MapPadAction::Collect : (t && !c) ? MapPadAction::Teleport : MapPadAction::None;
        if (now == MapPadAction::None) {
            m_held = MapPadAction::None;
            m_spent = false;
            m_sec = 0.0;
            return MapPadAction::None;
        }
        if (now != m_held) {  // another button, or a new press
            m_held = now;
            m_spent = !armed;
            m_sec = 0.0;
        }
        if (m_spent) return MapPadAction::None;
        if (!armed) {
            m_spent = true;
            return MapPadAction::None;
        }
        m_sec += dt;
        if (m_sec < kMapPadHoldSec) return MapPadAction::None;
        m_spent = true;
        return now;
    }
    // The button being held toward an action, and how far (0..1); None when nothing is under way
    MapPadAction holding() const { return (m_held != MapPadAction::None && !m_spent) ? m_held : MapPadAction::None; }
    float progress() const {
        return holding() == MapPadAction::None ? 0.0f : static_cast<float>(m_sec / kMapPadHoldSec);
    }

private:
    MapPadAction m_held = MapPadAction::None;
    bool m_spent = false;
    double m_sec = 0.0;
};

// A PlayStation controller's input report (as read from its HID device) to XInput's bits. dualSense: a DualSense
// (or Edge), else a DualShock 4. Returns false for a report that carries no buttons.
// Buttons: low nibble the d-pad, then square 0x10, cross 0x20, circle 0x40, triangle 0x80; next byte L1 0x01,
// R1 0x02, L3 0x40, R3 0x80. Where they sit: DualShock 4 USB (report 1) bytes 5-6, Bluetooth (0x11) 7-8;
// DualSense USB (report 1, 64 bytes) 8-9, Bluetooth (0x31) 9-10, its short Bluetooth report (1) 5-6.
inline bool psReportButtons(const uint8_t* r, size_t n, bool dualSense, uint32_t& out) {
    if (n < 2) return false;
    size_t at = 0;
    if (r[0] == 0x01) at = (dualSense && n >= 32) ? 8 : 5;
    else if (r[0] == 0x11 && !dualSense) at = 7;
    else if (r[0] == 0x31 && dualSense) at = 9;
    else return false;
    if (n < at + 2) return false;
    const uint8_t a = r[at], b = r[at + 1];
    out = 0;
    if (a & 0x80) out |= MAPPAD_Y;
    if (a & 0x10) out |= MAPPAD_X;
    if (a & 0x20) out |= MAPPAD_A;
    if (a & 0x40) out |= MAPPAD_B;
    if (b & 0x01) out |= MAPPAD_LB;
    if (b & 0x02) out |= MAPPAD_RB;
    if (b & 0x40) out |= MAPPAD_LS;
    if (b & 0x80) out |= MAPPAD_RS;
    return true;
}

#ifdef _WIN32
// PlayStation controllers read straight from their HID devices, read only (as Kerosene does). Under VISE the
// game reads them through SDL, and ViceHook's pad state does not move while the pause map holds the scripts.
// Reports are taken without waiting (overlapped), all that are queued at each look.
class PsPadHid {
public:
    ~PsPadHid() { closeAll(); }

    uint32_t read(bool& connected) {
        const uint64_t nowMs = GetTickCount64();
        if (m_pads.empty() && nowMs >= m_scanNextMs) {
            scan();
            m_scanNextMs = nowMs + 3000;  // looking for one is slow: not at every frame
        }
        uint32_t out = 0;
        for (size_t i = 0; i < m_pads.size();) {
            Pad& p = *m_pads[i];
            if (!pump(p)) {
                close(p);
                m_pads.erase(m_pads.begin() + static_cast<std::ptrdiff_t>(i));
                continue;
            }
            out |= p.buttons;
            ++i;
        }
        connected = !m_pads.empty();
        return out;
    }

private:
    struct Pad {
        HANDLE h = INVALID_HANDLE_VALUE;
        OVERLAPPED ov{};
        bool dualSense = false;
        bool pending = false;
        uint32_t buttons = 0;
        uint8_t buf[1024] = {};  // a Bluetooth DualShock 4 declares 547 bytes
        DWORD len = sizeof(buf);
    };

    static bool isDualSense(USHORT pid) { return pid == 0x0CE6 || pid == 0x0DF2; }
    static bool isDualShock4(USHORT pid) { return pid == 0x05C4 || pid == 0x09CC || pid == 0x0BA0; }

    // Reads every report waiting; false when the device is gone
    bool pump(Pad& p) {
        for (int guard = 0; guard < 256; ++guard) {
            if (!p.pending) {
                ResetEvent(p.ov.hEvent);
                DWORD got = 0;
                if (ReadFile(p.h, p.buf, p.len, &got, &p.ov)) {
                    uint32_t b = 0;
                    if (psReportButtons(p.buf, got, p.dualSense, b)) p.buttons = b;
                    continue;
                }
                if (GetLastError() != ERROR_IO_PENDING) return false;
                p.pending = true;
            }
            DWORD got = 0;
            if (!GetOverlappedResult(p.h, &p.ov, &got, FALSE)) {
                return GetLastError() == ERROR_IO_INCOMPLETE;  // nothing new yet
            }
            p.pending = false;
            uint32_t b = 0;
            if (psReportButtons(p.buf, got, p.dualSense, b)) p.buttons = b;
        }
        return true;
    }

    void close(Pad& p) {
        if (p.h != INVALID_HANDLE_VALUE) {
            if (p.pending) {
                CancelIo(p.h);
                DWORD got = 0;
                GetOverlappedResult(p.h, &p.ov, &got, TRUE);
            }
            CloseHandle(p.h);
        }
        if (p.ov.hEvent) CloseHandle(p.ov.hEvent);
        p.h = INVALID_HANDLE_VALUE;
        p.ov.hEvent = nullptr;
    }
    void closeAll() {
        for (auto& p : m_pads) close(*p);
        m_pads.clear();
    }

    void scan() {
        // hid.dll and setupapi.dll are asked for here only: the mod links neither
        struct Api {
            void(__stdcall* getHidGuid)(GUID*) = nullptr;
            BOOLEAN(__stdcall* getAttributes)(HANDLE, void*) = nullptr;
            void*(WINAPI* getClassDevs)(const GUID*, PCWSTR, HWND, DWORD) = nullptr;
            BOOL(WINAPI* enumInterfaces)(void*, void*, const GUID*, DWORD, void*) = nullptr;
            BOOL(WINAPI* interfaceDetail)(void*, void*, void*, DWORD, DWORD*, void*) = nullptr;
            BOOL(WINAPI* destroyList)(void*) = nullptr;
            bool ok = false;
        };
        static const Api api = [] {
            Api a;
            HMODULE hid = LoadLibraryExW(L"hid.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            HMODULE setup = LoadLibraryExW(L"setupapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (!hid || !setup) return a;
            const auto get = [](HMODULE m, const char* n) { return reinterpret_cast<void*>(GetProcAddress(m, n)); };
            a.getHidGuid = reinterpret_cast<decltype(a.getHidGuid)>(get(hid, "HidD_GetHidGuid"));
            a.getAttributes = reinterpret_cast<decltype(a.getAttributes)>(get(hid, "HidD_GetAttributes"));
            a.getClassDevs = reinterpret_cast<decltype(a.getClassDevs)>(get(setup, "SetupDiGetClassDevsW"));
            a.enumInterfaces = reinterpret_cast<decltype(a.enumInterfaces)>(get(setup, "SetupDiEnumDeviceInterfaces"));
            a.interfaceDetail = reinterpret_cast<decltype(a.interfaceDetail)>(get(setup, "SetupDiGetDeviceInterfaceDetailW"));
            a.destroyList = reinterpret_cast<decltype(a.destroyList)>(get(setup, "SetupDiDestroyDeviceInfoList"));
            a.ok = a.getHidGuid && a.getAttributes && a.getClassDevs && a.enumInterfaces && a.interfaceDetail && a.destroyList;
            return a;
        }();
        if (!api.ok) return;
        struct Attributes { ULONG Size; USHORT VendorID; USHORT ProductID; USHORT VersionNumber; };
        struct InterfaceData { DWORD cbSize; GUID InterfaceClassGuid; DWORD Flags; ULONG_PTR Reserved; };
        GUID guid{};
        api.getHidGuid(&guid);
        void* list = api.getClassDevs(&guid, nullptr, nullptr, 0x10 /*DIGCF_DEVICEINTERFACE*/ | 0x2 /*DIGCF_PRESENT*/);
        if (list == INVALID_HANDLE_VALUE || !list) return;
        for (DWORD i = 0; i < 64; ++i) {
            InterfaceData d{sizeof(InterfaceData)};
            if (!api.enumInterfaces(list, nullptr, &guid, i, &d)) break;
            DWORD need = 0;
            api.interfaceDetail(list, &d, nullptr, 0, &need, nullptr);
            if (need < 8 || need > 4096) continue;
            std::vector<uint8_t> detail(need);
            *reinterpret_cast<DWORD*>(detail.data()) = sizeof(void*) == 8 ? 8 : 6;  // cbSize of the fixed part
            if (!api.interfaceDetail(list, &d, detail.data(), need, nullptr, nullptr)) continue;
            const wchar_t* path = reinterpret_cast<const wchar_t*>(detail.data() + sizeof(DWORD));
            HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                   FILE_FLAG_OVERLAPPED, nullptr);
            if (h == INVALID_HANDLE_VALUE) continue;
            Attributes at{sizeof(Attributes)};
            const bool sony = api.getAttributes(h, &at) && at.VendorID == 0x054C &&
                              (isDualSense(at.ProductID) || isDualShock4(at.ProductID));
            if (!sony) {
                CloseHandle(h);
                continue;
            }
            auto p = std::make_unique<Pad>();
            p->h = h;
            p->dualSense = isDualSense(at.ProductID);
            p->ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            m_pads.push_back(std::move(p));
        }
        api.destroyList(list);
    }

    std::vector<std::unique_ptr<Pad>> m_pads;
    uint64_t m_scanNextMs = 0;
};

#endif  // _WIN32

// The buttons of every controller, as one mask of XInput's bits. connected: one was seen.
class MapPadReader {
public:
    uint32_t read(bool& connected, bool playstationHid, bool* outPadActive = nullptr) {
        connected = false;
        bool padActive = false;
        uint32_t out = readPsAndViceHook(connected, playstationHid, padActive);
#ifdef _WIN32
        if (out == 0) {
            pollXInput(connected, out, padActive);
        }
#endif
        if (outPadActive) *outPadActive = padActive || (out != 0);
        return out & kMapPadFaceAndShoulders;
    }

private:
    static constexpr int kStickDeadzone = 8600;
    static constexpr int kTriggerDeadzone = 35;

    static bool sticksDeflected(int lx, int ly, int rx, int ry) {
        if (std::abs(lx) > kStickDeadzone || std::abs(ly) > kStickDeadzone) return true;
        return std::abs(rx) > kStickDeadzone || std::abs(ry) > kStickDeadzone;
    }

    static bool padAxesOrButtonsActive(uint32_t buttons, int lt, int rt, int lx, int ly, int rx, int ry) {
        if (buttons != 0 || lt > kTriggerDeadzone || rt > kTriggerDeadzone) return true;
        return sticksDeflected(lx, ly, rx, ry);
    }

    uint32_t readPsAndViceHook(bool& connected, bool playstationHid, bool& padActive) {
        uint32_t out = 0;
#ifdef _WIN32
        // HID enumeration can block the overlay on a virtual controller.
        // Skip the entire scan when disabled, keeping ViceHook and XInput available.
        if (playstationHid) {
            out = m_ps.read(connected);
            if (out != 0) padActive = true;
        }
#else
        (void)playstationHid;
#endif
        if (vh::api().getPadState) {
            vh::VhPad pad{};
            if (vh::api().getPadState(&pad) != FALSE) {
                connected = true;
                out |= pad.buttons;
                if (padAxesOrButtonsActive(pad.buttons, pad.leftTrigger, pad.rightTrigger,
                                           pad.thumbLX, pad.thumbLY, pad.thumbRX, pad.thumbRY)) {
                    padActive = true;
                }
            }
        }
        return out;
    }

#ifdef _WIN32
    using XInputGetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);

    static XInputGetStateFn resolveXInputGetState() {
        static const XInputGetStateFn fn = [] {
            HMODULE dll = LoadLibraryExW(L"xinput1_4.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            return dll ? reinterpret_cast<XInputGetStateFn>(reinterpret_cast<void*>(GetProcAddress(dll, "XInputGetState")))
                       : nullptr;
        }();
        return fn;
    }

    void pollXInput(bool& connected, uint32_t& out, bool& padActive) {
        const uint64_t nowMs = GetTickCount64();
        if (nowMs < m_xinputNextMs) return;
        const XInputGetStateFn getState = resolveXInputGetState();
        if (!getState) {
            m_xinputNextMs = nowMs + 2000;
            return;
        }
        bool any = false;
        for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
            XINPUT_STATE s{};
            if (getState(i, &s) != ERROR_SUCCESS) continue;
            any = true;
            out |= s.Gamepad.wButtons;
            if (padAxesOrButtonsActive(s.Gamepad.wButtons, s.Gamepad.bLeftTrigger, s.Gamepad.bRightTrigger,
                                       s.Gamepad.sThumbLX, s.Gamepad.sThumbLY,
                                       s.Gamepad.sThumbRX, s.Gamepad.sThumbRY)) {
                padActive = true;
            }
        }
        if (!any) m_xinputNextMs = nowMs + 2000;  // asking for a controller that is not there is slow
        connected = connected || any;
    }

    PsPadHid m_ps;
    uint64_t m_xinputNextMs = 0;
#endif
};

}  // namespace lmap
