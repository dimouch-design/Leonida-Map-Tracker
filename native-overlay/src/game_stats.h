#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lmap {

// What the game itself counts of a save, for the menu's statistics, session and badges. Read only, with the owner
// story000: the two characters together. Every one of them was read in a running game of build 1.0.2.1 (probe of
// 2027-01-01). The names come from gta6-hash-database (NotHGM, MIT License), data/save.
enum class StatId : int {
    WheelieLongest, StoppieLongest, TwoWheelsLongest, FallSurvived, SkydiveLongest, FlipsInJump, SpinsInJump,
    Shots, Accuracy, Headshots, Tires, Windows, Reloads,
    PlayTime, Missions, SideTasks, Deaths,
    Earned, EarnedRobberies, EarnedCollectibles, SpentClothes, SpentFood, SpentFuel,
    Driven, Walked, Run, Swum, Sailed, Flown, Parachuted, WheelieTotal, StoppieTotal, VehiclesStolen, Accidents,
    Jumps, PlaneLandings,
    StarsLost, LongestWanted, CopCars, Cameras, Sprayed,
    Fish, FishSpecies, Hoops, Meditations, Workouts, Meals, HandHolding, Tills, Safes,
    Count
};
constexpr size_t kStats = static_cast<size_t>(StatId::Count);

enum class StatKind : int { Count, Metres, Milliseconds, Percent, Dollars };

enum class StatGroup : int { Records, Shooting, General, Money, Travel, Police, Activities, Count };
constexpr int kStatGroups = static_cast<int>(StatGroup::Count);

struct StatLine {
    StatId id;
    StatGroup group;
    StatKind kind;
    const char* textKey;
    const char* base;       // the game's names, hashed as it does
    const char* qualifier;  // "": none
};

inline const std::array<StatLine, kStats>& statLines() {
    using I = StatId;
    using G = StatGroup;
    using K = StatKind;
    static const std::array<StatLine, kStats> lines = {{
        {I::WheelieLongest, G::Records, K::Metres, "stat.wheelie_longest", "longestdist", "wheelie"},
        {I::StoppieLongest, G::Records, K::Metres, "stat.stoppie_longest", "longestdist", "stoppie"},
        {I::TwoWheelsLongest, G::Records, K::Metres, "stat.two_wheels_longest", "longestdist", "twowheel"},
        {I::FallSurvived, G::Records, K::Metres, "stat.fall_survived", "longestsurvivedfreefall", ""},
        {I::SkydiveLongest, G::Records, K::Metres, "stat.skydive_longest", "longestskydive", ""},
        {I::FlipsInJump, G::Records, K::Count, "stat.flips", "mostflipsinonejump", ""},
        {I::SpinsInJump, G::Records, K::Count, "stat.spins", "mostspinsinonejump", ""},
        {I::Shots, G::Shooting, K::Count, "stat.shots", "numused", "ammo"},
        {I::Accuracy, G::Shooting, K::Percent, "stat.accuracy", "weaponaccuracy", ""},
        {I::Headshots, G::Shooting, K::Count, "stat.headshots", "headshots", ""},
        {I::Tires, G::Shooting, K::Count, "stat.tires", "tirespoppedbygunshot", ""},
        {I::Windows, G::Shooting, K::Count, "stat.windows", "windowsbroken", ""},
        {I::Reloads, G::Shooting, K::Count, "stat.reloads", "timesreloaded", ""},
        {I::PlayTime, G::General, K::Milliseconds, "stat.play_time", "totalplayingtimems", ""},
        {I::Missions, G::General, K::Count, "stat.missions", "numcompleted", "storymissions"},
        {I::SideTasks, G::General, K::Count, "stat.side_tasks", "sidetaskscompleted", ""},
        {I::Deaths, G::General, K::Count, "stat.deaths", "deaths", ""},
        {I::Earned, G::Money, K::Dollars, "stat.earned", "lifetimemoneyearned", ""},
        {I::EarnedRobberies, G::Money, K::Dollars, "stat.earned_robberies", "lifetimemoneyearned", "robberies"},
        {I::EarnedCollectibles, G::Money, K::Dollars, "stat.earned_collectibles", "lifetimemoneyearned", "soldcollectibles"},
        {I::SpentClothes, G::Money, K::Dollars, "stat.spent_clothes", "lifetimemoneyspent", "clothes"},
        {I::SpentFood, G::Money, K::Dollars, "stat.spent_food", "lifetimemoneyspent", "food"},
        {I::SpentFuel, G::Money, K::Dollars, "stat.spent_fuel", "lifetimemoneyspent", "vehiclerefuel"},
        {I::Driven, G::Travel, K::Metres, "stat.driven", "dist", "landcraft"},
        {I::Walked, G::Travel, K::Metres, "stat.walked", "dist", "walking"},
        {I::Run, G::Travel, K::Metres, "stat.run", "dist", "running"},
        {I::Swum, G::Travel, K::Metres, "stat.swum", "dist", "swimming"},
        {I::Sailed, G::Travel, K::Metres, "stat.sailed", "dist", "watercraft"},
        {I::Flown, G::Travel, K::Metres, "stat.flown", "dist", "aircraft"},
        {I::Parachuted, G::Travel, K::Metres, "stat.parachuted", "dist", "parachute"},
        {I::WheelieTotal, G::Travel, K::Metres, "stat.wheelie_total", "totaldist", "wheelie"},
        {I::StoppieTotal, G::Travel, K::Metres, "stat.stoppie_total", "totaldist", "stoppie"},
        {I::VehiclesStolen, G::Travel, K::Count, "stat.vehicles_stolen", "stolen", "vehicle"},
        {I::Accidents, G::Travel, K::Count, "stat.accidents", "largeaccidents", ""},
        {I::Jumps, G::Travel, K::Count, "stat.jumps", "uniquestuntscompleted", "stuntjumps"},
        {I::PlaneLandings, G::Travel, K::Count, "stat.plane_landings", "planelandings", ""},
        {I::StarsLost, G::Police, K::Count, "stat.stars_lost", "evadedwantedlevel", "any"},
        {I::LongestWanted, G::Police, K::Milliseconds, "stat.longest_wanted", "longesttimeinwantedlevel", "any"},
        {I::CopCars, G::Police, K::Count, "stat.cop_cars", "stolen", "copveh"},
        {I::Cameras, G::Police, K::Count, "stat.cameras", "destroyed", "cctv"},
        {I::Sprayed, G::Police, K::Count, "stat.sprayed", "paynsprayed", ""},
        {I::Fish, G::Activities, K::Count, "stat.fish", "totalcaught", "fish"},
        {I::FishSpecies, G::Activities, K::Count, "stat.fish_species", "uniquecaught", "fish"},
        {I::Hoops, G::Activities, K::Count, "stat.hoops", "timesscored", "basketball"},
        {I::Meditations, G::Activities, K::Count, "stat.meditations", "totalmeditations", ""},
        {I::Workouts, G::Activities, K::Count, "stat.workouts", "numworkoutscompleted", ""},
        {I::Meals, G::Activities, K::Count, "stat.meals", "numconsumed", "food"},
        {I::HandHolding, G::Activities, K::Milliseconds, "stat.hand_holding", "totalplayingtimems", "partnerhandholding"},
        {I::Tills, G::Activities, K::Count, "stat.tills", "robbedtills", ""},
        {I::Safes, G::Activities, K::Count, "stat.safes", "robbedsafes", ""},
    }};
    return lines;
}

