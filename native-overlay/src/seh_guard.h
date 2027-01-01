#pragma once
// Cross-platform guarded memory access helper:
// uses native SEH (__try / __except) on Windows and forwards to PengVIn's
// memory_ext.run_guarded via lmap_seh::runGuarded on Linux.
#include <memory>
#include <type_traits>

#ifdef _WIN32
#include <windows.h>
#else
#include "lmap_seh_api.h"
#endif

namespace lmap {

template <typename F>
inline auto runGuardedSeh(F&& fn) -> decltype(fn()) {
    using R = decltype(fn());
    static_assert(std::is_trivially_destructible_v<R>, "SEH return type must be trivially destructible");
#ifdef _WIN32
    __try {
        return fn();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return R{};
    }
#else
    struct Env {
        std::remove_reference_t<F>* fn;
        R out;
    } env{std::addressof(fn), R{}};
    const bool ok = lmap_seh::runGuarded(
        [](void* p) {
            auto* e = static_cast<Env*>(p);
            e->out = (*e->fn)();
        },
        &env);
    return ok ? env.out : R{};
#endif
}

}  // namespace lmap
