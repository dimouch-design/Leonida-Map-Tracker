#include "ui_text.h"
#include "overlay_window.h"
#include "game_notice.h"
#include "blip_tracker.h"
#ifndef _WIN32
#include "pengvin.h"
#endif
#include "blip_text.h"
#include "loot_markers.h"
#include "rare_vehicles.h"
#include "gamersky_fold.h"
#include "reshade.h"
#include "game_build.h"
#include "collect_notice.h"
#include "setup_guide.h"
#include "update_check.h"
#include "overlay_style.h"
#include "key_conflicts.h"
#include "vicehook_dyn.h"
#include "tile_manager.h"
#include "icon_pixels.h"
#include <windowsx.h>
#include <shellapi.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <optional>
#include <unordered_map>

namespace lmap {

namespace {
constexpr wchar_t kOverlayClassName[] = L"LeonidaNativeMapOverlayWndClass";

bool pauseMapLiveOwned(bool nativeMapActive, bool gamePaused) {
#ifndef _WIN32
    // On PengVIn the elected script thread keeps ticking during the pause menu, while dllmain
    // holds Section 6 whenever nativeMapOpen is set, so the overlay exclusively owns live
    // pause-map edits while the map is open.
    (void)gamePaused;
    return nativeMapActive;
#else
    return nativeMapActive && gamePaused;
#endif
}

// Releases the game's pause-map hover/zoom blip lock when a live flush hides or reassigns
// the mod blip currently snapped by mapCam, avoiding stale tooltips and zoom jumps to parked slots.
class LockedBlipUnlocker {
public:
    void capture(const NativeMapCamReader& cam, const BlipTracker& tracker, bool pausedMap) {
        m_probeHandle = pausedMap ? cam.lockedBlipHandle() : 0u;
        m_before = m_probeHandle ? tracker.liveHandleState(m_probeHandle) : BlipTracker::LiveHandleState{};
    }

    void finish(const NativeMapCamReader& cam, const BlipTracker& tracker, bool pausedMap, double nowSec) {
        if (!pausedMap || !m_probeHandle) return;
        const auto after = tracker.liveHandleState(m_probeHandle);
        if (!BlipTracker::shouldUnlockBlip(m_before, after)) return;
        cam.unlockLockedBlip(m_probeHandle);
        m_pendingHandle = m_probeHandle;
        m_pendingUntilSec = nowSec + 0.10;
    }

    void tick(const NativeMapCamReader& cam, bool pausedMap, double nowSec) {
        if (!m_pendingHandle) return;
        if (!pausedMap || nowSec >= m_pendingUntilSec || cam.lockedBlipHandle() != m_pendingHandle) {
            m_pendingHandle = 0u;
            return;
        }
        cam.unlockLockedBlip(m_pendingHandle);
    }

private:
    uint32_t m_probeHandle = 0u;
    BlipTracker::LiveHandleState m_before{};
    uint32_t m_pendingHandle = 0u;
    double m_pendingUntilSec = 0.0;
};

struct FindGameCtx {
    DWORD pid = 0;
    HWND exclude = nullptr;
    HWND sgaMatch = nullptr;
    HWND bestFallback = nullptr;
    LONG bestArea = 0;
};

BOOL CALLBACK enumWindowsProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<FindGameCtx*>(lParam);
    if (hwnd == ctx->exclude || !IsWindowVisible(hwnd)) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != ctx->pid) return TRUE;

    wchar_t cls[128] = {};
    GetClassNameW(hwnd, cls, 128);
    if (_wcsicmp(cls, L"sgaWindowClass") == 0) {
        ctx->sgaMatch = hwnd;
        return FALSE;
    }
    if (wcsstr(cls, L"ViceHook") != nullptr || wcsstr(cls, L"Leonida") != nullptr) return TRUE;

    RECT rc{};
    if (GetClientRect(hwnd, &rc)) {
        LONG area = (rc.right - rc.left) * (rc.bottom - rc.top);
        if (area > ctx->bestArea && (rc.right - rc.left) >= 640 && (rc.bottom - rc.top) >= 360) {
            ctx->bestArea = area;
            ctx->bestFallback = hwnd;
        }
    }
    return TRUE;
}
}  // namespace

std::vector<std::filesystem::path> possibleGameDirs() {
    std::vector<std::filesystem::path> dirs;
    std::error_code ec;
    wchar_t exe[MAX_PATH * 2] = {};
    const DWORD len = GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)));
    if (len > 0 && len < std::size(exe)) dirs.push_back(std::filesystem::path(exe).parent_path());
    dirs.push_back(std::filesystem::current_path(ec));
    int count = 0;
    if (LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &count)) {
        for (int i = 1; i < count; ++i) {
            const std::filesystem::path arg(args[i]);
            if (std::filesystem::is_directory(arg, ec)) dirs.push_back(arg);
            else if (std::filesystem::is_regular_file(arg, ec)) dirs.push_back(arg.parent_path());
        }
        LocalFree(args);
    }
    return dirs;
}

void OverlayWindow::start(HINSTANCE hInst, const std::filesystem::path& baseDir, SharedBridge* bridge) {
    if (m_running.exchange(true)) return;
    m_hInst = hInst;
    m_bridge = bridge;
    m_state.baseDir = baseDir;
    m_state.iniPath = baseDir / "LeonidaNativeMap.ini";
    m_state.cfg.load(m_state.iniPath);
#ifdef _WIN32
    if (!m_state.cfg.playstationHid)
        vh::log("Map pad: playstation_hid=0, skipping direct HID scan, ViceHook and XInput enabled");
#endif
    m_state.cfg.resolveLanguage(m_state.langDir());
    m_state.texts.load(m_state.langDir(), m_state.cfg.uiLanguage);

    m_cleanupDone.store(false, std::memory_order_release);
    m_thread = std::thread([this]() {
        // An error that escapes (a file, memory) stops the overlay, not the game: uncaught, it would end the process
        try {
            threadMain();
        } catch (const std::exception& e) {
            vh::log("Overlay stopped by an error: %s", e.what());
        } catch (...) {
            vh::log("Overlay stopped by an unknown error");
        }
    });
}

void OverlayWindow::stop(bool insideDllMain) {
    if (m_running.exchange(false) && m_hwnd) {
        PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
    }
    if (insideDllMain) {
        for (int i = 0; i < 100 && !m_cleanupDone.load(std::memory_order_acquire); ++i) {
            Sleep(5);
        }
        if (m_thread.joinable()) m_thread.detach();
    } else {
        if (m_thread.joinable()) m_thread.join();
    }
}

namespace {
constexpr UINT kMsgGiveFocusBack = WM_APP + 1;

bool runningUnderWine() {
    static const bool wine = [] {
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        return ntdll && GetProcAddress(ntdll, "wine_get_version") != nullptr;
    }();
    return wine;
}
}  // namespace

HWND OverlayWindow::findGameWindow() const {
    if (m_gameHwnd && IsWindow(m_gameHwnd) && IsWindowVisible(m_gameHwnd)) {
        return m_gameHwnd;
    }
    FindGameCtx ctx{};
    ctx.pid = GetCurrentProcessId();
    ctx.exclude = m_hwnd;
    EnumWindows(enumWindowsProc, reinterpret_cast<LPARAM>(&ctx));
    return ctx.sgaMatch ? ctx.sgaMatch : ctx.bestFallback;
}

bool OverlayWindow::createOverlayHwnd() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wndProcStatic;
    wc.hInstance = m_hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kOverlayClassName;

    if (!m_wndClass) {  // a second window (copy mode) uses the same class
        m_wndClass = RegisterClassExW(&wc);
        if (!m_wndClass && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            vh::log("RegisterClassExW failed: %lu", GetLastError());
            return false;
        }
    }

    // Copied window (Proton, #8): owned by the game's window, as ViceHook does under Wine. X11 then gets
    // WM_TRANSIENT_FOR and keeps the window above the game; without an owner it stays behind it.
    // Only there: on Windows a window owned by another thread's window shares its input queue with the game.
    HWND owner = m_copyMode && runningUnderWine() && m_gameHwnd && IsWindow(m_gameHwnd) ? m_gameHwnd : nullptr;
    m_hwnd = CreateWindowExW(overlayExStyle(false, m_copyMode), kOverlayClassName, L"LeonidaNativeMapOverlay",
                             WS_POPUP, 0, 0, m_width, m_height,
                             owner, nullptr, m_hInst, this);
    if (m_hwnd) applyOverlayStyle(m_hwnd, false, m_copyMode);
    return m_hwnd != nullptr;
}

bool OverlayWindow::copyAsked() {
    const int asked = m_state.cfg.overlayCopy;
    if (!copyWanted(asked, asked < 0 && reshadeLoaded())) return false;
    vh::log("Overlay: the picture is copied to the window (%s)", asked > 0 ? "overlay_copy=1" : "ReShade is loaded; overlay_copy=0 in the .ini refuses it");
    return true;
}

bool OverlayWindow::initGraphics(int width, int height) {
    if (!m_copyMode && copyAsked() && !switchToCopyMode()) return false;  // ReShade came after the start
    if (createGraphics(width, height)) {
#ifndef _WIN32
        lmap_pv::setOverlayGraphicsReady(true);
#endif
        return m_graphicsSeen = true;
    }
    releaseGraphics();  // nothing half made is ever drawn with
    if (!m_copyMode && m_compositionMissing) {
        vh::log("Overlay: no DirectComposition here (Wine or Proton?), the picture is copied to the window instead");
        if (switchToCopyMode() && createGraphics(width, height)) {
#ifndef _WIN32
            lmap_pv::setOverlayGraphicsReady(true);
#endif
            return m_graphicsSeen = true;
        }
        releaseGraphics();
    }
    return false;
}

bool OverlayWindow::switchToCopyMode() {
    releaseGraphics();
    m_copyMode = true;
    if (m_hwnd) {
        m_replacingWindow = true;
        DestroyWindow(m_hwnd);
        m_replacingWindow = false;
        m_hwnd = nullptr;
    }
    m_visible = false;
    return createOverlayHwnd();
}

bool OverlayWindow::createGraphics(int width, int height) {
    releaseGraphics();
    m_width = std::max(64, width);
    m_height = std::max(64, height);

    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    D3D_FEATURE_LEVEL outLevel{};
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
                                   levels, 2, D3D11_SDK_VERSION,
                                   &m_d3dDevice, &outLevel, &m_d3dCtx);
    if (FAILED(hr)) {
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags,
                               levels, 2, D3D11_SDK_VERSION,
                               &m_d3dDevice, &outLevel, &m_d3dCtx);
        if (FAILED(hr)) return false;
    }

    if (FAILED(m_d3dDevice.As(&m_dxgiDevice))) return false;
    m_compositionMissing = false;
    if (!m_copyMode) {
        Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
        Microsoft::WRL::ComPtr<IDXGIFactory2> factory;
        if (FAILED(m_dxgiDevice->GetAdapter(&adapter))) return false;
        if (FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) return false;

        DXGI_SWAP_CHAIN_DESC1 scDesc{};
        scDesc.Width = static_cast<UINT>(m_width);
        scDesc.Height = static_cast<UINT>(m_height);
        scDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        scDesc.SampleDesc.Count = 1;
        scDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        scDesc.BufferCount = 2;
        scDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        scDesc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        scDesc.Scaling = DXGI_SCALING_STRETCH;
        scDesc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

        m_swapChainFlags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        if (FAILED(factory->CreateSwapChainForComposition(m_dxgiDevice.Get(), &scDesc, nullptr, &m_swapChain))) {
            scDesc.Flags = 0;
            m_swapChainFlags = 0;
            if (FAILED(factory->CreateSwapChainForComposition(m_dxgiDevice.Get(), &scDesc, nullptr, &m_swapChain))) {
                m_compositionMissing = true;
                return false;
            }
        }

        if (m_swapChainFlags & DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT) {
            Microsoft::WRL::ComPtr<IDXGISwapChain2> sc2;
            if (SUCCEEDED(m_swapChain.As(&sc2))) {
                sc2->SetMaximumFrameLatency(1);
                m_frameLatencyWaitable = sc2->GetFrameLatencyWaitableObject();
            }
        }

        m_compositionMissing = true;  // until the last step of it
        if (FAILED(DCompositionCreateDevice(m_dxgiDevice.Get(), IID_PPV_ARGS(&m_dcompDevice)))) return false;
        if (FAILED(m_dcompDevice->CreateTargetForHwnd(m_hwnd, TRUE, &m_dcompTarget))) return false;
        if (FAILED(m_dcompDevice->CreateVisual(&m_dcompVisual))) return false;
        m_dcompVisual->SetContent(m_swapChain.Get());
        m_dcompTarget->SetRoot(m_dcompVisual.Get());
        m_dcompDevice->Commit();
        m_compositionMissing = false;
    }

    D2D1_FACTORY_OPTIONS opts{};
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1),
                                 &opts, reinterpret_cast<void**>(m_d2dFactory.GetAddressOf())))) return false;
    if (FAILED(m_d2dFactory->CreateDevice(m_dxgiDevice.Get(), &m_d2dDevice))) return false;
    if (FAILED(m_d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &m_d2dCtx))) return false;

    if (!(m_copyMode ? createCopyTargets(m_width, m_height) : resizeSwapChain(m_width, m_height))) return false;

    m_icons.init(m_state.baseDir, m_d2dCtx.Get());
