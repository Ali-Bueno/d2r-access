#pragma once

#include "native_level_areas.h"
#include "radar.h"

#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

// A level only crossed to reach the one beyond it: the Monastery Gate, a strip round the
// monastery's walls whose one way on is the gate into the Outer Cloister. A way into it from
// beside it leads to that gate. Pure logic. docs/level-exits.md#pass-through-levels
namespace D2RAccess::PassThrough {
// The level `level` is crossed to reach, or 0 when it is not a pass-through.
uint32_t Onward(uint32_t level);
// What a lock on an exit into `destination`, taken on `from`, goes on as once the player stands
// on `to`, 0 when nothing changes: into a pass-through from beside it, its way on; out of a
// pass-through whose way on was followed, across its border (`across`), the way back into it.
uint32_t Relay(uint32_t from, uint32_t to, uint32_t destination, bool across);
// Where the way on from pass-through `through` is: its crossing seen this game nearest `near`
// (CrossingMemory), else the middle of the edge it shares with the level beyond.
std::optional<Radar::Position> Gate(uint64_t session, const std::vector<NativeLevelAreas::Area>& areas, uint32_t through,
	Radar::Position near);
// The gates of the pass-throughs beside `level`, each as the point the crossing into it is chosen toward.
std::vector<Radar::LevelExit> Toward(uint64_t session, int level, const std::vector<NativeLevelAreas::Area>& areas,
	Radar::Position player);
// The cell of the axis-aligned stretch `first`..`last` nearest `gate`.
Radar::Position OnEdge(Radar::Position first, Radar::Position last, Radar::Position gate);
// How far crossing `at` stands from `gate`: the crossing into a pass-through is the one nearest its gate,
// wherever along the border the player stands (docs/level-exits.md#pass-through-levels).
inline double FromGate(Radar::Position at, Radar::Position gate) {
	return std::hypot(gate.x - at.x, gate.y - at.y);
}
}
