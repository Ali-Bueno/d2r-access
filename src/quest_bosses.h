#pragma once

#include "entity_radar.h"
#include "generated/quest_bosses.h"
#include "radar.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

// The kill quests' bosses listed from the level's maps until the quest is done or the
// boss is seen dead. Pure logic over what the native reader found. docs/quest-bosses.md
namespace D2RAccess::QuestBosses {
// Quest record rows in the save's order (docs/quests.md); 2, 13, 25, 35 and 38 are
// inferred from that order, not measured.
inline constexpr int SistersBurialRow = 2, RadamentRow = 9, SummonerRow = 13, IzualRow = 25, SiegeRow = 35, NihlathakRow = 38;

struct Boss { const Generated::QuestBossRows* rows; int questRow; };
inline constexpr std::array<Boss, 7> Bosses{{
	{&Generated::QuestBossBloodRaven, SistersBurialRow},
	{&Generated::QuestBossTheCountess, EntityRadar::TowerQuestRow},
	{&Generated::QuestBossRadament, RadamentRow},
	{&Generated::QuestBossSummoner, SummonerRow},
	{&Generated::QuestBossIzual, IzualRow},
	{&Generated::QuestBossShenk, SiegeRow},
	{&Generated::QuestBossNihlathak, NihlathakRow},
}};

// The boss a loaded monster unit is, as an index of Bosses.
std::optional<size_t> LiveUnit(uint32_t monster, bool superUnique);

// A map (DS1 file) the level is cut from, as the game names it, and its origin in level tiles.
struct MapPiece { std::string path; int tileX = 0, tileY = 0; };
struct Spawn { size_t boss = 0; Radar::Position position; }; // a boss's spawn on this level
// The spawns the level's maps hold (Generated::QuestBossPlacements), in level subtiles.
std::vector<Spawn> Spawns(const std::vector<MapPiece>& maps);

// Open until its goal is met or it is done; unreadable flags leave it open.
bool Open(std::optional<uint16_t> flags);

// One identity for a boss's entry, its unit loaded or not, apart from every place identity.
uint64_t Identity(size_t boss);

// Bosses noted in one game, kept by its session: seen alive (Seen) or seen dying or dead (Defeated).
class Noted {
public:
	void Note(uint64_t session, size_t boss);
	bool Has(uint64_t session, size_t boss) const;
private:
	uint64_t session_ = 0;
	std::vector<size_t> bosses_;
};
using Defeated = Noted;
using Seen = Noted;

struct Live { size_t boss = 0; Radar::Position position; };  // a boss's loaded unit, alive
// The spawns of the bosses the player has perceived: the boss's unit loaded now or once this
// game, the range at which any monster is listed. `everywhere` keeps every spawn, seen or not
// (Ctrl+S quest-bosses-everywhere).
std::vector<Spawn> Perceived(const std::vector<Spawn>& spawns, const std::vector<Live>& live,
	const std::function<bool(size_t boss)>& seen, bool everywhere);

using QuestFlags = std::function<std::optional<uint16_t>(int row)>;
using NameOf = std::function<std::string(size_t boss)>;

// Appends one Quest entry for each boss the maps place whose quest is open and that is not
// defeated: at its loaded unit, silent (its enemy cue sounds), else at its spawn with the quest loop.
void Add(const std::vector<Spawn>& spawns, const std::vector<Live>& live, const QuestFlags& flags,
	const std::function<bool(size_t boss)>& defeated, const NameOf& name, std::vector<EntityRadar::Entity>& entities);
}
