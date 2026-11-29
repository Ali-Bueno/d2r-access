#pragma once

#include "radar.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// What an auto-walk treats as shut beyond what the terrain layer reads: the
// monsters that never move, and the steps the game refused. The terrain layer
// drops every live unit's bits, so a barricade reads as floor
// (docs/keyboard-play.md, barricades). Pure logic over the collision World.
namespace D2RAccess::WalkObstacles {
using Radar::Position;

struct Cell {
	int x = 0, y = 0;
	bool operator==(const Cell&) const = default;
};

// The loaded cells round `at` that carry a monster's stamp.
std::vector<Cell> Footprint(const Radar::World& world, Position at);
// Writes OBJECT on each loaded cell: shut on every layer, and to the remembered
// map a thing that no way crosses but that cuts nothing off, as a barricade breaks.
void Stamp(Radar::World& world, std::span<const Cell> cells);

// The immobile monsters read on the level, by unit id: one stands where it was
// read until its stamp is gone, so it is a wall while no read reaches it.
class Immobile {
public:
	void Note(uint64_t session, int level, uint32_t id, Position at);
	// The stamped cells of every one; one whose loaded cells show no stamp is forgotten.
	std::vector<Cell> Cells(const Radar::World& world);
	size_t Size() const { return units_.size(); }
private:
	struct Unit { uint32_t id = 0; Position at; };
	uint64_t session_ = 0;
	int level_ = 0;
	std::vector<Unit> units_;
};

// The cells blamed for an order the body at `world.player` did not get to: on
// the line to it, the ones a unit marks if any do, never the body's own; for
// an order within the body's reach, the cells just past it.
std::vector<Cell> Blamed(const Radar::World& world, Position order);

// Refused cells, shut for the walks planned after the refusal until the cell
// changes, `RefusalMs` passes, or the level or game does.
class Refusals {
public:
	// Notes the cells blamed for `order`; how many were not noted already.
	size_t Note(const Radar::World& world, Position order, uint64_t now);
	void Expire(const Radar::World& world, uint64_t now);
	std::vector<Cell> Cells(const Radar::World& world) const; // none of another level or game
	size_t Size() const { return kept_.size(); }
private:
	struct Kept { Cell cell; uint16_t flags = 0; uint64_t at = 0; };
	uint64_t session_ = 0;
	int level_ = 0;
	std::vector<Kept> kept_;
};

// Policy, not game constants. Distances are collision subtiles.
inline constexpr uint64_t RefusalMs = 60000;  // how long a refused cell stays shut
inline constexpr size_t MaxRefused = 48;      // the oldest goes first past this
inline constexpr int RefusedSpan = 6;         // how far along the line to an order cells are blamed
inline constexpr int PastOrder = 2;           // the cells blamed past an order within the body's reach
inline constexpr size_t MaxImmobile = 64;     // immobile monsters kept, the oldest going first
}
