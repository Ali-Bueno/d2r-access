#include "beacon_service.h"
#include "crossing_memory.h"
#include "input_actions.h"
#include "beacon.h"
#include "beacon_audio.h"
#include "input_direction.h"
#include "keyboard_service.h"
#include "level_route.h"
#include "descriptions.h"
#include "native_entities.h"
#include "native_ground_items.h"
#include "native_level_areas.h"
#include "native_automap.h"
#include "native_level_exits.h"
#include "native_rooms.h"
#include "native_world.h"
#include "navigation_policy.h"
#include "radar_config.h"
#include "radar_ui.h"
#include "screen_reader.h"
#include "speech_priority.h"
#include "speech_strings.h"
#include "terrain_service.h"
#include "zone_transitions.h"
#include "test_support.h"

#include <windows.h>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

using namespace D2RAccess;
namespace {
std::vector<D2RL::Lifecycle::GameplayEventListener> listeners;
D2RL::ConsoleCommandCallback console = nullptr;
bool playing = true;
bool worldReadable = false;
Radar::Position playerAt{100, 100};
// Fixture rooms are measured in subtiles: two side by side over one open collision grid.
const std::vector<NativeRooms::Room> levelRooms{{0, 0, 50, 50, 1}, {50, 0, 50, 50, 2}};
std::vector<NativeRooms::Room> visitedRooms;
std::optional<std::vector<NativeRooms::Room>> chartedRooms; // what the automap has drawn; none when unreadable
struct Box { int minX = 0, minY = 0, maxX = -1, maxY = -1; } blocked; // walled cells, inclusive
int roomReads = 0;
int silences = 0, plays = 0;
std::vector<std::string> speech;
std::vector<NativeLevelAreas::Area> actAreas; // the act's built areas; none when unreadable
bool remembering = false; // the keyboard keeps a map of the level
LevelRoute::Memory remembered;
bool entitiesReadable = false;
std::vector<EntityRadar::Entity> nativeEntities; // what the scanner reads on the level stood on

auto RegisterListener(const D2RL::PluginContext*, const D2RL::Lifecycle::GameplayEventListener* listener,
	D2RL::Lifecycle::ListenerHandle* handle) noexcept -> D2RL::Lifecycle::Result {
	listeners.push_back(*listener); *handle = listeners.size(); return D2RL::Lifecycle::Result::Success;
}
auto UnregisterListener(const D2RL::PluginContext*, D2RL::Lifecycle::ListenerHandle) noexcept -> D2RL::Lifecycle::Result {
	return D2RL::Lifecycle::Result::Success;
}
const D2RL::LifecycleService lifecycle{.serviceSize = D2RL::LifecycleServiceSize,
	.serviceVersion = D2RL::LifecycleService::AbiVersion, .registerGameplayEventListener = RegisterListener,
	.unregisterGameplayEventListener = UnregisterListener};
auto Query(const D2RL::PluginContext*, D2RL::ServiceId id, uint32_t, const void** service) noexcept -> D2RL::ServiceQueryResult {
	if (id != D2RL::ServiceId::Lifecycle) return D2RL::ServiceQueryResult::Unavailable;
	*service = &lifecycle; return D2RL::ServiceQueryResult::Success;
}
bool RegisterCommand(const D2RL::PluginContext*, const D2RL::ConsoleCommandRegistration* registration) noexcept {
	console = registration->callback; return true;
}
const D2RL::PluginApi api{.apiSize = D2RL::PluginApiSize, .registerConsoleCommand = RegisterCommand, .queryService = Query};
const D2RL::PluginContext context{.contextSize = sizeof(D2RL::PluginContext), .api = &api};

void Event(D2RL::Lifecycle::GameplayEventKind kind, int32_t level = 0) {
	const D2RL::Lifecycle::GameplayEvent event{.structSize = D2RL::Lifecycle::GameplayEventSize, .kind = kind,
		.playerId = 42, .sessionGeneration = 1, .currentValue = level};
	for (const auto& listener : listeners) if (listener.kind == kind) listener.callback(&context, &event, nullptr);
}
void Command(const char* text) {
	D2RL::ConsoleCommandContext command{}; command.plugin = &context; command.args = text;
	command.argsLength = static_cast<uint32_t>(std::strlen(text));
	Check(console(nullptr, &command, nullptr) == D2RL::ConsoleCommandResult::Handled, "beacon command accepted");
}
std::string Format(const char* format, const char* name) {
	char text[256]{};
	std::snprintf(text, sizeof text, format, name);
	return text;
}
}

