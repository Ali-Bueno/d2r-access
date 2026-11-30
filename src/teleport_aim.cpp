#include "teleport_aim.h"

#include <algorithm>
#include <cmath>

namespace D2RAccess::TeleportAim {
bool OpenAround(const Radar::World& world, int x, int y) {
	for (int dy = -1; dy <= 1; ++dy)
		for (int dx = -1; dx <= 1; ++dx)
			if (world.Cell(x + dx, y + dy, Radar::Layer::Terrain) != Radar::State::Open) return false;
	return true;
}

Result Toward(const Radar::World& world, Radar::Position target) {
	const double dx = target.x - world.player.x, dy = target.y - world.player.y;
	const double distance = std::hypot(dx, dy);
	if (distance < MinHop) return {Outcome::Close, target};
	const double ux = dx / distance, uy = dy / distance;
	// Back from the farthest point along the line, the line itself first at each step, then
	// one cell either side of it, then two, and so on.
	for (double along = std::min(distance, Range); along >= MinHop; along -= 1) {
		for (int side = 0; side <= Slack * 2; ++side) {
			const int offset = (side + 1) / 2 * (side % 2 ? 1 : -1);
			const int x = static_cast<int>(std::round(world.player.x + ux * along - uy * offset));
			const int y = static_cast<int>(std::round(world.player.y + uy * along + ux * offset));
			if (OpenAround(world, x, y)) return {Outcome::Aim, {static_cast<double>(x), static_cast<double>(y)}};
		}
	}
	return {Outcome::NoGround, {}};
}
}
