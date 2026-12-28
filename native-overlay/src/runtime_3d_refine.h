#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_set>
#include <vector>
#include "vicehook_dyn.h"

namespace lmap {

enum class RefineChannel : uint8_t {
    GuidProp   = 0,  // COLLECTABLE::_COLLECTABLE_GET_DATA_GUID + OBJECT::_GET_PROP_WORLD_POSITION
    SpawnModel = 1,  // COLLECTABLE::_COLLECTABLE_GET_SPAWN_MODEL + OBJECT::GET_CLOSEST_OBJECT_OF_TYPE
    Location   = 2,  // MISC::_GET_LOCATION_BLIP_COORDS(hash, 0)
};

inline const char* refineChannelTag(RefineChannel ch) {
    switch (ch) {
        case RefineChannel::GuidProp:   return "guid";
        case RefineChannel::SpawnModel: return "model";
        case RefineChannel::Location:   return "loc";
    }
    return "3d";
}

struct RuntimeRefineTarget {
    uint32_t hash = 0;
    char kind = 'c';
    std::string progressKey;
    double wx = 0.0;
    double wy = 0.0;
    float wz = 0.0f;
    bool hasWz = false;
    uint32_t queryHash = 0;  // underlying native hash when `hash` is synthetic (0 -> use `hash`)

    uint32_t nativeHash() const { return queryHash != 0 ? queryHash : hash; }
};

struct RuntimeRefinedCoord {
    uint32_t hash = 0;
    std::string progressKey;
    RefineChannel channel = RefineChannel::GuidProp;
    double wx = 0.0;
    double wy = 0.0;
    float wz = 0.0f;
};

enum class RefineVerdict : uint8_t {
    RejectInvalid = 0,
    RejectUnderwaterSentinel,
    RejectTooFar,
    SettledNoChange,
    Accepted,
};

inline double refineMaxHorizontalM(RefineChannel ch) {
    switch (ch) {
        case RefineChannel::GuidProp:   return 20.0;
        case RefineChannel::SpawnModel: return 15.0;
        case RefineChannel::Location:   return 25.0;
    }
    return 15.0;
}

inline double refineMinJitterM(RefineChannel ch) {
    return (ch == RefineChannel::Location) ? 0.10 : 0.05;
}

inline bool isFiniteNonZero3d(double x, double y, float z) {
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
    return std::fabs(x) >= 0.01 || std::fabs(y) >= 0.01 || std::fabs(z) >= 0.01;
}

inline bool isWithinLeonidaRefineBounds(double x, double y, float z) {
    const bool okX = (x >= -11000.0 && x <= 6000.0);
    const bool okY = (y >= -9000.0 && y <= 10000.0);
    const bool okZ = (z >= -200.0f && z <= 600.0f);
    return okX && okY && okZ;
}

inline RefineVerdict evaluateVerticalDelta(RefineChannel ch, double dxy, double dz, double maxDxy) {
    const double dist3d = std::hypot(dxy, dz);
    // GET_CLOSEST_OBJECT_OF_TYPE searches a 3D sphere of radius <= 15.0 m around Path-2 (wx, wy, wz)
    const bool tooFar = (ch == RefineChannel::SpawnModel) ? (dist3d > maxDxy) : (std::fabs(dz) > 50.0);
    if (tooFar) return RefineVerdict::RejectTooFar;
    if (dist3d < refineMinJitterM(ch)) return RefineVerdict::SettledNoChange;
    return RefineVerdict::Accepted;
}

// Pure validation and clamping rules for Path-3 runtime 3D coordinate candidates.
inline RefineVerdict evaluateRuntime3dCandidate(RefineChannel ch,
                                                double baseWx, double baseWy, float baseWz, bool hasBaseWz,
                                                double candX, double candY, float candZ) {
    if (!isFiniteNonZero3d(candX, candY, candZ) || !isWithinLeonidaRefineBounds(candX, candY, candZ)) {
        return RefineVerdict::RejectInvalid;
    }
    // Guard against positive/surface Z sentinels in discovery.zmt for underwater markers (wz < -2.0 m)
    if (ch == RefineChannel::Location && hasBaseWz && baseWz < -2.0f && candZ >= 0.0f) {
        return RefineVerdict::RejectUnderwaterSentinel;
    }
    const double dxy = std::hypot(candX - baseWx, candY - baseWy);
    const double maxDxy = refineMaxHorizontalM(ch);
    if (dxy > maxDxy) return RefineVerdict::RejectTooFar;
    if (!hasBaseWz) return RefineVerdict::Accepted;
    return evaluateVerticalDelta(ch, dxy, static_cast<double>(candZ) - static_cast<double>(baseWz), maxDxy);
}

struct Runtime3dNatives {
    bool hasGuidProp = false;
    bool hasSpawnModel = false;
    bool hasLocation = false;
    std::function<bool(uint32_t hash, vh::Entity& outGuid)> getGuid;
    std::function<bool(const vh::Entity& guid, vh::Vector3& outPos)> getPropPos;
    std::function<uint64_t(uint32_t hash)> getSpawnModel;
    std::function<bool(const vh::Vector3& center, float radius, uint64_t model64, vh::Vector3& outPos)> snapClosestModel;
    std::function<bool(uint32_t locHash, vh::Vector3& outPos)> getLocationPos;