namespace D2RAccess::InputActions {
D2RL::Input::Result Register(const D2RL::InputService* input, const D2RL::PluginContext* plugin, const D2RL::Input::ActionRegistration* action, D2RL::Input::ActionHandle* handle) { return input->registerAction(plugin, action, handle); }
D2RL::Input::Result Unregister(const D2RL::InputService* input, const D2RL::PluginContext* plugin, D2RL::Input::ActionHandle handle) { return input->unregisterAction(plugin, handle); }
}
namespace D2RAccess::RadarUi { bool InPlay() { return playing; } }
namespace D2RAccess::BeaconAudio {
bool Start(const D2RL::PluginContext*, double, double, double) { return true; }
void Stop() {}
bool Available() { return true; }
void Play(Sound, Placement) { ++plays; }
void Silence(const char*) { ++silences; }
}
bool backWithA = false;
namespace D2RAccess::InputDirection {
bool TakeBackWithLb() { return false; }
bool TakeBackWith(FaceButton button) {
	const bool pressed = button == FaceButton::A && backWithA;
	if (pressed) backWithA = false;
	return pressed;
}
StickPush TakeBackWithRightStick() { return StickPush::None; }
const char* PushName(StickPush) { return ""; }
}
namespace D2RAccess::KeyboardService {
const LevelRoute::Memory* RememberedMap(const Radar::World& world) {
	if (!remembering) return nullptr;
	if (!remembered.Revision()) (void)remembered.Begin(world.session, world.level, levelRooms);
	(void)remembered.Learn(world);
	return &remembered;
}
}
namespace D2RAccess::MapSurveyService { bool TownNpcsEverywhere() { return false; } }
namespace D2RAccess::TutorialService { void Routed(const EntityRadar::Entity&) {} void Arrived(const EntityRadar::Entity&) {} }
namespace D2RAccess::PadFilter { void Claim(const D2RL::PluginContext*, bool) {} }
namespace D2RAccess::RadarConfig {
Result Read(const D2RL::PluginContext*) { return {}; }
Navigation ReadNavigation(const D2RL::PluginContext*) { return {.fullAssistance = true}; }
BeaconSettings ReadBeacon(const D2RL::PluginContext*) { return {}; }
}
namespace D2RAccess::NativeAutomap {
std::optional<std::vector<NativeRooms::Room>> RevealedRooms(const std::vector<NativeRooms::Room>&) { return chartedRooms; }
}
namespace D2RAccess::TerrainService {
std::vector<NativeRooms::Room> VisitedRooms(int, const std::vector<NativeRooms::Room>&) { return visitedRooms; }
std::vector<NativeRooms::Room> ExploredRooms(int level, const std::vector<NativeRooms::Room>& rooms, Radar::Position player) {
	const auto charted = NativeAutomap::RevealedRooms(rooms);
	return NavigationPolicy::Explored(VisitedRooms(level, rooms), charted ? &*charted : nullptr, rooms, player);
}
}
namespace D2RAccess::NativeWorld {
bool Read(uint32_t, uint64_t, int, Radar::World& world, Diagnostics*) {
	if (!worldReadable) return false;
	world.player = playerAt;
	world.walkingMask = Radar::Collision::Wall;
	world.rooms = {{0, 0, 100, 50, std::vector<uint16_t>(100 * 50, 0)}};
	for (int y = blocked.minY; y <= blocked.maxY; ++y)
		for (int x = blocked.minX; x <= blocked.maxX; ++x) world.rooms[0].cells[static_cast<size_t>(y) * 100 + x] = Radar::Collision::Wall;
	return true;
}
uintptr_t PlayerRoom() noexcept { return 0; }
}
namespace D2RAccess::NativeRooms {
Bounds Subtiles(const Room& room) { return {room.tileX, room.tileY, room.tileX + room.tileWidth, room.tileY + room.tileHeight}; }
bool Contains(const Bounds& bounds, int x, int y) { return x >= bounds.minX && x < bounds.maxX && y >= bounds.minY && y < bounds.maxY; }
bool Read(uintptr_t, std::vector<Room>& rooms, int) {
	if (++roomReads == 1) return false;
	rooms = levelRooms;
	return true;
}
size_t Containing(const std::vector<Room>& rooms, Radar::Position subtile) {
	for (size_t i = 0; i < rooms.size(); ++i)
		if (Contains(Subtiles(rooms[i]), static_cast<int>(subtile.x), static_cast<int>(subtile.y))) return i;
	return None;
}
}
namespace D2RAccess::NativeLevelAreas {
bool Read(uintptr_t, std::vector<Area>& output) { output = actAreas; return !actAreas.empty(); }
}
namespace D2RAccess::NativeGroundItems {
bool Read(uint32_t, uint64_t, GroundItems::Snapshot&) { return false; }
bool ReadLevel(uint32_t, uint64_t, GroundItems::Snapshot&) { return false; }
}
namespace D2RAccess::NativeEntities {
bool Read(uint32_t, uint64_t, std::vector<EntityRadar::Entity>& output, bool, bool, bool, bool, bool) {
	output = nativeEntities;
	return entitiesReadable;
}
bool ReadLayout(uint32_t, bool, NativeLevelExits::Layout&) { return false; }
std::string LevelName(uint32_t) { return {}; }
}
namespace D2RAccess::Descriptions {
std::string FindArea(int) { return {}; }
void NoteLevel(int) {}
}
namespace D2RAccess::AudioDescription {
void NoteLevel(const D2RL::PluginContext*, int) {}
}
namespace D2RAccess::QuestService {
bool Eclipsed(int) { return false; }
}
namespace D2RAccess::ZoneTransitions {
std::vector<Radar::LevelExit> Find(const Radar::World&, const NativeLevelExits::Layout&, double, const std::vector<Radar::LevelExit>&) { return {}; }
bool Crosses(const EntityRadar::Entity& entity) { return entity.destinationLevel != 0; }
bool MoveToCrossing(EntityRadar::Entity&, const std::vector<Radar::LevelExit>&) { return false; }
}
namespace D2RAccess::EntityRadar { bool SameTarget(const Entity& a, const Entity& b) { return a.id == b.id; }
bool Recreated(const Entity&, const Entity&) { return false; }
std::string DistancePhrase(double, const Settings&, const Strings::Table&) { return {}; }
int SpokenCount(double units) { return static_cast<int>(units); } }
namespace D2RAccess::NativeLevelExits { uint64_t Identity(Radar::Position) { return 1; } }
namespace D2RAccess::RadarTrace { void Collision(const D2RL::PluginContext*, const Radar::World&, int, uint64_t) {} }
namespace D2RAccess::ScreenReader { void Speak(std::string_view text, bool) { speech.emplace_back(text); } }
namespace D2RAccess::SpeechPriority { void Say(Kind, std::string_view text, bool) { speech.emplace_back(text); } }

