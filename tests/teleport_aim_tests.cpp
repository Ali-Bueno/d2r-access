#include "teleport_aim.h"
#include "test_support.h"

#include <cmath>
#include <vector>

using namespace D2RAccess;
using namespace TeleportAim;
namespace {
constexpr int Size = 120;
constexpr uint16_t PlayerPath = 0x1C09, Wall = 1;

struct Map {
	Radar::World world;
	Map() {
		world.player = {10, 60};
		world.walkingMask = PlayerPath;
		world.bodyPattern = 1;
		world.rooms.push_back({0, 0, Size, Size, std::vector<uint16_t>(Size * Size)});
	}
	void Put(int x, int y, uint16_t flags = Wall) { world.rooms[0].cells[static_cast<size_t>(y) * Size + x] = flags; }
	void Column(int x) { for (int y = 0; y < Size; ++y) Put(x, y); }
};

double From(const Radar::World& world, Radar::Position aim) { return std::hypot(aim.x - world.player.x, aim.y - world.player.y); }

void Reach() {
	Map map;
	auto near = Toward(map.world, {30, 60});
	Check(near.outcome == Outcome::Aim && near.aim.x == 30 && near.aim.y == 60, "a place within range is aimed at itself");
	auto far = Toward(map.world, {110, 60});
	Check(far.outcome == Outcome::Aim && far.aim.x - map.world.player.x == AxisReach, "a place out of range is aimed at the range, on the line");
	Check(far.aim.y == 60, "and straight toward it");
	// The user's log, 2026-12-02: -8,-54 was refused, the server's cap being on either axis.
	auto nearAxis = Toward(map.world, {110, 75});
	Check(nearAxis.outcome == Outcome::Aim && std::abs(nearAxis.aim.x - map.world.player.x) <= AxisReach
		&& std::abs(nearAxis.aim.y - map.world.player.y) <= AxisReach, "a line close to one axis stops at the cap on that axis");
	auto diagonal = Toward(map.world, {100, 0});
	Check(diagonal.outcome == Outcome::Aim && std::abs(diagonal.aim.x - map.world.player.x) <= AxisReach
		&& std::abs(diagonal.aim.y - map.world.player.y) <= AxisReach, "a diagonal stays within the cap on both axes");
	Check(From(map.world, diagonal.aim) > 55, "and goes farther than along one axis");
	Check(Toward(map.world, {11, 61}).outcome == Outcome::Close, "a place within a step needs no Teleport");
}

void OverWalls() {
	Map map;
	map.Column(20);
	map.Column(21);
	auto hop = Toward(map.world, {40, 60});
	Check(hop.outcome == Outcome::Aim && hop.aim.x == 40, "a wall between is jumped: the aim is past it");
}

// The user's log, 2026-12-02 (Black Marsh, a river across the line): only cells beside the line
// were looked at, so each hop was 5 to 14 steps along the near bank.
void AroundWater() {
	Map map;
	for (int x = 14; x <= 70; ++x) for (int y = 50; y <= 70; ++y) map.Put(x, y);
	const Radar::Position target{110, 60};
	auto hop = Toward(map.world, target);
	Check(hop.outcome == Outcome::Aim, "water across the line still gives an aim");
	Check(From(map.world, hop.aim) > 40, "a long hop past the water's side, not a step along the bank");
	Check(std::hypot(target.x - hop.aim.x, target.y - hop.aim.y) < 60, "and much nearer the place");
	Check(std::abs(hop.aim.x - map.world.player.x) <= AxisReach && std::abs(hop.aim.y - map.world.player.y) <= AxisReach,
		"within the cap on both axes");
}

// The user's log, 2026-12-02: three casts toward the Forgotten Tower, two rooms east, made the
// sound and left the player where they stood; every hop that landed ended in a near room.
void NearRooms() {
	Map map;
	map.world.rooms = {{0, 0, 40, Size, std::vector<uint16_t>(40 * Size)}, {40, 0, 80, Size, std::vector<uint16_t>(80 * Size)}};
	map.world.rooms[1].nearPlayer = false;
	auto hop = Toward(map.world, {110, 60});
	Check(hop.outcome == Outcome::Aim && hop.aim.x < 40, "a room not near the player's is not aimed into");
	Check(hop.aim.x >= 38, "the hop goes as far as the near rooms do");
}

// The game tests the body's cross on the live grid: a monster's NO_PATH counts, a corner beside
// a block does not (COLLISION_CheckCollisionMaskWithAdjacentCells).
void Body() {
	Map map;
	map.Put(31, 61);
	Check(Lands(map.world, 30, 60), "a block on the diagonal leaves the cross clear");
	Check(!Lands(map.world, 31, 60), "a block beside the centre does not");
	map.Put(50, 60, 0x1000); // a unit's NO_PATH
	Check(!Lands(map.world, 50, 60), "a unit's marker blocks as in game");
}

// Levels.txt Teleport 2 (Duriel's Lair): the server traces the line with DOOR|MISSILE_BARRIER.
void InSight() {
	Map map;
	// A missile barrier five cells thick, from x 30 to 34. The trace ends 2 short of the aim, as the
	// server's does, so an aim just inside it passes; none past it does.
	for (int y = 0; y < Size; ++y) for (int x = 30; x <= 34; ++x) map.Put(x, y, 0x0004);
	Check(!ClearLine(map.world, map.world.player, {40, 60}), "a missile barrier across the line stops the trace");
	Check(ClearLine(map.world, map.world.player, {25, 60}), "short of it the line is clear");
	auto hop = Toward(map.world, {110, 60}, TeleportInSight);
	Check(hop.outcome == Outcome::Aim && hop.aim.x < 35, "where the level wants sight, the aim does not go past");
	auto anywhere = Toward(map.world, {110, 60});
	Check(anywhere.outcome == Outcome::Aim && anywhere.aim.x > 34, "elsewhere it goes past");

	Map walled;
	walled.Column(30);
	Check(ClearLine(walled.world, walled.world.player, {40, 60}), "a plain wall does not stop the trace");
	Check(Toward(map.world, {110, 60}, TeleportRefused).outcome == Outcome::NoGround, "a level refusing Teleport has no aim");
}

void OpenGround() {
	Map map;
	for (int x = 28; x <= 32; ++x) for (int y = 58; y <= 62; ++y) map.Put(x, y);
	auto aim = Toward(map.world, {30, 60});
	Check(aim.outcome == Outcome::Aim, "a blocked place still gives an aim");
	Check(From(map.world, aim.aim) < 20 && From(map.world, aim.aim) > MinHop, "short of the block, on open ground");
	Check(Lands(map.world, static_cast<int>(aim.aim.x), static_cast<int>(aim.aim.y)), "where the body fits");

	Map walled;
	for (int x = 0; x < Size; ++x) for (int y = 0; y < Size; ++y)
		if (std::abs(x - 10) > 1 || std::abs(y - 60) > 1) walled.Put(x, y);
	Check(Toward(walled.world, {60, 60}).outcome == Outcome::NoGround, "no open ground along the line is none");
}
}

int main() {
	Reach();
	OverWalls();
	AroundWater();
	NearRooms();
	Body();
	InSight();
	OpenGround();
}