#ifdef _MSC_VER
    BOOL moving = TRUE;  // Windows' own setting for those who want nothing to move
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &moving, 0);
    m_ui.setMotion(moving != FALSE);
#else
    m_ui.setMotion(true);
#endif
    return m_ui.init(m_d2dFactory.Get(), m_d2dCtx.Get());
}

bool OverlayWindow::resizeSwapChain(int width, int height) {
    if (m_copyMode) return createCopyTargets(width, height);
    m_redraw.reset();
    if (!m_swapChain || !m_d2dCtx) return false;
    m_width = std::max(64, width);
    m_height = std::max(64, height);

    m_d2dCtx->SetTarget(nullptr);
    m_d2dTarget.Reset();

    if (FAILED(m_swapChain->ResizeBuffers(2, static_cast<UINT>(m_width), static_cast<UINT>(m_height),
                                          DXGI_FORMAT_B8G8R8A8_UNORM, m_swapChainFlags))) return false;

    Microsoft::WRL::ComPtr<IDXGISurface> surface;
    if (FAILED(m_swapChain->GetBuffer(0, IID_PPV_ARGS(&surface)))) return false;

    UINT dpi = GetDpiForWindow(m_hwnd);
    if (dpi < 72 || dpi > 384) dpi = 96;
    m_dpi = static_cast<float>(dpi);

    D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        m_dpi, m_dpi);
    if (FAILED(m_d2dCtx->CreateBitmapFromDxgiSurface(surface.Get(), &bp, &m_d2dTarget))) return false;

    m_d2dCtx->SetTarget(m_d2dTarget.Get());
    m_d2dCtx->SetDpi(m_dpi, m_dpi);
    return true;
}

namespace {
void releaseCopyBitmap(HDC& dc, HBITMAP& bitmap, HGDIOBJ& old, void*& bits) {
    if (dc && old) SelectObject(dc, old);
    if (bitmap) DeleteObject(bitmap);
    if (dc) DeleteDC(dc);
    dc = nullptr;
    bitmap = nullptr;
    old = nullptr;
    bits = nullptr;
}
}  // namespace

bool OverlayWindow::createCopyTargets(int width, int height) {
    m_redraw.reset();
    if (!m_d3dDevice || !m_d2dCtx) return false;
    m_width = std::max(64, width);
    m_height = std::max(64, height);

    m_d2dCtx->SetTarget(nullptr);
    m_d2dTarget.Reset();
    m_copyTexture.Reset();
    m_copyStaging.Reset();
    releaseCopyBitmap(m_copyDc, m_copyBitmap, m_copyOldBitmap, m_copyBits);

    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(m_width);
    td.Height = static_cast<UINT>(m_height);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(m_d3dDevice->CreateTexture2D(&td, nullptr, &m_copyTexture))) return false;
    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(m_d3dDevice->CreateTexture2D(&td, nullptr, &m_copyStaging))) return false;

    Microsoft::WRL::ComPtr<IDXGISurface> surface;
    if (FAILED(m_copyTexture.As(&surface))) return false;

    UINT dpi = GetDpiForWindow(m_hwnd);
    if (dpi < 72 || dpi > 384) dpi = 96;
    m_dpi = static_cast<float>(dpi);

    D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        m_dpi, m_dpi);
    if (FAILED(m_d2dCtx->CreateBitmapFromDxgiSurface(surface.Get(), &bp, &m_d2dTarget))) return false;
    m_d2dCtx->SetTarget(m_d2dTarget.Get());
    m_d2dCtx->SetDpi(m_dpi, m_dpi);

    // The window's copy: premultiplied BGRA, top row first, as UpdateLayeredWindow wants it
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = m_width;
    bi.bmiHeader.biHeight = -m_height;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    HDC screen = GetDC(nullptr);
    m_copyDc = CreateCompatibleDC(screen);
    ReleaseDC(nullptr, screen);
    if (!m_copyDc) return false;
    m_copyBitmap = CreateDIBSection(m_copyDc, &bi, DIB_RGB_COLORS, &m_copyBits, nullptr, 0);
    if (!m_copyBitmap || !m_copyBits) return false;
    m_copyOldBitmap = SelectObject(m_copyDc, m_copyBitmap);
    return true;
}

