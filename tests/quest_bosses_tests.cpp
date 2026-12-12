#include "quest_bosses.h"
#include "test_support.h"

#include <map>

using namespace D2RAccess;

namespace {
constexpr size_t BloodRaven = 0, Countess = 1, Radament = 2, Summoner = 3, Izual = 4, Shenk = 5, Nihlathak = 6;
constexpr uint16_t Started = 0x0004, Completed = 0x0001, RewardPending = 0x0002, Goal = 0x2000, DoneToo = 0x8000;

QuestBosses::QuestFlags Flags(std::map<int, uint16_t> words) {
	return [words](int row) -> std::optional<uint16_t> {
		const auto found = words.find(row);
		return found == words.end() ? uint16_t{0} : found->second;
	};
}
std::string Name(size_t boss) { return boss == Izual ? "Izual" : "Boss " + std::to_string(boss); }
bool NoneDefeated(size_t) { return false; }

void MapSpawns() {
	const auto spawns = QuestBosses::Spawns({{"Act2/Arcane/summW.ds1", 10, 20}, {"data\\global\\tiles\\Act2\\Arcane\\SummE.ds1", 0, 0},
		{"act2/arcane/arcane01.ds1", 0, 0}});
	Check(spawns.size() == 2, "a boss's map, from the tiles folder or the data root as the game keeps it, any case or slash; other maps none");
	Check(spawns[0].boss == Summoner && spawns[0].position.x == 10 * 5 + 35 && spawns[0].position.y == 20 * 5 + 20,
		"the map's origin in tiles, five subtiles each, plus the spawn within it");
	Check(spawns[1].boss == Summoner && spawns[1].position.x == 20 && spawns[1].position.y == 35, "each variant its own spot");
	const auto halls = QuestBosses::Spawns({{"Expansion/WildTemple/NihlE.ds1", 0, 0}, {"Act1/Crypt/CryptCountess2.ds1", 0, 0}});
	Check(halls.size() == 2 && halls[0].boss == Nihlathak && halls[1].boss == Countess, "a marker object and a superunique alike");
	Check(QuestBosses::Spawns({}).empty(), "no maps, no spawns");
}

void LiveUnits() {
	const uint32_t rogue = Generated::QuestBossTheCountess.monster;
	Check(!QuestBosses::LiveUnit(rogue, false), "a plain monster of the Countess's class is not her");
	Check(QuestBosses::LiveUnit(rogue, true) == Countess, "the superunique one is");
	Check(QuestBosses::LiveUnit(Generated::QuestBossBloodRaven.monster, false) == BloodRaven, "Blood Raven by her row");
	Check(QuestBosses::LiveUnit(Generated::QuestBossNihlathak.monster, false) == Nihlathak, "Nihlathak's boss row");
	Check(!QuestBosses::LiveUnit(514, false), "not the town's Nihlathak");
}

void QuestState() {
	Check(QuestBosses::Open(std::nullopt), "unreadable flags keep the boss");
	Check(QuestBosses::Open(uint16_t{0}) && QuestBosses::Open(Started), "a quest not begun or running is open");
	for (const uint16_t done : {Completed, RewardPending, Goal, DoneToo})
		Check(!QuestBosses::Open(static_cast<uint16_t>(Started | done)), "the goal met or the quest done closes it");
	QuestBosses::Defeated defeated;
	defeated.Note(1, Izual);
	Check(defeated.Has(1, Izual) && !defeated.Has(1, Summoner), "a boss seen dead stays so this game");
	Check(!defeated.Has(2, Izual), "a new game has it back");
	defeated.Note(2, Summoner);
	Check(!defeated.Has(1, Izual) && defeated.Has(2, Summoner), "each game its own");
}

void Entries() {
	const Radar::Position spawn{100, 200}, there{130, 210};
	std::vector<EntityRadar::Entity> placed;
	QuestBosses::Add({{Izual, spawn}}, {}, Flags({}), NoneDefeated, Name, placed);
	Check(placed.size() == 1, "an open quest's boss is listed from its preset");
	const auto& entry = placed.front();
	Check(entry.kind == EntityRadar::Kind::Object && entry.category == EntityRadar::Category::Quest && entry.questBoss
		&& entry.name == "Izual" && entry.position.x == spawn.x && entry.position.y == spawn.y, "in the Quest category, at its spawn");
	Check(EntityRadar::QuestSource(entry), "with the quest loop while only the preset is known");
	Check(entry.unit == EntityRadar::Entity::NoUnit, "never a unit to use");
	Check(entry.placeId > (uint64_t{UINT16_MAX} << 16 | UINT16_MAX) + 1, "apart from every place identity");

	std::vector<EntityRadar::Entity> loaded;
	QuestBosses::Add({{Izual, spawn}}, {{Izual, there}}, Flags({}), NoneDefeated, Name, loaded);
	Check(loaded.size() == 1 && loaded.front().position.x == there.x && loaded.front().position.y == there.y,
		"its loaded unit leads the entry");
	Check(!EntityRadar::QuestSource(loaded.front()), "silent then: the enemy cue sounds");
	Check(EntityRadar::SameTarget(entry, loaded.front()), "the same target either way, for the beacon");

	std::vector<EntityRadar::Entity> none;
	QuestBosses::Add({{Izual, spawn}}, {}, Flags({{QuestBosses::IzualRow, Goal}}), NoneDefeated, Name, none);
	Check(none.empty(), "not once the quest's goal is met");
	QuestBosses::Add({{Izual, spawn}}, {}, Flags({}), [](size_t boss) { return boss == Izual; }, Name, none);
	Check(none.empty(), "nor once seen dead");
	QuestBosses::Add({{Izual, spawn}}, {}, Flags({}), NoneDefeated, [](size_t) { return std::string{}; }, none);
	Check(none.empty(), "nor without a name");
	QuestBosses::Add({{Izual, spawn}}, {}, [](int) { return std::optional<uint16_t>{}; }, NoneDefeated, Name, none);
	Check(none.size() == 1, "unreadable flags list it");

	std::vector<EntityRadar::Entity> two;
	QuestBosses::Add({{Countess, spawn}, {Countess, there}, {Summoner, there}}, {}, Flags({}), NoneDefeated, Name, two);
	Check(two.size() == 2 && two[0].placeId != two[1].placeId && two[0].id != two[1].id, "one entry per boss, each its own identity");
	std::vector<EntityRadar::Entity> unplaced;
	QuestBosses::Add({}, {{Izual, there}}, Flags({}), NoneDefeated, Name, unplaced);
	Check(unplaced.empty(), "a boss this level does not place is not listed");
}

void Perception() {
	const Radar::Position spawn{100, 200}, there{130, 210};
	const std::vector<QuestBosses::Spawn> spawns{{Shenk, spawn}, {Izual, there}};
	const auto unseen = [](size_t) { return false; };
	Check(QuestBosses::Perceived(spawns, {}, unseen, false).empty(), "a boss never loaded is not listed from afar");
	const auto loaded = QuestBosses::Perceived(spawns, {{Shenk, there}}, unseen, false);
	Check(loaded.size() == 1 && loaded.front().boss == Shenk, "its unit loaded, it is");
	const auto remembered = QuestBosses::Perceived(spawns, {}, [](size_t boss) { return boss == Izual; }, false);
	Check(remembered.size() == 1 && remembered.front().boss == Izual, "once seen, kept at its spawn after its unit unloads");
	Check(QuestBosses::Perceived(spawns, {}, unseen, true).size() == 2, "everywhere lists every spawn, seen or not");
	QuestBosses::Seen seen;
	seen.Note(1, Shenk);
	Check(seen.Has(1, Shenk) && !seen.Has(2, Shenk), "seen in one game only");
}
}

int main() {
	MapSpawns();
	LiveUnits();
	QuestState();
	Entries();
	Perception();
	Passed();
	return 0;
}
