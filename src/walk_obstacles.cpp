#include "walk_obstacles.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace D2RAccess::WalkObstacles {
namespace {
// Collision bits (docs/collision-semantics.md).
constexpr uint16_t Missile = 0x40, Player = 0x80, Monster = 0x100, NoPath = 0x1000, Pet = 0x2000, Corpse = 0x8000;
// The game's footprint patterns span a cell round the centre (radar.h InBody),
// and a live stamp can sit a cell off where its unit is drawn (radar.h LeftMarkers).
constexpr int FootprintReach = 2;

int Round(double value) { return static_cast<int>(std::lround(value)); }
bool Loaded(const Radar::World& world, int x, int y, uint16_t& flags) {
	return world.Cell(x, y, Radar::Layer::Movement, &flags) != Radar::State::Unknown;
}
bool UnitMarked(uint16_t flags) {
	// 0xC0 is water, not a player.
	return (flags & (Monster | NoPath | Pet | Corpse)) || ((flags & Player) && !(flags & Missile));
}
bool InBodyAt(const Radar::World& world, int x, int y) {
	const int dx = x - Round(world.player.x), dy = y - Round(world.player.y);
	return (dx == 0 && dy == 0) || Radar::InBody(world.bodyPattern, dx, dy);
}
}

std::vector<Cell> Footprint(const Radar::World& world, Position at) {
	std::vector<Cell> cells;
	const int cx = Round(at.x), cy = Round(at.y);
	for (int y = cy - FootprintReach; y <= cy + FootprintReach; ++y)
		for (int x = cx - FootprintReach; x <= cx + FootprintReach; ++x)
			if (uint16_t flags = 0; Loaded(world, x, y, flags) && (flags & Monster)) cells.push_back({x, y});
	return cells;
}

void Stamp(Radar::World& world, std::span<const Cell> cells) {
	for (const auto cell : cells) {
		const int index = world.RoomAt(cell.x, cell.y);
		if (index < 0) continue;
		auto& room = world.rooms[static_cast<size_t>(index)];
		const auto offset = static_cast<size_t>(cell.y - room.y) * room.width + static_cast<size_t>(cell.x - room.x);
		if (offset < room.cells.size() && !(room.cells[offset] & Radar::Collision::Blank)) room.cells[offset] |= Radar::Collision::Object;
	}
}

void Immobile::Note(uint64_t session, int level, uint32_t id, Position at) {
	if (session != session_ || level != level_) { units_.clear(); session_ = session; level_ = level; }
	const auto known = std::find_if(units_.begin(), units_.end(), [&](const Unit& unit) { return unit.id == id; });
	if (known != units_.end()) { known->at = at; return; }
	units_.push_back({id, at});
	if (units_.size() > MaxImmobile) units_.erase(units_.begin());
}

std::vector<Cell> Immobile::Cells(const Radar::World& world) {
	std::vector<Cell> cells;
	if (world.session != session_ || world.level != level_) { units_.clear(); return cells; }
	std::erase_if(units_, [&](const Unit& unit) {
		const auto stamp = Footprint(world, unit.at);
		cells.insert(cells.end(), stamp.begin(), stamp.end());
		uint16_t flags = 0;
		return stamp.empty() && Loaded(world, Round(unit.at.x), Round(unit.at.y), flags);
	});
	return cells;
}

std::vector<Cell> Blamed(const Radar::World& world, Position order) {
	std::vector<Cell> line, marked;
	const int x0 = Round(world.player.x), y0 = Round(world.player.y), x1 = Round(order.x), y1 = Round(order.y);
	const int steps = std::max(std::abs(x1 - x0), std::abs(y1 - y0));
	for (int i = 1; i <= steps && static_cast<int>(line.size()) < RefusedSpan; ++i) {
		const int x = x0 + static_cast<int>(std::lround(static_cast<double>(x1 - x0) * i / steps));
		const int y = y0 + static_cast<int>(std::lround(static_cast<double>(y1 - y0) * i / steps));
		uint16_t flags = 0;
		if (InBodyAt(world, x, y) || !Loaded(world, x, y, flags)) continue;
		line.push_back({x, y});
		if (UnitMarked(flags)) marked.push_back({x, y});
	}
	if (!marked.empty()) return marked;
	if (!line.empty() || !steps) return line;
	// Within the body's reach: the step refused is the one past the order.
	const int dx = (x1 > x0) - (x1 < x0), dy = (y1 > y0) - (y1 < y0);
	for (int k = 1; k <= PastOrder; ++k) {
		const int x = x1 + dx * k, y = y1 + dy * k;
		if (uint16_t flags = 0; !InBodyAt(world, x, y) && Loaded(world, x, y, flags)) line.push_back({x, y});
	}
	return line;
}

size_t Refusals::Note(const Radar::World& world, Position order, uint64_t now) {
	if (world.session != session_ || world.level != level_) { kept_.clear(); session_ = world.session; level_ = world.level; }
	size_t added = 0;
	for (const auto cell : Blamed(world, order)) {
		uint16_t flags = 0;
		(void)Loaded(world, cell.x, cell.y, flags);
		// OBJECT is left out: the walk's own Stamp writes it.
		flags = static_cast<uint16_t>(flags & ~Radar::Collision::Object);
		const auto known = std::find_if(kept_.begin(), kept_.end(), [&](const Kept& kept) { return kept.cell == cell; });
		if (known != kept_.end()) { *known = {cell, flags, now}; continue; }
		kept_.push_back({cell, flags, now});
		++added;
	}
	while (kept_.size() > MaxRefused) kept_.erase(kept_.begin());
	return added;
}

void Refusals::Expire(const Radar::World& world, uint64_t now) {
	if (world.session != session_ || world.level != level_) { kept_.clear(); return; }
	std::erase_if(kept_, [&](const Kept& kept) {
		if (now < kept.at || now - kept.at >= RefusalMs) return true;
		uint16_t flags = 0;
		return Loaded(world, kept.cell.x, kept.cell.y, flags) && static_cast<uint16_t>(flags & ~Radar::Collision::Object) != kept.flags;
	});
}

std::vector<Cell> Refusals::Cells(const Radar::World& world) const {
	std::vector<Cell> cells;
	if (world.session != session_ || world.level != level_) return cells;
	for (const auto& kept : kept_) cells.push_back(kept.cell);
	return cells;
}
}
