// The part of the Windows API the mod uses, for its PengVIn build on Linux.
//
// The sources in native-overlay/src are written for Windows and stay as they are: on Linux they are compiled
// against this header (and the other headers of this folder, named like Windows' own), and every function
// declared here is made in ../src/*.cpp on top of PengVIn's mod interface. Only what the mod calls is here.
#pragma once

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <string>

// ---------------------------------------------------------------- calling conventions, keywords

#define APIENTRY
#define CALLBACK
#define __stdcall

#define EXCEPTION_EXECUTE_HANDLER 1

// ---------------------------------------------------------------- types

typedef int BOOL;
typedef unsigned char BYTE;
typedef unsigned short WORD;
typedef unsigned long DWORD;
typedef long LONG;
typedef unsigned long ULONG;
typedef short SHORT;
typedef unsigned int UINT;
typedef uint64_t ULONGLONG;
typedef int64_t LONGLONG;
typedef intptr_t LONG_PTR;
typedef uintptr_t DWORD_PTR;
typedef uintptr_t WPARAM;
typedef intptr_t LPARAM;
typedef intptr_t LRESULT;
typedef int32_t HRESULT;
typedef unsigned short ATOM;
typedef void* HANDLE;
typedef void* LPVOID;
typedef wchar_t* LPWSTR;
typedef const wchar_t* LPCWSTR;
typedef const char* LPCSTR;
typedef DWORD* LPDWORD;
typedef void* HGLOBAL;

#define LMAP_DECLARE_HANDLE(name) \
    struct name##__ {             \
        int unused;               \
    };                            \
    typedef struct name##__* name
LMAP_DECLARE_HANDLE(HWND);
LMAP_DECLARE_HANDLE(HINSTANCE);
LMAP_DECLARE_HANDLE(HDC);
LMAP_DECLARE_HANDLE(HBITMAP);
LMAP_DECLARE_HANDLE(HCURSOR);
LMAP_DECLARE_HANDLE(HICON);
LMAP_DECLARE_HANDLE(HBRUSH);
LMAP_DECLARE_HANDLE(HMENU);
LMAP_DECLARE_HANDLE(DPI_AWARENESS_CONTEXT);
typedef HINSTANCE HMODULE;
typedef void* HGDIOBJ;

typedef union _LARGE_INTEGER {
    struct {
        DWORD LowPart;
        LONG HighPart;
    };
    LONGLONG QuadPart;
} LARGE_INTEGER;

struct POINT {
    LONG x;
    LONG y;
};
struct SIZE {
    LONG cx;
    LONG cy;
};
struct RECT {
    LONG left;
    LONG top;
    LONG right;
    LONG bottom;
};

struct SYSTEMTIME {
    WORD wYear;
    WORD wMonth;
    WORD wDayOfWeek;
    WORD wDay;
    WORD wHour;
    WORD wMinute;
    WORD wSecond;
    WORD wMilliseconds;
};

struct MSG {
    HWND hwnd;
    UINT message;
    WPARAM wParam;
    LPARAM lParam;
    DWORD time;
    POINT pt;
};

typedef LRESULT (*WNDPROC)(HWND, UINT, WPARAM, LPARAM);
typedef BOOL (*WNDENUMPROC)(HWND, LPARAM);
typedef DWORD (*LPTHREAD_START_ROUTINE)(LPVOID);

struct WNDCLASSEXW {
    UINT cbSize;
    UINT style;
    WNDPROC lpfnWndProc;
    int cbClsExtra;
    int cbWndExtra;
    HINSTANCE hInstance;
    HICON hIcon;
    HCURSOR hCursor;
    HBRUSH hbrBackground;
    LPCWSTR lpszMenuName;
    LPCWSTR lpszClassName;
    HICON hIconSm;
};

struct CREATESTRUCTW {
    LPVOID lpCreateParams;
    HINSTANCE hInstance;
    HMENU hMenu;
    HWND hwndParent;
    int cy;
    int cx;
    int y;
    int x;
    LONG style;
    LPCWSTR lpszName;
    LPCWSTR lpszClass;
    DWORD dwExStyle;
};

