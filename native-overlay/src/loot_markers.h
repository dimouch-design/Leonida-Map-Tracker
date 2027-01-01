#pragma once
// Which marker of the Loot group is a thing the game says was opened (opened_list.h).
#include <cmath>
#include <cstdint>
#include <string>
#include "map_data.h"
#include "opened_list.h"

namespace lmap {

constexpr int kScoopContainerCategory = 900102;  // scripts/add_yellow_boxes.py
constexpr int kScoopCrateCategory = 900103;
constexpr int kOtherSafeCategory = 900104;
constexpr int kSafeWithCodeCategory = 900113;
// Seen in the list on 2027-01-01, each at its marker to the centimetre
constexpr uint64_t kScoopContainerModel64 = 0x30C4EDFF75B22870ull;
constexpr uint64_t kScoopCrateModel64 = 0x37A9BC8371C02112ull;

inline bool isYellowBox(uint64_t model) { return model == kYellowBoxModel64 || model == kYellowPhoneBoxModel64; }

inline bool isScoop(uint64_t model) { return model == kScoopContainerModel64 || model == kScoopCrateModel64; }

// The marker's key, empty when it is none of them
inline std::string lootMarkerOf(const MapDataStore& data, const OpenedThing& thing) {
    if (!isYellowBox(thing.model) && !isScoop(thing.model)) {
        // A safe has many models. In the list of 2027-01-01 one was at its marker to the centimetre; what lies in a
        // safe is a metre or two from it
        for (const int category : {kSafeWithCodeCategory, kOtherSafeCategory}) {
            const std::string key = data.nearestKeyOfCategory(category, thing.x, thing.y, 0.1);
            const Marker* safe = key.empty() ? nullptr : data.getMarker(data.refOf(key));
            if (safe && safe->hasWz && std::fabs(safe->wz - thing.z) < 0.1f) return key;
        }
        return {};
    }
    const int category = isYellowBox(thing.model)                 ? kYellowBoxCategory
                         : thing.model == kScoopContainerModel64 ? kScoopContainerCategory
                                                                 : kScoopCrateCategory;
    return data.nearestKeyOfCategory(category, thing.x, thing.y, kBoxMarkerM);
}

}  // namespace lmap
