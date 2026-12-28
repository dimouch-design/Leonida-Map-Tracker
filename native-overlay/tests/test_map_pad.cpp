// Standalone Windows regression check. All HID, XInput and ViceHook sources here are fakes.
#include <windows.h>
#include <xinput.h>
#include <cstdio>
#include <cwchar>
#include <cstring>
#include <cstdlib>
#include "../src/vicehook_dyn.h"

namespace vh {
Api& api() { static Api a{}; return a; }
}
namespace {
int hidLoads = 0, setupLoads = 0, xSamples = 0, vhSamples = 0;
WORD xboxButtons = XINPUT_GAMEPAD_Y, hookButtons = 0;
SHORT xboxThumbLX = 0;
DWORD WINAPI mockXInput(DWORD slot, XINPUT_STATE* state) {
    ++xSamples;
    if (slot != 0) return ERROR_DEVICE_NOT_CONNECTED;
    state->Gamepad.wButtons = xboxButtons;
    state->Gamepad.sThumbLX = xboxThumbLX;
    return ERROR_SUCCESS;
}
BOOL mockViceHook(vh::VhPad* pad) {
    ++vhSamples;
    pad->buttons = hookButtons;
    return hookButtons != 0;
}
HMODULE WINAPI mockLoad(LPCWSTR name, HANDLE, DWORD) {
    if (!_wcsicmp(name, L"hid.dll")) ++hidLoads;
    else if (!_wcsicmp(name, L"setupapi.dll")) ++setupLoads;
    else if (!_wcsicmp(name, L"xinput1_4.dll")) return reinterpret_cast<HMODULE>(&xSamples);
    else std::abort();
    return nullptr;
}
FARPROC WINAPI mockProc(HMODULE module, LPCSTR name) {
    if (module != reinterpret_cast<HMODULE>(&xSamples) || std::strcmp(name, "XInputGetState")) std::abort();
    return reinterpret_cast<FARPROC>(mockXInput);
}
}
#define LoadLibraryExW mockLoad
#define GetProcAddress mockProc
#include "../src/map_pad.h"
#undef GetProcAddress
#undef LoadLibraryExW
#define REQUIRE(c) do { if (!(c)) { std::fprintf(stderr, "FAILED %s\n", #c); return 1; } } while (0)
int main() {
    vh::api().getPadState = mockViceHook;
    bool connected = false;
    lmap::MapPadReader reader;
    for (int i = 0; i < 1000; ++i) {
        xboxButtons = i % 2 ? XINPUT_GAMEPAD_X : XINPUT_GAMEPAD_Y;
        REQUIRE(reader.read(connected, false) == xboxButtons && connected);
    }
    REQUIRE(xSamples > 0 && vhSamples == 1000);
    int before = xSamples;
    hookButtons = XINPUT_GAMEPAD_A;
    REQUIRE(reader.read(connected, false) == XINPUT_GAMEPAD_A && connected);
    REQUIRE(xSamples == before && vhSamples == 1001);
    REQUIRE(!hidLoads && !setupLoads);
    std::puts("[PASS] playstation_hid=0: zero HID/SetupAPI loads in 1001 reads, Xbox X/Y and ViceHook A delivered");
    // Positive control: the same reader must attempt PlayStation discovery when enabled.
    REQUIRE(reader.read(connected, true) == XINPUT_GAMEPAD_A && connected);
    REQUIRE(hidLoads == 1 && setupLoads == 1);
    // Stick deflection without face buttons sets outPadActive=true, while centered stick sets outPadActive=false.
    hookButtons = 0;
    xboxButtons = 0;
    xboxThumbLX = 0;
    bool padActive = true;
    REQUIRE(reader.read(connected, false, &padActive) == 0 && connected && !padActive);
    xboxThumbLX = 18000;
    REQUIRE(reader.read(connected, false, &padActive) == 0 && connected && padActive);
    std::puts("[PASS] playstation_hid=1: discovery attempted, no real device opened, stick activity detected");
}