struct CURSORINFO {
    DWORD cbSize;
    DWORD flags;
    HCURSOR hCursor;
    POINT ptScreenPos;
};

struct BLENDFUNCTION {
    BYTE BlendOp;
    BYTE BlendFlags;
    BYTE SourceConstantAlpha;
    BYTE AlphaFormat;
};

struct BITMAPINFOHEADER {
    DWORD biSize;
    LONG biWidth;
    LONG biHeight;
    WORD biPlanes;
    WORD biBitCount;
    DWORD biCompression;
    DWORD biSizeImage;
    LONG biXPelsPerMeter;
    LONG biYPelsPerMeter;
    DWORD biClrUsed;
    DWORD biClrImportant;
};
struct RGBQUAD {
    BYTE rgbBlue;
    BYTE rgbGreen;
    BYTE rgbRed;
    BYTE rgbReserved;
};
struct BITMAPINFO {
    BITMAPINFOHEADER bmiHeader;
    RGBQUAD bmiColors[1];
};

// PE headers: the game's own image is read to check its build
#pragma pack(push, 4)
struct IMAGE_DOS_HEADER {
    WORD e_magic;
    WORD e_cblp, e_cp, e_crlc, e_cparhdr, e_minalloc, e_maxalloc, e_ss, e_sp, e_csum, e_ip, e_cs, e_lfarlc, e_ovno;
    WORD e_res[4];
    WORD e_oemid, e_oeminfo;
    WORD e_res2[10];
    int32_t e_lfanew;
};
struct IMAGE_FILE_HEADER {
    WORD Machine;
    WORD NumberOfSections;
    uint32_t TimeDateStamp;
    uint32_t PointerToSymbolTable;
    uint32_t NumberOfSymbols;
    WORD SizeOfOptionalHeader;
    WORD Characteristics;
};
struct IMAGE_OPTIONAL_HEADER64 {
    WORD Magic;
    BYTE MajorLinkerVersion, MinorLinkerVersion;
    uint32_t SizeOfCode, SizeOfInitializedData, SizeOfUninitializedData, AddressOfEntryPoint, BaseOfCode;
    uint64_t ImageBase;
    uint32_t SectionAlignment, FileAlignment;
    WORD MajorOperatingSystemVersion, MinorOperatingSystemVersion, MajorImageVersion, MinorImageVersion;
    WORD MajorSubsystemVersion, MinorSubsystemVersion;
    uint32_t Win32VersionValue;
    uint32_t SizeOfImage;
    uint32_t SizeOfHeaders;
    uint32_t CheckSum;
};
struct IMAGE_NT_HEADERS64 {
    uint32_t Signature;
    IMAGE_FILE_HEADER FileHeader;
    IMAGE_OPTIONAL_HEADER64 OptionalHeader;
};
#pragma pack(pop)
static_assert(sizeof(IMAGE_DOS_HEADER) == 64, "IMAGE_DOS_HEADER");
#define IMAGE_DOS_SIGNATURE 0x5A4D
#define IMAGE_NT_SIGNATURE 0x00004550
#define IMAGE_FILE_MACHINE_AMD64 0x8664

// ---------------------------------------------------------------- values

#define TRUE 1
#define FALSE 0
#define MAX_PATH 260
#define INFINITE 0xFFFFFFFFul
#define S_OK ((HRESULT)0)
#define E_FAIL ((HRESULT)0x80004005)
#define E_NOTIMPL ((HRESULT)0x80004001)
#define E_NOINTERFACE ((HRESULT)0x80004002)
#define E_INVALIDARG ((HRESULT)0x80070057)
#define SUCCEEDED(hr) (((HRESULT)(hr)) >= 0)
#define FAILED(hr) (((HRESULT)(hr)) < 0)
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)