bool OverlayWindow::presentCopy() {
    if (!m_copyTexture || !m_copyStaging || !m_copyBits || !m_hwnd) return false;
    m_d3dCtx->CopyResource(m_copyStaging.Get(), m_copyTexture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(m_d3dCtx->Map(m_copyStaging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
    const size_t rowBytes = static_cast<size_t>(m_width) * 4;
    auto* dst = static_cast<uint8_t*>(m_copyBits);
    const auto* src = static_cast<const uint8_t*>(mapped.pData);
    for (int y = 0; y < m_height; ++y) {
        std::memcpy(dst + static_cast<size_t>(y) * rowBytes, src + static_cast<size_t>(y) * mapped.RowPitch, rowBytes);
    }
    m_d3dCtx->Unmap(m_copyStaging.Get(), 0);

    POINT from{0, 0};
    SIZE size{m_width, m_height};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    static int failures = 0;
    if (!UpdateLayeredWindow(m_hwnd, nullptr, nullptr, &size, m_copyDc, &from, 0, &blend, ULW_ALPHA) && failures++ < 3) {
        vh::log("Overlay: the picture could not be given to the window (%lu)", GetLastError());
    }
    return true;
}

void OverlayWindow::releaseGraphics() {
    m_state.board.saveNow();
    m_ui.shutdown();
    m_icons.shutdown();
    if (m_frameLatencyWaitable) {
        CloseHandle(m_frameLatencyWaitable);
        m_frameLatencyWaitable = nullptr;
    }
    m_swapChainFlags = 0;
    m_latencyTokenConsumed = false;
    m_d2dTarget.Reset();
    m_copyTexture.Reset();
    m_copyStaging.Reset();
    releaseCopyBitmap(m_copyDc, m_copyBitmap, m_copyOldBitmap, m_copyBits);
    m_d2dCtx.Reset();
    m_d2dDevice.Reset();
    m_d2dFactory.Reset();
    m_dcompVisual.Reset();
    m_dcompTarget.Reset();
    m_dcompDevice.Reset();
    m_swapChain.Reset();
    m_dxgiDevice.Reset();
    m_d3dCtx.Reset();
    m_d3dDevice.Reset();
#ifndef _WIN32
    lmap_pv::setOverlayGraphicsReady(false);
#endif
}

#ifndef _WIN32
namespace {
bool isPauseMapNavKey(UINT vk) {
    static constexpr UINT kNavKeys[] = {
        'W', 'A', 'S', 'D', 'Q', 'E',
        VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_PRIOR, VK_NEXT,
    };
    for (UINT nav : kNavKeys) {
        if (vk == nav) return true;
    }
    return false;
}

void addMenuModKey(lmap_pv::MenuInputState& st, UINT vk, bool allowNavKey = false) {
    if (vk == 0 || vk >= 256) return;
    if (!allowNavKey && isPauseMapNavKey(vk)) return;
    const uint8_t key = static_cast<uint8_t>(vk);
    for (uint8_t i = 0; i < st.modKeyCount; ++i) {
        if (st.modKeys[i] == key) return;
    }
    if (st.modKeyCount < lmap_pv::MenuInputState::kMaxModKeys) {
        st.modKeys[st.modKeyCount++] = key;
    }
}
void addPauseMenuModKeys(lmap_pv::MenuInputState& st, const Config& cfg) {
    addMenuModKey(st, VK_ESCAPE, true);
    addMenuModKey(st, VK_OEM_2);  // '/' opens search
    addMenuModKey(st, 'H');       // Toggle found markers in the menu
    const DelayKeys delay = delayKeys();
    addMenuModKey(st, delay.minus);
    addMenuModKey(st, delay.plus);
    for (int i = 0; i < kKeyActions; ++i) {
        const auto action = static_cast<KeyAction>(i);
        if (action == KeyAction::Photo) continue;
        if (action == KeyAction::Source && !cfg.sourceChoice()) continue;
        const bool essential = (action == KeyAction::Menu || action == KeyAction::Overlay);
        addMenuModKey(st, cfg.key(action), essential);
    }
}
}  // namespace

void OverlayWindow::drainPengvinNotifications() {
    std::string pvNotify;
    while (lmap_pv::takeOverlayNotification(pvNotify)) {
        const std::wstring text = MapDataStore::utf8ToWide(pvNotify);
        // Deduplicate against the overlay toast just shown by the mod, while rendering script notices with full Unicode fonts.
        if (!text.empty() && !(m_state.toastTimer > 0.0 && m_state.toastText == text)) {
            m_state.showToast(text, 3.0);
        }
    }
}

void OverlayWindow::syncPengvinMenuInput() {
    lmap_pv::MenuInputState st{};
    const bool onPauseMap = m_state.nativeMap.active && !m_state.setupOpen;
    st.textInputActive = m_state.setupOpen || m_state.keyCapture >= 0 || m_state.typingText();
    st.passthroughMap = m_state.menuOpen && onPauseMap && !st.textInputActive;
    st.draggingPanel = m_input.draggingPanel();
    addPauseMenuModKeys(st, m_state.cfg);
    const float s = uiDpi() / 96.0f;
    const auto toPxRect = [s](const D2D1_RECT_F& r) -> lmap_pv::MenuInputRect {
        return {r.left * s, r.top * s, r.right * s, r.bottom * s};
    };
    if (m_state.menuOpen) {
        st.panels[0] = toPxRect(m_state.menuRect);
        if (m_state.activeDetailMarker().valid()) st.panels[1] = toPxRect(m_state.detailRect);
        if (m_state.cfg.showTracker && m_state.cfg.overlayEnabled) st.panels[2] = toPxRect(m_state.trackerRect);
        if (!m_state.nativeMap.active && m_state.cfg.showNearbyHud) st.panels[3] = toPxRect(m_state.nearbyRect);
    }
    lmap_pv::setMenuInputState(st);
}
#endif

void OverlayWindow::setMenuMode(bool open, bool refocusGame) {
    if (m_state.menuOpen == open) return;
    if (open && !graphicsReady()) {  // an unseen menu would keep the keyboard
        if (!m_graphicsSeen) vh::notify(MapDataStore::wideToUtf8(m_state.texts.text("game.no_graphics")));
        return;
    }
    m_state.menuOpen = open;
    m_escapeDown = false;
    m_state.searchFocused = false;
    m_state.leavePresetEditing();
    m_state.leaveNote(true);
    // An installation from before the guide: asked once about updates, when the player opens the menu
    if (open && !m_state.setupOpen && m_state.cfg.setupDone && m_state.cfg.updateCheck < 0) startSetup(m_state, true);
    if (m_bridge) {
        m_bridge->menuOpen.store(open, std::memory_order_release);
    }
#ifndef _WIN32
    // Sync passthrough state before SetForegroundWindow takes focus, preventing a spurious block_title on the pause map.
    syncPengvinMenuInput();
#endif

    if (!m_hwnd) return;
    applyOverlayStyle(m_hwnd, open, m_copyMode);
    if (open) {
        ShowWindow(m_hwnd, SW_SHOW);
        SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED);
        SetForegroundWindow(m_hwnd);
        SetFocus(m_hwnd);
        m_visible = true;
        m_menuMouse.start(m_hwnd);
        MenuMouse::tellRawInput();
    } else {
        m_menuMouse.stop();
        SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        if (refocusGame && m_gameHwnd && IsWindow(m_gameHwnd)) {
            SetForegroundWindow(m_gameHwnd);
        }
    }
}

void OverlayWindow::syncToGameWindow() {
    m_gameHwnd = findGameWindow();
    if (!m_gameHwnd || !m_hwnd) return;

    HWND fg = GetForegroundWindow();
    DWORD fgPid = 0;
    if (fg) GetWindowThreadProcessId(fg, &fgPid);
    bool ourProcActive = (fgPid == GetCurrentProcessId()) && !IsIconic(m_gameHwnd);

    // Another program has the focus: close the menu without taking the focus back, or its keyboard block
    // and the hidden menu would stay behind the game when the player comes back.
    if (!ourProcActive && m_state.menuOpen) {
        setMenuMode(false, false);
    }

    const bool needDraw = m_state.windowWanted();
    // Without its graphics the window is not see-through but white, over the whole game (Proton, #8)
    bool shouldShow = ourProcActive && needDraw && graphicsReady();
    if (shouldShow != m_visible) {
        ShowWindow(m_hwnd, shouldShow ? (m_state.menuOpen ? SW_SHOW : SW_SHOWNOACTIVATE) : SW_HIDE);
        m_visible = shouldShow;
    }
    if (!shouldShow) return;

    // The game's window can come back in front of the overlay (a game that sets itself "always on top" when it
    // takes the focus back, after Alt+Tab or the mod's menu): the icons are drawn but hidden behind it (#24).
    // Looked at four times a second; the menu open, the overlay has the focus and is in front already.
    if (!m_state.menuOpen && m_gameHwnd != m_hwnd) {
        const ULONGLONG nowMs = GetTickCount64();
        if (nowMs >= m_frontCheckMs) {
            m_frontCheckMs = nowMs + 250;
            if (!windowAbove(m_hwnd, m_gameHwnd)) {
                SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                if (m_frontLogs < 5) {
                    ++m_frontLogs;
                    const bool gameTopmost = (GetWindowLongPtrW(m_gameHwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
                    vh::log("Overlay: was behind the game's window, put back in front (game window always on top: %s, now in front: %s)",
                            gameTopmost ? "yes" : "no", windowAbove(m_hwnd, m_gameHwnd) ? "yes" : "no");
                }
            }
        }
    }

    RECT cr{};
    if (!GetClientRect(m_gameHwnd, &cr)) return;
    POINT tl{cr.left, cr.top};
    POINT br{cr.right, cr.bottom};
    ClientToScreen(m_gameHwnd, &tl);
    ClientToScreen(m_gameHwnd, &br);

    int w = std::max(64, static_cast<int>(br.x - tl.x));
    int h = std::max(64, static_cast<int>(br.y - tl.y));

    RECT cur{};
    GetWindowRect(m_hwnd, &cur);
    if (cur.left != tl.x || cur.top != tl.y || (cur.right - cur.left) != w || (cur.bottom - cur.top) != h) {
        SetWindowPos(m_hwnd, HWND_TOPMOST, tl.x, tl.y, w, h,
                     SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
    const UINT dpi = GetDpiForWindow(m_hwnd);
    if (w != m_width || h != m_height || (dpi >= 72 && dpi <= 384 && dpi != m_dpi)) {
        if (!resizeSwapChain(w, h)) releaseGraphics();  // made again by the loop
    }
}

void OverlayWindow::threadMain() {
    struct DoneGuard {
        std::atomic<bool>& flag;
        SingleInstance& instance;
        ~DoneGuard() {
            instance.release();
            flag.store(true, std::memory_order_release);
        }
    } doneGuard{m_cleanupDone, m_instance};

    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    m_state.data.loadAll(m_state.baseDir);
    m_state.board.load(m_state.baseDir);
    m_state.data.applyCalibration(m_state.cfg.cal);
    m_state.loadMarkerLanguage();
    foldGamersky(m_state.data, m_state.cfg, m_state.iniPath, ProgressStore::now());
    if (const int mirrored = m_state.data.syncTwins(); mirrored > 0) {
        vh::log("Progress: %d marker(s) ticked, the same object being found at another of its places", mirrored);
    }
    GameItemMap gameItems;
    const bool hasGameItems = gameItems.load(m_state.baseDir / "data" / "game_items.txt");
    if (m_bridge) m_bridge->gameSyncEnabled.store(m_state.cfg.gameSync, std::memory_order_relaxed);
    LearnedItems learnedItems;
    std::vector<ClosedPlace> closedPlaces;  // as the game last told them
    size_t closedLearnt = 0;
    constexpr double kLearnMaxDist = 25.0;  // a farther match ticks the marker but is not remembered
    learnedItems.load(m_state.baseDir / "learned_items.txt");
    vh::log("Game sync: %zu known items, %zu learnt by position, %s", gameItems.items().size(),
            learnedItems.size(), m_state.cfg.gameSync ? "enabled" : "disabled in settings");
    m_surveys.init(m_state, gameItems);
    vh::log("Cards: %zu pictures delivered with the mod", m_state.loadShippedPhotos());
    std::vector<RuntimeRefineTarget> refineCatalog;
    if (hasGameItems) {
        refineCatalog.reserve(1900);
        for (const auto& item : gameItems.items()) {
            std::string key;
            if ((item.kind == 'c' || item.kind == 'g' || item.kind == 'r' || item.kind == 't' || item.kind == 'b') &&
                item.progressKey.rfind("mg:", 0) == 0) {
                key = item.progressKey;
            } else if (item.kind == 'j' || item.kind == 'p' || item.kind == 'q') {
                if (const std::string* learnt = learnedItems.find(item.hash); learnt && learnt->rfind("mg:", 0) == 0) {
                    key = *learnt;
                }
            }
            if (key.empty()) continue;
            const Marker* m = m_state.data.getMarker(m_state.data.refOf(key));
            if (!m) continue;
            const uint32_t qHash = (item.kind == 'b' && item.statOwner != 0) ? item.statOwner : item.hash;
            refineCatalog.push_back({item.hash, item.kind, key, m->wx, m->wy, m->wz, m->hasWz, qHash, m->exact3d});
        }
    }
    const auto buildRefineExcluded = [&]() {
        std::unordered_set<uint32_t> excl;
        excl.reserve(refineCatalog.size());
        for (const auto& rt : refineCatalog) {
            const Marker* m = m_state.data.getMarker(m_state.data.refOf(rt.progressKey));
            if (!m || m->collectedCached || m->moved) excl.insert(rt.hash);
        }
        return excl;
    };
    if (m_bridge && !refineCatalog.empty()) {
        auto targetsCopy = refineCatalog;
        m_bridge->setRefineTargets(std::move(targetsCopy), buildRefineExcluded());
    }
    std::vector<RuntimeRefinedCoord> refinedCoords;
    size_t lastProgressCount = m_state.data.progress.collected.size();
    std::vector<uint32_t> foundHashes, foundLive;
    std::vector<std::string> foundKeys;
    GameSyncResolver gameSyncResolver;
    std::vector<SharedBridge::FoundAt> foundAt;
    int positionMarked = 0;
    double minimapNextSec = 0.0;
    MinimapRenderer lastRenderer = MinimapRenderer::None;
    MapPinView lastView{};
    bool fading = false;
    uint64_t lastCollection = 0;
    bool hadLiveWorld = false;
    bool liveHitsActive = false;
    std::unordered_set<uint64_t> nearbyIds, nextNearby;
    std::vector<MapDataStore::NearbyMarker> radarCandidates;
    bool nearbyDirty = false;
    std::vector<uint8_t> filterKey, previousFilters;
    int lastDistrict = -2;
    MapSource mapSource{};
    bool filtersDirty = false;
    auto labelLanguage = m_state.cfg.uiLanguage;
    std::optional<std::unordered_map<uint64_t, std::string>> pendingLabels;
    std::shared_ptr<const MapHeightGrid> pinRelief;  // the relief the pins' heights were read on
    bool haveHeights = false, pendingHeights = false;
    auto& pinSelection = m_state.pauseSelection;
    bool hadOverflow = false;
    int lastCount = -1, lastRange = -1;
    double nextRadarSec = 0;
    MapSource lastSource{};
    bool minimapPublished = false;
    using PinPool = SharedBridge::PinPool;
    PinPool lastPool = PinPool::Legacy;
    std::vector<MapDataStore::NearbyMarker> minimapNear;
    std::vector<MapDataStore::NearbyMarker> pauseSelection;
    std::vector<SharedBridge::GamePin> gamePins;
    // Under VISE: the theme's atlas as pixels, and each category's icon cut from it once
    std::vector<uint8_t> viseAtlas;
    int viseAtlasW = 0, viseAtlasH = 0, viseAtlasIndex = -1;
    bool viseAtlasRead = false;
    std::unordered_map<std::string, std::shared_ptr<const IconPixels>> viseIcons;
    std::unordered_map<std::string, std::shared_ptr<const IconFamily>> families;
    const float initialOpacity = m_state.cfg.overlayOpacity;
    // Marker -> its game item, for the text of the game's card on the blip
    std::unordered_map<std::string, std::pair<char, uint32_t>> itemOfKey;
    for (const auto& item : gameItems.items()) {
        if (item.kind == 'c' || item.kind == 'k' || item.kind == 'g' ||
            item.kind == 'b' || item.kind == 'M' || item.kind == 'F') {
            itemOfKey.emplace(item.progressKey, std::make_pair(item.kind, item.hash));
        }
    }
    // Research (cursor_probe=2): while the map is open, five times a second, the floats of the map
    // camera and map manager objects that changed, with the mouse position, to cursor_probe.txt
    constexpr size_t kProbeBytes = 0x1000;
    std::vector<float> probeCam(kProbeBytes / 4), probeMgr(kProbeBytes / 4), probePrevCam, probePrevMgr;
    std::ofstream probeOut;
    double probeNextSec = 0.0;
    int probeLines = 0;
    if (m_state.cfg.cursorProbe >= 2) {
        probeOut.open(m_state.baseDir / "cursor_probe.txt", std::ios::trunc);
        vh::log("Cursor probe: writing cursor_probe.txt while the map is open");
    }
    MinimapIconRules iconRules;
    if (!iconRules.load(m_state.baseDir / "data" / "minimap_icons.txt")) iconRules.loadDefaults();
    vh::log("Minimap blips: %zu icon rule(s)", iconRules.rules().size());
    if (m_state.cfg.minimapRenderer() == MinimapRenderer::Game) {
        vh::log("Minimap blips: up to %d within %d m, style %s",
                m_state.cfg.minimapBlips, m_state.cfg.minimapBlipRange, m_state.cfg.minimapBlipStyle.c_str());
    }
    if (m_bridge) {
        m_mapCam.init(m_bridge->gameBase, m_bridge->gameVersion);
        m_minimapCam.init(m_mapCam.base(), m_mapCam.verified());
    }
    std::string trueKeysShared;  // still to be told, once per installation
    if (trueKeysIn(possibleGameDirs())) {
        const std::string shared = keysSharedWithTrueKeys(m_state.cfg);
        vh::log("TrueKeys is installed, keys used by both mods: %s", shared.empty() ? "none" : shared.c_str());
        if (!m_state.cfg.trueKeysTold) trueKeysShared = shared;
    }
    m_input.setCallbacks([this](bool open) { setMenuMode(open); });

    const auto stopping = [this] {
        if (m_bridge && m_instance.stopAsked()) m_bridge->shutdownRequested.store(true, std::memory_order_release);
        return !m_running.load() || (m_bridge && m_bridge->shutdownRequested.load());
    };
    for (int i = 0; i < 150 && !stopping(); ++i) {
        m_gameHwnd = findGameWindow();
        if (m_gameHwnd) break;
        Sleep(100);
    }
    if (stopping()) {
        CoUninitialize();
        return;
    }

    m_copyMode = copyAsked();
    if (!createOverlayHwnd()) {
        CoUninitialize();
        return;
    }

    RECT cr{};
    int initW = 1920, initH = 1080;
    if (m_gameHwnd && GetClientRect(m_gameHwnd, &cr)) {
        initW = std::max(640, static_cast<int>(cr.right - cr.left));
        initH = std::max(360, static_cast<int>(cr.bottom - cr.top));
    }

    if (!initGraphics(initW, initH)) vh::log("Overlay: the graphics could not be prepared, no map or menu from this mod until they are");

    vh::log("LeonidaNativeMap overlay ready (%dx%d, DPI=%.0f, waitable=%d, copy=%d, syncDelay=%dms). Menu=%s, Toggle=%s",
            m_width, m_height, m_dpi, m_frameLatencyWaitable ? 1 : 0, m_copyMode ? 1 : 0, m_state.cfg.syncDelayMs,
            m_state.cfg.menuKeyName.c_str(), m_state.cfg.overlayToggleKeyName.c_str());

    auto lastTime = std::chrono::steady_clock::now();
    MapProjectionExtent projectionExtent;
    bool mapCursorLogged = false;  // for this opening of the map
    int mapCursorLines = 0;
    float loggedProjectionW = 0.0f, loggedProjectionH = 0.0f;
    MSG msg{};
    // Between two looks at a still map. A plain Sleep can last 16 ms: the first frame of a move would be late
    HANDLE shortWait = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    long drawn = 0, leftAsIs = 0;
    int drawLogs = 0;
    UpdateCheck updates;
    bool updatesAsked = false, updateTold = false;
    bool settingsTold = !m_state.cfg.unread && !m_state.cfg.unreadable;  // the .ini held or unreadable: said once
    double mapOpenSec = 0.0;  // how long the map has been open
    bool setupOffered = false;
    CollectNotice collectNotice;
    double awardNextSec = 0.0;
    auto awardRevision = m_state.data.collectionRevision;
    size_t achievementsSeen = 0;      // of board.achievementNews: the others wait for the mod's own message
    bool achievementsLogged = false;
    std::vector<std::string> noticesBack;  // those the game would not show
    uint32_t saveLoads = 0;
    const auto overlayOpen = [this] {  // the window is over the game anyway
        return m_state.nativeMap.active || m_state.menuOpen || m_state.cfg.showNearbyHud;
    };
    bool wasOverlayOpen = false;
    AutoSyncDelay autoSync;
    int loggedDelayMs = -1;
    bool loggedFrameGen = false;
    bool frameGen = false;
#ifdef LMAP_RESEARCH
    double radarProbeSec = 0.0;
#endif
    uint64_t lastTick = 0;
    double lastTickSec = 0.0;
#ifdef LMAP_RESEARCH
    int radarProbes = 0;
#endif
    double frameGenCheckSec = 0.0;
    bool maskExpanded = false;
    MapPanels maskedPanels{};
    float maskW = 0, maskH = 0;
    LockedBlipUnlocker blipUnlocker;

    // Less and less often, up to a minute: a system that cannot show the overlay would make a device each time for nothing
    constexpr double kGraphicsWaitSec = 2.0, kGraphicsMaxWaitSec = 60.0;
    double graphicsWaitSec = kGraphicsWaitSec, graphicsRetrySec = 0.0, progressRetrySec = 0.0, playedSec = 0.0;
    bool unsupportedTold = false, oldCopy = false, oldCopyTold = false;
    double oldCopyNextSec = 0.0;
    if (m_bridge) m_state.unsupportedGame = unsupportedGameBuild(m_bridge->gameVersion);

    while (!stopping()) {
        // Wait for previous flip scanout BEFORE sampling camera so our matrix timestamp has minimal jitter
        if (m_visible && m_frameLatencyWaitable && !m_latencyTokenConsumed) {
            if (WaitForSingleObjectEx(m_frameLatencyWaitable, 50, TRUE) == WAIT_OBJECT_0) {
                m_latencyTokenConsumed = true;
            }
        }

        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                m_running.store(false);
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!m_running.load()) break;

        auto now = std::chrono::steady_clock::now();
        double nowSec = std::chrono::duration<double>(now.time_since_epoch()).count();
        double dt = std::chrono::duration<double>(now - lastTime).count();
        dt = std::clamp(dt, 0.001, 0.05);
        lastTime = now;

        // Read the live native world map camera with tear-free check + latency compensation
        if (m_state.cfg.autoSync) {
            if (nowSec >= frameGenCheckSec) {
                frameGen = frameGenLoaded();
                frameGenCheckSec = nowSec + 2.0;
            }
            if (autoSync.update(nowSec, m_mapCam.gameFrameSec(), m_mapCam.gameFrameSamples(), frameGen)) {
                m_state.autoSyncDelayMs = autoSync.valueMs();
                if (syncDelayWorthLog(loggedDelayMs, autoSync.valueMs(), frameGen != loggedFrameGen)) {
                    loggedDelayMs = autoSync.valueMs();
                    loggedFrameGen = frameGen;
                    vh::log("Auto sync delay: %d ms (game frame %.1f ms, frame generation library %s)",
                            loggedDelayMs, m_mapCam.gameFrameSec() * 1000.0, frameGen ? "loaded" : "not loaded");
                }
            }
        }
        m_mapCam.pollSynced(nowSec, m_state.syncDelayMs(), m_state.nativeMap);
        m_state.liveHeightGrid = m_mapCam.heightGrid().get();
        if (m_bridge) {
            m_bridge->nativeMapOpen.store(m_state.nativeMap.active, std::memory_order_release);
        }

        // Game progress sync: hashes found by the script thread's scan. 'p' items come without a
        // position when they were already found at load: only their learnt marker, or a whole pool
        // the game reports complete, can be ticked then.
        if (m_bridge) {
            if (m_state.menuOpen || m_state.nativeMap.active || m_state.padMenuOpen) {
                m_state.gameProgress = m_bridge->readGameProgress();
                m_state.refreshDistrictFocus();
            }
            m_state.viseFound = m_bridge->viseIcons.load(std::memory_order_acquire);
            if (m_bridge->takeGamePins(gamePins)) {
                m_state.setGamePins(gamePins);
                m_redraw.reset();
            }
            if (m_bridge->saveReloaded.exchange(false, std::memory_order_acq_rel)) {
                gameSyncResolver = GameSyncResolver{};
                if (!refineCatalog.empty()) m_bridge->setRefineExcluded(buildRefineExcluded());
            }
            // The list again when a place's marker has just been learnt: it may be one of them
            if (hasGameItems && (m_bridge->takeClosedPlaces(closedPlaces) || (!closedPlaces.empty() && closedLearnt != learnedItems.size()))) {
                closedLearnt = learnedItems.size();
                std::vector<std::pair<std::string, int>> closed;
                for (const auto& place : closedPlaces) {
                    const GameItem* item = gameItems.find(place.hash);
                    const std::string* key = !item ? nullptr : item->kind == 'q' ? learnedItems.find(place.hash) : &item->progressKey;
                    if (key) closed.emplace_back(*key, place.reopenMinute);
                }
                m_state.data.setClosed(closed);
                m_redraw.reset();
            }
            refinedCoords.clear();
            m_bridge->takeRefinedCoords(refinedCoords);
            if (!refinedCoords.empty()) {
                bool anyRefined = false;
                for (const auto& rc : refinedCoords) {
                    const auto applied = m_state.data.applyRuntimeRefinement(rc.progressKey, rc.wx, rc.wy, rc.wz);
                    if (!applied.updated) continue;
                    anyRefined = true;
                    vh::log("Runtime 3D refine [%s]: %s dXY=%.2fm dZ=%+.2fm -> (%.2f, %.2f, %.2f)%s%s",
                            refineChannelTag(rc.channel), applied.progressKey.c_str(),
                            applied.dxy, applied.dz, rc.wx, rc.wy, rc.wz,
                            applied.twinKey.empty() ? "" : " twin=",
                            applied.twinKey.empty() ? "" : applied.twinKey.c_str());
                }
                if (anyRefined) {
                    m_redraw.reset();
                    minimapNextSec = 0.0;
                }
            }
            if (!refineCatalog.empty() && m_state.data.progress.collected.size() != lastProgressCount) {
                lastProgressCount = m_state.data.progress.collected.size();
                m_bridge->setRefineExcluded(buildRefineExcluded());
            }
            foundHashes.clear();
            foundLive.clear();
            m_bridge->takeFound(foundHashes);
            m_bridge->takeFoundLive(foundLive);
            foundAt.clear();
            m_bridge->takeFoundAt(foundAt);
            const auto thingsOpened = m_bridge->takeOpened();
            const auto vehiclesBoarded = m_bridge->takeBoarded();
            if ((!foundHashes.empty() || !foundLive.empty() || !foundAt.empty() || !thingsOpened.empty() || !vehiclesBoarded.empty()) && hasGameItems && m_state.cfg.gameSync) {
                foundKeys.clear();
                gameSyncResolver.resolve(gameItems, foundHashes, foundKeys, &learnedItems);
                // Ticks what one find stands for, and counts it once for the session and the day when something was new
                const int today = localDay();
                const auto tickFind = [&](const std::vector<std::string>& keys, bool pickup, bool live) {
                    const int added = m_state.data.markCollectedKeys(keys);
                    if (added > 0 && live) m_state.board.found(pickup, today, nowSec);
                    return added;
                };
                for (const uint32_t hash : foundLive) {
                    std::vector<std::string> keys;
                    gameSyncResolver.resolve(gameItems, {hash}, keys, &learnedItems);
                    const GameItem* item = gameItems.find(hash);
                    positionMarked += tickFind(keys, item && isPickupKind(item->kind), true);
                }
                for (const auto& thing : thingsOpened) {
                    const bool box = isYellowBox(thing.model);
                    const bool scoop = isScoop(thing.model);
                    const std::string key = lootMarkerOf(m_state.data, thing);
                    if (!box && !scoop && key.empty()) continue;
                    vh::log("Game sync: %s opened at (%.1f, %.1f): %s", box ? "yellow box" : scoop ? "SCOOP" : "safe", thing.x, thing.y,
                            key.empty() ? "not one of the map's" : key.c_str());
                    if (!key.empty()) positionMarked += tickFind({key}, true, thing.live);
                }
                for (const auto& vehicle : vehiclesBoarded) {
                    const RareVehicleMatch rare = rareVehicleAt(m_state.data, vehicle);
                    if (rare.nearest.empty()) continue;
                    vh::log("Rare vehicles: model %08X got into at (%.1f, %.1f, %.1f), %.1f m from %s: %s", vehicle.model, vehicle.x,
                            vehicle.y, vehicle.z, rare.nearestM, rare.nearest.c_str(),
                            rare.key.empty() ? "nothing ticked" : rare.key.c_str());
                    if (!rare.key.empty()) positionMarked += tickFind({rare.key}, false, true);
                }
                // Items with no name on the map: their learnt marker, else the nearest uncollected
                // marker of their pool, learnt when it is close enough to be trusted
                for (const auto& at : foundAt) {
                    const GameItem* item = gameItems.find(at.hash);
                    if (!item) continue;
                    const std::vector<std::string> catPoolKeys =
                        (item->kind == 'n') ? gameItems.categoryPoolKeys(item->progressKey) : std::vector<std::string>{};
                    const auto* pool = (item->kind == 'n')
                        ? (catPoolKeys.empty() ? nullptr : &catPoolKeys)
                        : gameItems.pool(item->progressKey);
                    if (!pool) continue;
                    if (isCounterKind(item->kind) && !countsEachPlaceOnce(item->kind)) {
                        const CounterReach reach = counterReach(item->kind);
                        double away = 0.0;
                        const std::string towed = m_state.data.nearestKeyAlong(*pool, at.trail, at.wx, at.wy, reach.fromPlayer, reach.fromPath, &away);
                        vh::log("Game sync: %s counted by the game at (%.0f, %.0f): %s, %.0f m from the path",
                                item->progressKey.c_str(), at.wx, at.wy, towed.empty() ? "no marker near" : towed.c_str(), away);
                        if (!towed.empty()) positionMarked += tickFind({towed}, false, true);
                        continue;
                    }
                    if (isPoolKind(item->kind)) {
                        std::vector<std::string> known;
                        gameSyncResolver.resolve(gameItems, {at.hash}, known, &learnedItems);
                        if (!known.empty()) {
                            vh::log("Game sync: %08X (%s) found, %zu marker(s) from its learnt id or a complete pool (%s)",
                                    at.hash, item->progressKey.c_str(), known.size(), known.front().c_str());
                            // The survey's marker: the learnt one, else (whole pool found) the last one left around here
                            const std::string* learnt = learnedItems.find(at.hash);
                            const std::string own = learnt ? *learnt : m_state.data.nearestUncollectedKey(*pool, at.wx, at.wy, 60.0);
                            m_surveys.matched(at.hash, own, learnt != nullptr);
                            positionMarked += tickFind(known, isPickupKind(item->kind), true);
                            continue;
                        }
                    }
                    double dist = 0.0;
                    std::string key = m_state.data.nearestUncollectedKey(*pool, at.wx, at.wy, 60.0, &dist);
                    if (key.empty() && !at.trail.empty()) {
                        key = m_state.data.nearestUncollectedKeyAlong(*pool, at.trail, 60.0, &dist);
                        if (!key.empty()) vh::log("Game sync: %08X (%s) matched along the last positions", at.hash, item->progressKey.c_str());
                    }
                    if (key.empty()) {
                        vh::log("Game sync: %08X (%s) found at (%.0f, %.0f) but no uncollected marker within 60 m",
                                at.hash, item->progressKey.c_str(), at.wx, at.wy);
                        continue;
                    }
                    vh::log("Game sync: %08X (%s) matched by position to %s, %.0f m away",
                            at.hash, item->progressKey.c_str(), key.c_str(), dist);
                    if (isPoolKind(item->kind) && dist <= kLearnMaxDist && learnedItems.add(at.hash, key)) {
                        vh::log("Game sync: %08X -> %s learnt (learned_items.txt)", at.hash, key.c_str());
                    }
                    m_surveys.matched(at.hash, key, false);
                    // Marked one at a time so that two pickups in a row cannot take the same marker.
                    foundKeys.push_back(key);
                    positionMarked += tickFind({key}, isPickupKind(item->kind), true);
                }
                const int added = m_state.data.markCollectedKeys(foundKeys) + positionMarked;
                positionMarked = 0;
                if (added > 0) {
                    vh::log("Game sync: %d marker(s) marked as collected from the game", added);
                    if (collectNotice.collected(added, overlayOpen()) && m_state.cfg.collectSound) playCollectChime();
                    m_state.searchDirty = true;
                }
            }
        }

        if (m_bridge) m_surveys.tick(m_state, *m_bridge, m_bridge->readTelemetry(), gameItems, m_gameHwnd);

        // Resync to the loaded save (#26): the game's whole answer is in. What it finds is ticked as at a
        // start, what it was asked about and does not find is unticked; the rest is left as it is.
        if (SharedBridge::ResyncAnswer resync; m_bridge && m_bridge->takeResync(resync)) {
            m_state.resyncWaiting = false;
            if (!resync.ok || !hasGameItems) {
                m_state.showToast(m_state.texts.text("input.resync_failed"), 5.0);
            } else {
                gameSyncResolver = GameSyncResolver{};  // sets and pools are counted again for this save
                std::vector<std::string> keep;
                gameSyncResolver.resolve(gameItems, resync.found, keep, &learnedItems);
                const auto untick = resyncUnticks(gameItems, resync.found, resync.notFound, &learnedItems, keep);
                const int removed = m_state.data.resyncProgress(untick, ProgressStore::now());
                m_state.data.markCollectedKeys(keep);
                m_state.readProgressCopies();
                m_state.searchDirty = true;
                if (removed < 0) {
                    m_state.showToast(m_state.texts.text("input.restore_failed"), 5.0);
                } else if (removed == 0) {
                    m_state.showToast(m_state.texts.text("input.resync_none"), 5.0);
                } else {
                    wchar_t toast[256];
                    std::swprintf(toast, 256, m_state.texts.text("input.resync_done"), removed);
                    m_state.showToast(toast, 6.0);
                }
            }
        }

        // The game's achievements. One just won is told by the game's own message when VISE can show it: the mod's window
        // over the game would cost frames. Another mod that listens too is left to announce them.
        if (m_bridge) {
            m_state.achievementsRefused = AchievementWatch::state() == AchievementWatch::State::Refused;
            m_state.achievementsHeard = AchievementWatch::state() == AchievementWatch::State::Listening;
            if (!achievementsLogged && AchievementWatch::state() != AchievementWatch::State::Waiting) {
                achievementsLogged = true;
                vh::log("Achievements: %s (%s)", m_state.achievementsRefused ? "not listened to" : "listened to", AchievementWatch::detail());
            }
            const bool settledBefore = m_state.board.feed.settled();
            if (const uint32_t loads = m_bridge->saveLoads.load(); std::exchange(saveLoads, loads) != loads) m_state.board.feed.saveLoaded(nowSec);
            m_state.board.achievementsTold(m_bridge->achievements.take(), m_bridge->readTelemetry().valid, localDay(), nowSec);
            for (auto& m : m_bridge->takeGameNoticesBack()) noticesBack.push_back(m.title + ": " + m.text);
            if (!settledBefore && m_state.board.feed.settled()) {
                vh::log("Achievements: %zu told, %d won (%s)", m_state.board.store.achievements.size(),
                        achievementsWon(m_state.board.store.achievements), AchievementWatch::detail());
            }
            auto& news = m_state.board.achievementNews;
            if (news.size() > achievementsSeen) {
                for (size_t i = achievementsSeen; i < news.size(); ++i) vh::log("Achievements: number %d won", news[i]);
                if (AchievementWatch::others() || !m_state.cfg.achievementNotice) {
                    news.clear();
                } else {
                    if (m_state.cfg.collectSound) playCollectChime();
                    if (m_bridge->gameNoticesOk.load()) {
                        for (size_t i = achievementsSeen; i < news.size(); ++i) {
                            const std::wstring title = gameFontHas(m_state.cfg.uiLanguage) ? m_state.texts.text("ach.title") : L"Achievement unlocked";
                            m_bridge->pushGameNotice({MapDataStore::wideToUtf8(title), MapDataStore::wideToUtf8(achievement(news[i]).name)});
                        }
                        news.resize(achievementsSeen);
                    }
                }
            }
            achievementsSeen = news.size();
        }

        // The game's statistics, and the stars they bring: looked at again only when something moved
        if (m_bridge) {
            GameStats statsNow;
            uint32_t saveSerial = 0;
            const bool fresh = m_bridge->takeGameStats(statsNow, saveSerial);
            if (fresh) {
                m_state.board.gameStats(statsNow, saveSerial);
                m_state.gameProgress = m_bridge->readGameProgress();
            }
            if ((fresh || m_state.data.collectionRevision != awardRevision) && nowSec >= awardNextSec && m_state.board.stats.any()) {
                awardNextSec = nowSec + 2.0;
                awardRevision = m_state.data.collectionRevision;
                m_state.badgeNow = m_state.badgeInput();
                m_state.board.award(m_state.badgeNow, localDay());
            }
            if (m_bridge->findsDoubtful.exchange(false, std::memory_order_acq_rel)) m_state.board.dropPending();
            m_state.board.settle(nowSec);
            m_state.board.saveSoon(nowSec);
        }
        if (const int count = collectNotice.takeMessage(overlayOpen())) {
            wchar_t toast[128];
            std::swprintf(toast, 128, m_state.texts.text("sync.toast"), count);
            m_state.showToast(toast, 4.0);
        }
        // After the ticks' message, never in its place
        if (overlayOpen() && m_state.toastTimer <= 0.0) {
            std::wstring said;
            if (!noticesBack.empty()) {
                said = L"\u2605 " + MapDataStore::utf8ToWide(noticesBack.front());
                noticesBack.erase(noticesBack.begin());
            } else {
                said = m_state.takeAchievementNotice();
                achievementsSeen = 0;
            }
            if (said.empty()) said = m_state.takeBadgeNotice();
            if (said.empty()) said = m_state.takeRecordNotice(statFormat(m_state));
            if (!said.empty()) m_state.showToast(said, 5.0);
        }
        if (m_state.cfg.updateCheck == 1 && !updatesAsked) {
            updatesAsked = true;
            updates.start();
        }
        if (updatesAsked && m_state.newerVersion.empty()) {
            const std::string newer = updates.takeNewer();
            m_state.newerVersion.assign(newer.begin(), newer.end());
            if (!newer.empty()) vh::log("Update check: version %s is out (this is %s)", newer.c_str(), kVersion);
        }
        mapOpenSec = m_state.nativeMap.active ? mapOpenSec + dt : 0.0;
        if (m_bridge && m_state.unsupportedGame && m_bridge->readTelemetry().valid) playedSec += dt;
        if (m_state.unsupportedGame && !unsupportedTold && playedSec > 5.0 && m_state.toastTimer <= 0.0) {
            unsupportedTold = true;
            m_state.showToast(m_state.texts.text("game.unsupported"), 8.0);
        }
        // A copy from before 1.20 (a backup .asi left in the folder) does not know how to give way
        if (!oldCopyTold && nowSec >= oldCopyNextSec) {
            oldCopyNextSec = nowSec + 10.0;
            for (HWND h = nullptr; (h = FindWindowExW(nullptr, h, kOverlayClassName, nullptr)) != nullptr;) {
                DWORD pid = 0;
                GetWindowThreadProcessId(h, &pid);
                if (h == m_hwnd || pid != GetCurrentProcessId()) continue;
                if (!std::exchange(oldCopy, true)) {
                    vh::log("An older copy of this mod is running too: remove the other LeonidaNativeMap .asi from the plugin folder");
                }
            }
            if (oldCopy && overlayOpen() && m_state.toastTimer <= 0.0) {
                oldCopyTold = true;
                m_state.showToast(m_state.texts.text("game.old_copy"), 10.0);
            }
        }
        if (!trueKeysShared.empty() && overlayOpen() && m_state.toastTimer <= 0.0) {
            wchar_t text[200];
            std::swprintf(text, 200, m_state.texts.text("game.truekeys"), MapDataStore::utf8ToWide(trueKeysShared).c_str());
            m_state.showToast(text, 10.0);
            trueKeysShared.clear();
            m_state.cfg.trueKeysTold = true;
            m_state.saveConfig();
        }
        if (nowSec >= progressRetrySec) {
            progressRetrySec = nowSec + 5.0;
            m_state.data.retryProgressSave();
        }
        if (!settingsTold && overlayOpen() && m_state.toastTimer <= 0.0) {
            settingsTold = true;
            m_state.showToast(m_state.texts.text(m_state.cfg.unread ? "settings_file.locked" : "settings_file.unreadable"), 8.0);
        }
        if (m_state.data.progressNotice != MapDataStore::ProgressNotice::None && overlayOpen() && m_state.toastTimer <= 0.0) {
            const auto notice = std::exchange(m_state.data.progressNotice, MapDataStore::ProgressNotice::None);
            const wchar_t* said = m_state.texts.text(MapDataStore::progressNoticeKey(notice));
            wchar_t text[200];
            if (notice == MapDataStore::ProgressNotice::Recovered || notice == MapDataStore::ProgressNotice::Restored) {
                std::swprintf(text, 200, said, m_state.data.progressRecovered);
                said = text;
            }
            m_state.showToast(said, 8.0);
        }
        // On a build without the map, the message comes while playing: that is when an update is needed
        const bool canTell = mapOpenSec > 0.5 || (m_state.unsupportedGame && playedSec > 15.0);
        if (!m_state.newerVersion.empty() && !updateTold && canTell && m_state.toastTimer <= 0.0) {
            updateTold = true;
            m_state.showToast(m_state.texts.text("update.available") + m_state.newerVersion +
                              L"  ·  [" + m_state.actionLabel(KeyAction::Menu) + L"]", 5.0);
        }
        // New installation: the guide comes by itself with the first map
        if (!m_state.cfg.setupDone && !setupOffered && mapOpenSec > 0.8 && m_visible && !m_state.menuOpen) {
            setupOffered = true;
            startSetup(m_state, false);
            setMenuMode(true);
        }
        // An installation from before 1.29: the minimap's pages, once, the same way
        if (m_state.cfg.setupDone && !m_state.cfg.minimapAsked && !setupOffered && mapOpenSec > 0.8 && m_visible &&
            !m_state.menuOpen && !m_state.setupOpen) {
            setupOffered = true;
            startSetupMinimap(m_state);
            setMenuMode(true);
        }
        // A message still up when the map closes would keep the window over the game
        if (wasOverlayOpen && !overlayOpen()) m_state.toastTimer = 0.0;
        wasOverlayOpen = overlayOpen();

        syncToGameWindow();
        PlayerTelemetry tel = m_bridge ? m_bridge->readTelemetry() : PlayerTelemetry{};

        // Use the very same DIPs as drawing and picking, including after a
        // monitor, DPI or interface size change. Never crop the projection.
        const bool maskActive = m_state.liveWorld && m_state.nativeMap.active && m_state.cfg.overlayEnabled && m_visible;
        const float nextW = maskActive ? m_width * (96.0f / uiDpi()) : 0.0f;
        const float nextH = maskActive ? m_height * (96.0f / uiDpi()) : 0.0f;
        const bool expanded = maskActive && m_mapCam.filterMenuExpanded();
        const auto panels = maskActive ? m_mapCam.panelBounds() : MapPanels{};
        if (nextW != maskW || nextH != maskH || expanded != maskExpanded || panels != maskedPanels) {
            maskW = nextW;
            maskH = nextH;
            maskExpanded = expanded;
            maskedPanels = panels;
            m_state.updatePauseMask(maskW, maskH, expanded, panels);
            m_redraw.reset();
        }

        const float cameraViewportW = m_state.nativeMap.vpW;
        const float cameraViewportH = m_state.nativeMap.vpH;
        projectionExtent.apply(m_state.nativeMap, m_width, m_height);
        if ((m_state.nativeMap.vpW != cameraViewportW || m_state.nativeMap.vpH != cameraViewportH) &&
            (loggedProjectionW != m_state.nativeMap.vpW || loggedProjectionH != m_state.nativeMap.vpH)) {
            loggedProjectionW = m_state.nativeMap.vpW;
            loggedProjectionH = m_state.nativeMap.vpH;
            vh::log("NativeMapCam: projection %.0fx%.0f, camera viewport %.0fx%.0f, output client %dx%d, DPI %.0f",
                    loggedProjectionW, loggedProjectionH, cameraViewportW, cameraViewportH, m_width, m_height, m_dpi);
        }

        // For reports about the mouse on the map: where the game has its own cursor, a moment after the map opens
        if (!m_state.nativeMap.active) {
            mapCursorLogged = false;
        } else if (!mapCursorLogged && mapOpenSec > 1.5 && mapCursorLines < 10) {
            mapCursorLogged = true;
            ++mapCursorLines;
            vh::log("Map cursor: the game has it at %.0f, %.0f of %.0fx%.0f, Windows' cursor %s",
                    m_state.nativeMap.cursorX, m_state.nativeMap.cursorY, m_state.nativeMap.vpW, m_state.nativeMap.vpH,
                    windowsCursorUsableNow() ? "can be followed" : "is hidden or held");
        }

        // The game's minimap, only when the mod draws on it (not while the pause map is open)
        // The game's scripts stop in its pause menu: no new telemetry for a while means the HUD is hidden
        if (tel.tickCount != lastTick) {
            lastTick = tel.tickCount;
            lastTickSec = nowSec;
        }
        m_state.gamePaused = nowSec - lastTickSec > 0.25;
        const bool canEdit = m_bridge && m_bridge->liveSupported.load(std::memory_order_acquire);
        const auto renderer = m_state.cfg.minimapRenderer();
        m_state.liveWorld = m_state.cfg.liveWorldPins(m_state.viseFound, canEdit);
        // The capability keeps the menu and masks available in Overlay. Only the
        // Game pause map needs world artwork and live changes to native records.
        const bool gameMap = m_state.nativePauseMap();
        if (gameMap && families.empty()) {
            size_t mgCount = 0;
            auto catalog = loadCategoryIcons(m_state.baseDir, m_state.data, m_state.cfg.iconAtlas(), initialOpacity, mgCount);
            families.insert(catalog.begin(), catalog.end());
            std::lock_guard guard(m_bridge->liveMapMtx);
            m_bridge->mapGenieDesigns = mgCount;
            m_bridge->categoryIcons = std::move(catalog);
        }
        // The master switch releases the world list at the next gameplay
        // tick. The configured radar stays independent of the pause map.
        const auto pinPool = !gameMap ? PinPool::Legacy :
                             m_state.cfg.overlayEnabled ? PinPool::World : PinPool::Radar;
        const bool poolChanged = pinPool != lastPool;
        if (poolChanged) {
            lastPool = pinPool;
            minimapNextSec = nextRadarSec = 0;
            if (gameMap) minimapPublished = false;
        }
        const auto appliedPool = m_bridge ? m_bridge->appliedPool.load(std::memory_order_acquire) : PinPool::Legacy;
        // Keep the map plane through cleanup retries after switching to
        // Overlay in pause. The script can remove the old handles on resume.
        const bool liveMapOpen = m_state.nativeMap.active;
        const bool wantsGame = pinPool == PinPool::World && liveMapOpen;
        // The script cannot create new handles during pause. Still rank
        // on-screen markers against the last real budget when turning Game
        // back on from a radar-only pool, including when overflow is hidden.
        const size_t allowance = wantsGame ? m_bridge->worldAllowance.load() : 0;
        const bool fullMap = wantsGame && (appliedPool == PinPool::World ||
                                           (appliedPool == PinPool::Radar && allowance));
        const auto liveCapacity = [&]() -> size_t {
            return appliedPool == PinPool::World ? m_bridge->liveSlots.load() : 0;
        };
        const auto& cfg = m_state.cfg;
        if (labelLanguage != cfg.uiLanguage) {
            labelLanguage = cfg.uiLanguage;
            // Resolve translations outside the live lock. Keep them through a failed try_lock.
            if (canEdit && cfg.blipNames) pendingLabels = m_state.homeLabels();
            // Replace any queued ADD names for the first script tick after pause.
            minimapNextSec = nextRadarSec = 0;
            if (gameMap) minimapPublished = false;
        }
        // Only research probes 3 and 4 deliberately compare both layers.
        const bool gameBlips = renderer == MinimapRenderer::Game || (cfg.cursorProbe >= 3 && cfg.minimapBlips > 0);
        const bool customAlpha = fullMap && (m_state.nativeMap.inInterior || cfg.overlayOpacity != initialOpacity);
        // The nearest pins still appear on the pause map when O hides the full layer.
        // Keep their map position until the map closes. Radar selection stays independent.
        MapPinView view{fullMap,
                              liveMapOpen ? cfg.offsetWx : 0., liveMapOpen ? cfg.offsetWy : 0.,
                              fullMap ? cfg.iconScale : 1.f,
                              fullMap && !m_state.hidingCollected(),
                              fullMap ? PinArt::fadeStep(m_state.pinFade) : 0,
                              cfg.iconAtlas(), customAlpha && !pinSelection.limited(),
                              liveMapOpen};
        if (liveMapOpen) view.mapZ = m_state.pausePlane();
        const bool progressChanged = gameMap &&
            (!hadLiveWorld || lastCollection != m_state.data.collectionRevision);
        if (fullMap) {
            filterKey.clear();
            for (const auto* ds : {&m_state.data.gamersky, &m_state.data.mapgenie})
                for (const auto& c : ds->categories) filterKey.push_back(c.enabled);
            filtersDirty |= pendingLabels || !lastView.visible || mapSource != cfg.source ||
                            lastDistrict != m_state.data.districtFilter || previousFilters != filterKey ||
                            progressChanged || view.showCollected != lastView.showCollected;
        } else {
            filtersDirty = false;
            m_state.drawMissingPins = false;
        }
        if (!gameMap || !liveMapOpen) {
            pinRelief.reset();
            haveHeights = false;
        } else if (!haveHeights || filtersDirty || progressChanged || pinRelief != m_state.nativeMap.heightGrid ||
                   view.dx != lastView.dx || view.dy != lastView.dy) {
            m_state.resolvePauseHeights();
            pinRelief = m_state.nativeMap.heightGrid;
            haveHeights = pendingHeights = true;
            filtersDirty = fullMap;  // the ranking projects the same heights
        }
        // The script sleeps in pause, but both settings must stay live. Keep
        // the nearest set separate from the retained world list, including
        // when the full map is disabled or the nearest count is zero.
        const int radarCount = gameMap && tel.valid && gameBlips ? cfg.minimapBlips : 0;
        if (canEdit && (gameMap || hadLiveWorld) &&
            (radarCount != lastCount || cfg.minimapBlipRange != lastRange || cfg.source != lastSource ||
             renderer != lastRenderer || filtersDirty ||
             progressChanged || view.dx != lastView.dx || view.dy != lastView.dy ||
             view.visible != lastView.visible || nowSec >= nextRadarSec)) {
            lastCount = radarCount;
            lastRange = cfg.minimapBlipRange;
            lastSource = cfg.source;
            nextRadarSec = nowSec + .25;
            nextNearby.clear();
            radarCandidates.clear();
            if (radarCount) {
                m_state.data.nearestUncollected(cfg.source, tel.wx, tel.wy,
                                               lastRange, size_t(radarCount), radarCandidates);
                for (const auto& pin : radarCandidates)
                    nextNearby.insert(std::hash<std::string>{}(pin.progressKey));
            }
            if (nextNearby != nearbyIds) {
                nearbyIds.swap(nextNearby);
                nearbyDirty = true; // keep pending across a failed try_lock
                if (pinPool == PinPool::Radar) minimapNextSec = 0;
            }
        }
        const bool pausedMap = pauseMapLiveOwned(m_state.nativeMap.active, m_state.gamePaused);
        auto previous = lastView;
        if (pausedMap && fullMap && !view.useOverlayAlpha) previous.fade = view.fade;
        const bool changedView = hadLiveWorld != gameMap || progressChanged || nearbyDirty || filtersDirty ||
                                 pendingLabels || pendingHeights || (gameMap && view != previous);
        const bool fadeChanged = !changedView && lastView.fade != previous.fade;
        const bool reselect = canEdit && fullMap &&
            (filtersDirty || pinSelection.needsUpdate(m_state.nativeMap, view, liveCapacity(), allowance));
        bool ranked = false;
        if (canEdit && (changedView || fadeChanged || reselect || (pausedMap && (fading || m_bridge->livePending.load())))) {
            // Mouse changes were dispatched above. Handle keyboard/controller changes
            // on the next window frame, even when the game script is asleep.
            std::unique_lock guard(m_bridge->liveMapMtx, std::try_to_lock);
            if (guard && m_bridge->liveTracker && !m_bridge->shutdownRequested.load()) {
                bool membershipChanged = false;
                if (reselect) {
                    auto& choices = m_bridge->filterPins;
                    auto& allowed = m_bridge->liveFiltered;
                    const bool hadNoTargets = choices.empty();
                    if (filtersDirty) {
                        allowed.clear();
                        choices.clear();
                        m_state.data.worldBlips(cfg.source, m_state.nativeMap.camCenterX - view.dx,
                                                m_state.nativeMap.camCenterY - view.dy,
                                                pauseSelection, view.showCollected);
                        for (const auto& n : pauseSelection) {
                            const auto id = std::hash<std::string>{}(n.progressKey);
                            if (!allowed.insert(id).second || !n.category || !n.category->ownRect.valid() || n.vague) continue;
                            auto name = cfg.blipNames ? m_state.gameName(n) : std::string{};
                            if (cfg.blipNames && name.empty()) name = "Leonida";
                            choices.push_back({id, n.wx, n.wy, n.category->nativeIcon, std::move(name), n.collected});
                            if (const auto z = m_state.pauseHeights.find(id); z != m_state.pauseHeights.end())
                                choices.back().z = z->second;
                        }
                        previousFilters = filterKey;
                        mapSource = cfg.source;
                        lastDistrict = m_state.data.districtFilter;
                        m_state.searchDirty = true;
                        minimapNextSec = 0;
                    }
                    const auto slots = liveCapacity();
                    membershipChanged = pinSelection.update(m_state.nativeMap, view, slots, choices, allowed,
                                                           filtersDirty, true, allowance);
                    if (filtersDirty) {
                        m_state.indexPauseChoices();
                        // Queue an empty selection now so retirement starts on
                        // the first eligible script tick. A new filter before
                        // resume must be able to replace that queued request.
                        if (pausedMap && (choices.empty() || (lastView.visible && hadNoTargets))) minimapPublished = false;
                    }
                    if (membershipChanged) m_state.verifyOwners = true;
                    ranked = true;
                    // Custom alpha replaces the whole layer. Overflow uses its own exact ID list.
                    view.useOverlayAlpha = customAlpha && !pinSelection.limited();
                    filtersDirty = false;
                }
                auto& tracker = *m_bridge->liveTracker;
                if (std::exchange(pendingHeights, false)) tracker.setHeights(m_state.pauseHeights);
                if (pendingLabels) {
                    tracker.refreshHomeLabels(*pendingLabels);
                    pendingLabels.reset();
                }
                if (fadeChanged && !m_bridge->livePending.load()) {
                    tracker.requestFade(lastView, view);
                    m_bridge->liveView.fade = view.fade;
                }
                if (changedView || membershipChanged || view != previous || (fadeChanged && m_bridge->livePending.load())) {
                    if (nearbyDirty) {
                        m_bridge->liveNearest = nearbyIds;
                        nearbyDirty = false;
                    }
                    if (progressChanged) {
                        auto& completed = m_bridge->liveCollected;
                        completed.clear();
                        completed.reserve(m_state.data.progress.collected.size());
                        for (const auto& key : m_state.data.progress.collected)
                            completed.insert(std::hash<std::string>{}(key));
                        lastCollection = m_state.data.collectionRevision;
                        m_state.searchDirty = true;
                    }
                    m_bridge->setLiveView(view);
                }
                bool partial = false;
                blipUnlocker.capture(m_mapCam, tracker, pausedMap);
                const bool applied = pausedMap && tracker.flushView(
                    *m_bridge, GetTickCount64(), &partial, fullMap && ranked ? &pinSelection : nullptr);
                blipUnlocker.finish(m_mapCam, tracker, pausedMap, nowSec);
                if (pausedMap && fullMap && tracker.fading() && !m_bridge->livePending.load()) {
                    const auto pool = LiveMapPool::open(m_bridge->gameBase, m_bridge->gameVersion);
                    if (!tracker.advanceFade(pool, view, nowSec, m_bridge->liveCollected, m_bridge->filterPins)) {
                        m_bridge->liveRetryMs = 0;
                        m_bridge->livePending.store(true);
                    }
                }
                fading = tracker.fading();
                if (applied && !(partial && m_state.patchGamePins(*m_bridge, tracker.pinEdits())))
                    m_bridge->setGamePins(tracker.gamePins());
                guard.unlock();
                if (m_bridge->takeGamePins(gamePins)) m_state.setGamePins(gamePins);
                if (changedView || (applied && !m_state.nativeOnly())) m_redraw.reset();
                if (progressChanged || hadLiveWorld != gameMap || view.dx != lastView.dx || view.dy != lastView.dy)
                    minimapNextSec = 0;
                hadLiveWorld = gameMap;
                lastView = view;
            }
        }
        blipUnlocker.tick(m_mapCam, pausedMap, nowSec);
        const bool readyMap = fullMap && pausedMap && !filtersDirty;
        m_state.drawMissingPins = (wantsGame && !fullMap) ||
            (readyMap && view.useOverlayAlpha && m_state.gamePinIds.size() < pinSelection.requested);
        const bool wasWaiting = m_state.waitingPins;
        m_state.resolvePauseLayers(readyMap, ranked, readyMap && m_bridge->livePending.load());
        if (wasWaiting != m_state.waitingPins || (ranked && m_state.waitingPins)) m_redraw.reset();
        const size_t overflow = m_state.overflowCount();
        if (hadOverflow != (overflow != 0)) {
            hadOverflow = overflow != 0;
            m_redraw.reset();
        }
        if (renderer != lastRenderer) {
            lastRenderer = renderer;
            minimapNextSec = 0.0;  // publish or retire immediately, including when O hides the overlay
        }
        if (renderer == MinimapRenderer::Overlay && !m_state.nativeMap.active &&
            tel.valid && !tel.screenFadedOut && !tel.idleCam && !m_state.gamePaused) {
            MinimapSnapshot fresh;
            m_minimapCam.poll(tel.wx, tel.wy, tel.wz, fresh);
            if (fresh.active) {
                m_state.refreshMinimapNear(nowSec, tel.wx, tel.wy);
                m_minimapDelay.push(nowSec, fresh, tel.wx, tel.wy);
                m_minimapDelay.sample(nowSec, m_state.cfg.minimapTurnDelayMs, m_state.minimapSnap);
                m_minimapDelay.playerShift(nowSec, m_state.cfg.minimapDelayMs, m_state.minimapSnap.shiftWx,
                                           m_state.minimapSnap.shiftWy, m_state.cfg.minimapTurnDelayMs);
                m_state.minimapSnap.hasPlayer = m_minimapDelay.playerAt(nowSec, m_state.cfg.minimapTurnDelayMs,
                                                                        m_state.minimapSnap.playerWx, m_state.minimapSnap.playerWy);
                m_minimapSway.update(nowSec, tel.lookLR, m_state.cfg.minimapSwayX, m_state.cfg.minimapSwayY,
                                     m_state.minimapSnap.hudX, m_state.minimapSnap.hudY);
            } else {
                m_minimapDelay.clear();
                m_minimapSway.reset();
                m_state.minimapSnap = fresh;
            }
#ifdef LMAP_RESEARCH
            // Research (cursor_probe=4): the minimap's turn at every read, to model how the HUD sways with it
            if (m_state.cfg.cursorProbe >= 4 && fresh.active) {
                static std::ofstream track;
                static int trackLines = 0;
                if (!track.is_open() && trackLines == 0) {
                    std::error_code ec;
                    std::filesystem::create_directories(m_state.baseDir / "minimap_probe", ec);
                    track.open(m_state.baseDir / "minimap_probe" / "track.csv", std::ios::trunc);
                }
                if (track.is_open() && trackLines < 200000) {
                    SYSTEMTIME lt{};
                    GetLocalTime(&lt);
                    const auto& c = fresh.fullComposite.c;
                    char line[320];
                    std::snprintf(line, sizeof(line),
                                  "%02d:%02d:%02d.%03d,%.4f,%.5f,%.5f,%.2f,%.2f,%.4f,%.3f\n",
                                  lt.wHour, lt.wMinute, lt.wSecond, lt.wMilliseconds, nowSec, c[0][0], c[0][1], tel.wx, tel.wy,
                                  tel.camHeadingRad, tel.lookLR);
                    track << line;
                    if (++trackLines % 200 == 0) track.flush();
                }
            }
            // Research (cursor_probe=3): the radar's viewport context every second, to find what says the HUD is hidden;
            // 4: ten times a second, to find where the HUD moves the minimap while the camera turns
            const bool fastProbe = m_state.cfg.cursorProbe >= 4;
            if (m_state.cfg.cursorProbe >= 3 && m_state.minimapSnap.active && nowSec >= radarProbeSec &&
                radarProbes < (fastProbe ? 1200 : 400)) {
                radarProbeSec = nowSec + (fastProbe ? 0.1 : 1.0);
                static std::vector<uint8_t> bytes(0x1AC00);
                if (m_minimapCam.dumpViewport(bytes.data(), bytes.size())) {
                    std::error_code ec;
                    std::filesystem::create_directories(m_state.baseDir / "minimap_probe", ec);
                    char name[64];
                    std::snprintf(name, sizeof(name), fastProbe ? "%04d.bin" : "%03d.bin", radarProbes++);
                    std::ofstream(m_state.baseDir / "minimap_probe" / name, std::ios::binary)
                        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
                    if (fastProbe) {
                        const bool first = radarProbes == 1;  // times.txt names the files of this run only
                        SYSTEMTIME lt{};
                        GetLocalTime(&lt);
                        char when[32];
                        std::snprintf(when, sizeof(when), "%02d:%02d:%02d.%03d", lt.wHour, lt.wMinute, lt.wSecond, lt.wMilliseconds);
                        std::ofstream(m_state.baseDir / "minimap_probe" / "times.txt", first ? std::ios::trunc : std::ios::app)
                            << name << " " << when << "\n";
                    } else {
                        vh::log("Minimap probe %s", name);
                    }
                }
            }
#endif
        } else {
            m_minimapDelay.clear();
            m_minimapSway.reset();  // or the minimap would jump when it comes back
            m_state.minimapSnap = MinimapSnapshot{};
        }
        if (m_bridge) {
            m_bridge->minimapIcons.store(renderer == MinimapRenderer::Overlay, std::memory_order_relaxed);
        }
        if (probeOut.is_open() && probeLines < 3000 && nowSec >= probeNextSec) {
            probeNextSec = nowSec + 0.2;
            if (m_state.nativeMap.active && m_mapCam.readObjects(probeCam.data(), probeMgr.data(), kProbeBytes)) {
                POINT mouse{};
                GetCursorPos(&mouse);
                if (m_gameHwnd) ScreenToClient(m_gameHwnd, &mouse);
                char head[200];
                std::snprintf(head, sizeof(head), "%.2f mouse=%ld,%ld center=%.2f,%.2f zoom=%.4f",
                              nowSec, mouse.x, mouse.y, m_state.nativeMap.camCenterX, m_state.nativeMap.camCenterY,
                              m_state.nativeMap.camZoom);
                probeOut << head;
                auto diff = [&](const char* tag, const std::vector<float>& cur, const std::vector<float>& prev) {
                    for (size_t i = 0; i < cur.size(); ++i) {
                        const float v = cur[i];
                        if (!std::isfinite(v) || std::fabs(v) > 1.0e6f) continue;
                        if (!prev.empty() && (prev[i] == v || (!std::isfinite(prev[i])))) continue;
                        if (prev.empty() && (v == 0.0f || std::fabs(v) < 1.0e-6f)) continue;
                        char item[48];
                        std::snprintf(item, sizeof(item), " %s%03zX=%.4f", tag, i * 4, v);
                        probeOut << item;
                    }
                };
                diff("c", probeCam, probePrevCam);
                diff("m", probeMgr, probePrevMgr);
                probeOut << '\n';
                probeOut.flush();
                ++probeLines;
                probePrevCam = probeCam;
                probePrevMgr = probeMgr;
            } else {
                probePrevCam.clear();
                probePrevMgr.clear();
            }
        }
        // Anti-spoiler: the data shows uncollected markers in search circles of the chosen size
        m_state.data.searchCircleM = m_state.cfg.searchCircleM;
        // Minimap blips: nearest uncollected markers, refreshed about once a second
        // VISE cannot consume new ADD lists in pause. The handles already
        // exist and the live view above applies progress and display changes.
        // Leave one refresh due on resume instead of sorting the entire world
        // and copying thousands of strings every second during a pause.
        if (m_bridge && nowSec >= minimapNextSec &&
            !(pausedMap && gameMap && minimapPublished)) {
            minimapNextSec = nowSec + 1.0;
            // A Game pause map retains its world targets independently of the HUD.
            // A radar-only pool publishes an empty list when leaving Game blips.
            const bool wanted = gameMap || gameBlips;
            if (wanted && tel.valid) {
                if (pinPool == PinPool::World) {
                    m_state.data.worldBlips(cfg.source, tel.wx, tel.wy, minimapNear, !m_state.hidingCollected());
                } else if (pinPool == PinPool::Legacy) {
                    m_state.data.nearestUncollected(cfg.source, tel.wx, tel.wy,
                                                    cfg.minimapBlipRange, size_t(cfg.minimapBlips), minimapNear);
                }
                const auto& selected = pinPool == PinPool::Radar ? radarCandidates : minimapNear;
                std::vector<SharedBridge::MinimapTarget> targets;
                targets.reserve(selected.size());
                // Under VISE the blips get the mod's own icons, those of the chosen theme
                const bool viseOn = m_state.cfg.viseIcons && m_state.viseFound;
                const int atlasIndex = m_state.cfg.iconAtlas();
                const std::string atlasName = Config::iconAtlasName(atlasIndex);
                if (viseOn && !gameMap && !selected.empty() && viseAtlasIndex != atlasIndex) {
                    viseAtlasIndex = atlasIndex;
                    viseIcons.clear();
                    viseAtlasRead = loadPictureRgba(m_state.baseDir / "icons" / (atlasName + "_atlas.png"), viseAtlas,
                                                    viseAtlasW, viseAtlasH);
                    vh::log("Minimap blips: the mod's icons through VISE, atlas %s %s (%dx%d)", atlasName.c_str(),
                            viseAtlasRead ? "read" : "NOT read", viseAtlasW, viseAtlasH);
                }
                const MapHeightGrid* liveGrid = m_mapCam.heightGrid().get();
                m_state.gameBlipTargetZs.clear();
                for (const auto& n : selected) {
                    const MinimapIconRule* rule = iconRules.match(n.category ? n.category->name : std::string(),
                                                                  n.group ? n.group->name : std::string());
                    SharedBridge::MinimapTarget t;
                    t.markerId = std::hash<std::string>{}(n.progressKey);
                    t.id = t.markerId;
                    if (gameMap && n.category && !n.category->nativeIcon.empty()) {
                        t.iconName = n.category->nativeIcon;
                        t.family = families.at(t.iconName);
                        t.icon = t.family->cells[t.family->initial];
                        t.id = std::hash<std::string>{}(n.progressKey + "|" + t.iconName);
                    } else if (viseOn && viseAtlasRead && n.category && n.category->ownRect.valid()) {
                        // Multiple categories share the same picture (e.g. card sets).
                        // Spend one VISE sprite/style slot per distinct atlas cell.
                        const IconRect& r = n.category->ownRect;
                        const std::string name = viseIconName(atlasName, std::to_string(r.x) + "," + std::to_string(r.y)
                                                            + "," + std::to_string(r.w) + "," + std::to_string(r.h));
                        auto& icon = viseIcons[name];
                        if (!icon) {
                            auto cut = std::make_shared<IconPixels>();
                            if (cutIconPixels(viseAtlas, viseAtlasW, viseAtlasH, r.x, r.y, r.w, r.h, *cut)) icon = std::move(cut);
                        }
                        if (icon) {
                            t.icon = icon;
                            t.iconName = name;
                            t.id = std::hash<std::string>{}(n.progressKey + "|" + name);  // another theme: other blips
                        }
                    }
                    t.wx = n.wx;
                    t.wy = n.wy;
                    if (gameMap && !t.icon) continue;  // never create an uncontrollable stock pin
                    if (gameMap && !n.vague) {
                        t.live = true;
                        t.baseX = n.wx;
                        t.baseY = n.wy;
                        // Offsets and size are display edits, not a new identity.
                        t.id = std::hash<std::string>{}(std::to_string(t.id) + "|live|" +
                                                       std::to_string(n.wx) + "|" + std::to_string(n.wy));
                    }
                    if (const Marker* marker = m_state.data.getMarker(m_state.data.refOf(n.progressKey))) {
                        t.wz = m_state.resolveMarkerWorldZ(*marker, t.wx, t.wy, liveGrid, 0.0f, &t.hasWz);
                        if (t.hasWz) m_state.gameBlipTargetZs[t.markerId] = t.wz;
                        if (marker->runtimeRefined) {
                            char r3dBuf[64];
                            std::snprintf(r3dBuf, sizeof(r3dBuf), "|r3d:%.2f,%.2f,%.2f", t.wx, t.wy, t.wz);
                            t.id = std::hash<std::string>{}(std::to_string(t.id) + r3dBuf);
                        }
                    }
                    if (const MarkerEdit* e = m_state.edits.find(n.progressKey); e && e->hasPlace) {  // moved: another blip
                        t.id = std::hash<std::string>{}(std::to_string(t.id) + "|" + e->survey);
                    }
                    if (n.vague) {
                        t.radius = static_cast<float>(m_state.data.searchCircleM);
                        t.id = std::hash<std::string>{}(std::to_string(t.id) + "|circle" + std::to_string(m_state.data.searchCircleM));
                    }
                    const auto item = itemOfKey.find(n.progressKey);
                    t.label = item != itemOfKey.end() ? iconRules.labelFor(item->second.first, item->second.second)
                                                      : iconRules.labelFor(0, 0);
                    if (m_state.cfg.blipNames) t.name = m_state.gameName(n);
                    if (rule) {
                        t.style = rule->styleHash;
                        t.sprite = rule->spriteHash;
                        t.rule = static_cast<int>(rule - iconRules.rules().data());
                    }
                    targets.push_back(std::move(t));
                }
                m_bridge->setMinimapTargets(std::move(targets), pinPool);
                minimapPublished = true;
            } else if ((!wanted && minimapPublished) || (poolChanged && !gameMap)) {
                // Supersede any world list queued before a switch while the script was asleep.
                m_bridge->setMinimapTargets({});
                minimapPublished = false;
            }
        }
        if (maskActive && m_state.nativeOnly() && !tel.screenFadedOut) {
            m_ui.updateLiveHits(m_state, nextW, nextH, !liveHitsActive);
            liveHitsActive = true;
        } else {
            liveHitsActive = false;
            m_state.liveDrawDistricts = false;
        }
        if (m_bridge) {
            m_bridge->typingText.store(m_state.menuOpen && m_state.typingText(), std::memory_order_release);
            m_input.updateFrame(m_state, *m_bridge, tel, m_gameHwnd, uiDpi(), dt);
        }
#ifndef _WIN32
        drainPengvinNotifications();
        syncPengvinMenuInput();
#endif

        if (!m_visible) m_redraw.reset();
        if (!m_state.nativeMap.active && drawn + leftAsIs > 0) {
            if (drawLogs++ < 5) vh::log("Map overlay: %ld frames drawn, %ld left as they were (nothing moved)", drawn, leftAsIs);
            drawn = leftAsIs = 0;
        }
        if (!m_d2dCtx && nowSec >= graphicsRetrySec) {
            graphicsRetrySec = nowSec + graphicsWaitSec;
            if (initGraphics(m_width, m_height)) {
                graphicsWaitSec = kGraphicsWaitSec;
                vh::log("Overlay: graphics ready again");
            } else {
                graphicsWaitSec = std::min(graphicsWaitSec * 2.0, kGraphicsMaxWaitSec);
                if (m_state.menuOpen) setMenuMode(false);  // an invisible menu would keep the keyboard
            }
        }
        const bool ready = m_visible && graphicsReady();
        if (ready && !m_redraw.needed(nowSec, m_state, tel, m_width, m_height) && !m_ui.pictureUnfinished()) {
            ++leftAsIs;
            LARGE_INTEGER due{};
            due.QuadPart = -40000;  // 4 ms
            if (shortWait && SetWaitableTimer(shortWait, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(shortWait, 20);
            else Sleep(4);
        } else if (ready) {
            if (m_state.nativeMap.active) ++drawn;
            const float dpi = uiDpi();
            m_d2dCtx->SetDpi(dpi, dpi);
            float viewW = static_cast<float>(m_width) * (96.0f / dpi);
            float viewH = static_cast<float>(m_height) * (96.0f / dpi);
            // A copied window lets the mouse through where it is see-through: the open menu takes it everywhere
            m_ui.setBackdrop(m_copyMode && m_state.menuOpen ? 1.0f / 255.0f : 0.0f);
            m_ui.render(m_d2dCtx.Get(), m_state, m_icons, tel, viewW, viewH);
#ifndef _WIN32
            syncPengvinMenuInput();
#endif
            if (m_input.syncHoverToVisiblePins(m_state)) {
                m_redraw.reset();
            }
            HRESULT hr = m_copyMode ? (presentCopy() ? S_OK : E_FAIL) : m_swapChain->Present(1, 0);
            if (SUCCEEDED(hr)) {
                m_latencyTokenConsumed = false;
            } else {
                vh::log("Overlay: the graphics device was lost (0x%08X)", static_cast<unsigned>(hr));
                releaseGraphics();  // made again by the loop, at most every two seconds
            }
        } else {
            Sleep(16);
        }
    }

    m_state.data.retryProgressSave();
    m_surveys.stop(m_state);
    if (shortWait) CloseHandle(shortWait);
    PlaySoundW(nullptr, nullptr, 0);
    if (m_state.menuOpen) setMenuMode(false);
    releaseGraphics();
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    if (m_wndClass) {
        UnregisterClassW(kOverlayClassName, m_hInst);
        m_wndClass = 0;
    }
    CoUninitialize();
}

LRESULT CALLBACK OverlayWindow::wndProcStatic(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    OverlayWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<OverlayWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<OverlayWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    return self ? self->wndProc(hwnd, msg, wParam, lParam) : DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT OverlayWindow::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto pxToDip = [this](int px) -> float { return static_cast<float>(px) * (96.0f / uiDpi()); };

    switch (msg) {
        case WM_CLOSE:
            if (m_running.load() && (!m_bridge || !m_bridge->shutdownRequested.load())) {
                setMenuMode(false);  // Alt+F4 on the menu: the menu goes, not the mod. The next one is for the game
                return 0;
            }
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            // Not asked for (under Wine the game's window owns this one, and goes with it): said in the log, or
            // the map and menu would stop without a trace
            if (!m_replacingWindow && m_running.load() && (!m_bridge || !m_bridge->shutdownRequested.load())) {
                vh::log("Overlay: its window was closed from outside (the game's window recreated?), map and menu stop until the game restarts");
            }
            if (!m_replacingWindow) PostQuitMessage(0);
            return 0;
        case WM_MOUSEACTIVATE:
            if (!m_state.menuOpen) return MA_NOACTIVATE;
            break;
        case WM_ACTIVATE:
            // Menu closed, the window must not keep the focus: gamescope gives it to the owned copied window
            // (#8). The game gets it back once this message is done.
            if (LOWORD(wParam) != WA_INACTIVE && !m_state.menuOpen && m_gameHwnd) {
                PostMessageW(hwnd, kMsgGiveFocusBack, 0, 0);
            }
            break;
        case kMsgGiveFocusBack:
            if (!m_state.menuOpen && m_gameHwnd && IsWindow(m_gameHwnd) && GetForegroundWindow() == hwnd) {
                SetForegroundWindow(m_gameHwnd);
            }
            return 0;
#ifdef _WIN32
        case kMsgMenuMouse: {  // a click or a turn of the wheel kept from the game: the menu's, as if from Windows
            POINT pt{};
            if (!GetCursorPos(&pt)) return 0;
            // Kept from Windows too, which would have given the menu the focus
            if (m_state.menuOpen && GetForegroundWindow() != hwnd) SetForegroundWindow(hwnd);
            if (lParam != WM_MOUSEWHEEL) ScreenToClient(hwnd, &pt);  // the wheel's place is on the screen
            m_clickFromHook = true;
            const LRESULT done = SendMessageW(hwnd, static_cast<UINT>(lParam), wParam, MAKELPARAM(pt.x, pt.y));
            m_clickFromHook = false;
            return done;
        }
#endif
        case WM_SETCURSOR:
            if (m_state.menuOpen) {
                SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_MOUSEMOVE:
            if (m_state.menuOpen) {
                m_input.onMouseMove(m_state, pxToDip(GET_X_LPARAM(lParam)), pxToDip(GET_Y_LPARAM(lParam)));
                return 0;
            }
            break;
        case WM_LBUTTONDOWN:
            if (m_state.menuOpen && m_bridge) {
                if (!m_clickFromHook) m_menuMouse.missed();
                m_input.onLButtonDown(m_state, *m_bridge, m_bridge->readTelemetry(),
                                      pxToDip(GET_X_LPARAM(lParam)), pxToDip(GET_Y_LPARAM(lParam)));
                if (m_input.draggingPanel()) SetCapture(hwnd);
                return 0;
            }
            break;
        case WM_LBUTTONUP:
            if (m_input.draggingPanel()) {
                m_input.onLButtonUp(m_state);
                ReleaseCapture();
                return 0;
            }
            break;
        case WM_CAPTURECHANGED:
            if (m_input.draggingPanel()) m_input.onLButtonUp(m_state);
            break;
        case WM_MOUSEWHEEL:
            if (m_state.menuOpen) {
                POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                ScreenToClient(hwnd, &pt);
                m_input.onMouseWheel(m_state, pxToDip(pt.x), pxToDip(pt.y), GET_WHEEL_DELTA_WPARAM(wParam));
                return 0;
            }
            break;
        case WM_KEYDOWN:
            if (m_state.menuOpen && m_bridge) {
                const bool repeat = (lParam & (1 << 30)) != 0;
                if (repeat && !(m_state.noteEditing ? wParam != VK_ESCAPE : repeatsWhileHeld(wParam))) return 0;
                if (wParam == VK_ESCAPE) {  // once released: the game, given the focus back, saw it still held and left its map too
                    m_escapeDown = true;
                    return 0;
                }
                m_input.onKeyDown(m_state, *m_bridge, m_bridge->readTelemetry(), wParam);
                return 0;
            }
            break;
        case WM_KEYUP:
            if (wParam == VK_ESCAPE && std::exchange(m_escapeDown, false) && m_state.menuOpen && m_bridge) {
                m_input.onKeyDown(m_state, *m_bridge, m_bridge->readTelemetry(), wParam);
                return 0;
            }
            break;
        case WM_CHAR:
            if (m_state.menuOpen) {
                m_input.onChar(m_state, static_cast<wchar_t>(wParam));
                return 0;
            }
            break;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace lmap
