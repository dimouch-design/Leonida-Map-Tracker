#include "achievements.h"

#include <windows.h>

#include <atomic>
#include <mutex>
#include <thread>

#include "game_build.h"
#include "seh_guard.h"
#include "vicehook_dyn.h"

namespace lmap {
namespace {

std::atomic<const char*> g_detail{"not started"};
std::atomic<AchievementWatch::State> g_state{AchievementWatch::State::Waiting};
std::atomic<bool> g_others{false};

#ifdef _WIN32
constexpr char kDll[] = "libHttpClient.GDK.dll";
constexpr char kBytes[] = "HCHttpCallRequestSetRequestBodyBytes";
constexpr char kString[] = "HCHttpCallRequestSetRequestBodyString";
constexpr size_t kMaxBody = 64 * 1024;

using BytesFn = HRESULT(__stdcall*)(void*, const uint8_t*, uint32_t);
using StringFn = HRESULT(__stdcall*)(void*, const char*);

// Never cleared: a call may still be on its way through after stop()
std::atomic<BytesFn> g_nextBytes{nullptr};
std::atomic<StringFn> g_nextString{nullptr};
std::atomic<AchievementInbox*> g_inbox{nullptr};
ImportSlots g_slots;
std::mutex g_startMtx;  // starting and stopping
std::atomic<bool> g_stopped{false};

void look(const char* body, size_t size) noexcept {
    AchievementInbox* inbox = g_inbox.load(std::memory_order_acquire);
    if (!inbox) return;
    readAchievementBody(std::string_view(body, size), [&](AchievementReport r) { inbox->put(r); });
}

HRESULT __stdcall onBytes(void* call, const uint8_t* body, uint32_t size) {
    if (body && size > 0 && size <= kMaxBody) look(reinterpret_cast<const char*>(body), size);
    return g_nextBytes.load(std::memory_order_acquire)(call, body, size);
}

HRESULT __stdcall onString(void* call, const char* body) {
    if (body) {
        const size_t size = strnlen(body, kMaxBody + 1);
        if (size <= kMaxBody) look(body, size);
    }
    return g_nextString.load(std::memory_order_acquire)(call, body);
}

// The code an address leads to is in a loaded module other than the game's image
HMODULE codeModule(uintptr_t address, void* gameBase) {
    MEMORY_BASIC_INFORMATION mem{};
    if (address == 0 || VirtualQuery(reinterpret_cast<void*>(address), &mem, sizeof(mem)) == 0 || mem.State != MEM_COMMIT) return nullptr;
    constexpr DWORD kRuns = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if ((mem.Protect & kRuns) == 0 || (mem.Protect & PAGE_GUARD) || mem.AllocationBase == gameBase) return nullptr;
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(address), &module);
    return module;
}

// Puts `to` there only if `from` is still there
bool swapSlot(uintptr_t slot, uintptr_t from, uintptr_t to) {
    DWORD old = 0;
    void* at = reinterpret_cast<void*>(slot);
    if (slot % sizeof(void*) != 0 || !VirtualProtect(at, sizeof(void*), PAGE_READWRITE, &old)) return false;
    const bool done = InterlockedCompareExchangePointer(static_cast<void* volatile*>(at), reinterpret_cast<void*>(to),
                                                        reinterpret_cast<void*>(from)) == reinterpret_cast<void*>(from);
    DWORD ignored = 0;
    VirtualProtect(at, sizeof(void*), old, &ignored);
    return done;
}

size_t imageSize(const uint8_t* base) {
    uint32_t pe = 0, size = 0;
    if (base[0] != 'M' || base[1] != 'Z') return 0;
    std::memcpy(&pe, base + 0x3C, 4);
    if (pe > 0x1000) return 0;
    std::memcpy(&size, base + pe + 24 + 56, 4);
    return size;
}
#endif

}  // namespace

const char* AchievementWatch::detail() { return g_detail.load(); }
AchievementWatch::State AchievementWatch::state() { return g_state.load(); }
bool AchievementWatch::others() { return g_others.load(); }

