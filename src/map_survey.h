#pragma once

#include "entity_radar.h"
#include "native_rooms.h"
#include "navigation_grid.h"
#include "radar.h"

#include <cstdint>
#include <map>
#include <set>
#include <vector>

// A level-wide catalogue of what is on the map, with the WALKING distance to
// each thing rather than its straight line.
//
// The directional scan (entity_radar.h) answers "what is to my left, within
// fifteen subtiles, that I can see". That leaves the player stranded whenever
// nothing is in range or everything in range is behind a wall: the scan is
// silent and there is no way to learn where to go. This answers the other
// question -- "what is on this level at all, and how do I get to it" -- so
// there is always somewhere to head for.
//
// Distance comes from Navigation::Grid::steps, which counts steps along the
// game's own neighbouring-destination graph. That graph is what the game walks
// the player along when a tile is clicked, so the count already goes around
// obstacles instead of through them, and an unreachable object is reported as
// unreachable rather than as a straight line through a wall.
//
// Pure logic over a World and a Grid: no native calls, no SDK, unit-tested
// without the game.
namespace D2RAccess::MapSurvey {

// One catalogued object, placed relative to the player.
struct Landmark {
	EntityRadar::Entity entity;
	int                 steps        = -1; // -1 when no walkable route is known
	double              straightLine = 0;  // subtiles; ordering fallback and reporting
	Radar::Position     offset;           // from the player, for its spoken direction
	bool                reachable    = false;
	bool                alongWay     = false; // `steps` is said in either mode: the way through teleport pads
	std::string         detail;               // said after the name, as where a teleport pad leads
};

struct Settings {
	// An object is only dropped once the map has had this many chances to show
	// it again, so a monster stepping behind a corner does not erase it.
	int missesBeforeForgetting = 3;
	// And only while its place is this close to the player. The map reaches
	// further than the things standing on it: MEASURED 2026-09-28, Charsi and
	// Gheed left the list from across the camp, their places still on the map,
	// and came back when walked toward. Close by, a missing thing is gone.
	double forgetWithin = EntityRadar::Settings{}.range;
};

struct DroppedPortal { std::string owner; uint32_t id = 0, local = 0, remote = 0; };

// What has been seen on the current level. Entities come and go as the world
// window moves, so this accumulates them instead of trusting one frame, and
// drops one only when the map can currently see its last known place, within
// the scan's reach, and it is no longer there. Changing level clears everything.
class Registry {
public:
	// `visible` is what the world reports right now; `grid` says which cells
	// the map currently knows, so absence can be told from ignorance.
	void Observe(int level, const std::vector<EntityRadar::Entity>& visible,
		const Navigation::Grid& grid, const Settings& settings = {},
		const std::vector<EntityRadar::Entity>* present = nullptr);

	// Enemies the game now holds dead, wherever they lay.
	void ForgetEnemies(const std::vector<uint32_t>& dead);
	// Drops each remembered portal not in `present` whose owner's roster ids name another
	// portal; returns the dropped ones (docs/portals.md).
	std::vector<DroppedPortal> DropStalePortals(const std::vector<EntityRadar::RosterPortals>& roster,
		const std::vector<EntityRadar::Entity>& present);
	void Clear();
	// A return visit retains fixed places; enemies are transient unless `keepEnemies`. Loot stays with `keepItems`.
	void KeepLandmarks(bool keepItems = false, bool keepEnemies = false);
	// Drops every remembered item (the loot-memory switch is off).
	void ForgetItems();

