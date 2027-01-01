#pragma once
// The category "Rare Vehicle": the game counts none of them. One is ticked when the player gets into that very model
// at its marker, so the player's own car parked there ticks nothing. Nothing is ever unticked from it.
#include <cmath>
#include <cstdint>
#include <string>
#include "map_data.h"

namespace lmap {

constexpr int kRareVehicleCategory = 29092;  // MapGenie's
constexpr double kRareVehicleM = 15.0;       // from the vehicle got into to its marker, which was placed by hand
constexpr double kRareVehicleLogM = 60.0;    // one got into that close is written to the log even when it ticks nothing

struct RareVehicle {
    int64_t marker;
    uint64_t model;
};
// A model's key: the low half of MurmurHash3 x64-128 (seed 0) of its name, given here beside it
inline constexpr RareVehicle kRareVehicles[] = {
    {1091108, 0xFDA9BEA1D416F987ull},  // blast
    {1091110, 0xEFBDE46D13A6E565ull},  // boxville
    {1091118, 0xFDF0D712CD97F52Cull},  // hellion
    {1091121, 0x5CC62112F58B4E42ull},  // ragno
    {1091124, 0x4F0A932DE35A0E73ull},  // ridgway
    {1091125, 0xF1F7FF01F23FE089ull},  // rumpo
    {1091126, 0x22E9AE3CD4DC5EFFull},  // seashark
    {1091131, 0x4B82320CC5293143ull},  // verus
    {1091132, 0xD1AC77F0E14DBC67ull},  // volatus
    {1091150, 0xB8A9409BD69C586Cull},  // scorcher
    {1091154, 0x4491DD0C59FF2889ull},  // sungrazer
};

struct BoardedVehicle {
    uint32_t model = 0;  // the low half of the key: GET_ENTITY_MODEL promises no more
    float x = 0.0f, y = 0.0f, z = 0.0f;
};

struct RareVehicleMatch {
    std::string key;      // the marker to tick, empty: none
    std::string nearest;  // for the log: the nearest marker of the category, whatever the model, empty: none around
    double nearestM = 0.0;
};

inline RareVehicleMatch rareVehicleAt(const MapDataStore& data, const BoardedVehicle& vehicle) {
    RareVehicleMatch match;
    match.nearestM = kRareVehicleLogM;
    double keyM = kRareVehicleM;
    for (const auto& known : kRareVehicles) {
        const Marker* m = data.getMarker(data.refOf("mg:" + std::to_string(known.marker)));
        if (!m || m->catId != kRareVehicleCategory) continue;
        const double away = std::hypot(m->wx - vehicle.x, m->wy - vehicle.y);
        if (away <= match.nearestM) {
            match.nearestM = away;
            match.nearest = m->progressKey;
        }
        if (away <= keyM && vehicle.model == static_cast<uint32_t>(known.model)) {
            keyM = away;
            match.key = m->progressKey;
        }
    }
    return match;
}

// Tells when the player, seen on foot, is seen in a vehicle.
class BoardingWatch {
public:
    // PLAYING: false when the player is not there or behind a black screen: what comes next is not a boarding
    bool boarded(bool inVehicle, bool playing) {
        const bool now = playing && m_onFoot && inVehicle;
        m_onFoot = playing && !inVehicle;
        return now;
    }

private:
    bool m_onFoot = false;  // seen on foot the last time
};

}  // namespace lmap
