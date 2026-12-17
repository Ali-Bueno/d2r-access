#pragma once

#include "radar.h"
#include <cstdint>
#include <optional>
#include <string>

namespace D2RAccess::SummonTarget {
struct Target {
	uint32_t id;
	Radar::Position position;
	std::string name;
};

// Only the local player's actual hovered summon, never a match by name or distance.
std::optional<Target> Read(uint32_t player);
}
