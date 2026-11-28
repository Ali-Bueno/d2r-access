#include "pass_through.h"

#include "crossing_memory.h"
#include "level_areas.h"

#include <algorithm>

namespace D2RAccess::PassThrough {
namespace {
// Levels.txt Id and Name. No column of the sheet tells a pass-through apart: an outdoor border is
// in no Vis list (Tamoe Highland's Vis0-7 name only the Pit), and the Gate's Vis1 names the Cloister
// as every walked join does. docs/level-exits.md#pass-through-levels
constexpr uint32_t MonasteryGate = 26; // "Act 1 - Monastery", 64x18 tiles, no warp
constexpr uint32_t OuterCloister = 27; // "Act 1 - Courtyard 1", Depend 26
struct Way { uint32_t through, onward; };
constexpr Way Ways[] = {{MonasteryGate, OuterCloister}};
}

uint32_t Onward(uint32_t level) {
	for (const auto& way : Ways)
		if (way.through == level) return way.onward;
	return 0;
}

uint32_t Relay(uint32_t from, uint32_t to, uint32_t destination, bool across) {
	if (from == to || !destination) return 0;
	if (destination == to && Onward(to) && Onward(to) != from) return Onward(to);
	if (Onward(from) == destination && to != destination && across) return from;
	return 0;
}

std::optional<Radar::Position> Gate(uint64_t session, const std::vector<NativeLevelAreas::Area>& areas, uint32_t through,
	Radar::Position near) {
	const uint32_t onward = Onward(through);
	if (!onward) return std::nullopt;
	if (const auto seen = CrossingMemory::Find(session, static_cast<int>(through), onward, near)) return seen;
	for (const auto& crossing : LevelAreas::Neighbours(areas, through))
		if (crossing.level == onward) return crossing.position;
	return std::nullopt;
}

std::vector<Radar::LevelExit> Toward(uint64_t session, int level, const std::vector<NativeLevelAreas::Area>& areas,
	Radar::Position player) {
	std::vector<Radar::LevelExit> toward;
	for (const auto& crossing : LevelAreas::Neighbours(areas, static_cast<uint32_t>(level))) {
		const uint32_t onward = Onward(crossing.level);
		if (!onward || onward == static_cast<uint32_t>(level)) continue;
		if (const auto gate = Gate(session, areas, crossing.level, player)) toward.push_back({*gate, crossing.level});
	}
	return toward;
}

Radar::Position OnEdge(Radar::Position first, Radar::Position last, Radar::Position gate) {
	return {std::clamp(gate.x, std::min(first.x, last.x), std::max(first.x, last.x)),
		std::clamp(gate.y, std::min(first.y, last.y), std::max(first.y, last.y))};
}
}
