#include "map_survey.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>

namespace D2RAccess::MapSurvey {

namespace {

// Cycling order. A stranded player's first question is how to leave, so the
// ways out come first; then what the level is for, then its scenery. Items sit
// after enemies and scenery: loot is an errand, not a way to go, and the
// ground-item loops already cover what is underfoot.
constexpr EntityRadar::Category CategoryOrder[] = {
	EntityRadar::Category::Exit,
	EntityRadar::Category::Portal,
	EntityRadar::Category::Waypoint,
	// Where there is left to go, before who and what is there: a player with
	// no map needs the shape of the level before its contents.
	EntityRadar::Category::UnexploredRoom,
	EntityRadar::Category::Room,
	// What the level is for: the quest's objects, ahead of who and what else is there.
	EntityRadar::Category::Quest,
	EntityRadar::Category::Npc,
	EntityRadar::Category::Player,
	EntityRadar::Category::Corpse,
	EntityRadar::Category::Stash,
	EntityRadar::Category::Enemy,
	EntityRadar::Category::Treasure,
	EntityRadar::Category::Shrine,
	EntityRadar::Category::Interactable,
	EntityRadar::Category::Item,
	EntityRadar::Category::Unknown,
};

int Round(double value) { return static_cast<int>(std::lround(value)); }

// True when the map currently has an opinion about this cell. An entity whose
// last known cell is outside the grid, or inside it but still unknown, has not
// been shown to be gone -- it is simply out of view. So is one further from
// the player than `within`, where the game may hold the map but not the thing.
bool Observed(const Navigation::Grid& grid, Radar::Position position, double within) {
	const double dx = position.x - grid.playerX, dy = position.y - grid.playerY;
	if (dx * dx + dy * dy > within * within) return false;
	const Navigation::Cell* cell = grid.At(Round(position.x), Round(position.y));
	return cell != nullptr && cell->body != Radar::State::Unknown;
}

double StraightLine(Radar::Position from, Radar::Position to) {
	const double dx = to.x - from.x, dy = to.y - from.y;
	return std::sqrt(dx * dx + dy * dy);
}

// Steps to the entity's own cell, or to the closest walkable cell touching it:
// a monster or a chest stands ON a blocked cell, so its own cell often has no
// route while the tile beside it does.
int StepsTo(const Navigation::Grid& grid, Radar::Position position) {
	const int x = Round(position.x), y = Round(position.y);
	int best = -1;
	for (int dy = -1; dy <= 1; ++dy) {
		for (int dx = -1; dx <= 1; ++dx) {
			const Navigation::Cell* cell = grid.At(x + dx, y + dy);
			if (cell == nullptr || cell->steps < 0) continue;
			if (best < 0 || cell->steps < best) best = cell->steps;
		}
	}
	return best;
}

}

void Registry::Observe(int level, const std::vector<EntityRadar::Entity>& visible,
	const Navigation::Grid& grid, const Settings& settings,
	const std::vector<EntityRadar::Entity>* present) {
	if (level != m_level) {
		Clear();
		m_level = level;
	}

	const auto& currentlyPresent = present ? *present : visible;
	const auto loaded = [&currentlyPresent](const EntityRadar::Entity& known) {
		return std::any_of(currentlyPresent.begin(), currentlyPresent.end(), [&known](const EntityRadar::Entity& entity) {
			return EntityRadar::SameTarget(known, entity);
		});
	};
	for (const EntityRadar::Entity& entity : visible) {
		auto found = std::find_if(m_tracked.begin(), m_tracked.end(), [&entity](const Tracked& tracked) {
			return EntityRadar::SameTarget(tracked.entity, entity);
		});
		// A thing made again under a new id takes its old entry's place, rather
		// than being listed twice with the old one unreachable. One not loaded
		// is taken at most once, so two things alike stay two.
		if (found == m_tracked.end())
			found = std::find_if(m_tracked.begin(), m_tracked.end(), [&entity, &loaded](const Tracked& tracked) {
				return EntityRadar::Recreated(tracked.entity, entity) && !loaded(tracked.entity);
			});
		// A player has one town portal: a new one of the same owner replaces an old one no longer loaded.
		const bool isNew = found == m_tracked.end();
		if (isNew && entity.category == EntityRadar::Category::Portal && !entity.owner.empty())
			std::erase_if(m_tracked, [&](const Tracked& tracked) {
				return tracked.entity.category == EntityRadar::Category::Portal && tracked.entity.owner == entity.owner
					&& tracked.entity.id != entity.id && !loaded(tracked.entity);
			});
		if (isNew) {
			m_tracked.push_back({entity, 0});
		} else {
			found->entity = entity;
			found->misses = 0;
		}
	}

	// Anything not in this frame is only a miss when the map can currently see
	// where it was. Out-of-window objects keep their place indefinitely, which
	// is the point: they are what the player still has to walk to.
	for (Tracked& tracked : m_tracked) {
		// A discovered enemy follows its live unit while the game has it loaded, so
		// it is never listed where it no longer stands; missing within reach, it is gone.
		if (present && tracked.entity.kind == EntityRadar::Kind::Enemy) {
			const auto live = std::find_if(present->begin(), present->end(), [&tracked](const EntityRadar::Entity& entity) {
				return EntityRadar::SameTarget(tracked.entity, entity);
			});
			if (live != present->end()) tracked.entity.position = live->position;
			else if (Observed(grid, tracked.entity.position, settings.forgetWithin)) tracked.misses = settings.missesBeforeForgetting;
			continue;
		}
		bool stillPresent = loaded(tracked.entity);
		// An item loaded again under a new id, out of sight, is still there: it takes the new id.
		if (!stillPresent && present && tracked.entity.kind == EntityRadar::Kind::Item) {
			const auto again = std::find_if(present->begin(), present->end(), [&](const EntityRadar::Entity& entity) {
				return EntityRadar::Recreated(tracked.entity, entity) && std::none_of(m_tracked.begin(), m_tracked.end(), [&](const Tracked& other) {
					return EntityRadar::SameTarget(other.entity, entity); });
			});
			if (again != present->end()) { tracked.entity.id = again->id; stillPresent = true; }
		}
		if (!stillPresent && Observed(grid, tracked.entity.position, settings.forgetWithin)) ++tracked.misses;
	}
	m_tracked.erase(std::remove_if(m_tracked.begin(), m_tracked.end(), [&settings](const Tracked& tracked) {
		return tracked.misses >= settings.missesBeforeForgetting;
	}), m_tracked.end());

	m_entities.clear();
	m_entities.reserve(m_tracked.size());
	for (const Tracked& tracked : m_tracked) m_entities.push_back(tracked.entity);
}

void Registry::ForgetEnemies(const std::vector<uint32_t>& dead) {
	if (dead.empty()) return;
	std::erase_if(m_tracked, [&dead](const Tracked& tracked) {
		return tracked.entity.kind == EntityRadar::Kind::Enemy
			&& std::find(dead.begin(), dead.end(), tracked.entity.id) != dead.end();
	});
	m_entities.clear();
	for (const Tracked& tracked : m_tracked) m_entities.push_back(tracked.entity);
}

std::vector<DroppedPortal> Registry::DropStalePortals(const std::vector<EntityRadar::RosterPortals>& roster,
	const std::vector<EntityRadar::Entity>& present) {
	std::vector<DroppedPortal> dropped;
	for (const Tracked& tracked : m_tracked) {
		const auto& portal = tracked.entity;
		if (portal.category != EntityRadar::Category::Portal || portal.owner.empty()) continue;
		if (std::any_of(present.begin(), present.end(), [&](const auto& entity) { return EntityRadar::SameTarget(portal, entity); })) continue;
		const auto member = std::find_if(roster.begin(), roster.end(), [&](const auto& entry) { return entry.owner == portal.owner; });
		// Both ids zero says nothing: the member may have no portal, or the client may not have it.
		if (member == roster.end() || (!member->local && !member->remote)) continue;
		if (member->local != portal.id && member->remote != portal.id) dropped.push_back({portal.owner, portal.id, member->local, member->remote});
	}
	if (dropped.empty()) return dropped;
	std::erase_if(m_tracked, [&](const Tracked& tracked) {
		return std::any_of(dropped.begin(), dropped.end(), [&](const auto& drop) {
			return tracked.entity.category == EntityRadar::Category::Portal && tracked.entity.id == drop.id; });
	});
	m_entities.clear();
	for (const Tracked& tracked : m_tracked) m_entities.push_back(tracked.entity);
	return dropped;
}

std::vector<DroppedPortal> Memory::DropStalePortals(const std::vector<EntityRadar::RosterPortals>& roster,
	const std::vector<EntityRadar::Entity>& present) {
	const auto found = m_levels.find(m_level);
	return found == m_levels.end() ? std::vector<DroppedPortal>{} : found->second.DropStalePortals(roster, present);
}

bool Memory::HasPortals() const {
	const auto& entities = Entities();
	return std::any_of(entities.begin(), entities.end(), [](const auto& entity) { return entity.category == EntityRadar::Category::Portal && !entity.owner.empty(); });
}

void Memory::ForgetEnemies(const std::vector<uint32_t>& dead) {
	for (auto& [level, registry] : m_levels) registry.ForgetEnemies(dead);
}

void Registry::Clear() {
	m_tracked.clear();
	m_entities.clear();
}

void Registry::KeepLandmarks(bool keepItems, bool keepEnemies) {
	std::erase_if(m_tracked, [keepItems, keepEnemies](const Tracked& tracked) {
		const auto kind = tracked.entity.kind;
		return kind != EntityRadar::Kind::Object && kind != EntityRadar::Kind::Exit
			&& !(keepItems && kind == EntityRadar::Kind::Item) && !(keepEnemies && kind == EntityRadar::Kind::Enemy);
	});
	m_entities.clear();
	for (const Tracked& tracked : m_tracked) m_entities.push_back(tracked.entity);
}

void Registry::ForgetItems() {
	std::erase_if(m_tracked, [](const Tracked& tracked) { return tracked.entity.kind == EntityRadar::Kind::Item; });
	m_entities.clear();
	for (const Tracked& tracked : m_tracked) m_entities.push_back(tracked.entity);
}

void Memory::Select(int level, bool exploration, bool rememberItems, int keepEnemiesOf) {
	if (level == m_level) return;
	// Full assistance keeps every level's discoveries whole for the session, to
	// be walked back to (the user, 2026-09-28: "if it has been discovered and
	// loaded, I should be able to return to it using the scanner").
	if (const auto previous = m_levels.find(m_level); previous != m_levels.end()) {
		if (exploration) previous->second.KeepLandmarks(rememberItems, m_level == keepEnemiesOf);
		else if (!rememberItems) previous->second.ForgetItems();
	}
	m_level = level;
}

void Memory::Observe(int level, const std::vector<EntityRadar::Entity>& visible,
	const Navigation::Grid& grid, bool exploration, const Settings& settings,
	const std::vector<EntityRadar::Entity>* present, bool rememberItems, int keepEnemiesOf) {
	Select(level, exploration, rememberItems, keepEnemiesOf);
	m_levels[level].Observe(level, visible, grid, settings, present);
}

const std::vector<EntityRadar::Entity>& Memory::Entities() const {
	static const std::vector<EntityRadar::Entity> Empty;
	const auto found = m_levels.find(m_level);
	return found == m_levels.end() ? Empty : found->second.Entities();
}

void Memory::Clear() {
	m_levels.clear();
	m_level = 0;
}

std::vector<Landmark> Survey(const Radar::World& world, const Navigation::Grid& grid,
	const std::vector<EntityRadar::Entity>& entities, bool fullAssistance) {
	std::vector<Landmark> result;
	result.reserve(entities.size());
	for (const EntityRadar::Entity& entity : entities) {
		Landmark landmark;
		landmark.entity       = entity;
		landmark.steps        = fullAssistance ? StepsTo(grid, entity.position) : -1;
		landmark.reachable    = landmark.steps >= 0;
		// From where the player stands, not the collision cell, which drops up to a subtile on each axis.
		const Radar::Position player{world.player.x + world.subtileFraction.x, world.player.y + world.subtileFraction.y};
		landmark.straightLine = StraightLine(player, entity.position);
		landmark.offset       = {entity.position.x - player.x, entity.position.y - player.y};
		result.push_back(std::move(landmark));
	}
	Sort(result);
	return result;
}

void Sort(std::vector<Landmark>& landmarks) {
	// Its walking steps when known, else its straight line (a tester: always the closest
	// first, never a reachable one across the zone before an unreachable one beside the player).
	const auto spoken = [](const Landmark& landmark) { return landmark.reachable ? landmark.steps : landmark.straightLine; };
	std::sort(landmarks.begin(), landmarks.end(), [&](const Landmark& a, const Landmark& b) {
		return std::tuple(spoken(a), a.straightLine, a.entity.id) < std::tuple(spoken(b), b.straightLine, b.entity.id);
	});
}

bool KnownLine(const Radar::World& world, Radar::Position target, double distance) {
	constexpr double SampleStep = 0.5; // match LineOfSight's half-subtile trace
	for (double depth = 0; depth <= distance; depth += SampleStep) {
		const double share = distance > 0 ? depth / distance : 0;
		const int x = Round(world.player.x + (target.x - world.player.x) * share);
		const int y = Round(world.player.y + (target.y - world.player.y) * share);
		if (world.Cell(x, y, Radar::Layer::Terrain) == Radar::State::Unknown) return false;
	}
	return world.Cell(Round(target.x), Round(target.y), Radar::Layer::Terrain) != Radar::State::Unknown;
}

Scene Split(std::vector<EntityRadar::Entity> entities) {
	Scene scene;
	for (auto& entity : entities) {
		if (entity.questBoss) scene.questBosses.push_back(std::move(entity));
		else if (entity.category == EntityRadar::Category::Enemy) scene.enemies.push_back(std::move(entity));
		else if (entity.category == EntityRadar::Category::Player) scene.players.push_back(std::move(entity));
		else if (entity.category == EntityRadar::Category::Corpse) scene.corpses.push_back(std::move(entity));
		else if (entity.kind == EntityRadar::Kind::Npc && entity.placeId) scene.townNpcs.push_back(std::move(entity));
		else if (entity.category != EntityRadar::Category::Item) scene.landmarks.push_back(std::move(entity));
	}
	return scene;
}

bool InView(const Radar::World& world, const EntityRadar::Entity& entity, double range) {
	const double distance = StraightLine(world.player, entity.position);
	return std::isfinite(distance) && distance <= range && KnownLine(world, entity.position, distance)
		&& EntityRadar::LineOfSight(world, world.player, entity);
}

std::vector<EntityRadar::Entity> Discoverable(const Radar::World& world,
	const std::vector<EntityRadar::Entity>& entities, double range) {
	std::vector<EntityRadar::Entity> result;
	for (const auto& entity : entities)
		if (InView(world, entity, range)) result.push_back(entity);
	return result;
}

bool Fixed(const EntityRadar::Entity& entity) {
	using EntityRadar::Category;
	using EntityRadar::Kind;
	if (!entity.placeId) return false;
	return (entity.kind == Kind::Exit && (entity.category == Category::Exit || entity.category == Category::Waypoint
			|| entity.category == Category::Quest))
		|| (entity.kind == Kind::Object && entity.category == Category::Stash) || (entity.mapLandmark && !entity.doorway);
}

// An exit is found from twice the scan's range, seen or not: the way into the
// Forgotten Tower stands inside ruin walls (a tester, 2026-10-14), as visible
// from afar to a sighted player as the tower itself.
constexpr double ExitSightFactor = 2;

std::vector<EntityRadar::Entity> Charted(const Radar::World& world,
	const std::vector<EntityRadar::Entity>& entities, const std::vector<NativeRooms::Room>& charted) {
	std::vector<EntityRadar::Entity> result;
	const double range = EntityRadar::Settings{}.range;
	for (const auto& entity : entities) {
		const double straight = entity.kind == EntityRadar::Kind::Exit ? StraightLine(world.player, entity.position) : 0;
		if (NativeRooms::Containing(charted, entity.position) != NativeRooms::None || InView(world, entity, range)
			|| (entity.kind == EntityRadar::Kind::Exit && std::isfinite(straight) && straight <= range * ExitSightFactor))
			result.push_back(entity);
	}
	return result;
}

void TownNpcSightings::Found(int level, const std::vector<EntityRadar::Entity>& found) {
	for (const auto& npc : found)
		if (npc.placeId) m_seen[level][npc.placeId] = npc;
}

void TownNpcSightings::Forget(int level, const std::vector<EntityRadar::Entity>& townNpcs, const std::vector<uint64_t>& gone,
	const Navigation::Grid& grid, const Settings& settings) {
	const auto seen = m_seen.find(level);
	if (seen == m_seen.end()) return;
	std::erase_if(seen->second, [&](const auto& sighting) {
		const auto& [placeId, npc] = sighting;
		if (std::any_of(townNpcs.begin(), townNpcs.end(), [&](const auto& other) { return other.placeId == placeId; })) return false;
		return std::find(gone.begin(), gone.end(), placeId) != gone.end() || Observed(grid, npc.position, settings.forgetWithin);
	});
}

std::vector<EntityRadar::Entity> TownNpcSightings::Seen(int level, const std::vector<EntityRadar::Entity>& townNpcs) const {
	std::vector<EntityRadar::Entity> result;
	const auto seen = m_seen.find(level);
	if (seen == m_seen.end()) return result;
	for (const auto& npc : townNpcs)
		if (seen->second.contains(npc.placeId)) result.push_back(npc);
	for (const auto& [placeId, npc] : seen->second) {
		const bool listed = std::any_of(townNpcs.begin(), townNpcs.end(), [&](const auto& other) { return other.placeId == placeId; });
		if (listed) continue;
		auto standIn = npc;
		standIn.unit = EntityRadar::Entity::NoUnit;
		standIn.id = static_cast<uint32_t>(placeId);
		result.push_back(std::move(standIn));
	}
	return result;
}

std::vector<EntityRadar::Entity> TownNpcSightings::Listed(int level, const std::vector<EntityRadar::Entity>& townNpcs, bool everywhere) const {
	auto result = Seen(level, townNpcs);
	if (!everywhere) return result;
	for (const auto& npc : townNpcs)
		if (std::none_of(result.begin(), result.end(), [&](const auto& other) { return other.placeId == npc.placeId; })) result.push_back(npc);
	return result;
}

std::vector<Landmark> OfCategory(const std::vector<Landmark>& landmarks, EntityRadar::Category category) {
	std::vector<Landmark> result;
	for (const Landmark& landmark : landmarks) {
		if (landmark.entity.category == category) result.push_back(landmark);
	}
	return result;
}

std::vector<Landmark> SpreadByDirection(const std::vector<Landmark>& landmarks) {
	std::vector<int> sectors, rank;
	std::array<int, Radar::ScreenSectors> counts{};
	for (const Landmark& landmark : landmarks) {
		sectors.push_back(Radar::ScreenSector(landmark.offset));
		rank.push_back(counts[static_cast<size_t>(sectors.back())]++);
	}
	std::vector<Landmark> result;
	result.reserve(landmarks.size());
	for (int round = 0; result.size() < landmarks.size(); ++round)
		for (size_t i = 0; i < landmarks.size(); ++i)
			if (rank[i] == round) result.push_back(landmarks[i]);
	return result;
}

std::vector<EntityRadar::Category> Categories(const std::vector<Landmark>& landmarks) {
	std::vector<EntityRadar::Category> result;
	for (EntityRadar::Category category : CategoryOrder) {
		if (std::any_of(landmarks.begin(), landmarks.end(), [category](const Landmark& landmark) {
				return landmark.entity.category == category;
			})) {
			result.push_back(category);
		}
	}
	return result;
}

EntityRadar::Category StepCategory(const std::vector<Landmark>& landmarks, EntityRadar::Category category, int delta) {
	const std::vector<EntityRadar::Category> present = Categories(landmarks);
	if (present.empty()) return EntityRadar::Category::Unknown;
	const auto found = std::find(present.begin(), present.end(), category);
	if (found == present.end()) return present.front();
	const auto size  = static_cast<int>(present.size());
	const auto index = static_cast<int>(found - present.begin());
	// Wrap in both directions without relying on C++ modulo of a negative.
	return present[static_cast<size_t>(((index + delta) % size + size) % size)];
}

std::vector<Landmark> OfKind(const std::vector<Landmark>& landmarks, EntityRadar::Kind kind, size_t count) {
	std::vector<Landmark> result;
	for (const Landmark& landmark : landmarks) {
		if (result.size() >= count) break;
		if (landmark.entity.kind == kind) result.push_back(landmark);
	}
	return result;
}

}