#define ERROR_SUCCESS 0ul
#define ERROR_FILE_NOT_FOUND 2ul
#define ERROR_PATH_NOT_FOUND 3ul
#define ERROR_ACCESS_DENIED 5ul
#define ERROR_SHARING_VIOLATION 32ul
#define ERROR_ALREADY_EXISTS 183ul
#define ERROR_CLASS_ALREADY_EXISTS 1410ul

#define DLL_PROCESS_DETACH 0
#define DLL_PROCESS_ATTACH 1
#define GET_MODULE_HANDLE_EX_FLAG_PIN 0x1ul
#define GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT 0x2ul
#define GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS 0x4ul

#define GENERIC_READ 0x80000000ul
#define GENERIC_WRITE 0x40000000ul
#define FILE_SHARE_READ 0x1ul
#define FILE_SHARE_WRITE 0x2ul
#define FILE_SHARE_DELETE 0x4ul
#define CREATE_ALWAYS 2ul
#define OPEN_EXISTING 3ul
#define FILE_ATTRIBUTE_NORMAL 0x80ul
#define MOVEFILE_REPLACE_EXISTING 0x1ul
#define MOVEFILE_WRITE_THROUGH 0x8ul
#define REPLACEFILE_IGNORE_MERGE_ERRORS 0x2ul

#define WAIT_OBJECT_0 0ul
#define WAIT_TIMEOUT 258ul
#define WAIT_FAILED 0xFFFFFFFFul
#define EVENT_MODIFY_STATE 0x2ul
#define TIMER_ALL_ACCESS 0x1F0003ul
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x2ul
#define COINIT_APARTMENTTHREADED 0x2

#define CP_UTF8 65001u
#define MB_ERR_INVALID_CHARS 0x8ul
#define CSTR_LESS_THAN 1
#define CSTR_EQUAL 2
#define CSTR_GREATER_THAN 3
#define NORM_IGNORECASE 0x1ul
#define NORM_IGNORENONSPACE 0x2ul
#define FIND_FROMSTART 0x00400000ul
#define MUI_LANGUAGE_NAME 0x8ul
#define MAPVK_VK_TO_VSC 0u

#define CF_UNICODETEXT 13u
#define SND_ASYNC 0x1ul
#define SND_NODEFAULT 0x2ul
#define SND_MEMORY 0x4ul

// Windows and messages
#define WS_POPUP 0x80000000ul
#define WS_EX_TOPMOST 0x8ul
#define WS_EX_TRANSPARENT 0x20ul
#define WS_EX_TOOLWINDOW 0x80ul
#define WS_EX_LAYERED 0x80000ul
#define WS_EX_NOREDIRECTIONBITMAP 0x200000ul
#define WS_EX_NOACTIVATE 0x8000000ul
#define CS_VREDRAW 0x1u
#define CS_HREDRAW 0x2u
#define GWL_EXSTYLE (-20)
#define GWLP_USERDATA (-21)
#define SW_HIDE 0
#define SW_SHOWNORMAL 1
#define SW_SHOWNOACTIVATE 4
#define SW_SHOW 5
#define SWP_NOSIZE 0x1u
#define SWP_NOMOVE 0x2u
#define SWP_NOACTIVATE 0x10u
#define SWP_FRAMECHANGED 0x20u
#define SWP_NOOWNERZORDER 0x200u
#define HWND_TOPMOST ((HWND)(intptr_t)-1)
#define LWA_ALPHA 0x2ul
#define ULW_ALPHA 0x2ul
#define AC_SRC_OVER 0x0
#define AC_SRC_ALPHA 0x1
#define BI_RGB 0ul
#define DIB_RGB_COLORS 0u
#define CURSOR_SHOWING 0x1ul
#define MA_NOACTIVATE 3
#define WA_INACTIVE 0
#define PM_REMOVE 0x1u
#define DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 ((DPI_AWARENESS_CONTEXT)(intptr_t)-4)
#define IDC_ARROW ((LPCWSTR)(uintptr_t)32512)
#define WHEEL_DELTA 120

