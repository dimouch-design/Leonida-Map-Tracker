#pragma once
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <d2d1_1.h>
#include <dcomp.h>
#include <wrl/client.h>
#include <atomic>
#include <filesystem>
#include <thread>
#include "app_state.h"
#include "input_controller.h"
#include "menu_mouse.h"
#include "minimap_cam.h"
#include "native_map_cam.h"
#include "redraw_gate.h"
#include "shared_state.h"
#include "single_instance.h"
#include "survey_desk.h"
#include "tile_manager.h"
#include "ui_renderer.h"

namespace lmap {

class OverlayWindow {
public:
    OverlayWindow() = default;
    ~OverlayWindow() { stop(); }

    void start(HINSTANCE hInst, const std::filesystem::path& baseDir, SharedBridge* bridge);
    void stop(bool insideDllMain = false);

    const Config& config() const { return m_state.cfg; }
    // Before start(): false while another copy of the mod is at work. Given back when the overlay thread ends.
    bool claimInstance() { return m_instance.claim(); }

private:
    void threadMain();
    bool createOverlayHwnd();
    bool initGraphics(int width, int height);  // all of it, or nothing
    bool createGraphics(int width, int height);
    bool resizeSwapChain(int width, int height);
    // Copy mode (no DirectComposition, as under Wine): the picture is drawn into a texture, read back
    // and given to the window with UpdateLayeredWindow, as ViceHook's own overlay does there.
    bool createCopyTargets(int width, int height);
    bool presentCopy();
    bool switchToCopyMode();  // a new window, with the style that mode needs
    void releaseGraphics();

    HWND findGameWindow() const;
    void syncToGameWindow();
    void setMenuMode(bool open, bool refocusGame = true);
    bool copyAsked();  // by the .ini, or for ReShade
    // DPI the picture is drawn at: the window's, times the size of the interface chosen in the menu
    float uiDpi() const { return m_dpi * std::clamp(m_state.cfg.uiScale, 0.5f, 2.0f); }
    bool graphicsReady() const { return m_d2dCtx && (m_swapChain || m_copyTexture); }
#ifndef _WIN32
    void drainPengvinNotifications();
    void syncPengvinMenuInput();
#endif

    static LRESULT CALLBACK wndProcStatic(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HINSTANCE m_hInst = nullptr;
    SharedBridge* m_bridge = nullptr;
    HWND m_hwnd = nullptr;
    HWND m_gameHwnd = nullptr;
    ATOM m_wndClass = 0;

    int m_width = 1280;
    int m_height = 720;
    float m_dpi = 96.0f;
    bool m_visible = false;
    ULONGLONG m_frontCheckMs = 0;      // next look at whether the overlay is still in front of the game (#24)
    int m_frontLogs = 0;
    bool m_graphicsSeen = false;  // made at least once: if not, this system may never show the overlay
    UINT m_swapChainFlags = 0;
    HANDLE m_frameLatencyWaitable = nullptr;
    bool m_latencyTokenConsumed = false;
    bool m_copyMode = false;           // the picture goes to the window by UpdateLayeredWindow
    bool m_compositionMissing = false;  // the last try failed at DirectComposition, not at the device
    bool m_replacingWindow = false;     // the old window's WM_DESTROY must not end the thread
    HDC m_copyDc = nullptr;
    HBITMAP m_copyBitmap = nullptr;
    HGDIOBJ m_copyOldBitmap = nullptr;
    void* m_copyBits = nullptr;

    Microsoft::WRL::ComPtr<ID3D11Device> m_d3dDevice;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_d3dCtx;
    Microsoft::WRL::ComPtr<IDXGIDevice> m_dxgiDevice;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> m_swapChain;
    Microsoft::WRL::ComPtr<ID2D1Factory1> m_d2dFactory;
    Microsoft::WRL::ComPtr<ID2D1Device> m_d2dDevice;
    Microsoft::WRL::ComPtr<ID2D1DeviceContext> m_d2dCtx;
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> m_d2dTarget;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> m_copyTexture;  // drawn into
    Microsoft::WRL::ComPtr<ID3D11Texture2D> m_copyStaging;  // read back from
    Microsoft::WRL::ComPtr<IDCompositionDevice> m_dcompDevice;
    Microsoft::WRL::ComPtr<IDCompositionTarget> m_dcompTarget;
    Microsoft::WRL::ComPtr<IDCompositionVisual> m_dcompVisual;

    OverlayAppState m_state;
    NativeMapCamReader m_mapCam;
    MinimapCamReader m_minimapCam;
    MinimapDelayBuffer m_minimapDelay;
    MinimapHudSway m_minimapSway;
    IconAtlasManager m_icons;
    UiRenderer m_ui;
    InputController m_input;
    MenuMouse m_menuMouse;
    bool m_escapeDown = false;  // pressed in the menu, not released yet
    bool m_clickFromHook = false;  // the message being handled is one the hook kept from the game
    RedrawGate m_redraw;
    SingleInstance m_instance;
    SurveyDesk m_surveys;

    std::atomic<bool> m_running{false};
    std::atomic<bool> m_cleanupDone{true};
    std::thread m_thread;
};

}  // namespace lmap
