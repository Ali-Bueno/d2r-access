#include "quest_bosses.h"
#include "level_exit_layout.h"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <limits>

namespace D2RAccess::QuestBosses {
namespace {
// Past every place identity, which NativeLevelExits::Identity keeps within 32 bits.
constexpr uint64_t IdentityBase = uint64_t{1} << 33;
// Far past the unit ids a game hands out, so its loop never shares a quest voice with an object's.
constexpr uint32_t EntryIdTop = std::numeric_limits<uint32_t>::max();

using LevelExitLayout::SubtilesPerTile;

// The game keeps a map's path from the data root ("data\global\tiles\Act2\..."); the table
// names it from the tiles folder, as LvlPrest.txt does.
constexpr std::string_view TilesFolder = "tiles/";
std::string Normalized(std::string_view path) {
	std::string out(path);
	for (auto& c : out) c = c == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	if (const auto at = out.rfind(TilesFolder); at != std::string::npos) out.erase(0, at + TilesFolder.size());
	return out;
}
std::optional<size_t> Index(const Generated::QuestBossRows* rows) {
	for (size_t boss = 0; boss < Bosses.size(); ++boss)
		if (Bosses[boss].rows == rows) return boss;
	return std::nullopt;
}
}

std::optional<size_t> LiveUnit(uint32_t monster, bool superUnique) {
	for (size_t boss = 0; boss < Bosses.size(); ++boss) {
		const auto& rows = *Bosses[boss].rows;
		if (rows.monster == monster && (superUnique || !rows.superUnique)) return boss;
	}
	return std::nullopt;
}

std::vector<Spawn> Spawns(const std::vector<MapPiece>& maps) {
	std::vector<Spawn> spawns;
	for (const auto& map : maps) {
		const auto path = Normalized(map.path);
		for (const auto& placement : Generated::QuestBossPlacements)
			if (const auto boss = Index(placement.boss); boss && path == placement.file)
				spawns.push_back({*boss, {static_cast<double>(map.tileX * SubtilesPerTile + placement.x),
					static_cast<double>(map.tileY * SubtilesPerTile + placement.y)}});
	}
	return spawns;
}

bool Open(std::optional<uint16_t> flags) { return !flags || !(*flags & EntityRadar::QuestGoalMetBits); }

uint64_t Identity(size_t boss) { return IdentityBase + boss; }

void Noted::Note(uint64_t session, size_t boss) {
	if (session != session_) { session_ = session; bosses_.clear(); }
	if (std::find(bosses_.begin(), bosses_.end(), boss) == bosses_.end()) bosses_.push_back(boss);
}

bool Noted::Has(uint64_t session, size_t boss) const {
	return session == session_ && std::find(bosses_.begin(), bosses_.end(), boss) != bosses_.end();
}

std::vector<Spawn> Perceived(const std::vector<Spawn>& spawns, const std::vector<Live>& live,
	const std::function<bool(size_t boss)>& seen, bool everywhere) {
	std::vector<Spawn> kept;
	for (const auto& spawn : spawns)
		if (everywhere || seen(spawn.boss)
			|| std::any_of(live.begin(), live.end(), [&](const Live& loaded) { return loaded.boss == spawn.boss; }))
			kept.push_back(spawn);
	return kept;
}

void Add(const std::vector<Spawn>& spawns, const std::vector<Live>& live, const QuestFlags& flags,
	const std::function<bool(size_t boss)>& defeated, const NameOf& name, std::vector<EntityRadar::Entity>& entities) {
	std::vector<size_t> added;
	for (const auto& spawn : spawns) {
		if (spawn.boss >= Bosses.size() || std::find(added.begin(), added.end(), spawn.boss) != added.end()
			|| defeated(spawn.boss) || !Open(flags(Bosses[spawn.boss].questRow))) continue;
		auto bossName = name(spawn.boss);
		if (bossName.empty()) continue;
		added.push_back(spawn.boss);
		const auto unit = std::find_if(live.begin(), live.end(), [&](const Live& loaded) { return loaded.boss == spawn.boss; });
		EntityRadar::Entity entity{EntryIdTop - static_cast<uint32_t>(spawn.boss), EntityRadar::Kind::Object,
			unit == live.end() ? spawn.position : unit->position, std::move(bossName), Identity(spawn.boss),
			false, EntityRadar::Category::Quest};
		entity.questObject = unit == live.end();
		entity.questBoss = true;
		entities.push_back(std::move(entity));
	}
}
}
