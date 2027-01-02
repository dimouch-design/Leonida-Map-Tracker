#pragma once
// A short message drawn by the game itself, through VISE (vise/game_ui.hpp): the mod's own window over the game
// would cost frames while it shows. Script thread only.
#include <windows.h>

#include <cstddef>

#include "vise/game_ui.hpp"

namespace lmap {

// The kind the achievements are told with
inline constexpr vise_gameui_notice_kind_t kAchievementNotice = VISE_GAMEUI_NOTICE_TOAST;

class GameNotice {
public:
    using GetApiFn = int(VISE_CALL*)(void* out, uint32_t size);

    bool attached() const { return m_ok; }
    bool attach() {
        if (m_ok) return true;
        HMODULE core = GetModuleHandleW(L"vise_core.dll");
        return core && attachTo(reinterpret_cast<GetApiFn>(GetProcAddress(core, "vise_core_get_gameui_api")));
    }
    bool attachTo(GetApiFn get) {
        vise_gameui_api_v1 api{};
        if (!get || !get(&api, sizeof(api))) return false;
        if (api.size < offsetof(vise_gameui_api_v1, notice_show) + sizeof(api.notice_show) || !api.notice_show) return false;
        m_api = api;
        return m_ok = true;
    }
    // At most 255 bytes of UTF-8 each
    vise_status_t show(vise_gameui_notice_kind_t kind, const char* title, const char* body, float seconds) const {
        if (!m_ok) return VISE_ERR_NOT_SUPPORTED;
        uint32_t id = 0;
        return m_api.notice_show(m_api.ctx, kind, title, body, 0, seconds, nullptr, 0, &id);
    }

private:
    vise_gameui_api_v1 m_api{};
    bool m_ok = false;
};

}  // namespace lmap