    bool anyAvailable() const { return hasGuidProp || hasSpawnModel || hasLocation; }
};

// Script-fiber proximity-gated, rate-limited, per-session cached runtime 3D coordinate refiner.
class Runtime3dRefiner {
public:
    static constexpr double kGuidProximityM      = 80.0;
    static constexpr double kModelProximityM     = 45.0;
    static constexpr double kModelResetDistM     = 120.0;
    static constexpr float  kModelSearchRadiusM  = 15.0f;
    static constexpr double kLocProximityM       = 100.0;
    static constexpr double kLocResetDistM       = 180.0;
    static constexpr uint64_t kTickIntervalMs    = 500;
    static constexpr uint64_t kGuidRetryMs       = 2500;
    static constexpr uint64_t kModelRetryMs      = 8000;
    static constexpr int    kMaxModelProbesTick  = 2;
    static constexpr uint8_t kMaxModelTriesVisit = 3;

    void setTargets(std::vector<RuntimeRefineTarget> targets) {
        m_baseline = std::move(targets);
        resetSession();
    }

    // Resets all per-session probe caches and restores baseline coordinates on save reload/switch.
    void resetSession() {
        m_live = m_baseline;
        m_states.assign(m_live.size(), TargetState{});
        m_nextTickMs = 0;
        m_cursor = 0;
    }

    size_t targetCount() const { return m_live.size(); }
    const std::vector<RuntimeRefineTarget>& liveTargets() const { return m_live; }

    void tick(uint64_t nowMs, double playerWx, double playerWy, double playerWz,
              const Runtime3dNatives& natives,
              const std::unordered_set<uint32_t>& excludedHashes,
              std::vector<RuntimeRefinedCoord>& outRefined) {
        if (m_live.empty() || !natives.anyAvailable() || nowMs < m_nextTickMs) return;
        if (!std::isfinite(playerWx) || !std::isfinite(playerWy) || !std::isfinite(playerWz)) return;
        m_nextTickMs = nowMs + kTickIntervalMs;

        int modelProbes = 0;
        const size_t n = m_live.size();
        for (size_t step = 0; step < n; ++step) {
            const size_t idx = (m_cursor + step) % n;
            RuntimeRefineTarget& t = m_live[idx];
            TargetState& st = m_states[idx];
            if (st.done || excludedHashes.count(t.hash) != 0) continue;
            tickTarget(nowMs, playerWx, playerWy, playerWz, natives, t, st, modelProbes, outRefined);
        }
        m_cursor = (m_cursor + 7) % n;
    }

private:
    struct TargetState {
        bool done = false;
        bool guidChecked = false;
        bool hasGuid = false;
        vh::Entity guid{};
        uint64_t guidCooldownMs = 0;
        bool modelChecked = false;
        uint64_t spawnModel = 0;
        uint64_t modelCooldownMs = 0;
        uint8_t modelTries = 0;
        bool locVisited = false;
    };

    static void tickTarget(uint64_t nowMs, double playerWx, double playerWy, double playerWz,
                           const Runtime3dNatives& natives, RuntimeRefineTarget& t, TargetState& st,
                           int& modelProbes, std::vector<RuntimeRefinedCoord>& outRefined) {
        const double dist = std::hypot(t.wx - playerWx, t.wy - playerWy);
        if (dist > kLocResetDistM) st.locVisited = false;
        if (dist > kModelResetDistM) st.modelTries = 0;
        if (dist > kLocProximityM) return;
        if (tryGuidChannel(nowMs, dist, natives, t, st, outRefined)) return;
        if (trySpawnModelChannel(nowMs, dist, playerWz, natives, t, st, modelProbes, outRefined)) return;
        tryLocationChannel(natives, t, st, outRefined);
    }

    // Channel 1: Zero-side-effect GUID prop snapping (112 AHOL street-art items, dist <= 80 m)
    static bool tryGuidChannel(uint64_t nowMs, double dist, const Runtime3dNatives& natives,
                               RuntimeRefineTarget& t, TargetState& st,
                               std::vector<RuntimeRefinedCoord>& outRefined) {
        if (t.kind != 'c' || !natives.hasGuidProp || dist > kGuidProximityM) return false;
        if (!st.guidChecked) {
            st.guidChecked = true;
            st.hasGuid = natives.getGuid && natives.getGuid(t.nativeHash(), st.guid) && st.guid.valid();
        }
        if (!st.hasGuid) return false;
        if (nowMs >= st.guidCooldownMs && natives.getPropPos) {
            vh::Vector3 pos{};
            if (natives.getPropPos(st.guid, pos)) {
                applyVerdict(t, st, RefineChannel::GuidProp, pos, outRefined);
            } else {
                st.guidCooldownMs = nowMs + kGuidRetryMs;
            }
        }
        return true;  // Has an exact GUID: never fall back to SpawnModel or Location blip
    }

