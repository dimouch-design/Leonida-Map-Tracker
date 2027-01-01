#pragma once
// Zero-side-effect, SEH-guarded read-only CObject pool scanner for GTA 6 v1.0.2.1 (build 1794606036).
//
// Why this exists:
// OBJECT::GET_CLOSEST_OBJECT_OF_TYPE (RVA 0x04C20020 -> 0x029DE830) filters out all script-owned,
// pickup, and scenario-spawned collectible objects (popMask = 0x9036 and [ent+0xCC] != 0x3FFFFF),
// making script/scenario-spawned collectible cards (e.g. 0x721099CD Crystal) 100% invisible to it.
//
// Walking the live CObject fwPool (RVA 0x0ABBE2E8) directly in read-only memory sees ALL streamed
// CObject / CPickup props, filters by 3D distance <= maxRadius first on packed [ent+0x70/+0x7C],
// and resolves [ent+0x20] -> modelIndex (+0x5C) -> CModelInfo array -> uint64_t modelHash64 (+0x60)
// with zero native calls and zero dummy-promotion side effects.
#include <cstdint>

namespace lmap {

struct ObjectPoolMatch {
    float wx = 0.0f;
    float wy = 0.0f;
    float wz = 0.0f;
    float dist3d = 0.0f;
};

// Finds the nearest live CObject in `RVA 0x0ABBE2E8` within `maxRadius` metres (3D sphere around
// `(centerX, centerY, centerZ)`) whose 64-bit model hash equals `targetModel64`.
// Returns true and populates `out` when a matching object is found; false otherwise (or on non-1794606036 builds / faults).
bool findNearestObjectInPoolByModel64(const void* gameBase, uint32_t gameVersion,
                                      float centerX, float centerY, float centerZ, float maxRadius,
                                      uint64_t targetModel64, ObjectPoolMatch& out);

// Copies some of the game's memory; false, and no crash, where there is none.
bool copyGameMemory(uintptr_t from, void* to, size_t bytes);

}  // namespace lmap
