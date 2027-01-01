#pragma once
#include <cmath>
#include <cstdio>
#include <string>

#include "app_state.h"

namespace lmap {

// Small helpers shared by the files that draw the interface
inline const wchar_t* tr(const OverlayAppState& st, const char* key) { return st.texts.text(key); }

inline bool decimalComma(const OverlayAppState& st) {
    const std::wstring code = st.texts.locale().substr(0, 2);
    return !code.empty() && code != L"en" && code != L"zh";
}

// "40,7 %" or "40.7%"; "?" when unknown. Never rounded up to 100 before it is.
inline std::wstring percentText(const OverlayAppState& st, float share, int decimals) {
    if (share < 0.0f) return L"?";
    const double scale = decimals > 0 ? 10.0 : 1.0;
    double v = std::round(share * scale) / scale;
    if (v >= 100.0 && share < 99.999f) v = std::floor(share * scale) / scale;
    wchar_t buf[32];
    std::swprintf(buf, 32, L"%.*f", decimals, v);
    std::wstring s = buf;
    if (!decimalComma(st)) return s + L"%";
    for (wchar_t& c : s) if (c == L'.') c = L',';
    return s + L"\x00A0%";
}

inline bool ptIn(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

// How this language writes distances, times and amounts (game_stats.h)
inline StatFormat statFormat(const OverlayAppState& st) {
    StatFormat f;
    f.decimalComma = decimalComma(st);
    f.miles = st.texts.locale().substr(0, 2) == L"en";
    f.m = tr(st, "unit.m");
    f.km = tr(st, "unit.km");
    f.min = tr(st, "unit.min");
    f.h = tr(st, "unit.h");
    f.s = tr(st, "unit.s");
    return f;
}

}  // namespace lmap