#ifdef _WIN32
AchievementWatch::State AchievementWatch::tryStart(void* gameBase, AchievementInbox& inbox) {
    if (g_state != State::Waiting) return g_state;
    const auto refuse = [](const char* why) {
        g_detail = why;
        g_state = State::Refused;
        return State::Refused;
    };
    if (!gameBase) return refuse("the game's image is not known");
    if (!g_slots.both()) {
        const auto* base = static_cast<const uint8_t*>(gameBase);
        g_slots = runGuardedSeh([&] {
            const size_t size = imageSize(base);
            const ImportSlots header = findImportSlots(base, size, 0, kDll, kBytes, kString);
            return header.both() ? header : findImportSlots(base, size, kGameImportList, kDll, kBytes, kString);
        });
        if (!g_slots.both()) return refuse("the two functions are not in the game's list");
    }
    struct Pair { uintptr_t first, second; };
    const Pair now = runGuardedSeh([&] {
        return Pair{*reinterpret_cast<const volatile uintptr_t*>(g_slots.first), *reinterpret_cast<const volatile uintptr_t*>(g_slots.second)};
    });
    const HMODULE first = codeModule(now.first, gameBase), second = codeModule(now.second, gameBase);
    if (!first || !second) {
        g_detail = "the functions are not there yet";
        return State::Waiting;
    }
    const bool straight = reinterpret_cast<uintptr_t>(GetProcAddress(first, kBytes)) == now.first &&
                          reinterpret_cast<uintptr_t>(GetProcAddress(second, kString)) == now.second;
    // all in place before the first call can come through
    g_inbox.store(&inbox, std::memory_order_release);
    g_nextBytes.store(reinterpret_cast<BytesFn>(now.first), std::memory_order_release);
    g_nextString.store(reinterpret_cast<StringFn>(now.second), std::memory_order_release);
    if (!swapSlot(g_slots.first, now.first, reinterpret_cast<uintptr_t>(&onBytes))) return refuse("the first address could not be written");
    if (!swapSlot(g_slots.second, now.second, reinterpret_cast<uintptr_t>(&onString))) {
        swapSlot(g_slots.first, reinterpret_cast<uintptr_t>(&onBytes), now.first);
        return refuse("the second address could not be written");
    }
    g_detail = straight ? "straight from the game" : "after another achievements mod";
    g_others = !straight;
    g_state = State::Listening;
    return State::Listening;
}

void AchievementWatch::startEarly(AchievementInbox& inbox) {
    std::thread([&inbox] {
        try {
            // The other achievements mods first, within a few seconds: they want the addresses as the game has them
            for (Sleep(8000); !g_stopped; Sleep(250)) {
                const uint32_t build = vh::api().getGameVersion ? vh::api().getGameVersion() : 0u;
                void* base = vh::api().getGameBase ? vh::api().getGameBase() : nullptr;
                if (!base || build == 0) continue;
                std::lock_guard<std::mutex> lk(g_startMtx);
                if (g_stopped) return;
                if (build != kKnownGameBuild) {
                    g_detail = "another version of the game";
                    g_state = State::Refused;
                    return;
                }
                if (tryStart(base, inbox) != State::Waiting) return;
            }
        } catch (...) {  // the achievements are left alone, the rest of the mod goes on
        }
    }).detach();
}

void AchievementWatch::stop() {
    g_stopped = true;
    std::lock_guard<std::mutex> lk(g_startMtx);
    g_inbox.store(nullptr, std::memory_order_release);
    if (g_state != State::Listening) return;
    swapSlot(g_slots.first, reinterpret_cast<uintptr_t>(&onBytes), reinterpret_cast<uintptr_t>(g_nextBytes.load()));
    swapSlot(g_slots.second, reinterpret_cast<uintptr_t>(&onString), reinterpret_cast<uintptr_t>(g_nextString.load()));
    g_state = State::Refused;
}
#else
AchievementWatch::State AchievementWatch::tryStart(void*, AchievementInbox&) {
    g_detail = "only on Windows";
    g_state = State::Refused;
    return State::Refused;
}
void AchievementWatch::startEarly(AchievementInbox& inbox) { tryStart(nullptr, inbox); }
void AchievementWatch::stop() {}
#endif

}  // namespace lmap
