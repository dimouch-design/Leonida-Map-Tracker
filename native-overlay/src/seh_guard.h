#pragma once
// 跨平台受保护内存访问辅助：
// Windows 下使用原生 SEH（__try / __except），Linux（PengVIn）下通过
// lmap_seh::runGuarded 转发给 PengVIn 的 memory_ext.run_guarded。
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
    static_assert(std::is_trivially_destructible_v<R>, "SEH 返回类型必须平凡可析构");
#ifdef _WIN32
    __try {
        return fn();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return R{};
    }
#else
    struct Env {
        F* fn;
        R out;
    } env{&fn, R{}};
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
