#pragma once

// What a marker asks to do (pick it up, scan it, a stunt…), said on its card: the text key for a category,
// nullptr when its name says enough (shops, bus stops) or when its markers ask different things.
// MapGenie's ids (29xxx), Gamersky's (10xxx) and the mod's own (900xxx) never mean two things: one table.
namespace lmap {

inline const char* todoKey(int catId) {
    if (catId >= 29270 && catId <= 29294) return "todo.standout";
    if ((catId >= 29167 && catId <= 29181) || (catId >= 29112 && catId <= 29114) ||
        (catId >= 10375 && catId <= 10392)) return "todo.collect";                      // cards
    if (catId >= 29133 && catId <= 29141) return "todo.operation";
    if (catId == 29154 || (catId >= 29156 && catId <= 29165)) return "todo.scan";       // AHOL street art (29155: meteorites, below)
    if (catId >= 29086 && catId <= 29091) return "todo.race";
    if (catId >= 29022 && catId <= 29027) return "todo.rob";
    switch (catId) {
    case 29146: case 10394: case 29155: case 10357:                                     // doubloons, meteorites
    case 29149: case 10393: case 29183: case 29185: return "todo.collect";              // treasures, clothing, watches
    case 29120: case 10299: case 900112: case 29093: case 10300: return "todo.read";
    case 29182: case 10303: return "todo.flamingo";
    case 29065: case 29066: case 29067: case 29152: case 29153:
    case 10292: case 10293: case 10294: case 10309: case 10371: case 10373:
    case 29143: case 10367:                                                             // playlists: posters
    case 29186: case 10372: return "todo.scan";                                         // Wyman's wrecks
    case 29244: case 29245: case 29246: return "todo.scan_magazine";
    case 29144: case 10368: return "todo.mural";
    case 29060: return "todo.bridge";
    case 29059: return "todo.knife";
    case 10312: return "todo.flight";                                                   // Gamersky: bridges and knife flights
    case 29019: case 10316: return "todo.jump";
    case 29057: case 10317: return "todo.base";
    case 29084: case 29085: return "todo.trial";
    case 10313: return "todo.race";
    case 29142: case 10315: return "todo.drone";
    case 29051: case 29052: case 29054: case 10286: case 10287: case 10288: case 10289: return "todo.rob";
    case 29037: return "todo.tow";
    case 29216: case 10284: return "todo.lab";
    case 10285: return "todo.operation";
    case 10296: case 29083: case 10366: case 900102: case 900103: case 900104: case 900113: return "todo.open";
    case 10305: return "todo.standout";
    case 29092: return "todo.rare";
    case 29097: case 10281: return "todo.moses";
    case 29096: case 10282: return "todo.randy";
    case 29011: case 10310: return "todo.hoop";
    case 29196: case 10302: return "todo.meditate";
    case 29150: case 10295: return "todo.dive";
    case 29148: case 10298: return "todo.wreck";
    case 900108: return "todo.bottle";
    case 900107: return "todo.effigy";
    case 10374: return "todo.hunt";
    default: return nullptr;
    }
}

}  // namespace lmap