inline const StatLine& statLine(StatId id) { return statLines()[static_cast<size_t>(id)]; }

// Distances and shares keep their decimals; the rest is read as a whole number, exact
inline bool readAsFloat(StatKind kind) { return kind == StatKind::Metres || kind == StatKind::Percent; }

// What the game last answered; -1: no answer.
struct GameStats {
    std::array<double, kStats> value;
    GameStats() { value.fill(-1.0); }
    double get(StatId id) const { return value[static_cast<size_t>(id)]; }
    bool known(StatId id) const { return get(id) >= 0.0; }
    void set(StatId id, double v) { value[static_cast<size_t>(id)] = v; }
    bool any() const {
        for (double v : value) if (v >= 0.0) return true;
        return false;
    }
    // The ways of moving that do not overlap (a wheelie is driven, swimming under water is swum)
    double travelled() const {
        double sum = 0.0;
        for (StatId id : {StatId::Driven, StatId::Walked, StatId::Run, StatId::Swum, StatId::Sailed, StatId::Flown, StatId::Parachuted}) {
            if (!known(id)) return -1.0;
            sum += get(id);
        }
        return sum;
    }
};

// An answer of the game as a value, -1 when it cannot be one.
inline double checkedStat(bool answered, double value) {
    return answered && std::isfinite(value) && value >= 0.0 ? value : -1.0;
}

// How a language writes them; the units come from its texts file.
struct StatFormat {
    bool decimalComma = true;
    bool miles = false;  // feet and miles, in English
    std::wstring m = L"m", km = L"km", min = L"min", h = L"h", s = L"s";
};

inline std::wstring statDigits(long long n, bool decimalComma) {
    std::wstring s = std::to_wstring(n);
    for (int at = static_cast<int>(s.size()) - 3; at > 0; at -= 3) s.insert(static_cast<size_t>(at), 1, decimalComma ? L'\x202F' : L',');
    return s;
}

// Cut, never rounded up: "300 m" means that 300 were done.
inline std::wstring statText(StatKind kind, double value, const StatFormat& f) {
    if (value < 0.0 || !std::isfinite(value)) return L"-";
    const auto whole = [&](double v) { return statDigits(static_cast<long long>(std::floor(v + 1e-6)), f.decimalComma); };
    const auto tenth = [&](double v) {
        const long long t = static_cast<long long>(std::floor(v * 10.0 + 1e-6));
        std::wstring out = statDigits(t / 10, f.decimalComma);
        if (t % 10 != 0 && t < 1000) out += (f.decimalComma ? L"," : L".") + std::to_wstring(t % 10);
        return out;
    };
    switch (kind) {
        case StatKind::Metres:
            if (f.miles) return value < 1609.344 ? whole(value * 3.28084) + L"\x00A0" L"ft" : tenth(value / 1609.344) + L"\x00A0" L"mi";
            return value < 1000.0 ? whole(value) + L"\x00A0" + f.m : tenth(value / 1000.0) + L"\x00A0" + f.km;
        case StatKind::Milliseconds: {
            const long long minutes = static_cast<long long>(value / 60000.0);
            if (minutes == 0) return whole(value / 1000.0) + L"\x00A0" + f.s;
            if (minutes < 60) return std::to_wstring(minutes) + L"\x00A0" + f.min;
            std::wstring rest = std::to_wstring(minutes % 60);
            if (rest.size() < 2) rest.insert(0, 1, L'0');
            return statDigits(minutes / 60, f.decimalComma) + L"\x00A0" + f.h + (minutes % 60 == 0 ? L"" : L"\x00A0" + rest);
        }
        case StatKind::Percent: return tenth(value) + (f.decimalComma ? L"\x00A0%" : L"%");
        case StatKind::Dollars: return f.decimalComma ? whole(value) + L"\x00A0$" : L"$" + whole(value);
        case StatKind::Count: break;
    }
    return whole(value);
}

}  // namespace lmap
