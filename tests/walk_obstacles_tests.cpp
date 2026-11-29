#include "walk_obstacles.h"
#include "test_support.h"

#include <algorithm>
#include <vector>

using namespace D2RAccess;
using Radar::Position;
using Radar::World;
using WalkObstacles::Cell;

namespace {
constexpr int Size = 40;
constexpr uint16_t PlayerPath = 0x1C09; // observed native player walking mask
// A live barricade's cells and the body a broken one leaves (a tester's log, 2026-11-29).
constexpr uint16_t Barricade = 0x1110, Broken = 0x9010, Monster = 0x0100, Corpse = 0x8000;

World Field(Position player, int pattern = 1) {
	World world;
	world.session = world.level = 1;
	world.player = player;
	world.bodyPattern = pattern;
	world.walkingMask = PlayerPath;
	world.rooms = {{0, 0, Size, Size, std::vector<uint16_t>(static_cast<size_t>(Size) * Size, 0)}};
	return world;
}
uint16_t& At(World& world, int x, int y) { return world.rooms.front().cells[static_cast<size_t>(y) * Size + x]; }
void Cross(World& world, int x, int y, uint16_t flags) {
	At(world, x, y) = flags;
	At(world, x - 1, y) = At(world, x + 1, y) = At(world, x, y - 1) = At(world, x, y + 1) = flags;
}
bool Has(const std::vector<Cell>& cells, int x, int y) { return std::find(cells.begin(), cells.end(), Cell{x, y}) != cells.end(); }
}

int main() {
	{
		// The terrain layer reads a live barricade as floor; stamped, it is shut on both layers.
		World world = Field({10, 20});
		Cross(world, 20, 20, Barricade);
		At(world, 25, 20) = Monster; // another monster, out of the footprint's reach
		Check(world.Cell(20, 20, Radar::Layer::Terrain) == Radar::State::Open, "fixture: the terrain layer reads a barricade as floor");
		const auto stamp = WalkObstacles::Footprint(world, {20, 20});
		Check(stamp.size() == 5 && Has(stamp, 19, 20) && Has(stamp, 20, 21), "the footprint is the cells the monster stamps");
		Check(!Has(stamp, 25, 20), "a monster out of reach is no part of it");
		WalkObstacles::Stamp(world, stamp);
		Check(world.Cell(20, 20, Radar::Layer::Terrain) == Radar::State::Blocked
			&& world.Cell(19, 20, Radar::Layer::Movement) == Radar::State::Blocked, "a stamped footprint is shut on every layer");
		Check(world.Cell(22, 20, Radar::Layer::Terrain) == Radar::State::Open, "the floor beside it is not");
	}
	{
		// Kept while no read reaches it; forgotten once its stamp is a body.
		World world = Field({10, 20});
		Cross(world, 20, 20, Barricade);
		WalkObstacles::Immobile immobile;
		immobile.Note(1, 1, 7, {20, 20});
		immobile.Note(1, 1, 7, {20, 20});
		Check(immobile.Size() == 1 && immobile.Cells(world).size() == 5, "a barricade noted twice is one, with its footprint");
		World far = world;
		far.rooms.front().cells.assign(far.rooms.front().cells.size(), 0x20); // not loaded
		Check(immobile.Cells(far).empty() && immobile.Size() == 1, "one whose cells are not loaded is kept");
		Cross(world, 20, 20, Broken);
		Check(immobile.Cells(world).empty() && immobile.Size() == 0, "a broken one is forgotten");
		immobile.Note(1, 1, 8, {20, 20});
		World other = world;
		other.level = 2;
		Check(immobile.Cells(other).empty() && immobile.Size() == 0, "another level forgets them all");
		for (uint32_t id = 0; id < WalkObstacles::MaxImmobile + 5; ++id) immobile.Note(1, 1, id, {static_cast<double>(id % Size), 5});
		Check(immobile.Size() == WalkObstacles::MaxImmobile, "the kept are capped");
	}
	{
		// The line to a refused order: the cells a unit marks are blamed alone.
		World world = Field({10, 20});
		At(world, 14, 20) = Broken;
		auto blamed = WalkObstacles::Blamed(world, {20, 20});
		Check(blamed.size() == 1 && Has(blamed, 14, 20), "a body's marker on the line is blamed alone");
		At(world, 14, 20) = 0;
		blamed = WalkObstacles::Blamed(world, {30, 20});
		Check(static_cast<int>(blamed.size()) == WalkObstacles::RefusedSpan && Has(blamed, 12, 20) && !Has(blamed, 11, 20),
			"open ground is blamed as far as the span, past the body");
		blamed = WalkObstacles::Blamed(world, {11, 20});
		Check(blamed.size() == WalkObstacles::PastOrder && Has(blamed, 12, 20) && Has(blamed, 13, 20),
			"an order within the body's reach blames the cells past it");
		Check(WalkObstacles::Blamed(world, {10, 20}).empty(), "an order on the player's own cell blames nothing");
		blamed = WalkObstacles::Blamed(world, {11, 21});
		Check(blamed.size() == 1 && Has(blamed, 11, 21), "a diagonal step beside a cross body is blamed itself");
	}
	{
		// Refusals: noted once, kept until the cell changes, time passes, or the level does.
		World world = Field({10, 20});
		At(world, 14, 20) = Broken;
		WalkObstacles::Refusals refusals;
		Check(refusals.Note(world, {20, 20}, 1000) == 1, "a refusal shuts its cell");
		Check(refusals.Note(world, {20, 20}, 1500) == 0, "the same refusal again shuts nothing new");
		World stamped = world;
		WalkObstacles::Stamp(stamped, refusals.Cells(world));
		Check(stamped.Cell(14, 20, Radar::Layer::Terrain) == Radar::State::Blocked, "a refused cell is shut to the walk");
		refusals.Expire(stamped, 2000);
		Check(refusals.Size() == 1, "the walk's own stamp is no change of the cell");
		refusals.Expire(world, 1500 + WalkObstacles::RefusalMs);
		Check(refusals.Size() == 0, "a refusal is forgotten after its time");
		(void)refusals.Note(world, {20, 20}, 1000);
		At(world, 14, 20) = Corpse;
		refusals.Expire(world, 2000);
		Check(refusals.Size() == 0, "a cell that changed is open to the walk again");
		At(world, 14, 20) = Broken;
		(void)refusals.Note(world, {20, 20}, 1000);
		World other = world;
		other.session = 2;
		refusals.Expire(other, 2000);
		Check(refusals.Size() == 0 && refusals.Cells(world).empty(), "another game forgets them");
		for (int y = 0; y < Size; ++y) {
			World row = Field({5, static_cast<double>(y)});
			(void)refusals.Note(row, {30, static_cast<double>(y)}, 1000);
		}
		Check(refusals.Size() == WalkObstacles::MaxRefused, "the refusals kept are capped");
	}
	Passed();
	return 0;
}
