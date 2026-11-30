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
	void Put(int x, int y) { world.rooms[0].cells[static_cast<size_t>(y) * Size + x] = Wall; }
	void Column(int x) { for (int y = 0; y < Size; ++y) Put(x, y); }
};

double From(const Radar::World& world, Radar::Position aim) { return std::hypot(aim.x - world.player.x, aim.y - world.player.y); }

void Reach() {
	Map map;
	auto near = Toward(map.world, {30, 60});
	Check(near.outcome == Outcome::Aim && near.aim.x == 30 && near.aim.y == 60, "a place within range is aimed at itself");
	auto far = Toward(map.world, {110, 60});
	Check(far.outcome == Outcome::Aim && std::abs(From(map.world, far.aim) - Range) < 1, "a place out of range is aimed at the range, on the line");
	Check(far.aim.y == 60, "and straight toward it");
	Check(Toward(map.world, {11, 61}).outcome == Outcome::Close, "a place within a step needs no Teleport");
}

void OverWalls() {
	Map map;
	map.Column(20);
	map.Column(21);
	auto hop = Toward(map.world, {40, 60});
	Check(hop.outcome == Outcome::Aim && hop.aim.x == 40, "a wall between is jumped: the aim is past it");
}

void OpenGround() {
	Map map;
	for (int x = 28; x <= 32; ++x) for (int y = 58; y <= 62; ++y) map.Put(x, y);
	auto aim = Toward(map.world, {30, 60});
	Check(aim.outcome == Outcome::Aim, "a blocked place still gives an aim");
	Check(From(map.world, aim.aim) < 20 && From(map.world, aim.aim) > MinHop, "short of the block, on open ground");
	bool clear = true;
	for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx)
		clear &= map.world.Cell(static_cast<int>(aim.aim.x) + dx, static_cast<int>(aim.aim.y) + dy, Radar::Layer::Terrain) == Radar::State::Open;
	Check(clear, "and its eight neighbours are open too");

	Map walled;
	for (int x = 0; x < Size; ++x) for (int y = 0; y < Size; ++y)
		if (std::abs(x - 10) > 1 || std::abs(y - 60) > 1) walled.Put(x, y);
	Check(Toward(walled.world, {60, 60}).outcome == Outcome::NoGround, "no open ground along the line is none");
}
}

int main() {
	Reach();
	OverWalls();
	OpenGround();
}
