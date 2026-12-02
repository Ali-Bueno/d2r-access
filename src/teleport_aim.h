#pragma once

#include "radar.h"

#include <cstdint>

// Where a Teleport toward a place lands: the open ground within the skill's reach that is
// nearest the place. Teleport ignores walls, water and gaps, so no way is walked, only the
// landing chosen. Pure logic, unit-tested (tests/teleport_aim_tests.cpp). docs/teleport.md
namespace D2RAccess::TeleportAim {
// Teleport's skill id (skills.txt), the Sorceress's own and an item's alike.
inline constexpr int Skill = 54;
// The farthest hop asked for, in subtiles on either axis. The server drops a cast at a place more
// than 50 out on one axis (sub_6FC82D10, READ in D2MOO, docs/teleport.md); MEASURED: -42,-42 (60
// out) and 44,33 landed, -65,+27 and -8,-54 were refused. Two under the cap, for the player's
// position as the server has it.
inline constexpr double AxisReach = 48;
// A hop shorter than this is not worth a cast: the place is already within reach.
inline constexpr double MinHop = 3;

enum class Outcome { Aim, Close, NoGround };
struct Result {
	Outcome outcome = Outcome::NoGround;
	Radar::Position aim{};
};

// The cell and its eight neighbours are open terrain (the probe's measure, docs/teleport.md#the-probe).
bool OpenAround(const Radar::World& world, int x, int y);

// Levels.txt Teleport (Generated::LevelFlags::teleport): 0 refuses the skill, 2 lets it only with
// nothing between (ClearLine).
inline constexpr int TeleportRefused = 0, TeleportInSight = 2;
// The DOOR and MISSILE_BARRIER bits, COLLIDE_MASK_PLAYER_FLYING: what stops a Teleport where the
// level's Teleport is 2.
inline constexpr uint16_t FlyingMask = 0x0804;

// Nothing between the player at `from` and `to` as the server traces it where the level's Teleport
// is 2 (UNITS_TestCollision with both sizes 2, then COLLISION_RayTrace with FlyingMask): ends drawn
// 2 cells in along the longer axis, a cell outside every room stops it, a blank one does not.
bool ClearLine(const Radar::World& world, Radar::Position from, Radar::Position to);

// The game takes the landing as aimed: the player's body (the five-cell cross) fits there on the live
// grid, the walking mask 0x1C09 with units' NO_PATH (COLLISION_CheckMaskWithSize, docs/teleport.md).
bool Lands(const Radar::World& world, int x, int y);

// The aim toward `target` from the player, as the server would land it (docs/teleport.md): of the
// cells within AxisReach on both axes, in the player's room or a near one (RoomGrid::nearPlayer),
// where the body lands (Lands) and, where `levelTeleport` is TeleportInSight, with nothing between
// (ClearLine), the one nearest `target`; on a tie, the one nearer the straight line, then the
// shorter hop. The whole square is searched, not only the line: a river or cliff across it would
// leave only the ground beside the player (the user, 2026-12-02). NoGround when none brings the
// player MinHop nearer, or where the level refuses Teleport.
Result Toward(const Radar::World& world, Radar::Position target, int levelTeleport = 1);
}
