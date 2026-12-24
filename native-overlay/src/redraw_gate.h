#pragma once
#include <string>
#include "app_state.h"

namespace lmap {

// Whether the overlay has to be drawn again. While the map stands still, the same picture was drawn at
// every refresh of the screen: up to two thirds of a processor core with 900 icons in view (measured).
// What is on screen stays there by itself, so drawing is only needed when something in it changed.
// Anything animated or under the mouse (menu, message, pinned marker) is always drawn.
class RedrawGate {
public:
    // Nothing is presented while the map is still, so a lost graphics device would go unseen and the
    // pins stay gone until the next move: drawn again now and then, whatever happens
    static constexpr double kSafetySec = 5.0;
    // While playing, the minimap's place is smoothed anew at every turn of the loop: nothing was ever the same
    // and the window was drawn 138 times a second over a game at 31 (measured), which cost the game 11 % of its
    // frames. What only moves is drawn at most 20 times a second.
    static constexpr double kMovingSec = 0.05;

    bool needed(double nowSec, const OverlayAppState& st, const PlayerTelemetry& tel, int viewW, int viewH) {
        // While playing too only what changes is drawn: the minimap keeps the window shown (#10)
        const bool live = st.menuOpen || st.padMenuOpen || st.pinnedMarker.valid() || st.toastTimer > 0.0 ||
                          st.cfg.cursorProbe > 0;
        Picture now = live ? Picture{} : picture(st, tel, viewW, viewH);
        // The picture below lists everything the still map draws (pins, banner,
        // tracker, detail card): while it is unchanged the screen already shows
        // it, so nothing is drawn or presented again. Hover is part of it, and
        // the input update runs before this call, so moving onto an icon still
        // redraws in the same iteration.
        if (!live && m_valid && now == m_last && nowSec - m_drawnSec < kSafetySec) return false;
        if (!live && m_valid && nowSec - m_drawnSec < kMovingSec && onlyMoved(now)) return false;
        m_valid = !live;  // after a live picture, the next still one is drawn at least once
        m_last = std::move(now);
        m_drawnSec = nowSec;
        return true;
    }

    // The window was hidden, resized or its graphics were made again: nothing of it can be relied on
    void reset() { m_valid = false; }

private:
    struct Picture {
        Mat4Col camera{};
        float zPlane = 0.0f, vpW = 0.0f, vpH = 0.0f;
        float camCenterX = 0.0f, camCenterY = 0.0f, camZoom = 0.0f;  // pin size is derived from the centre projection
        bool inInterior = false;                                       // pins are drawn faded inside
        int viewW = 0, viewH = 0;
        MarkerRef hovered{};
        float detailScroll = 0.0f;
        bool fadedOut = false, telValid = false;
        double playerX = 0.0, playerY = 0.0;  // distance on the marker's card
        int collectedGamersky = 0, collectedMapGenie = 0;  // ticked by the game, or by hand; per source for the banner and tracker
        MapSource source = MapSource::MapGenie;
        bool overlayEnabled = false, banner = false, tracker = false, hideCollected = false, detailOnHover = false;
        int syncDelay = 0, trackerCorner = 0;
        int iconStyle = 0, iconSet = 0;
        float trackerX = 0.0f, trackerY = 0.0f, iconScale = 0.0f, uiScale = 0.0f, pinFade = 0.0f, opacity = 0.0f;
        double offsetX = 0.0, offsetY = 0.0;
        bool mapActive = false, nearbyHud = false;
        int district = -1;
        bool districtNames = false;
        float gameShare = 0.0f;  // what the game says is done counts in the districts' progress
        std::string language;