#define WM_CREATE 0x0001u
#define WM_DESTROY 0x0002u
#define WM_ACTIVATE 0x0006u
#define WM_CLOSE 0x0010u
#define WM_QUIT 0x0012u
#define WM_SETCURSOR 0x0020u
#define WM_MOUSEACTIVATE 0x0021u
#define WM_NCCREATE 0x0081u
#define WM_KEYDOWN 0x0100u
#define WM_KEYUP 0x0101u
#define WM_CHAR 0x0102u
#define WM_MOUSEMOVE 0x0200u
#define WM_LBUTTONDOWN 0x0201u
#define WM_LBUTTONUP 0x0202u
#define WM_MOUSEWHEEL 0x020Au
#define WM_CAPTURECHANGED 0x0215u
#define WM_APP 0x8000u

#define LOWORD(l) ((WORD)(((DWORD_PTR)(l)) & 0xffff))
#define HIWORD(l) ((WORD)((((DWORD_PTR)(l)) >> 16) & 0xffff))

// Virtual keys: the same numbers in PengVIn's input
#define VK_LBUTTON 0x01
#define VK_RBUTTON 0x02
#define VK_MBUTTON 0x04
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_RETURN 0x0D
#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_MENU 0x12
#define VK_PAUSE 0x13
#define VK_CAPITAL 0x14
#define VK_ESCAPE 0x1B
#define VK_SPACE 0x20
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_END 0x23
#define VK_HOME 0x24
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28
#define VK_INSERT 0x2D
#define VK_DELETE 0x2E
#define VK_LWIN 0x5B
#define VK_RWIN 0x5C
#define VK_NUMPAD0 0x60
#define VK_MULTIPLY 0x6A
#define VK_ADD 0x6B
#define VK_SEPARATOR 0x6C
#define VK_SUBTRACT 0x6D
#define VK_DECIMAL 0x6E
#define VK_DIVIDE 0x6F
#define VK_F1 0x70
#define VK_F2 0x71
#define VK_F3 0x72
#define VK_F4 0x73
#define VK_F5 0x74
#define VK_F6 0x75
#define VK_F7 0x76
#define VK_F8 0x77
#define VK_F9 0x78
#define VK_F10 0x79
#define VK_F11 0x7A
#define VK_F12 0x7B
#define VK_NUMLOCK 0x90
#define VK_SCROLL 0x91
#define VK_LSHIFT 0xA0
#define VK_RSHIFT 0xA1
#define VK_LCONTROL 0xA2
#define VK_RCONTROL 0xA3
#define VK_LMENU 0xA4
#define VK_RMENU 0xA5
#define VK_OEM_1 0xBA
#define VK_OEM_PLUS 0xBB
#define VK_OEM_COMMA 0xBC
#define VK_OEM_MINUS 0xBD
#define VK_OEM_PERIOD 0xBE
#define VK_OEM_2 0xBF
#define VK_OEM_3 0xC0
#define VK_OEM_4 0xDB
#define VK_OEM_5 0xDC
#define VK_OEM_6 0xDD
#define VK_OEM_7 0xDE
#define VK_OEM_102 0xE2

// ---------------------------------------------------------------- kernel32

DWORD GetLastError();
void SetLastError(DWORD error);
ULONGLONG GetTickCount64();
void Sleep(DWORD ms);
void GetLocalTime(SYSTEMTIME* out);
DWORD GetCurrentProcessId();
DWORD GetCurrentThreadId();
void OutputDebugStringA(LPCSTR text);
inline void MemoryBarrier() { __atomic_thread_fence(__ATOMIC_SEQ_CST); }
inline void YieldProcessor() { __builtin_ia32_pause(); }
inline BOOL DisableThreadLibraryCalls(HMODULE) { return TRUE; }

