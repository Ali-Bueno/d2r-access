#include "teleport_aim.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>

namespace D2RAccess::TeleportAim {
bool OpenAround(const Radar::World& world, int x, int y) {
	for (int dy = -1; dy <= 1; ++dy)
		for (int dx = -1; dx <= 1; ++dx)
			if (world.Cell(x + dx, y + dy, Radar::Layer::Terrain) != Radar::State::Open) return false;
	return true;
}

bool ClearLine(const Radar::World& world, Radar::Position from, Radar::Position to) {
	constexpr int Size = 2; // the player's, and the target's as UNITS_TestCollisionByCoordinates passes it
	int x1 = static_cast<int>(std::lround(from.x)), y1 = static_cast<int>(std::lround(from.y));
	int x2 = static_cast<int>(std::lround(to.x)), y2 = static_cast<int>(std::lround(to.y));
	const int xDiff = std::abs(x2 - x1), yDiff = std::abs(y2 - y1);
	if (xDiff + yDiff < Size + Size) return true;
	if (xDiff >= yDiff) { const int step = x2 <= x1 ? -Size : Size; x1 += step; x2 -= step; }
	if (yDiff >= xDiff) { const int step = y2 <= y1 ? -Size : Size; y1 += step; y2 -= step; }
	const auto blocks = [&](int x, int y) {
		if (world.RoomAt(x, y) < 0) return true; // the trace leaves the rooms: the server stops it
		uint16_t flags = 0;
		(void)world.Cell(x, y, Radar::Layer::Movement, &flags);
		return (flags & FlyingMask) != 0;
	};
	// COLLISION_RayTrace: each cell from the start to the end, the longer axis a step at a time.
	const int dx = std::abs(x2 - x1), dy = std::abs(y2 - y1);
	const int sx = x2 < x1 ? -1 : 1, sy = y2 < y1 ? -1 : 1;
	int x = x1, y = y1, deviation = 0;
	const int steps = std::max(dx, dy);
	for (int i = 0; i <= steps; ++i) {
		if (blocks(x, y)) return false;
		if (dx >= dy) {
			x += sx;
			deviation += dy;
			if (dx && deviation >= dx) { deviation -= dx; y += sy; }
		} else {
			y += sy;
			deviation += dx;
			if (deviation >= dy) { deviation -= dy; x += sx; }
		}
	}
	return true;
}

bool Lands(const Radar::World& world, int x, int y) {
	return world.Body(x, y, Radar::Layer::Movement) == Radar::State::Open;
}

Result Toward(const Radar::World& world, Radar::Position target, int levelTeleport) {
	if (levelTeleport == TeleportRefused) return {Outcome::NoGround, {}};
	const double px = world.player.x, py = world.player.y; // whole cells: the read drops the fraction
	const double distance = std::hypot(target.x - px, target.y - py);
	if (distance < MinHop) return {Outcome::Close, target};
	const double ux = (target.x - px) / distance, uy = (target.y - py) / distance;
	// Nearest the target, then nearest the line, then the shorter hop; it must bring the player
	// MinHop nearer.
	constexpr double None = std::numeric_limits<double>::infinity();
	std::array<double, 3> best{distance - MinHop, None, None};
	std::optional<Radar::Position> aim;
	const int reach = static_cast<int>(AxisReach), cx = static_cast<int>(px), cy = static_cast<int>(py);
	for (int y = cy - reach; y <= cy + reach; ++y) {
		for (int x = cx - reach; x <= cx + reach; ++x) {
			if (const int room = world.RoomAt(x, y); room < 0 || !world.rooms[static_cast<size_t>(room)].nearPlayer) continue;
			const double left = std::hypot(target.x - x, target.y - y);
			if (left > best[0]) continue;
			const double hop = std::hypot(x - px, y - py);
			if (hop < MinHop) continue;
			const std::array score{left, std::abs((x - px) * uy - (y - py) * ux), hop};
			if (!(score < best) || !Lands(world, x, y)) continue;
			const Radar::Position cell{static_cast<double>(x), static_cast<double>(y)};
			if (levelTeleport == TeleportInSight && !ClearLine(world, world.player, cell)) continue;
			best = score;
			aim = cell;
		}
	}
	return aim ? Result{Outcome::Aim, *aim} : Result{Outcome::NoGround, {}};
}
}
