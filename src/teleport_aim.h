#pragma once

#include "radar.h"

#include <optional>

// Where a Teleport toward a place lands: open ground on the straight line to it, as far as the
// skill reaches. Teleport ignores walls and gaps, so the line is not walked, only its end is
// chosen. Pure logic, unit-tested (tests/teleport_aim_tests.cpp). docs/teleport.md
namespace D2RAccess::TeleportAim {
// Teleport's skill id (skills.txt), the Sorceress's own and an item's alike.
inline constexpr int Skill = 54;
// The farthest hop asked for, in subtiles. MEASURED 2026-11-29: 60 landed, 70 was refused; kept
// under 60 since whether the limit is on the distance or on one axis is not known yet.
inline constexpr double Range = 55;
// A hop shorter than this is not worth a cast: the place is already within reach.
inline constexpr double MinHop = 3;
// How far either side of the line an aim may move to find open ground.
inline constexpr int Slack = 3;

enum class Outcome { Aim, Close, NoGround };
struct Result {
	Outcome outcome = Outcome::NoGround;
	Radar::Position aim{};
};

// The cell and its eight neighbours are open terrain: a landing the game has no reason to move.
bool OpenAround(const Radar::World& world, int x, int y);

// The aim toward `target` from the player: the farthest cell on the line within Range whose
// eight neighbours are open too (so the game has no reason to move the landing, docs/teleport.md),
// within Slack cells of the line; none nearer than MinHop is NoGround.
Result Toward(const Radar::World& world, Radar::Position target);
}