        bool operator==(const Picture& o) const {
            return camera.equals(o.camera) && zPlane == o.zPlane && vpW == o.vpW && vpH == o.vpH &&
                   camCenterX == o.camCenterX && camCenterY == o.camCenterY && camZoom == o.camZoom &&
                   inInterior == o.inInterior && viewW == o.viewW &&
                   viewH == o.viewH && hovered == o.hovered && detailScroll == o.detailScroll && fadedOut == o.fadedOut &&
                   telValid == o.telValid && playerX == o.playerX && playerY == o.playerY &&
                   collectedGamersky == o.collectedGamersky && collectedMapGenie == o.collectedMapGenie &&
                   source == o.source && overlayEnabled == o.overlayEnabled && banner == o.banner && tracker == o.tracker &&
                   hideCollected == o.hideCollected && detailOnHover == o.detailOnHover && syncDelay == o.syncDelay &&
                   trackerCorner == o.trackerCorner && trackerX == o.trackerX && trackerY == o.trackerY &&
                   iconScale == o.iconScale && uiScale == o.uiScale && pinFade == o.pinFade && iconStyle == o.iconStyle && iconSet == o.iconSet && opacity == o.opacity && offsetX == o.offsetX && offsetY == o.offsetY &&
                   mapActive == o.mapActive && nearbyHud == o.nearbyHud && language == o.language &&
                   district == o.district && districtNames == o.districtNames && gameShare == o.gameShare;
        }
    };

    // While playing, nothing but the player's place is not as it was drawn
    bool onlyMoved(const Picture& now) const {
        if (now.mapActive || m_last.mapActive) return false;
        Picture still = now;
        still.playerX = m_last.playerX;
        still.playerY = m_last.playerY;
        return still == m_last;
    }

    static Picture picture(const OverlayAppState& st, const PlayerTelemetry& tel, int viewW, int viewH) {
        Picture p;
        p.camera = st.nativeMap.fullComposite;
        p.zPlane = st.nativeMap.zPlane;
        p.vpW = st.nativeMap.vpW;
        p.vpH = st.nativeMap.vpH;
        p.camCenterX = st.nativeMap.camCenterX;
        p.camCenterY = st.nativeMap.camCenterY;
        p.camZoom = st.nativeMap.camZoom;
        p.inInterior = st.nativeMap.inInterior;
        p.viewW = viewW;
        p.viewH = viewH;
        p.hovered = st.hoveredMarker;
        p.detailScroll = st.detailScroll;
        p.fadedOut = tel.screenFadedOut;
        p.telValid = tel.valid;
        p.playerX = tel.wx;
        p.playerY = tel.wy;
        for (const auto& c : st.data.gamersky.categories) p.collectedGamersky += c.collectedCount;
        for (const auto& c : st.data.mapgenie.categories) p.collectedMapGenie += c.collectedCount;
        p.source = st.cfg.source;
        p.overlayEnabled = st.cfg.overlayEnabled;
        p.banner = st.cfg.showMapBanner;
        p.tracker = st.cfg.showTracker;
        p.hideCollected = st.hidingCollected();
        p.detailOnHover = st.cfg.showDetailOnHover;
        p.syncDelay = st.syncDelayMs();
        p.trackerCorner = st.cfg.trackerCorner;
        p.trackerX = st.cfg.trackerX;
        p.trackerY = st.cfg.trackerY;
        p.iconScale = st.cfg.iconScale;
        p.uiScale = st.cfg.uiScale;
        p.pinFade = st.pinFade;
        p.iconStyle = st.cfg.iconStyle;
        p.iconSet = st.cfg.iconSet;
        p.opacity = st.cfg.overlayOpacity;
        p.offsetX = st.cfg.offsetWx;
        p.offsetY = st.cfg.offsetWy;
        p.language = st.cfg.uiLanguage;
        p.district = st.data.districtFilter;
        p.districtNames = st.cfg.showDistricts;
        for (float share : st.gameProgress.share) p.gameShare += share;
        p.mapActive = st.nativeMap.active;
        p.nearbyHud = st.cfg.showNearbyHud;
        // Where the player is shows on the map (distance on a card) and in the list of nearby markers.
        // With neither a player on the move changes nothing of the picture
        if (!p.mapActive && !p.nearbyHud) p.playerX = p.playerY = 0.0;
        return p;
    }

    Picture m_last;
    bool m_valid = false;
    double m_drawnSec = 0.0;
};

}  // namespace lmap