BOOL CloseHandle(HANDLE h);
HANDLE CreateMutexW(void* attributes, BOOL initialOwner, LPCWSTR name);
HANDLE CreateEventW(void* attributes, BOOL manualReset, BOOL initialState, LPCWSTR name);
HANDLE OpenEventW(DWORD access, BOOL inherit, LPCWSTR name);
BOOL SetEvent(HANDLE h);
BOOL ResetEvent(HANDLE h);
HANDLE CreateWaitableTimerExW(void* attributes, LPCWSTR name, DWORD flags, DWORD access);
BOOL SetWaitableTimer(HANDLE timer, const LARGE_INTEGER* due, LONG period, void* completion, void* arg, BOOL resume);
DWORD WaitForSingleObject(HANDLE h, DWORD ms);
DWORD WaitForSingleObjectEx(HANDLE h, DWORD ms, BOOL alertable);
HANDLE CreateThread(void* attributes, size_t stack, LPTHREAD_START_ROUTINE start, LPVOID param, DWORD flags, LPDWORD id);
[[noreturn]] void FreeLibraryAndExitThread(HMODULE module, DWORD code);
BOOL FreeLibrary(HMODULE module);

HMODULE GetModuleHandleW(LPCWSTR name);
BOOL GetModuleHandleExW(DWORD flags, LPCWSTR name, HMODULE* out);
DWORD GetModuleFileNameW(HMODULE module, LPWSTR out, DWORD size);
typedef intptr_t (*FARPROC)();
FARPROC GetProcAddress(HMODULE module, LPCSTR name);
LPWSTR GetCommandLineW();
LPWSTR* CommandLineToArgvW(LPCWSTR line, int* count);
HGLOBAL LocalFree(HGLOBAL mem);

// Files: Linux paths are narrow (UTF-8), so std::filesystem::path::c_str() is a char string there
HANDLE CreateFileW(const char* path, DWORD access, DWORD share, void* security, DWORD disposition, DWORD flags, HANDLE tmpl);
BOOL ReadFile(HANDLE h, void* out, DWORD size, DWORD* got, void* overlapped);
BOOL WriteFile(HANDLE h, const void* data, DWORD size, DWORD* written, void* overlapped);
BOOL FlushFileBuffers(HANDLE h);
BOOL DeleteFileW(const char* path);
BOOL CopyFileW(const char* from, const char* to, BOOL failIfExists);
BOOL MoveFileExW(const char* from, const char* to, DWORD flags);
BOOL ReplaceFileW(const char* replaced, const char* replacement, const char* backup, DWORD flags, void*, void*);
DWORD GetFileAttributesW(const char* path);
BOOL SetFileAttributesW(const char* path, DWORD attributes);

// Text
int MultiByteToWideChar(UINT codePage, DWORD flags, const char* in, int inLen, wchar_t* out, int outLen);
int WideCharToMultiByte(UINT codePage, DWORD flags, const wchar_t* in, int inLen, char* out, int outLen,
                        const char* defaultChar, BOOL* usedDefault);
int CompareStringOrdinal(const wchar_t* a, int aLen, const wchar_t* b, int bLen, BOOL ignoreCase);
int FindNLSStringEx(const wchar_t* locale, DWORD flags, const wchar_t* source, int sourceLen, const wchar_t* value,
                    int valueLen, int* found, void* version, void* reserved, LPARAM param);
BOOL GetUserPreferredUILanguages(DWORD flags, ULONG* count, wchar_t* buffer, ULONG* size);
int _wcsicmp(const wchar_t* a, const wchar_t* b);
// wchar_t holds a whole code point on Linux: never a surrogate
#define IS_HIGH_SURROGATE(c) ((c) >= 0xD800 && (c) <= 0xDBFF)
#define IS_LOW_SURROGATE(c) ((c) >= 0xDC00 && (c) <= 0xDFFF)

// ---------------------------------------------------------------- user32, gdi32, shell32, winmm, ole32

ATOM RegisterClassExW(const WNDCLASSEXW* wc);
BOOL UnregisterClassW(LPCWSTR name, HINSTANCE instance);
HWND CreateWindowExW(DWORD exStyle, LPCWSTR className, LPCWSTR title, DWORD style, int x, int y, int w, int h,
                     HWND parent, HMENU menu, HINSTANCE instance, LPVOID param);
