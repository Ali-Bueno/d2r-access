#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <numbers>
#include <span>
#include <vector>

namespace D2RAccess::Radar {
struct Position { double x = 0, y = 0; };
// A cell is Open or Blocked. A sensor reading adds what the route means:
// Open is floor that leads nowhere new, Exit a route into another chamber or
// to a level exit, Blocked a wall, Door a closed door. `docs/radar-readings.md`
enum class State { Unknown, Open, Blocked, Exit, Door };
inline constexpr bool Passable(State state) { return state == State::Open || state == State::Exit; }
inline constexpr bool Obstacle(State state) { return state == State::Blocked || state == State::Door; }
// D2 collision bits, corroborated by the native reader (docs/collision-semantics.md).
namespace Collision { inline constexpr uint16_t Wall = 0x0001, Blank = 0x0020, Object = 0x0400, Door = 0x0800; }
// The four left-stick cardinals (fixed screen axes; the user's choice: four
// sounds are enough information). Native projection 0x334DB0: screen
// X = 80*(X-Y), screen Y = 40*(X+Y), so each screen cardinal is a world
// diagonal. D2 walls follow the world axes, which these rays meet at 45
// degrees; the travel-based confirmation absorbs the resulting raster steps.
enum class Direction { Up, Left, Right, Down };
inline constexpr size_t DirectionCount = 4;
inline constexpr double Diagonal = std::numbers::sqrt2 / 2;
inline constexpr std::array<Position, DirectionCount> Axes{{{-Diagonal, -Diagonal},
	{-Diagonal, Diagonal}, {Diagonal, -Diagonal}, {Diagonal, Diagonal}}};
// Screen components of each direction (x right, y down), for stereo position.
struct ScreenVector { int x = 0, y = 0; };
inline constexpr std::array<ScreenVector, DirectionCount> ScreenAxes{{{0, -1}, {-1, 0}, {1, 0}, {0, 1}}};
// Eight screen sectors clockwise from up (compassPoints order) for a
// world offset, through the same projection at its 2:1 ratio; 0 when zero.
inline constexpr int ScreenSectors = 8;
// A world offset on the screen (x right, y down), at the projection's 2:1 ratio.
inline Position ScreenOffset(Position offset) { return {2 * (offset.x - offset.y), offset.x + offset.y}; }
inline int ScreenSector(Position offset) {
	const auto [x, y] = ScreenOffset(offset);
	const auto sector = std::lround(std::atan2(x, -y) / (2 * std::numbers::pi / ScreenSectors));
	return static_cast<int>((sector + ScreenSectors) % ScreenSectors);
}
// The navigation radar's four rays. Cardinal: the stick cardinals above.
// Diagonal: the stick diagonals, which the game turns into the world axes (it
// rotates the stick by 45 degrees; logged stick against velocity, 2026-09-25),
// so the rays run along and across D2's walls. `docs/radar-readings.md`
enum class Frame { Cardinal, Diagonal };
inline constexpr size_t FrameCount = 2;
struct Ray {
	Position world;      // unit world direction
	ScreenVector screen; // its screen side, for stereo position and pitch
	int sector = 0;      // its name among the eight screen sectors
};
inline constexpr std::array<std::array<Ray, DirectionCount>, FrameCount> Rays{{
	{{{Axes[0], ScreenAxes[0], 0}, {Axes[1], ScreenAxes[1], 6}, {Axes[2], ScreenAxes[2], 2}, {Axes[3], ScreenAxes[3], 4}}},
	{{{{-1, 0}, {-1, -1}, 7}, {{0, -1}, {1, -1}, 1}, {{0, 1}, {-1, 1}, 5}, {{1, 0}, {1, 1}, 3}}},
}};
inline constexpr const std::array<Ray, DirectionCount>& RaysOf(Frame frame) { return Rays[static_cast<size_t>(frame)]; }
using Events = std::array<State, DirectionCount>; // Unknown means no event.
// The repeat intervals of the wall ahead the settings list offers, in milliseconds; 0 is
// once per change, where the mod starts (Engine::SetWallRepeat).
inline constexpr uint64_t WallRepeatMs[] = {0, 250, 350, 500, 750, 1000, 1500};
// The unexplored qualifier of a passable reading: the way leads to ground the
// player has not covered. Rides on the exit/floor cue as a short tail; never a
// state of its own, so walls and doors are untouched. `docs/exploration.md`
using Marks = std::array<bool, DirectionCount>;
inline constexpr uint64_t PollMs = 50;
// One cue is a short tin/tock; the gap keeps successive directions separable.
// The floor breath is longer so its rising or falling sweep can be heard.
inline constexpr uint64_t CueDurationMs = 120, BreathDurationMs = 180, CueGapMs = 50;
// Two short pips below the tin, distinct from the beacon's single steady ping.
// Sound-design values chosen for cue separation; docs/exploration.md.
inline constexpr uint64_t UnexploredPipMs = 35, UnexploredPipGapMs = 30, UnexploredMarkGapMs = 30;
inline constexpr uint64_t UnexploredMarkMs = 2 * UnexploredPipMs + UnexploredPipGapMs;
inline constexpr double UnexploredMarkHz = 900;
enum class Layer { Movement, Terrain };

// Navigation policy values (subtile = one D2 collision cell, five per map
// tile). None of them is a game constant; each comment states its origin.
struct Settings {
	Frame frame = Frame::Cardinal; // the service applies [radar] diagonals
	double farRange = 150; // native snapshot bound: 30 map tiles
	double boundaryRange = 20; // structural neighbourhood, radar_structure.cpp
	double openDepth = 10; // two map tiles of straight route ahead is an exit; walls close one body span nearer
	double blockedDepth = 3; // lower bound of the closing depth in front of a wall
	double teleportDistance = 20; // discontinuity between two 50 ms observations
	uint64_t maxGapMs = 250; // a longer poll gap discards live evidence
	uint64_t motionWindowMs = 250, stoppedMs = 200, recentMotionMs = 100; // velocity smoothing
	// Confirmation by travel, not time: a changed state must persist while the
	// player moves one native cell. A stationary player confirms after two polls.
	double confirmDistance = 1;
	uint64_t stationaryConfirmMs = 2 * PollMs;
	// At most one opening cue per direction in this interval (counted between
	// openings, so a wall cue never delays the next opening). A wall cue is a
	// safety warning and is never delayed.
	uint64_t cueIntervalMs = 500;
	// Reach measured beyond the opening depth, so a doorway seen after backing
	// away from a wall can still be proved to lead past that wall.
	double reachDepth = 20;
};
// A level exit as the passage scan sees it; unexplored when the level it leads
// to (0 when unknown) has no room the player has seen yet.
struct LevelExit { Position position; uint32_t level = 0; bool unexplored = false; };
// The room partition of a maze level (Levels.txt DrlgType 1) is one chamber
// per streamed room; elsewhere it cuts across open floor and means nothing.
struct PassageQuery {
	double openDepth = 0, closeDepth = 0;
	State committed = State::Unknown; // the sensor's verdict: inside the hysteresis band it stands
	bool maze = false;
	double wayThrough = 0; // a doorway's width: how far past a border, or how near an exit, a route must reach
	const std::vector<LevelExit>* exits = nullptr; // level exits, in world cells
};

struct RoomGrid {
	int x = 0, y = 0, width = 0, height = 0;
	std::vector<uint16_t> cells;
	bool visited = false; // the player has stood in this room (exploration memory)
	// The player's room or one on its near list (RoomNear): the only rooms the game finds a Teleport's
	// target in (DUNGEON_GetRoomAtPosition, docs/teleport.md). True where no live read says otherwise.
	bool nearPlayer = true;
};
// Whether the cell `dx`,`dy` off the body's centre is part of the body, as the
// game's footprint dispatch (0x364C70 / 0x366D40) has it: pattern 0 is a point,
// 1/3/5 a five-cell cross, 2/4 a 3x3 square. The centre is not counted.
inline bool InBody(int bodyPattern, int dx, int dy) {
	return (dx || dy) && bodyPattern != 0 && std::abs(dx) <= 1 && std::abs(dy) <= 1
		&& (bodyPattern % 2 == 0 || dx == 0 || dy == 0);
}
struct World {
	Position player;
	Position subtileFraction; // native 16.16 low words, for motion only; collision uses player cells
	uint64_t session = 0;
	int level = 0, bodyPattern = 0;
	uint16_t walkingMask = 0;
	std::vector<RoomGrid> rooms;
	bool maze = false; // one streamed room is one chamber (Levels.txt DrlgType 1)
	// Stock movement steers a blocked stick direction around small obstacles;
	// with wall-slide prevention on it stops at them. `docs/radar-readings.md`
	bool slides = true;
	std::vector<LevelExit> exits; // the level's exits: warps, stairs, portals, border exits
	// Open ground (DrlgType 3): ground never streamed is reachable in that
	// screen quadrant, so floor that way is unexplored. Stamped by the terrain
	// service from the exploration memory; false everywhere else.
	Marks frontier{};
	// Tell a small obstacle (bypassable clutter) from a wall in the rays' cues:
	// the small-obstacles switch, stamped by the radar service.
	bool smallObstacles = false;
	int RoomAt(int x, int y) const; // index into rooms, or -1
	State Cell(int x, int y, Layer layer = Layer::Movement, uint16_t* flags = nullptr) const;
	State Body(int x, int y, Layer layer = Layer::Movement, uint16_t* flags = nullptr) const;
};
uint16_t TerrainCollisionFlags(uint16_t flags);
// A presence marker (NO_PATH 0x1000) no unit stands on any more, in a world
// the player's own stamp is already taken out of (NativeWorld). The game stamps
// a player as 0x80 on a five-cell cross with the marker at its centre, and a
// stamp can be left behind when the player moves on: 2026-09-29 two beside the
// player, with a shrine on the third side, refused every first step; 2026-09-30
// three more, each a cell ahead of the player with an arm or two already gone
// (the remover of a stamp beside it clears 0x80 on every cell of its own cross),
// and one marker with nothing left round it at all. Neither the game nor the
// routes here cross a marker, so one in a doorway shuts the doorway.
//
// Two kinds are found: a player stamp's centre (0x80 with the marker, no
// monster or missile on the cell), whatever is left of its arms, and a bare
// marker (no player, monster or pet bit, and not on a corpse: the game keeps
// refusing that one). One within a cell of a unit in
// `units` is that unit's own and is left alone: a live stamp can sit a cell off
// where its unit is drawn. The player's own cell is never listed; the eight
// cells round it only when `beside` is set, which is for a player the game has
// refused to move: there a stamp is in the way whoever's it is.
struct LeftMarker { int x = 0, y = 0; uint16_t flags = 0; };
std::vector<LeftMarker> LeftMarkers(const World& world, std::span<const Position> units, bool beside);
// What to take off the game's map for one of them: the marker and the player
// bit at its centre, and the player bit on each arm that carries nothing else
// of a stamp and is no part of the player's own cross.
struct MarkerCell { int x = 0, y = 0; uint16_t mask = 0; };
std::vector<MarkerCell> MarkerCells(const World& world, const LeftMarker& marker);
// A local geometry-only view: actors removed, and bypassable clutter too
// while the game slides around it (World::slides).
World StructuralWorld(const World& world, const Settings& settings);
int StructuralRadius(const Settings& settings, int bodyPattern);
// Whether a blocked cell belongs to bypassable clutter: an 8-connected WALL or
// OBJECT group, fully loaded, at most one map tile across, standing alone with
// a way round it. Explores no further than that bound; `explored` counts cells.
bool SmallObstacle(const World& world, int x, int y, size_t* explored = nullptr);

struct Passage {
	double depth = 0; // proved connected route along the axis, in cells (up to the scan window)
	double openDepth = 0, closeDepth = 0; // thresholds used for this observation
	State observed = State::Unknown; // Unknown only while coverage is insufficient
	bool available = false; // false means coverage within openDepth is insufficient, not a dead end
	double crossing = -1; // depth at which the route enters another streamed room, if it does
	int crossingRoom = -1; // index into World::rooms of the room entered at `crossing`
	int exit = -1; // index into the query's level exits when the route arrives at one
	bool door = false; // a closed door stands on the route within the closing depth
	bool unexplored = false; // the qualifier of a passable reading, see Engine::Qualify
	// The blocked body position nearest the axis within the closing depth: what
	// the body meets head-on. `small` when it is clutter (World::smallObstacles).
	bool obstacle = false, small = false;
	int obstacleX = 0, obstacleY = 0; // world cell
};
// A wall the player has been warned about stays where it is. Backing away
// from it makes the route ahead longer again, but nothing opened: an opening
// cue needs the proved route to reach past this wall's position in the world.
struct Frontier {
	bool known = false;
	double projection = 0; // world position of the wall along the direction axis
	Position origin; // where the player stood when the wall was announced
};
struct Sensor {
	Passage passage;
	State state = State::Unknown; // confirmed verdict, Unknown until the baseline
	bool unexplored = false; // qualifier of `state`; a change of it alone is a change too
	bool small = false; // the confirmed obstacle is small clutter: rides on its cue, never a change of its own
	bool baseline = false; // the first observation after a reset is silent, dead band included
	State candidate = State::Unknown;
	bool candidateUnexplored = false;
	Position candidateOrigin; // motion position where the candidate first appeared
	uint64_t candidateSince = 0;
	State deferred = State::Unknown; // confirmed opening waiting for the cue interval
	bool deferredUnexplored = false;
	State lastCue = State::Unknown;
	bool lastCueUnexplored = false;
	uint64_t lastCueMs = 0;
	uint64_t lastOpeningMs = 0; // the last exit or floor cue; the cue interval counts from it
	Frontier frontier;
	bool wayBack = false; // the doorway just crossed: its next exit reading is taken as read
	Position wayBackAt; // where it was crossed; the mark lapses a doorway's width from there
	const char* hold = ""; // why the last confirmed change did not sound (diagnostics)
};

class Engine {
public:
	explicit Engine(Settings settings = {}) : settings_(settings) {}
	// `marks`, when given, receives the unexplored qualifier of each event;
	// `small`, whether each wall event is a small obstacle. `heading`, when not
	// zero, is a push the game refuses: the way the player heads while standing.
	Events Tick(const World& world, uint64_t now, Marks* marks = nullptr, Marks* small = nullptr, Position heading = {});
	// The wall on the ray the player heads along -- moving, or pushing against it --
	// sounds again every `ms` while it stays (a tester, 2026-10-15: knock, knock,
	// knock); 0, the default, is once per change. The other rays keep once.
	void SetWallRepeat(uint64_t ms) { wallRepeatMs_ = ms; }
	// Confirmed qualifiers, one per direction, for the audio queue's retention.
	Marks Unexplored() const;
	// The qualifier of a passable reading: an exit into a chamber never stood
	// in, a level exit to a level never seen, or open ground towards the
	// frontier of what has been streamed. `docs/exploration.md`
	static bool Qualify(const Passage& passage, const World& world, size_t direction);
	void Reset(); // discard observations; the next known observation is a silent baseline
	const auto& Sensors() const { return sensors_; }
	const Settings& Configuration() const { return settings_; }
	uint64_t Revision() const { return revision_; } // cancel pending audio after a rebase
	Position Velocity() const { return velocity_; }
	double Speed() const;
	bool HasMotionSamples() const { return motion_.size() > 1; }
	// Fixed thresholds: the user asked for the same verdicts whether walking
	// or running. Closing sits one body span under opening (hysteresis band).
	static double CloseDepth(const Settings& settings, int bodyPattern);
	// The level's own doorway width, from its streamed rooms; the opening depth
	// when the partition means nothing or no opening is loaded yet.
	static double WayThrough(const World& world, const Settings& settings);
	double CurrentWayThrough() const { return wayThrough_; }
private:
	void TrackRoom(const World& world, Position motion, Position travel);
	void UpdateMotion(Position player, uint64_t now);
	State Observe(Sensor& sensor, Position axis, Position motion, uint64_t now) const;
	State Deliver(Sensor& sensor, Position axis, Position motion, uint64_t now) const;
	void RepeatWall(Events& events, Position heading, uint64_t now, Marks* small);
	Settings settings_;
	uint64_t wallRepeatMs_ = 0;
	std::array<Sensor, DirectionCount> sensors_{};
	Position previous_{};
	uint64_t session_ = 0, lastTick_ = 0;
	int level_ = 0;
	bool positioned_ = false;
	uint64_t revision_ = 0;
	struct MotionSample { Position position; uint64_t time; };
	std::deque<MotionSample> motion_;
	Position velocity_{};
	uint64_t lastMove_ = 0;
	double wayThrough_ = 0;
	size_t wayThroughRooms_ = 0; // rooms counted when wayThrough_ was derived
	int roomX_ = 0, roomY_ = 0; // origin of the streamed room the player stands in
	bool roomKnown_ = false;
};
}
