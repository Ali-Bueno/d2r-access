# Quest bosses from the level's maps

A tester (2026-12-06): the Act II quest sound leads to the Horadric Scroll chest, not to Radament,
and the Countess, Izual and Nihlathak have no quest sound at all. The quest sound marked only things
fixed on the map ([quest objects](quest-objects.md)). A monster unit does not exist until the
player comes near its room, so the client cannot follow it from afar.

## What does not work

- **The server-side read.** [Server units](server-units-re.md) sees the units in the level's live
  rooms and the saved records of rooms already freed. A boss whose room was never populated is in
  neither.
- **The level's presets (`NativeLevelExits::ReadMonsters`).** A map's presets are copied onto the map
  only when the first room of that map is set up ([entity scan](entity-scan.md#presets-of-rooms-not-built-yet-fixed-2026-10-12)).
  A town is one map, so every NPC is there on arrival; a maze or an outdoor level is many maps, and
  the boss's map is not set up until the player is near. MEASURED 2026-12-06: entering the Arcane
  Sanctuary by waypoint, the Summoner's preset was not among the level's presets.

## What works: the map each room is cut from

Every preset room of the level, built or not, names its DrlgMap (`RoomEx+0x40 -> +0x08`): the
LvlPrest def, the File column the generator picked and the map's origin in tiles
(`preset_map_layout.h`, the reader [places](places.md) already uses). `NativePresetMap::ReadLevel`
walks the level's rooms and reads each map once. `tools/gen_quest_bosses.py` finds, in every DS1
LvlPrest.txt names, the presets that are a boss (DS1 monster index -> MonPreset.txt place of its act;
object index -> objpreset.txt class) and writes their map-local subtiles to
`src/generated/quest_bosses.h`. The spawn is then `origin * 5 + local`, the same sum the game's
copy makes (`0x3DBB60`). No preset class is read, so how the game numbers superunique presets does
not matter.

The game keeps the path from the data root (`data\global\tiles\Act2\Arcane\SanctNSEW4.ds1`); the
table holds it from the tiles folder, as LvlPrest.txt does.

| Boss | Level | DS1 (map-local subtiles) | Named as | Quest row |
|---|---|---|---|---|
| Blood Raven | 17 Burial Grounds | `act1/graveyard/gravey.ds1` 48,74 | MonPlace `place_bloodraven` | 2 |
| The Countess | 25 Tower Cellar 5 | `act1/crypt/cryptcountess1.ds1` 21,70; `…2.ds1` 65,15 | SuperUniques | 5 |
| Radament | 49 Sewers 3 | `act2/sewer/sew{e,n,s,w}rad.ds1` | SuperUniques | 9 |
| The Summoner | 74 Arcane Sanctuary | `act2/arcane/summ{e,n,s,w}.ds1` | MonStats `summoner` | 13 |
| Izual | 105 Plains of Despair | `act4/mesa/mid08x08izual.ds1` 18,18 | MonStats `izual` | 25 |
| Shenk | 110 Bloody Foothills | `expansion/siege/strip13.ds1` 26,114 | SuperUniques `Siege Boss` | 35 |
| Nihlathak | 124 Halls of Vaught | `expansion/wildtemple/nihl{e,n,s,w}.ds1` | object `NihlathakOutsideTown` | 38 |

Out of scope: the Ancients are not on any map (only their statues; the quest code spawns them, and
the Altar of the Heavens has the quest cue); Coldworm, Griswold and Frozenstein guard quest objects or
people that already have it.

## Behaviour (built 2026-12-06)

In a level whose maps place one of these bosses, the scanner lists the boss in the **quest**
category under the game's own name once the player has perceived it, while the quest is open: its record
row has none of bits 0, 1, 13 and 15 (`EntityRadar::QuestGoalMetBits`); unreadable flags count as
open, and the quest need not have begun. At the spawn it loops the quest cue. Once the boss's unit is
loaded the entry follows it and goes quiet, since its enemy cue sounds; the entry keeps one identity
(`QuestBosses::Identity`), so an L3 beacon stays on it, and the beacon may lead through unexplored
rooms as for town NPCs. Seen dying or dead, it is dropped for the rest of the game
(`QuestBosses::Defeated`, by session), as the flags may lag. Never in a town (Harrogath holds
Nihlathak's town marker).

**Perceived** (since 2026-12-12) means the boss's unit has been loaded this game, the range at which
every monster is listed (`QuestBosses::Perceived`, `QuestBosses::Seen` by session). After that the
entry stays at the spawn while the unit is unloaded, as a seen quest object is kept. Before, the boss
was listed on arriving in the level: bfbeast heard Shenk at 191 steps from just outside Harrogath, on a
map never visited ([decisions](decisions.md)). Ctrl+S, Navigation, `quest-bosses-everywhere` (off)
lists it from the spawn on arrival, as before. The level's maps are walked again at most every 2 s
(`QuestBossSpawnRefreshMs`). Switch: Ctrl+S, Navigation, `quest-bosses` (on by default).

- A loaded unit is a boss by its MonStats class, plus the superunique flag (`MonsterData+0x1A`) for a
  superunique; no other superunique shares these bosses' classes (SuperUniques.txt `Class`).
- From D2MOO, unverified in D2R: `place_bloodraven` spawns `bloodraven`; the marker
  `NihlathakOutsideTown` (InitFn 69) spawns `nihlathakboss` (526). Declared in the generator.
- Quest rows 2, 13, 25, 35 and 38 are inferred from the save order (`QuestBosses` constants); 13
  agrees with a character past Act II (below).
- Code: `src/quest_bosses.{h,cpp}` (pure, `quest_bosses_tests`), `NativePresetMap::ReadLevel`,
  `NativeEntities::AddQuestBosses` and `NoteQuestBoss`; `Read(..., questBosses)` from the scanner,
  the beacon and the quest loops only.

**Log**, once per level and game: `[quest-bosses] level 74 (61 maps): Summoner at 25440,5020 (quest
row 13 done)`.

**Measured live 2026-12-06** (yarkey, level 24, Act III, normal): the Arcane Sanctuary by waypoint
logged the line above on arrival; the player stood at 25448,5448 in the hub, so the spawn is about
430 subtiles north, at an arm's end. Quest done, so nothing listed, as intended.

**Still to verify live**: a boss of an open quest listed, looping, silent once loaded and dropped
after the kill (needs a character before that quest); the spawn against the boss's real position;
the Halls of Vaught marker; quest rows 2, 25, 35, 38.