    static void probeSpawnModelOnce(uint64_t nowMs, double playerWz, const Runtime3dNatives& natives,
                                    RuntimeRefineTarget& t, TargetState& st, int& modelProbes,
                                    std::vector<RuntimeRefinedCoord>& outRefined) {
        ++modelProbes;
        ++st.modelTries;
        const float cz = t.hasWz ? t.wz : static_cast<float>(playerWz);
        const vh::Vector3 center{static_cast<float>(t.wx), static_cast<float>(t.wy), cz, 0.0f};
        vh::Vector3 pos{};
        if (natives.snapClosestModel(center, kModelSearchRadiusM, st.spawnModel, pos)) {
            if (!applyVerdict(t, st, RefineChannel::SpawnModel, pos, outRefined)) {
                st.modelCooldownMs = nowMs + kModelRetryMs * 2;
            }
        } else {
            st.modelCooldownMs = nowMs + kModelRetryMs;
        }
    }

    // Channel 2: Proximity-gated, one-shot cached SpawnModel snapping (793 collectibles, dist <= 45 m)
    static bool trySpawnModelChannel(uint64_t nowMs, double dist, double playerWz,
                                     const Runtime3dNatives& natives,
                                     RuntimeRefineTarget& t, TargetState& st, int& modelProbes,
                                     std::vector<RuntimeRefinedCoord>& outRefined) {
        if (t.kind != 'c' || !natives.hasSpawnModel) return false;
        if (!st.modelChecked) {
            st.modelChecked = true;
            st.spawnModel = natives.getSpawnModel ? natives.getSpawnModel(t.nativeHash()) : 0ull;
        }
        if (st.spawnModel == 0) return false;
        const bool ready = dist <= kModelProximityM && modelProbes < kMaxModelProbesTick &&
                           st.modelTries < kMaxModelTriesVisit && nowMs >= st.modelCooldownMs;
        if (ready && natives.snapClosestModel) {
            probeSpawnModelOnce(nowMs, playerWz, natives, t, st, modelProbes, outRefined);
        }
        return true;  // Has a physical SpawnModel: do not overwrite with a discovery blip anchor
    }

    static bool isDiscoveryKind(char kind) {
        return kind == 'b' || kind == 'g' || kind == 'r' || kind == 't' || kind == 'j';
    }

    static bool canUseLocationFallback(const RuntimeRefineTarget& t, const TargetState& st,
                                       const Runtime3dNatives& natives) {
        if (isDiscoveryKind(t.kind)) return true;
        if (t.kind != 'c') return false;
        const bool noGuid = !natives.hasGuidProp || (st.guidChecked && !st.hasGuid);
        const bool noModel = !natives.hasSpawnModel || (st.modelChecked && st.spawnModel == 0);
        return noGuid && noModel;
    }

    // Channel 3: Live Discovery Location Entity Override ('b'/'g'/'r'/'t'/'j' + non-prop 'c', dist <= 100 m)
    static void tryLocationChannel(const Runtime3dNatives& natives,
                                   RuntimeRefineTarget& t, TargetState& st,
                                   std::vector<RuntimeRefinedCoord>& outRefined) {
        if (!natives.hasLocation || st.locVisited || !natives.getLocationPos) return;
        if (!canUseLocationFallback(t, st, natives)) return;
        st.locVisited = true;
        vh::Vector3 pos{};
        if (natives.getLocationPos(t.nativeHash(), pos)) {
            applyVerdict(t, st, RefineChannel::Location, pos, outRefined);
        }
    }

    static double roundCm(double v) {
        const double r = std::round(v * 100.0) / 100.0;
        return r == 0.0 ? 0.0 : r;
    }

    static bool applyVerdict(RuntimeRefineTarget& t, TargetState& st, RefineChannel ch,
                             const vh::Vector3& pos, std::vector<RuntimeRefinedCoord>& outRefined) {
        const double cx = roundCm(static_cast<double>(pos.x));
        const double cy = roundCm(static_cast<double>(pos.y));
        const float cz = static_cast<float>(roundCm(static_cast<double>(pos.z)));
        const RefineVerdict v = evaluateRuntime3dCandidate(ch, t.wx, t.wy, t.wz, t.hasWz, cx, cy, cz);
        if (v == RefineVerdict::Accepted) {
            t.wx = cx;
            t.wy = cy;
            t.wz = cz;
            t.hasWz = true;
            st.done = true;
            outRefined.push_back({t.hash, t.progressKey, ch, cx, cy, cz});
            return true;
        }
        if (v == RefineVerdict::SettledNoChange) {
            st.done = true;
            return true;
        }
        return false;
    }

    std::vector<RuntimeRefineTarget> m_baseline;
    std::vector<RuntimeRefineTarget> m_live;
    std::vector<TargetState> m_states;
    uint64_t m_nextTickMs = 0;
    size_t m_cursor = 0;
};

}  // namespace lmap