	int                                     Level() const { return m_level; }
	const std::vector<EntityRadar::Entity>& Entities() const { return m_entities; }

private:
	struct Tracked {
		EntityRadar::Entity entity;
		int                 misses = 0;
	};
	int                  m_level = 0;
	std::vector<Tracked> m_tracked;
	// Rebuilt with m_tracked so callers get a plain list.
	std::vector<EntityRadar::Entity> m_entities;
};

// Session-scoped memory of everything discovered, one registry a level. Full
// assistance keeps every level whole until Clear; exploration keeps only the
// fixed places of a level it leaves. Ground items follow `rememberItems`: kept
// with the level in either mode, or dropped on leaving it (docs/ground-items.md).
class Memory {
public:
	// `keepEnemiesOf` is a level whose enemies are kept on leaving it in exploration mode (0: none).
	void Select(int level, bool exploration, bool rememberItems = true, int keepEnemiesOf = 0);
	void Observe(int level, const std::vector<EntityRadar::Entity>& visible,
		const Navigation::Grid& grid, bool exploration, const Settings& settings = {},
		const std::vector<EntityRadar::Entity>* present = nullptr, bool rememberItems = true, int keepEnemiesOf = 0);
	const std::vector<EntityRadar::Entity>& Entities() const;
	// Enemies the game now holds dead, on every level kept.
	void ForgetEnemies(const std::vector<uint32_t>& dead);
	// Registry::DropStalePortals on the current level.
	std::vector<DroppedPortal> DropStalePortals(const std::vector<EntityRadar::RosterPortals>& roster,
		const std::vector<EntityRadar::Entity>& present);
	bool HasPortals() const;
	void Clear();
private:
	int m_level = 0;
	std::map<int, Registry> m_levels;
};

// The town NPCs the player has seen, by place identity, with where each was last
// seen: once found, one is listed from anywhere in its town for the rest of the game.
class TownNpcSightings {
public:
	void Found(int level, const std::vector<EntityRadar::Entity>& found);
	// Drops the sightings `townNpcs` lacks that are among `gone` (taken from town by the
	// game), or whose last place the map sees within the scan's reach: nobody is there.
	void Forget(int level, const std::vector<EntityRadar::Entity>& townNpcs, const std::vector<uint64_t>& gone,
		const Navigation::Grid& grid, const Settings& settings = {});
	// The seen NPCs of this level: the ones of `townNpcs` that were, and a stand-in at
	// the last known place for each seen one `townNpcs` lacks (no preset, not loaded).
	std::vector<EntityRadar::Entity> Seen(int level, const std::vector<EntityRadar::Entity>& townNpcs) const;
	// What the scanner lists: all of `townNpcs` when `everywhere` (plus those remembered), else the seen ones.
	std::vector<EntityRadar::Entity> Listed(int level, const std::vector<EntityRadar::Entity>& townNpcs, bool everywhere) const;
	void Clear() { m_seen.clear(); }
private:
	std::map<int, std::map<uint64_t, EntityRadar::Entity>> m_seen;
};

// Distance and direction for everything known, nearest first: walking steps
// with full assistance, otherwise the straight line alone. Unreachable objects
// sort after reachable ones, by straight line.
// Nearest first, by the distance each is spoken with.
void Sort(std::vector<Landmark>& landmarks);
std::vector<Landmark> Survey(const Radar::World& world, const Navigation::Grid& grid,
	const std::vector<EntityRadar::Entity>& entities, bool fullAssistance = true);

// What the scanner lists: map landmarks the registry remembers, chests and
// every other container among them (the user, 2026-09-28), enemies and other
// players read live because they move, and player corpses, which the corpse
// memory keeps level-wide. Items on the ground are read on their own.
struct Scene { std::vector<EntityRadar::Entity> landmarks, enemies, players, corpses, townNpcs, questBosses; };
Scene Split(std::vector<EntityRadar::Entity> entities);

// A landmark the level's layout puts in the same place in every game on the
// same map: exits (stairs, level passages, area borders), waypoints and the
// stash, each with a place identity. Shrines, chests, quest objects and
// portals are left out: what they are, or whether they are there, changes
// between games. These are kept with the map (TerrainService::RememberPlaces).
bool Fixed(const EntityRadar::Entity& entity);

// New discoveries require the scan's ordinary range and an unobstructed view.
// Fixed exits do not inherit the short scan's through-wall exception.
std::vector<EntityRadar::Entity> Discoverable(const Radar::World& world,
	const std::vector<EntityRadar::Entity>& entities,
	double range = EntityRadar::Settings{}.range);
// Discoverable, plus anything standing in `charted` rooms (drawn on the automap).
std::vector<EntityRadar::Entity> Charted(const Radar::World& world,
	const std::vector<EntityRadar::Entity>& entities, const std::vector<NativeRooms::Room>& charted);

// The nearest `count` of one kind, in Survey order.
std::vector<Landmark> OfKind(const std::vector<Landmark>& landmarks, EntityRadar::Kind kind, size_t count);

// Everything of one category, in Survey order (nearest on foot first).
std::vector<Landmark> OfCategory(const std::vector<Landmark>& landmarks, EntityRadar::Category category);
// The same places, one per screen direction in turn, nearest first within each round: a player
// picks a way to explore, not three neighbours one way (a tester, 2026-10-21). `landmarks` nearest first.
std::vector<Landmark> SpreadByDirection(const std::vector<Landmark>& landmarks);

// The categories actually present, in a fixed order that puts what a stranded
// player most needs -- a way out, then a way onward -- before the scenery.
std::vector<EntityRadar::Category> Categories(const std::vector<Landmark>& landmarks);

// Step from `category` to the next or previous one that has anything in it,
// wrapping. Returns the first present category when `category` has none.
EntityRadar::Category StepCategory(const std::vector<Landmark>& landmarks, EntityRadar::Category category, int delta);

}