int main() {
	using Kind = D2RL::Lifecycle::GameplayEventKind;
	Check(BeaconService::Register(&context), "beacon service registers with lifecycle");
	BeaconService::Tick(&context);
	Check(silences == 0, "playing baseline does not cancel audio");

	playing = false;
	BeaconService::Tick(&context);
	Check(silences == 1, "an unlocked beacon cancels pending confirmation audio on the blocked edge");
	BeaconService::Tick(&context);
	Check(silences == 1, "blocked ticks do not repeat cancellation or logging");
	playing = true;
	BeaconService::Tick(&context);
	Check(silences == 1, "returning to play rearms without cancelling");

	Event(Kind::LocalPlayerReady);
	BeaconService::Tick(&context); // consume lifecycle revision before offering a target
	const int lifecycleSilences = silences;
	EntityRadar::Entity exit{.id = 7, .kind = EntityRadar::Kind::Exit, .position = {10, 10}, .name = "exit"};
	BeaconService::Offer(exit, 0, GetTickCount64());
	Command("lock");
	BeaconService::Tick(&context);
	Check(plays == 1, "locking plays its confirmation and arms guidance");
	playing = false;
	BeaconService::Tick(&context);
	Check(silences == lifecycleSilences + 1, "pause cancels a locked beacon before its guidance cadence");
	playing = true;
	BeaconService::Tick(&context);
	Command("status");
	BeaconService::Tick(&context);
	Check(!speech.empty() && speech.back().find("exit") != std::string::npos,
		"resume retains the lock and status still names its target");
	Command("clear");
	BeaconService::Tick(&context);
	worldReadable = true;
	EntityRadar::Entity farExit{.id = 8, .kind = EntityRadar::Kind::Exit, .position = {120, 100}, .name = "far exit"};
	BeaconService::Offer(farExit, 0, GetTickCount64());
	int before = plays;
	Command("lock");
	BeaconService::Tick(&context);
	Check(plays == before + 1, "full assistance locks while the first room-graph read fails");
	Check(roomReads == 1, "fixture: the lock's first update made the failing read");
	Sleep(160); // the service's 150 ms target refresh cadence
	BeaconService::Tick(&context);
	Check(roomReads == 2, "a failed room-graph read is retried by the next use in the same level instance");
	Sleep(160);
	BeaconService::Tick(&context);
	Check(roomReads == 2, "a successfully built room graph is cached");

	// Walled off as far as the level has been seen: no ping points through the wall.
	Command("clear");
	BeaconService::Tick(&context);
	remembering = true;
	playerAt = {10, 10};
	blocked = {60, 0, 62, 49};
	BeaconService::Offer(EntityRadar::Entity{.id = 10, .kind = EntityRadar::Kind::Exit, .position = {80, 10}, .name = "walled exit"},
		0, GetTickCount64());
	Command("lock");
	BeaconService::Tick(&context);
	const int locked = plays;
	for (int i = 0; i < 8; ++i) { Sleep(160); BeaconService::Tick(&context); }
	Command("status");
	BeaconService::Tick(&context);
	Check(plays == locked && speech.back().find("walled exit") != std::string::npos,
		"full assistance keeps the lock and plays no ping while no walkable way is known");
	blocked = {60, 0, 62, 39}; // a way round below the wall
	for (int i = 0; i < 8; ++i) { Sleep(160); BeaconService::Tick(&context); }
	Check(plays > locked, "the ping resumes once a way round is seen");
	Command("route");
	BeaconService::Tick(&context);
	Check(speech.back().starts_with("Route to walled exit") && speech.back().find("; then ") != std::string::npos,
		"the route to the followed target is said as legs, round the wall");
	Command("clear");
	BeaconService::Tick(&context);
	blocked = {};
	remembering = false;

	const auto& strings = Strings::Current();
	Command("exploration");
	BeaconService::Tick(&context);
	Check(speech.back() == strings.navigationExploration, "the exploration command releases the lock and names the mode");
	playerAt = {10, 10};
	visitedRooms = {levelRooms[0]};
	const Box border{50, 0, 50, 49}; // a wall all along the border between the two rooms
	blocked = border;
	EntityRadar::Entity gate{.id = 9, .kind = EntityRadar::Kind::Exit, .position = {70, 10}, .name = "gate"};
	BeaconService::Offer(gate, 0, GetTickCount64());
	before = plays;
	Command("lock");
	BeaconService::Tick(&context);
	Check(plays == before && speech.back() == Format(strings.beaconKnownRouteOnly, "gate"),
		"exploration refuses a target no known way leads to");
	Command("route");
	BeaconService::Tick(&context);
	Check(speech.back() == Format(strings.beaconKnownRouteOnly, "gate"), "and has no route to describe there either");
	blocked = {};
	visitedRooms = {};
	Command("lock");
	BeaconService::Tick(&context);
	Check(plays == before + 1, "what the scanner lists is led to, in a room never entered (the user, 2026-10-14)");

	// Guidance following the scanner (the user, 2026-11-04).
	const auto following = [](const char* name) {
		Command("status");
		BeaconService::Tick(&context);
		return speech.back().find(Format(Strings::Current().beaconFollowing, name)) != std::string::npos;
	};
	EntityRadar::Entity well{.id = 30, .kind = EntityRadar::Kind::Exit, .position = {20, 10}, .name = "well"};
	EntityRadar::Entity cart{.id = 31, .kind = EntityRadar::Kind::Exit, .position = {30, 10}, .name = "cart"};
	BeaconService::Offer(well, 0, GetTickCount64());
	BeaconService::Tick(&context);
	Check(following("gate"), "off, naming something else moves nothing");
	backWithA = true;
	BeaconService::Tick(&context);
	Check(BeaconService::FollowsScan() && speech.back() == strings.beaconFollowScanOn, "BACK+A turns it on and says so");
	Check(following("gate"), "what was named before stays a plain offer");
	auto said = speech.size();
	BeaconService::Offer(cart, 0, GetTickCount64());
	BeaconService::Tick(&context);
	Check(speech.size() == said, "the lock adds no words to the scanner's");
	Check(following("cart"), "what is named next is followed, in place of the old lock");
	BeaconService::Offer(cart, 0, GetTickCount64());
	BeaconService::Tick(&context);
	Check(following("cart"), "the same thing named again stays followed");
	BeaconService::Offer(well, 0, GetTickCount64());
	BeaconService::Offer(cart, 0, GetTickCount64());
	BeaconService::Offer(well, 0, GetTickCount64());
	BeaconService::Tick(&context);
	Check(following("well"), "the last of quick names is the one followed");
	blocked = border;
	visitedRooms = {levelRooms[0]};
	said = speech.size();
	BeaconService::Offer(gate, 0, GetTickCount64());
	BeaconService::Tick(&context);
	Check(speech.size() == said, "a refused target says nothing over the scanner");
	Command("status");
	BeaconService::Tick(&context);
	Check(speech.back().find(strings.beaconNothing) != std::string::npos, "and what was followed goes: it was moved on from");
	blocked = {};
	visitedRooms = {};
	backWithA = true;
	BeaconService::Tick(&context);
	Check(!BeaconService::FollowsScan() && speech.back() == strings.beaconFollowScanOff, "BACK+A turns it off");
	BeaconService::Offer(gate, 0, GetTickCount64());
	Command("lock");
	BeaconService::Tick(&context);

	worldReadable = false;
	const int silenced = silences;
	Sleep(160);
	BeaconService::Tick(&context);
	Command("status");
	BeaconService::Tick(&context);
	Check(silences == silenced && speech.back().find(strings.navigationExploration) == 0
		&& speech.back().find("gate") != std::string::npos, "an unreadable world keeps the exploration lock");
	worldReadable = true;
	visitedRooms = {levelRooms[0]};
	blocked = border;
	// Past the route's own recompute interval (Settings::routeIntervalMs, longer for a far target).
	Sleep(700);
	BeaconService::Tick(&context);
	Check(silences == silenced, "a target briefly cut off keeps the lock in silence");
	Sleep(static_cast<DWORD>(Beacon::Settings{}.routeLossMs) + 160);
	BeaconService::Tick(&context);
	Check(silences == silenced + 1 && speech.back() == Format(strings.beaconKnownRouteEnded, "gate"),
		"a target cut off for the whole grace ends the known route");
	blocked = {};
	chartedRooms = std::vector<NativeRooms::Room>{levelRooms[1]};
	BeaconService::Offer(gate, 0, GetTickCount64());
	before = plays;
	Command("lock");
	BeaconService::Tick(&context);
	Check(plays == before + 1, "with the automap readable the gate is led to again once a way is seen");
	EntityRadar::Entity lever{901, EntityRadar::Kind::Object, {70, 10}, "lever"};
	BeaconService::Offer(lever, 0, GetTickCount64());
	before = plays;
	Command("lock");
	BeaconService::Tick(&context);
	Check(plays == before + 1 && speech.back().find("lever") != std::string::npos,
		"one press on a newly scanned target moves the beacon there");
	Command("lock");
	BeaconService::Tick(&context);
	Check(speech.back() == strings.beaconCleared, "a second press on the same target releases it");
	Command("clear");
	BeaconService::Tick(&context);
	chartedRooms.reset();

	blocked = {28, 8, 32, 12}; // a 5x5 object's own collision around its centre
	EntityRadar::Entity statue{900, EntityRadar::Kind::Object, {30, 10}, "statue"};
	statue.footprint = {5, 5};
	BeaconService::Offer(statue, 0, GetTickCount64());
	before = plays;
	Command("lock");
	BeaconService::Tick(&context);
	Check(plays == before + 1, "a large object is reached from beside its footprint");
	Command("clear");
	BeaconService::Tick(&context);

	blocked = {70, 20, 79, 29}; // the unexplored room's centre is walled in
	visitedRooms = {levelRooms[0]};
	EntityRadar::Entity unexplored{2, EntityRadar::Kind::Room, {74.5, 24.5}, "unexplored area 2"};
	unexplored.category = EntityRadar::Category::UnexploredRoom;
	unexplored.placeId = levelRooms[1].id;
	BeaconService::Offer(unexplored, 0, GetTickCount64());
	before = plays;
	Command("lock");
	BeaconService::Tick(&context);
	Check(plays == before + 1, "exploration may lead into an unexplored room beside known ground");
	playerAt = {55, 10};
	Sleep(160);
	BeaconService::Tick(&context);
	Check(speech.back() == Format(strings.beaconArrived, "unexplored area 2"),
		"stepping into the unexplored room arrives, wherever its centre lies");
	playerAt = {10, 10};
	remembering = true;
	BeaconService::Offer(unexplored, 0, GetTickCount64());
	Command("route");
	BeaconService::Tick(&context);
	Check(speech.back().starts_with("Route to unexplored area 2"), "fixture: a route into the unexplored room");
	playerAt = {90, 45}; // inside it, far from the way's end
	Sleep(300);
	BeaconService::Tick(&context);
	Check(speech.back() == Format(strings.beaconArrived, "unexplored area 2"),
		"the route's room is reached anywhere in it, as the beacon's (a tester, 2026-10-20)");
	remembering = false;
	playerAt = {10, 10};
	blocked = {};

	EntityRadar::Entity ally{60, EntityRadar::Kind::Player, {70, 10}, "Amiga"};
	ally.category = EntityRadar::Category::Player;
	BeaconService::Offer(ally, 0, GetTickCount64());
	before = plays;
	Command("lock");
	BeaconService::Tick(&context);
	Check(plays == before + 1 && speech.back().find("Amiga") != std::string::npos,
		"exploration follows another player into a room never entered");
	Sleep(static_cast<DWORD>(Beacon::Settings{}.routeLossMs) + 160);
	BeaconService::Tick(&context);
	Command("status");
	BeaconService::Tick(&context);
	Check(speech.back().find("Amiga") != std::string::npos, "the known-route limit never ends following a player");
	Command("clear");
	BeaconService::Tick(&context);
	Command("sounds-off");
	BeaconService::Tick(&context);
	Check(speech.back() == strings.beaconSoundsOff && !BeaconService::Sounds(), "the sounds command names its switch");
	BeaconService::Offer(ally, 0, GetTickCount64());
	before = plays;
	Command("lock");
	BeaconService::Tick(&context);
	Check(plays == before && speech.back().find("Amiga") != std::string::npos, "with its sounds off the beacon locks in speech alone");
	Command("clear");
	BeaconService::Tick(&context);
	Check(plays == before && speech.back() == strings.beaconCleared, "and releases in speech alone");
	Command("sounds-on");
	BeaconService::Tick(&context);
	Check(speech.back() == strings.beaconSoundsOn && BeaconService::Sounds(), "the beacon's sounds can be turned back on");
	Command("full");
	BeaconService::Tick(&context);
	Check(speech.back() == strings.navigationFullAssistance, "the full command names full assistance");

	// Monastery Gate, 2026-09-28: the way to the Outer Cloister runs along the border with Tamoe Highland.
	actAreas = {{26, 3000, 1000, 64, 18}, {7, 3000, 1018, 80, 80}, {8, 1000, 1000, 10, 10}};
	const auto status = [] { Command("status"); BeaconService::Tick(&context); return speech.back(); };
	Event(Kind::LevelChanged, 26);
	BeaconService::Tick(&context);
	BeaconService::Offer(EntityRadar::Entity{900, EntityRadar::Kind::Exit, {70, 10}, "cloister", 900}, 26, GetTickCount64());
	Command("lock");
	BeaconService::Tick(&context);
	Event(Kind::LevelChanged, 7);
	BeaconService::Tick(&context);
	Check(status().find(strings.beaconNothing) != std::string::npos, "a step into the neighbouring area stops the guidance");
	before = plays;
	Event(Kind::LevelChanged, 26);
	BeaconService::Tick(&context);
	Check(plays == before + 1 && status().find("cloister") != std::string::npos,
		"walking back into the area resumes the lock the step across its border interrupted");
	Event(Kind::LevelChanged, 8);
	BeaconService::Tick(&context);
	Event(Kind::LevelChanged, 26);
	BeaconService::Tick(&context);
	Check(status().find(strings.beaconNothing) != std::string::npos, "a warp to an area far away ends the lock");
	BeaconService::Offer(EntityRadar::Entity{900, EntityRadar::Kind::Exit, {70, 10}, "cloister", 900}, 26, GetTickCount64());
	Command("lock");
	BeaconService::Tick(&context);
	Event(Kind::LevelChanged, 7);
	BeaconService::Tick(&context);
	Command("lock");
	BeaconService::Tick(&context);
	Check(speech.back() == strings.beaconCleared, "a press while the lock waits across the border releases it");
	Event(Kind::LevelChanged, 26);
	BeaconService::Tick(&context);
	Check(status().find(strings.beaconNothing) != std::string::npos, "a released lock does not come back");

	// Tamoe Highland, 2026-11-28: the Monastery Gate is only passed through; its exit leads to the gate.
	actAreas = {{26, 3000, 1000, 64, 18}, {27, 3000, 960, 56, 40}, {7, 2984, 1018, 80, 80}};
	EntityRadar::Entity gateWay{.id = 26, .kind = EntityRadar::Kind::Exit, .position = {12, 10}, .name = "Monastery Gate", .placeId = 901};
	gateWay.destinationLevel = 26;
	gateWay.category = EntityRadar::Category::Exit;
	EntityRadar::Entity cloister{.id = 27, .kind = EntityRadar::Kind::Exit, .position = {90, 40}, .name = "Outer Cloister", .placeId = 902};
	cloister.destinationLevel = 27;
	cloister.category = EntityRadar::Category::Exit;
	const auto leading = [&](const char* name) { const auto said = status(); return said.find(name) != std::string::npos; };
	Event(Kind::LevelChanged, 7);
	BeaconService::Tick(&context);
	playerAt = {10, 10};
	CrossingMemory::Note(1, 7, {{{12, 10}, 26}});
	entitiesReadable = true;
	nativeEntities = {gateWay};
	BeaconService::Offer(gateWay, 7, GetTickCount64());
	Command("lock");
	BeaconService::Tick(&context);
	BeaconService::Tick(&context);
	Check(leading("Monastery Gate"), "the crossing into a level only passed through is not arrived at");
	nativeEntities = {cloister};
	Event(Kind::LevelChanged, 26);
	BeaconService::Tick(&context);
	EntityRadar::Entity offeredWay;
	Check(leading("Outer Cloister") && BeaconService::Offered(offeredWay, 26) && offeredWay.placeId == 902,
		"into the Gate the lock and the offer go on to its gate");
	nativeEntities = {gateWay};
	Event(Kind::LevelChanged, 7);
	BeaconService::Tick(&context);
	Check(leading("Monastery Gate"), "a step back onto Tamoe leads back across, not parked");
	nativeEntities = {cloister};
	Event(Kind::LevelChanged, 26);
	BeaconService::Tick(&context);
	Event(Kind::LevelChanged, 27);
	BeaconService::Tick(&context);
	Check(status().find(strings.beaconNothing) != std::string::npos, "through the gate the guidance ends");
	entitiesReadable = false;
	nativeEntities.clear();

	// Lut Gholein, 2026-10-20: before its gate was seen, the border to the Rocky Waste
	// was led to round the middle of the shared edge, here walled 20 subtiles deep
	// and more; the gate is a corridor at its far end.
	actAreas = {{40, 0, 0, 20, 10}, {41, 20, 0, 20, 10}};
	Event(Kind::LevelChanged, 40);
	BeaconService::Tick(&context);
	remembering = true;
	playerAt = {10, 10};
	blocked = {79, 0, 99, 45};
	EntityRadar::Entity waste{.id = 902, .kind = EntityRadar::Kind::Exit, .position = {99, 25}, .name = "Rocky Waste"};
	waste.destinationLevel = 41;
	BeaconService::Offer(waste, 40, GetTickCount64());
	Command("route");
	BeaconService::Tick(&context);
	Check(speech.back().starts_with("Route to Rocky Waste") && speech.back().find("; then ") != std::string::npos,
		"an unseen border crossing is led to anywhere along the shared edge, through the gap far from its middle");
	blocked = {};

	// A map landmark has a place id and no unit id, and is still offered and routed to.
	EntityRadar::Entity stairs{.kind = EntityRadar::Kind::Object, .position = {60, 10}, .name = "stairs up", .placeId = 7};
	stairs.mapLandmark = true;
	BeaconService::Offer(stairs, 40, GetTickCount64());
	EntityRadar::Entity offered;
	Check(BeaconService::Offered(offered, 40) && offered.placeId == 7, "an offer with a place id and no unit id is kept");
	Command("route");
	BeaconService::Tick(&context);
	Check(speech.back().starts_with("Route to stairs up"), "the route goes to the landmark, not to an earlier offer");
	BeaconService::Offer(EntityRadar::Entity{.kind = EntityRadar::Kind::Object, .name = "nothing"}, 40, GetTickCount64());
	Check(!BeaconService::Offered(offered, 40), "an offer that cannot be routed clears the old one");
	Command("route");
	BeaconService::Tick(&context);
	Check(speech.back() == strings.beaconNothing, "and no stale target is spoken");
	remembering = false;

	BeaconService::Unregister();
	Passed();
}