BOOL DestroyWindow(HWND hwnd);
LRESULT DefWindowProcW(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
LONG_PTR SetWindowLongPtrW(HWND hwnd, int index, LONG_PTR value);
LONG_PTR GetWindowLongPtrW(HWND hwnd, int index);
BOOL SetLayeredWindowAttributes(HWND hwnd, DWORD key, BYTE alpha, DWORD flags);
BOOL ShowWindow(HWND hwnd, int cmd);
BOOL SetWindowPos(HWND hwnd, HWND after, int x, int y, int w, int h, UINT flags);
BOOL IsWindow(HWND hwnd);
BOOL IsWindowVisible(HWND hwnd);
BOOL IsIconic(HWND hwnd);
BOOL EnumWindows(WNDENUMPROC proc, LPARAM param);
HWND FindWindowExW(HWND parent, HWND after, LPCWSTR className, LPCWSTR title);
DWORD GetWindowThreadProcessId(HWND hwnd, DWORD* pid);
int GetClassNameW(HWND hwnd, LPWSTR out, int size);
BOOL GetClientRect(HWND hwnd, RECT* out);
BOOL GetWindowRect(HWND hwnd, RECT* out);
BOOL ClientToScreen(HWND hwnd, POINT* pt);
BOOL ScreenToClient(HWND hwnd, POINT* pt);
UINT GetDpiForWindow(HWND hwnd);
DPI_AWARENESS_CONTEXT SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT context);
HWND GetForegroundWindow();
BOOL SetForegroundWindow(HWND hwnd);
HWND SetFocus(HWND hwnd);
HWND SetCapture(HWND hwnd);
BOOL ReleaseCapture();
BOOL PostMessageW(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
void PostQuitMessage(int code);
BOOL PeekMessageW(MSG* msg, HWND hwnd, UINT first, UINT last, UINT remove);
BOOL TranslateMessage(const MSG* msg);
LRESULT DispatchMessageW(const MSG* msg);
HCURSOR LoadCursorW(HINSTANCE instance, LPCWSTR name);
HCURSOR SetCursor(HCURSOR cursor);
BOOL GetCursorPos(POINT* pt);
BOOL GetCursorInfo(CURSORINFO* info);
BOOL GetClipCursor(RECT* rect);
SHORT GetAsyncKeyState(int vk);
SHORT GetKeyState(int vk);
UINT MapVirtualKeyW(UINT code, UINT type);
int GetKeyNameTextW(LONG lParam, LPWSTR out, int size);
BOOL OpenClipboard(HWND owner);
BOOL CloseClipboard();
HANDLE GetClipboardData(UINT format);
LPVOID GlobalLock(HGLOBAL mem);
BOOL GlobalUnlock(HGLOBAL mem);

HDC GetDC(HWND hwnd);
int ReleaseDC(HWND hwnd, HDC dc);
HDC CreateCompatibleDC(HDC dc);
BOOL DeleteDC(HDC dc);
HBITMAP CreateDIBSection(HDC dc, const BITMAPINFO* info, UINT usage, void** bits, HANDLE section, DWORD offset);
HGDIOBJ SelectObject(HDC dc, HGDIOBJ object);
BOOL DeleteObject(HGDIOBJ object);
BOOL UpdateLayeredWindow(HWND hwnd, HDC dst, POINT* dstPt, SIZE* size, HDC src, POINT* srcPt, DWORD key,
                         BLENDFUNCTION* blend, DWORD flags);

HINSTANCE ShellExecuteW(HWND hwnd, LPCWSTR op, LPCWSTR file, LPCWSTR params, LPCWSTR dir, int show);
BOOL PlaySoundW(LPCWSTR sound, HMODULE module, DWORD flags);
HRESULT CoInitializeEx(void* reserved, DWORD flags);
void CoUninitialize();
