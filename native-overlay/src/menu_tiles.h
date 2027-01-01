#pragma once
#include <array>
#include <vector>

#include "badges.h"

namespace lmap {

// The families of the menu's Map page, a way to lay out MapGenie's categories on the screen and nothing else: the
// filters kept in filters.txt are the categories' own. Each category is in one family (checked by the tests); one
// that a later map adds goes with "others", shown only then.
struct MenuTile {
    const char* textKey;
    MenuIcon icon;
    std::vector<int> categories;  // MapGenie ids
};

inline const std::vector<MenuTile>& menuTiles() {
    static const std::vector<MenuTile> tiles = {
        {"tile.collection", {4, 3},
         {29182, 29093, 29120, 29143, 29146, 29149, 29155, 29183, 29185, 29244, 29246, 29245, 29167, 29168,
          29169, 29170, 29171, 29172, 29173, 29174, 29175, 29176, 29177, 29178, 29112, 29113, 29114, 29179,
          29180, 29181, 29159, 29163, 29165, 29162, 29161, 29158, 29154, 29164, 29156, 29160, 29157, 900112,
          900108}},
        {"tile.weapons", {9, 3},
         {29166}},
        {"tile.robberies", {5, 0},
         {29022, 29023, 29024, 29025, 29026, 29027, 29037, 29051, 29052, 29054, 29082, 29216, 10283}},
        {"tile.explore", {6, 1},
         {29065, 29066, 29067, 29152, 29153, 29150, 29144, 29148, 10323, 10374, 10352, 10355, 10354, 900107}},
        {"tile.boxes", {11, 1},
         {10296, 900102, 900103, 900113, 900104, 29083, 900109}},
        {"tile.gangs", {7, 6},
         {29133, 29134, 29135, 29136, 29137, 29138, 29139, 29140, 29141}},
        {"tile.stunts", {0, 6},
         {29019, 29057, 29059, 29060}},
        {"tile.races", {3, 3},
         {29084, 29085, 29086, 29087, 29088, 29089, 29090, 29091, 29142}},
        {"tile.vehicles", {7, 1},
         {29092, 29096, 29097, 29186, 29270, 29271, 29272, 29273, 29274, 29275, 29276, 29277, 29278, 29279,
          29280, 29281, 29282, 29283, 29284, 29285, 29286, 29287, 29288, 29289, 29290, 29291, 29292, 29293,
          29294}},
        {"tile.activities", {2, 4},
         {29011, 29013, 29015, 29061, 29196, 29017, 29028, 29099, 29030, 900110, 900111}},
        {"tile.missions", {1, 1},
         {10358, 10359, 10360, 10279, 10362, 10308, 10311, 900105}},
        {"tile.shops", {6, 0},
         {29021, 29031, 29041, 29029, 29032, 29033, 29034, 29035, 29036, 29038, 29039, 29040, 29062, 29063,
          29042, 29043, 29044, 29045, 29046, 29047, 29048, 29049, 29050, 29053, 29055, 29056, 10280, 900106}},
    };
    return tiles;
}

}  // namespace lmap
