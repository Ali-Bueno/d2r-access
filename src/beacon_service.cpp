#include "beacon_service.h"
#include "input_actions.h"
#include "async_log.h"
#include "beacon.h"
#include "death_place.h"
#include "beacon_audio.h"
#include "beacon_navigation.h"
#include "crossing_memory.h"
#include "input_direction.h"
#include "keyboard_service.h"
#include "level_areas.h"
#include "map_survey_service.h"
#include "audio_description.h"
#include "descriptions.h"
#include "native_entities.h"
#include "native_ground_items.h"
#include "native_level_areas.h"
#include "native_level_exits.h"
#include "native_rooms.h"
#include "native_world.h"
#include "navigation_grid.h"
#include "navigation_mode.h"
#include "navigation_policy.h"
#include "pad_filter.h"
#include "pass_through.h"
#include "quest_service.h"
#include "room_graph.h"
#include "radar_config.h"
#include "radar_trace.h"
#include "radar_ui.h"
#include "route_follow.h"
#include "route_legs.h"
#include "screen_reader.h"
#include "speech_priority.h"
#include "speech_strings.h"
#include "spoken_direction.h"
#include "terrain_service.h"
#include "tutorial_service.h"
#include "zone_transitions.h"

#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <limits>
#include <mutex>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace D2RAccess::BeaconService {
namespace {
using Kind = D2RL::Lifecycle::GameplayEventKind;
enum class Command { None, Toggle, Clear, Status, Exploration, FullAssistance, SoundsOn, SoundsOff, Route, FollowScan };
// The locked target is re-read on this cadence: fast enough to follow a
// walking monster, far cheaper than the 50 ms UI poll.
constexpr uint64_t UpdateMs = 150;
// What the scanner named last stays lockable on its level. A monster, a corpse or
// another player, which die, rot or walk off, only this long after it was named;
// anything else until the next scan (the user, 2026-10-21: Akara, named before the
// tutorial's next message, had to be scanned again).
constexpr uint64_t OfferWindowMs = 15000;
constexpr uint64_t LogIntervalMs = 1000;
// Policy: a target last read this recently counts as reached when it vanishes at arrival.
constexpr uint64_t VanishedOnArrivalMs = 2000;

struct Lifecycle { bool ready = false; uint32_t player = 0; uint64_t session = 0; int level = 0, revision = 0; };
std::mutex g_mutex;
Lifecycle g_state;
const D2RL::PluginContext* g_context = nullptr;
const D2RL::LifecycleService* g_lifecycle = nullptr;
const D2RL::InputService* g_input = nullptr;
std::vector<D2RL::Lifecycle::ListenerHandle> g_listeners;
std::vector<D2RL::Input::ActionHandle> g_actions;
std::atomic<Command> g_command{Command::None};
Beacon::Settings g_settings;
Beacon::Tracker g_tracker;
struct Target { EntityRadar::Entity entity; int level = 0; uint64_t offeredMs = 0, seenMs = 0, missingMs = 0; };
Target g_offer, g_target, g_parked;
// A lock or offer carried across the border of a level only passed through (PassThrough::Relay),
// waiting for the exit it goes on as to be read on the level come into.
struct Relay { int level = 0; uint32_t destination = 0; bool lock = false, offer = false; uint64_t since = 0; };
Relay g_relay;
// Policy: the level come into has its exits read within a few updates; past this the carried lock ends.
constexpr uint64_t RelayWaitMs = 3000;
std::atomic<bool> g_followScan{false};
uint64_t g_offers = 0, g_followedOffers = 0; // how many were made, and looked at by FollowScanned
Lifecycle g_seen;
bool g_supported = false, g_sounds = true;
int g_revision = 0;
uint64_t g_nextUpdate = 0, g_lastLog = 0;
bool g_wasPlaying = false;
// The level's logical rooms are fixed for as long as the level instance is,
// so the graph is built once per instance rather than on a timer. A new
// session or a new level id is a new instance.
RoomGraph::Graph g_graph;
int g_graphLevel = 0;
uint64_t g_graphSession = 0;
// The locked target's way over the remembered map, kept between updates.
BeaconNavigation::RememberedWay g_way;
// How guidance leads, for the log line written when it changes.
enum class Lead { Direct, Rooms, Map, Guess, None };
std::optional<Lead> g_lead;
// The route described last, followed on foot while its level lasts.
constexpr uint64_t FollowMs = 250;
// Policy: how often a followed target that walks (a player, an NPC, a monster) is read again.
constexpr uint64_t MovedCheckMs = 1000;
// Policy: its way is planned again once it stands this far from where the way was
// planned to: past the arrival margin (3 units) and a stride.
constexpr double MovedUnits = 5;
// Diagnostics: a described route logs the collision this far around the player (a 49-cell square).
constexpr int RouteCollisionRadius = 24;
// `entity` where the way was planned to; `ofLock`: the route leads to the locked
// target, and ends when the lock does.
struct Followed { EntityRadar::Entity entity; int level = 0; uint64_t session = 0, nextMs = 0, movedMs = 0; bool ofLock = false; };
Followed g_followed;
RouteFollow::Follower g_follower;
std::atomic<bool> g_routePrompts{true};
std::atomic<bool> g_routeTotal{true}, g_routeLegs{true}, g_routeLongLegs{true};

// The room graph for the level being played, or nothing when the level's
// rooms cannot be read. Never a stale level's graph.
const RoomGraph::Graph* Rooms(const Lifecycle& state) {
	if (g_graphLevel != state.level || g_graphSession != state.session || g_graph.Empty()) {
		std::vector<NativeRooms::Room> rooms;
		g_graph = NativeRooms::Read(NativeWorld::PlayerRoom(), rooms, state.level) ? RoomGraph::Build(rooms) : RoomGraph::Graph{};
		g_graphLevel = state.level;
		g_graphSession = state.session;
	}
	return g_graph.Empty() ? nullptr : &g_graph;
}
// Nothing when the world or its rooms cannot be read right now: a failed read
// is not a lost route, so a locked beacon waits instead of releasing.
// A large object is reached from beside its native footprint, not at its centre.
double HalfFootprint(const EntityRadar::Entity& entity) {
	const auto side = std::max(entity.footprint.width, entity.footprint.height);
	return side > 1 ? (side - 1) / 2.0 : 0;
}
// Following another player leads through rooms this player has not explored, as full
// assistance does: the user asked for it on 2026-09-26. So does a town NPC or quest boss listed unseen.
bool Unrestricted(const EntityRadar::Entity& entity) {
	return NavigationMode::FullAssistance() || entity.category == EntityRadar::Category::Player
		|| (MapSurveyService::TownNpcsEverywhere() && entity.kind == EntityRadar::Kind::Npc && entity.placeId) || entity.questBoss;
}
Beacon::Settings SettingsFor(const EntityRadar::Entity& entity) {
	Beacon::Settings settings = g_settings;
	settings.arrivalDistance += HalfFootprint(entity);
	settings.requireKnownRoute = !Unrestricted(entity);
	return settings;
}
// The cells round a target a way over the map may end in, for the beacon's guidance
// and the route it describes alike: within the arrival distance, and never closer
// than a step beside the footprint. A stair set in a wall has no cell the body fits
// within one of it (the user's log, 2026-10-20). docs/beacon.md
int ArrivalMargin(const EntityRadar::Entity& entity) {
	return std::max(1 + static_cast<int>(std::ceil(HalfFootprint(entity))),
		static_cast<int>(std::ceil(SettingsFor(entity).arrivalDistance)));
}
// The crossing from area `level` into `neighbour`, when they share an edge.
std::optional<LevelAreas::Crossing> SharedEdge(const std::vector<NativeLevelAreas::Area>& areas, int level, int neighbour) {
	for (const auto& crossing : LevelAreas::Neighbours(areas, static_cast<uint32_t>(level)))
		if (crossing.level == static_cast<uint32_t>(neighbour)) return crossing;
	return std::nullopt;
}
std::optional<LevelAreas::Crossing> SharedEdge(int level, int neighbour) {
	std::vector<NativeLevelAreas::Area> areas;
	if (!NativeLevelAreas::Read(NativeWorld::PlayerRoom(), areas)) return std::nullopt;
	return SharedEdge(areas, level, neighbour);
}
// Whether `to` is an area the player walks into from `from` across their shared edge.
bool AcrossBorder(int from, int to) { return SharedEdge(to, from).has_value(); }
// Where an area border is walked across: at a crossing seen, or, before one is,
// anywhere along the edge both areas share (`edge`, this area's last cells).
struct Border {
	enum class Kind { None, Crossing, Unknown } kind = Kind::None;
	LevelRoute::Area edge;
};
// When `entity` is a way into a level only passed through, the gates such ways lead to, `areas`
// read for them (docs/level-exits.md#pass-through-levels); nothing for any other exit.
std::vector<Radar::LevelExit> Gates(const Lifecycle& state, const EntityRadar::Entity& entity, Radar::Position player,
	std::vector<NativeLevelAreas::Area>& areas) {
	if (!ZoneTransitions::Crosses(entity) || !PassThrough::Onward(entity.destinationLevel)
		|| !NativeLevelAreas::Read(NativeWorld::PlayerRoom(), areas)) return {};
	return PassThrough::Toward(state.session, state.level, areas, player);
}
std::optional<Radar::Position> GateBeyond(const EntityRadar::Entity& entity, const std::vector<Radar::LevelExit>& gates) {
	for (const auto& gate : gates)
		if (gate.level == entity.destinationLevel) return gate.position;
	return std::nullopt;
}
// An area border is walked across where both levels' floor meets, rarely at the
// middle of the shared edge that names it: the crossing loaded now, else one seen
// this game (CrossingMemory); into a pass-through, the one on the way to its gate.
// docs/beacon.md#area-borders
Border ToCrossing(const Lifecycle& state, const Radar::World& world, EntityRadar::Entity& entity) {
	if (!ZoneTransitions::Crosses(entity)) return {};
	std::vector<NativeLevelAreas::Area> areas;
	const auto toward = Gates(state, entity, world.player, areas);
	const auto gate = GateBeyond(entity, toward);
	if (NativeLevelExits::Layout layout; NativeEntities::ReadLayout(state.player, true, layout)) {
		const auto crossings = ZoneTransitions::Find(world, layout, Navigation::MaxRadius, toward);
		CrossingMemory::Note(state.session, state.level, crossings);
		if (ZoneTransitions::MoveToCrossing(entity, crossings)) return {Border::Kind::Crossing};
	}
	if (const auto known = CrossingMemory::Find(state.session, state.level, entity.destinationLevel, world.player, gate)) {
		entity.position = *known;
		return {Border::Kind::Crossing};
	}
	// A warp unit is where it is; only an edge between two areas is walked across anywhere along it.
	if (entity.unit != EntityRadar::Entity::NoUnit) return {};
	const auto edge = gate ? SharedEdge(areas, state.level, static_cast<int>(entity.destinationLevel))
		: SharedEdge(state.level, static_cast<int>(entity.destinationLevel));
	if (!edge) return {};
	if (gate) entity.position = PassThrough::OnEdge(edge->first, edge->last, *gate);
	// The middle of the edge can fall just inside the other area: the nearest cell of this one stands for it.
	const auto* graph = Rooms(state);
	if (graph && NativeRooms::Containing(graph->rooms, entity.position) == NativeRooms::None) {
		double best = std::numeric_limits<double>::infinity();
		const auto from = entity.position;
		for (const auto& room : graph->rooms) {
			const auto bounds = NativeRooms::Subtiles(room);
			const Radar::Position inside{std::clamp(from.x, static_cast<double>(bounds.minX), bounds.maxX - 1.0),
				std::clamp(from.y, static_cast<double>(bounds.minY), bounds.maxY - 1.0)};
			if (const double distance = std::hypot(inside.x - from.x, inside.y - from.y); distance < best) {
				best = distance;
				entity.position = inside;
			}
		}
	}
	const auto cell = [](double coordinate) { return static_cast<int>(std::lround(coordinate)); };
	return {Border::Kind::Unknown, {cell(std::min(edge->first.x, edge->last.x)), cell(std::min(edge->first.y, edge->last.y)),
		cell(std::max(edge->first.x, edge->last.x)), cell(std::max(edge->first.y, edge->last.y))}};
}
// The rooms a way to `entity` may cross in exploration: the explored ones, and
// the target's own room. Nothing when the player stands in no room of the level.
// What the scanner lists has been found, so a way to it can be planned even
// where its room was never stood in (the user, 2026-10-14): an unexplored room
// at the edge of the known map, an exit seen from the doorway, a border crossed
// where a known one is. docs/beacon.md#exploration-mode
std::optional<std::vector<NativeRooms::Room>> ExploredFor(const Lifecycle& state, const RoomGraph::Graph& graph,
	Radar::Position player, const EntityRadar::Entity& entity) {
	if (NativeRooms::Containing(graph.rooms, player) == NativeRooms::None) return std::nullopt;
	auto explored = TerrainService::ExploredRooms(state.level, graph.rooms, player);
	if (!NavigationPolicy::Contains(explored, entity.position))
		if (const size_t room = NativeRooms::Containing(graph.rooms, entity.position); room != NativeRooms::None)
			explored.push_back(graph.rooms[room]);
	return explored;
}
// Where a way to `entity` may end other than round it: a room's own rectangle,
// reached at the first step inside since its centre may be in a wall, or the
// stretch of a border whose crossing is not known yet.
std::optional<LevelRoute::Area> GoalArea(const Lifecycle& state, const EntityRadar::Entity& entity, const Border& border) {
	if (border.kind == Border::Kind::Unknown) {
		// Policy: anywhere a crossing on the shared edge would be reached from. The
		// gap through the palisade, trees or cliffs lining it is seldom at its middle:
		// Lut Gholein's gate is 40 subtiles off, past a box round the middle that held
		// no floor (the user's log, 2026-10-20). Once the crossing loads (the game keeps
		// two rooms round the player) the target moves to it.
		const int margin = ArrivalMargin(entity);
		return LevelRoute::Area{border.edge.minX - margin, border.edge.minY - margin,
			border.edge.maxX + margin, border.edge.maxY + margin, false};
	}
	const auto* graph = entity.kind == EntityRadar::Kind::Room ? Rooms(state) : nullptr;
	if (!graph) return std::nullopt;
	const auto room = std::find_if(graph->rooms.begin(), graph->rooms.end(), [&](const auto& known) { return known.id == entity.placeId; });
	if (room == graph->rooms.end()) return std::nullopt;
	return LevelRoute::Area::Of(*room);
}
std::optional<BeaconNavigation::Guidance> Guidance(const Lifecycle& state, EntityRadar::Entity entity, uint64_t now,
	BeaconNavigation::RememberedWay& way) {
	// The loaded floor reaches a target from beside it; a way over the map may end
	// anywhere the beacon arrives (ArrivalMargin), on the target's side of any wall.
	const int margin = 1 + static_cast<int>(std::ceil(HalfFootprint(entity)));
	Radar::World world;
	if (!NativeWorld::Read(state.player, state.session, state.level, world)) return std::nullopt;
	const auto border = ToCrossing(state, world, entity);
	const Radar::Position target = entity.position;
	const auto* graph = Rooms(state);
	// The walks' own map, learnt from the whole world before exploration masks it.
	const BeaconNavigation::Recall recall{KeyboardService::RememberedMap(world), &way, now, GoalArea(state, entity, border),
		ArrivalMargin(entity)};
	if (Unrestricted(entity)) return BeaconNavigation::Prepare(std::move(world), target, graph, nullptr, margin, nullptr, recall);
	if (!graph) return std::nullopt;
	auto explored = ExploredFor(state, *graph, world.player, entity);
	if (!explored) return std::nullopt;
	return BeaconNavigation::Prepare(std::move(world), target, graph, &*explored, margin, nullptr, recall);
}
void LogLead(const D2RL::PluginContext* context, const BeaconNavigation::Guidance& guidance) {
	const Lead lead = !guidance.remembered ? (guidance.hasWaypoint ? Lead::Rooms : Lead::Direct)
		: !guidance.hasWaypoint ? Lead::None : guidance.guess ? Lead::Guess : Lead::Map;
	if (g_lead == lead) return;
	g_lead = lead;
	constexpr const char* Names[] = {"direct", "room-graph", "remembered-map", "remembered-map-guess", "no-way"};
	const auto to = guidance.hasWaypoint ? guidance.waypoint : guidance.target;
	AsyncLog::InfoF(context, "[beacon] lead=%s way_cells=%zu to=%.0f,%.0f name=%s", Names[static_cast<int>(lead)],
		guidance.wayCells, to.x, to.y, g_target.entity.name.c_str());
}
// A room is reached by stepping into it, anywhere: its centre may lie inside a
// wall, and what is in it is in sight from its doorway (the user, 2026-10-14).
bool InRoom(const Lifecycle& state, const EntityRadar::Entity& entity, Radar::Position player) {
	if (entity.kind != EntityRadar::Kind::Room) return false;
	const auto* graph = Rooms(state);
	const size_t room = graph ? NativeRooms::Containing(graph->rooms, player) : NativeRooms::None;
	return room != NativeRooms::None && graph->rooms[room].id == entity.placeId;
}
bool InTargetRoom(const Lifecycle& state, Radar::Position player) { return InRoom(state, g_target.entity, player); }
bool Playing() {
	return RadarUi::InPlay();
}
// Screen placement of a world direction, the ground-item loops' convention:
// native projection 0x334DB0 turns the world diagonals into the screen axes.
BeaconAudio::Placement Place(Beacon::Position heading) {
	constexpr double Diagonal = std::numbers::sqrt2 / 2;
	return {(heading.x - heading.y) * Diagonal, -(heading.x + heading.y) * Diagonal};
}
void __cdecl OnGameplay(const D2RL::PluginContext*, const D2RL::Lifecycle::GameplayEvent* event, void*) noexcept {
	if (!D2RL::Lifecycle::HasGameplayEventField(event, D2RL::Lifecycle::GameplayEventRequiredSize)) return;
	std::lock_guard lock(g_mutex);
	g_state.session = event->sessionGeneration;
	if (event->kind == Kind::GameJoined || event->kind == Kind::GameLeft) { g_state.ready = false; g_state.level = 0; }
	else if (event->kind == Kind::LocalPlayerReady) { g_state.ready = true; g_state.player = event->playerId; g_state.level = 0; }
	else if (event->kind == Kind::ActChanged) g_state.level = 0;
	else if (event->kind == Kind::LevelChanged) g_state.level = event->currentValue;
	++g_state.revision;
}
// The beacon's sounds have a switch of their own. With it off the beacon still
// locks, follows and arrives, in speech alone.
void Cue(BeaconAudio::Sound sound, BeaconAudio::Placement placement = {}) {
	if (g_sounds) BeaconAudio::Play(sound, placement);
}
void Release(const char* reason) {
	if (g_tracker.Locked()) AsyncLog::InfoF(g_context, "[beacon] released reason=%s id=%u name=%s", reason, g_target.entity.id, g_target.entity.name.c_str());
	g_tracker.Clear();
	g_target = {};
	g_relay.lock = false;
	g_way.Clear();
	if (g_follower.Active() && g_followed.ofLock) g_follower.Stop();
	g_lead.reset();
	BeaconAudio::Silence(reason);
}
// A unit has an id; a fixed place or map landmark has only its placeId.
bool Identified(const EntityRadar::Entity& entity) { return entity.id || entity.placeId; }
bool Parked() { return Identified(g_parked.entity); }
// A lifecycle change ends the lock, except a step into a neighbouring area: a
// route along a border may cross it, so the lock waits there for the way back.
// Across the border of a level only passed through, a lock or offer goes on as the next exit of
// the way to its gate, and guidance carries on (docs/level-exits.md#pass-through-levels).
void OnLifecycle(const Lifecycle& state, uint64_t now) {
	const Lifecycle before = std::exchange(g_seen, state);
	const Target offered = std::exchange(g_offer, {});
	g_relay = {};
	const bool walked = before.ready && state.ready && before.session == state.session
		&& before.level && state.level && before.level != state.level;
	const auto relay = [&](const Target& target) {
		if (!walked || target.level != before.level || !Identified(target.entity)) return 0u;
		const uint32_t from = static_cast<uint32_t>(before.level), to = static_cast<uint32_t>(state.level);
		const uint32_t destination = target.entity.destinationLevel;
		// Whether the step was across a border matters only on the way back in.
		const bool back = PassThrough::Onward(from) == destination && to != destination;
		return PassThrough::Relay(from, to, destination, back && AcrossBorder(before.level, state.level));
	};
	if (const uint32_t onward = relay(offered)) g_relay = {state.level, onward, false, true, now};
	if (const uint32_t onward = g_tracker.Locked() ? relay(g_target) : 0u) {
		g_relay = {state.level, onward, true, g_relay.offer, now};
		g_parked = {};
		g_target.level = state.level;
		g_way.Clear();
		g_lead.reset();
		AsyncLog::InfoF(g_context, "[beacon] carried from=%d to=%d on_to=%u name=%s", before.level, state.level, onward,
			g_target.entity.name.c_str());
		return;
	}
	if (walked && Parked() && g_parked.level == state.level) {
		g_target = std::exchange(g_parked, {});
		g_target.seenMs = now;
		g_tracker.Lock(now);
		g_nextUpdate = now;
		Cue(BeaconAudio::Sound::Locked);
		AsyncLog::InfoF(g_context, "[beacon] resumed id=%u level=%d name=%s", g_target.entity.id, g_target.level, g_target.entity.name.c_str());
		return;
	}
	g_parked = {};
	const bool parks = walked && g_tracker.Locked() && g_target.level == before.level
		&& g_target.entity.destinationLevel != static_cast<uint32_t>(state.level) && AcrossBorder(before.level, state.level);
	if (parks) g_parked = g_target;
	Release(parks ? "left-area" : "lifecycle");
}
auto Console(D2R::Game::Client*, const D2RL::ConsoleCommandContext* command, void*) noexcept -> D2RL::ConsoleCommandResult {
	if (!command) return D2RL::ConsoleCommandResult::Failed;
	const std::string_view arg(command->args ? command->args : "", command->args ? command->argsLength : 0);
	if (arg == "lock" || arg == "toggle") g_command = Command::Toggle;
	else if (arg == "clear" || arg == "off") g_command = Command::Clear;
	else if (arg == "status") g_command = Command::Status;
	else if (arg == "exploration") g_command = Command::Exploration;
	else if (arg == "full") g_command = Command::FullAssistance;
	else if (arg == "sounds-on") g_command = Command::SoundsOn;
	else if (arg == "sounds-off") g_command = Command::SoundsOff;
	else if (arg == "route") g_command = Command::Route;
	else return D2RL::ConsoleCommandResult::InvalidArguments;
	return D2RL::ConsoleCommandResult::Handled;
}
auto Action(const D2RL::PluginContext*, const D2RL::Input::ActionEvent* event, void* data) noexcept -> D2RL::Input::ActionResult {
	if (!D2RL::Input::HasActionEventField(event, D2RL::Input::ActionEventRequiredSize) || event->kind != D2RL::Input::ActionEventKind::Pressed)
		return D2RL::Input::ActionResult::Ignored;
	g_command = static_cast<Command>(reinterpret_cast<uintptr_t>(data));
	return D2RL::Input::ActionResult::Handled;
}
std::string Named(const char* format, const std::string& name) {
	char text[256]{};
	std::snprintf(text, sizeof text, format, name.c_str());
	return text;
}
void Announce(const char* format, const std::string& name) { ScreenReader::Speak(Named(format, name), true); }
// "Arrived at X", ahead of what the arrival puts under the cursor: the Cathedral's door (a tester, 2026-10-20).
void AnnounceArrival(const std::string& name) {
	SpeechPriority::Say(SpeechPriority::Kind::Arrivals, Named(Strings::Current().beaconArrived, name), true);
}
bool Lockable(const Target& offer, const Lifecycle& state, uint64_t now) {
	if (!Identified(offer.entity) || offer.level != state.level) return false;
	const auto kind = offer.entity.kind;
	const bool fleeting = kind == EntityRadar::Kind::Enemy || kind == EntityRadar::Kind::Corpse || kind == EntityRadar::Kind::Player;
	return !fleeting || now - offer.offeredMs <= OfferWindowMs;
}
bool SameOfferedTarget() {
	return EntityRadar::SameTarget(g_offer.entity, g_target.entity);
}
// Exploration follows only what a known way reaches. Silent: the caller knows who may speak.
bool Refused(const Lifecycle& state, uint64_t now) {
	if (!Unrestricted(g_offer.entity)) {
		// Its own way: a refused offer must not cost the locked target its plan.
		BeaconNavigation::RememberedWay probe;
		const auto guidance = Guidance(state, g_offer.entity, now, probe);
		const auto settings = SettingsFor(g_offer.entity);
		const bool known = guidance && guidance->available;
		const auto destination = !known ? g_offer.entity.position : guidance->hasWaypoint ? guidance->waypoint : guidance->target;
		if (!known || !Beacon::Reaches(guidance->world, Beacon::FindRoute(guidance->world, destination, settings),
			destination, settings)) {
			// What the guidance had: a refusal reads the same whether the way was
			// empty, its waypoint off the loaded floor, or the route to it short,
			// and only these fields tell those apart. A synthetic level of the
			// same shape is led across correctly (tests/beacon_guidance_tests.cpp,
			// RoomAcrossTheLevel), so a live refusal needs its own evidence.
			AsyncLog::InfoF(g_context, "[beacon] refused reason=%s lead=%s waypoint=%u guess=%u way_cells=%zu rooms=%zu to=%.0f,%.0f name=%s",
				!guidance ? "unreadable" : !known ? "outside-explored" : "no-route",
				!guidance ? "-" : !guidance->remembered ? "room-graph" : guidance->hasWaypoint ? (guidance->guess ? "remembered-map-guess" : "remembered-map") : "no-way",
				guidance && guidance->hasWaypoint ? 1u : 0u, guidance && guidance->guess ? 1u : 0u,
				guidance ? guidance->wayCells : 0u, guidance ? guidance->roomCount : 0u,
				destination.x, destination.y, g_offer.entity.name.c_str());
			return true;
		}
	}
	return false;
}
// The offer becomes what is followed, in place of any lock.
void Follow(uint64_t now) {
	if (g_tracker.Locked()) Release("retargeted");
	g_parked = {};
	g_target = g_offer;
	g_target.seenMs = now;
	g_tracker.Lock(now);
	g_nextUpdate = now;
	Cue(BeaconAudio::Sound::Locked);
	AsyncLog::InfoF(g_context, "[beacon] locked id=%u kind=%u at=%.0f,%.0f level=%d name=%s", g_target.entity.id,
		static_cast<unsigned>(g_target.entity.kind), g_target.entity.position.x, g_target.entity.position.y,
		g_target.level, g_target.entity.name.c_str());
}
// A press on what is already followed releases it; on a newly scanned target it
// moves the beacon there in one press. docs/beacon.md
void Toggle(const Lifecycle& state, uint64_t now) {
	const auto& strings = Strings::Current();
	const bool offered = Lockable(g_offer, state, now);
	const bool retarget = g_tracker.Locked() && offered && !SameOfferedTarget();
	if ((g_tracker.Locked() && !retarget) || (Parked() && !offered)) {
		g_parked = {};
		Release("cancelled");
		Cue(BeaconAudio::Sound::Cleared);
		ScreenReader::Speak(strings.beaconCleared, true);
		return;
	}
	if (!BeaconAudio::Available()) { ScreenReader::Speak(strings.beaconUnavailable, true); return; }
	if (!offered) {
		ScreenReader::Speak(strings.beaconNothing, true);
		return;
	}
	// A refused retarget keeps the old lock.
	if (Refused(state, now)) {
		Announce(strings.beaconKnownRouteOnly, g_offer.entity.name);
		return;
	}
	Follow(now);
	Announce(strings.beaconFollowing, g_target.entity.name);
}
// With the switch on, what the scanner names is followed as it is named, and what was followed
// goes. No words: the scanner is speaking, and the cue says which it was. docs/beacon.md
void FollowScanned(const Lifecycle& state, uint64_t now) {
	const bool fresh = g_offers != g_followedOffers;
	g_followedOffers = g_offers;
	if (!fresh || !g_followScan.load() || !Lockable(g_offer, state, now)) return;
	const bool locked = g_tracker.Locked();
	if (locked && SameOfferedTarget()) return;
	if (BeaconAudio::Available() && !Refused(state, now)) { Follow(now); return; }
	if (!locked) return;
	Release("scanner moved on");
	Cue(BeaconAudio::Sound::Cleared);
}
// The target was read for and not found: since when, for Gone().
bool Missing(Target& target, uint64_t now) {
	if (!target.missingMs) target.missingMs = now;
	return false;
}
// Re-reads where `target` is now. A target out of the loaded rooms keeps its
// last known place: that is still where it was.
bool Refresh(Target& target, const Lifecycle& state, uint64_t now) {
	if (target.entity.placeId == DeathPlace::Identity) { target.seenMs = now; return true; }
	std::vector<EntityRadar::Entity> entities;
	// A room is not a native unit and never moves: it is exactly where the
	// catalogue said it was, so there is nothing to re-read and nothing that
	// could be reported lost on arrival.
	if (target.entity.kind == EntityRadar::Kind::Room) {
		target.seenMs = now;
		return true;
	}
	// A map landmark has no unit to re-read either.
	if (target.entity.mapLandmark) {
		target.seenMs = now;
		return true;
	}
	if (target.entity.kind == EntityRadar::Kind::Item) {
		GroundItems::Snapshot snapshot;
		if (!NativeGroundItems::ReadLevel(state.player, state.session, snapshot)) return false;
		for (const auto& item : snapshot.items)
			if (item.id == target.entity.id) {
				target.entity.position = {item.position.x, item.position.y};
				target.seenMs = now;
				return true;
			}
		// An item is loaded again under a new id as an object is (MEASURED
		// 2026-09-28): one of the same name where it lay is the one led to. The
		// walk to an item already took it so; the beacon said the item was lost
		// with the item lying there.
		for (const auto& item : snapshot.items)
			if (item.source == GroundItems::SourceKind::Item && item.name == target.entity.name
				&& std::abs(item.position.x - target.entity.position.x) <= 1 && std::abs(item.position.y - target.entity.position.y) <= 1) {
				target.entity.id = item.id;
				target.entity.position = {item.position.x, item.position.y};
				target.seenMs = now;
				return true;
			}
		return Missing(target, now);
	}
	// A locked exit may be a warp or a boundary with the next area; read both
	// so the beacon can still find the one it is leading to.
	const bool exit = target.entity.kind == EntityRadar::Kind::Exit && target.entity.placeId != 0;
	// As far as the scanner reads: what it named may be rooms away.
	const bool townNpc = target.entity.kind == EntityRadar::Kind::Npc && target.entity.placeId != 0;
	if (!NativeEntities::Read(state.player, state.session, entities, exit, exit, true, townNpc, target.entity.questBoss)) return false;
	for (const auto& entity : entities)
		if (EntityRadar::SameTarget(entity, target.entity)) {
			target.entity = entity;
			target.seenMs = now;
			return true;
		}
	// An object is loaded again under a new id: it is still the one led to.
	for (const auto& entity : entities)
		if (EntityRadar::Recreated(target.entity, entity)) {
			target.entity = entity;
			target.seenMs = now;
			return true;
		}
	return Missing(target, now);
}
// A unit read absent from a room the game keeps loaded beside the player -- an item
// another player took, Cain led away -- is gone, not still where it was (a tester,
// 2026-10-15). Exits are not all units, so they are left to arrival.
bool Gone(const Lifecycle& state, Radar::Position player, uint64_t now) {
	if (!g_target.missingMs || now - g_target.seenMs <= VanishedOnArrivalMs || g_target.entity.kind == EntityRadar::Kind::Exit) return false;
	const auto* graph = Rooms(state);
	if (!graph) return false;
	const size_t here = NativeRooms::Containing(graph->rooms, player);
	const size_t there = NativeRooms::Containing(graph->rooms, g_target.entity.position);
	return here != NativeRooms::None && there != NativeRooms::None
		&& (here == there || RoomGraph::Touching(graph->rooms[here], graph->rooms[there]));
}
// The way out of the level stood on into `destination` across their border, as the scanner reads it.
std::optional<EntityRadar::Entity> BorderInto(const Lifecycle& state, uint32_t destination) {
	std::vector<EntityRadar::Entity> entities;
	if (!NativeEntities::Read(state.player, state.session, entities, false, true)) return std::nullopt;
	for (const auto& entity : entities)
		if (entity.kind == EntityRadar::Kind::Exit && entity.category == EntityRadar::Category::Exit
			&& entity.unit == EntityRadar::Entity::NoUnit && entity.destinationLevel == destination) return entity;
	return std::nullopt;
}
// A lock or offer carried across a pass-through's border becomes the exit it goes on as, once read.
void CarryOn(const Lifecycle& state, uint64_t now) {
	if (!g_relay.lock && !g_relay.offer) return;
	if (g_relay.level != state.level) { g_relay = {}; return; }
	const auto way = BorderInto(state, g_relay.destination);
	if (!way) {
		if (now - g_relay.since < RelayWaitMs) return;
		AsyncLog::InfoF(g_context, "[beacon] carried lock lost: no exit into %u read on level %d", g_relay.destination, state.level);
		const bool lock = g_relay.lock;
		g_relay = {};
		if (lock) Release("carried-unread");
		return;
	}
	if (g_relay.offer) g_offer = {*way, state.level, now, now};
	if (g_relay.lock) {
		g_target.entity = *way;
		g_target.seenMs = now;
		g_target.missingMs = 0;
		g_nextUpdate = now;
		AsyncLog::InfoF(g_context, "[beacon] goes on to id=%u at=%.0f,%.0f level=%d name=%s", way->id, way->position.x,
			way->position.y, state.level, way->name.c_str());
	}
	g_relay = {};
}
void Update(const D2RL::PluginContext* context, const Lifecycle& state, uint64_t now) {
	if (!Playing()) return; // dialogue, pause or another window: keep the lock, stay quiet
	const bool seen = Refresh(g_target, state, now);
	if (seen) g_target.missingMs = 0;
	const auto prepared = Guidance(state, g_target.entity, now, g_way);
	if (!prepared) return;
	const auto& guidance = *prepared;
	if (!guidance.available) {
		if (!g_tracker.RouteLost(now, g_settings)) return;
		const auto name = g_target.entity.name;
		// Its own reason: the guidance had no way at all, which is a different
		// fault from a way whose proved route stops short, and the two were
		// indistinguishable in the log.
		Release("outside-explored");
		Announce(Strings::Current().beaconKnownRouteEnded, name);
		return;
	}
	const auto& world = guidance.world;
	if (!seen && Gone(state, world.player, now)) {
		const auto name = g_target.entity.name;
		AsyncLog::InfoF(context, "[beacon] gone id=%u name=%s", g_target.entity.id, name.c_str());
		Release("gone");
		Announce(Strings::Current().beaconLost, name);
		return;
	}
	// A target that vanished as the player reached it (a chest opened, an item
	// picked up) was reached; one gone for longer was lost before the player came.
	const bool reached = seen || (g_target.seenMs && now - g_target.seenMs <= VanishedOnArrivalMs);
	const auto arrive = [reached] {
		if (reached) TutorialService::Arrived(g_target.entity);
		const auto name = g_target.entity.name;
		Release("arrived");
		Cue(BeaconAudio::Sound::Arrived);
		if (reached) AnnounceArrival(name);
		else Announce(Strings::Current().beaconLost, name);
	};
	if (InTargetRoom(state, world.player)) { arrive(); return; }
	const auto* waypoint = guidance.hasWaypoint ? &guidance.waypoint : nullptr;
	const auto update = g_tracker.Tick(world, guidance.target, now, SettingsFor(g_target.entity), waypoint);
	if (!update.valid) return;
	if (update.routeUnavailable) {
		const auto name = g_target.entity.name;
		AsyncLog::InfoF(context, "[beacon] route stopped short: lead=%s waypoint=%u guess=%u way_cells=%zu rooms=%zu to=%.0f,%.0f",
			!guidance.remembered ? "room-graph" : guidance.hasWaypoint ? (guidance.guess ? "remembered-map-guess" : "remembered-map") : "no-way",
			guidance.hasWaypoint ? 1u : 0u, guidance.guess ? 1u : 0u, guidance.wayCells, guidance.roomCount,
			guidance.hasWaypoint ? guidance.waypoint.x : guidance.target.x, guidance.hasWaypoint ? guidance.waypoint.y : guidance.target.y);
		Release("known-route-unavailable");
		Announce(Strings::Current().beaconKnownRouteEnded, name);
		return;
	}
	if (update.arrived) {
		// At the crossing into a level only passed through: the gate is still ahead, across the border.
		std::vector<NativeLevelAreas::Area> areas;
		const auto gate = GateBeyond(g_target.entity, Gates(state, g_target.entity, world.player, areas));
		if (!gate) { arrive(); return; }
		const Beacon::Position ahead{gate->x - world.player.x, gate->y - world.player.y};
		if (const double length = std::hypot(ahead.x, ahead.y); update.ping && length > 0)
			Cue(BeaconAudio::Sound::Ping, Place({ahead.x / length, ahead.y / length}));
		return;
	}
	LogLead(context, guidance);
	if (update.ping) Cue(BeaconAudio::Sound::Ping, Place(update.heading));
	if (!g_lastLog || now - g_lastLog >= LogIntervalMs) {
		g_lastLog = now;
		AsyncLog::InfoF(context, "[beacon] position=%.0f,%.0f target=%.0f,%.0f seen=%u distance=%.1f remaining=%.1f routed=%u heading=%.2f,%.2f route_cells=%zu name=%s",
			world.player.x, world.player.y, guidance.target.x, guidance.target.y, seen ? 1u : 0u,
			update.distance, update.remaining, update.routed ? 1u : 0u, update.heading.x, update.heading.y,
			g_tracker.CurrentRoute().path.size(), g_target.entity.name.c_str());
		if (waypoint != nullptr && !guidance.remembered) {
			// Room size is the open question the first dungeon answers: the
			// doorway case needs the next room inside the 152-subtile window.
			const auto& room = guidance.waypointRoom;
			AsyncLog::InfoF(context, "[beacon] hop=%.0f,%.0f in_next_room=%u room=%d,%d %dx%d tiles rooms=%zu",
				waypoint->x, waypoint->y, guidance.inNextRoom ? 1u : 0u, room.tileX, room.tileY, room.tileWidth, room.tileHeight,
				guidance.roomCount);
		}
	}
}
// controllersettings.json primaryTargetingData.RoomTile.targetAcquisitionDistance: the pad's A takes a
// stair, a warp tile, from within this many subtiles of it, from any side (docs/controller-targeting.md).
constexpr double StairTakeUnits = 4;
// A way to a stair ends on cells wholly within that reach: their centres half a diagonal nearer.
constexpr double StairEndCellUnits = StairTakeUnits - std::numbers::sqrt2 / 2;
// Policy: "Arrived" at a stair within its reach less half a unit, the drift of letting go of the stick.
constexpr double StairArrivedUnits = StairTakeUnits - 0.5;
// A stair or a cave mouth: an exit the game takes with its own command once within StairTakeUnits,
// not an area border walked across, nor an object with a footprint, a pad or a doorway.
// The Flayer Dungeon's stairs have walls on three sides (a tester, 2026-10-25). docs/beacon.md
bool TakenWithinReach(const EntityRadar::Entity& entity, const Border& border) {
	return entity.kind == EntityRadar::Kind::Exit && border.kind == Border::Kind::None && !entity.footprint.width
		&& !entity.footprint.height && !entity.padClass && !entity.doorway && !entity.mapLandmark;
}
// Where a way to `entity` ends: where guidance would say it has arrived, at the
// first step into a room, or near a border whose crossing is not known yet.
LevelRoute::Area WayEnd(const Lifecycle& state, const EntityRadar::Entity& entity, const Border& border) {
	if (const auto area = GoalArea(state, entity, border)) return *area;
	return LevelRoute::Area::Around(entity.position, ArrivalMargin(entity), TakenWithinReach(entity, border) ? StairEndCellUnits : 0);
}
// The way to `entity` from where the player stands, as legs: what a sighted
// player plans off the map. docs/route-description.md
struct PlannedRoute {
	bool read = false; // the world could be read
	Radar::World world;
	Radar::Position place;
	std::vector<RouteLegs::Leg> legs; // none: no way, or already there (`here`)
	size_t cells = 0, doors = 0;
	bool here = false, map = false, restricted = false, guess = false;
	std::optional<Radar::Position> takeAt; // a stair the way ends within reach of: arrived there, not at the way's end
};
PlannedRoute PlanRoute(const Lifecycle& state, EntityRadar::Entity entity, uint64_t now) {
	PlannedRoute route;
	if (!NativeWorld::Read(state.player, state.session, state.level, route.world)) return route;
	route.read = true;
	const auto& world = route.world;
	auto end = WayEnd(state, entity, ToCrossing(state, world, entity));
	route.place = end.Centre();
	const auto* memory = KeyboardService::RememberedMap(world);
	const auto* graph = Rooms(state);
	route.map = memory != nullptr;
	route.restricted = !Unrestricted(entity);
	std::optional<std::vector<NativeRooms::Room>> explored;
	if (route.restricted && graph) explored = ExploredFor(state, *graph, world.player, entity);
	LevelRoute::Way way;
	if (memory && (!route.restricted || explored)) {
		BeaconNavigation::RememberedWay planner;
		way = planner.From(*memory, explored ? &*explored : nullptr, world.player, end, world.bodyPattern, now);
		// No floor known within a stair's reach: the way ends beside it, as for anything else.
		if (way.path.empty() && end.reach > 0 && !LevelRoute::Arrival(*memory, end).Contains(static_cast<int>(std::lround(world.player.x)),
			static_cast<int>(std::lround(world.player.y)))) {
			end.reach = 0;
			way = BeaconNavigation::RememberedWay{}.From(*memory, explored ? &*explored : nullptr, world.player, end, world.bodyPattern, now);
		}
	}
	if (end.reach > 0) route.takeAt = entity.position;
	if (way.path.empty()) {
		route.here = memory ? LevelRoute::Arrival(*memory, end).Contains(static_cast<int>(std::lround(world.player.x)),
			static_cast<int>(std::lround(world.player.y))) : end.Contains(world.player);
		return route;
	}
	// The ground as the way knew it: past the explored rooms only guessed at, as ground not seen yet.
	const auto groundAt = [&](int x, int y) {
		const auto ground = memory->At(x, y);
		const bool known = !explored || NavigationPolicy::Contains(*explored, {static_cast<double>(x), static_cast<double>(y)});
		return known || ground == LevelRoute::Ground::Outside ? ground : LevelRoute::Ground::Unseen;
	};
	const auto cell = [](double coordinate) { return static_cast<int>(std::lround(coordinate)); };
	std::vector<size_t> doors;
	for (size_t i = 0; i < way.path.size(); ++i)
		if (groundAt(cell(way.path[i].x), cell(way.path[i].y)) == LevelRoute::Ground::Door) doors.push_back(i);
	const auto crossable = [&](int x, int y) {
		const auto ground = groundAt(x, y);
		return ground == LevelRoute::Ground::Open || ground == LevelRoute::Ground::Door
			|| (way.guess && ground == LevelRoute::Ground::Unseen);
	};
	// A leg crosses only ground the way may cross with the whole body on it: one
	// cut across a door frame's corner walks into the wall.
	const auto passable = [&](int x, int y) {
		if (!crossable(x, y)) return false;
		for (int dy = -1; dy <= 1; ++dy)
			for (int dx = -1; dx <= 1; ++dx)
				if (Radar::InBody(world.bodyPattern, dx, dy) && !crossable(x + dx, y + dy)) return false;
		return true;
	};
	const LevelRoute::Arrival arrival(*memory, end);
	const RouteLegs::End reached{end.minX, end.minY, end.maxX, end.maxY, [&arrival](int x, int y) { return arrival.Contains(x, y); }};
	route.legs = RouteLegs::Describe(world.player, way.path, doors, passable, SpokenDirection::CurrentStyle(), &reached,
		g_routeLongLegs.load(std::memory_order_relaxed) ? RouteLegs::MinLegUnits : 0, crossable);
	route.cells = way.path.size();
	route.doors = doors.size();
	route.guess = way.guess;
	return route;
}
// The whole way to what guidance follows, else to what was named last, said as legs.
void DescribeRoute(const Lifecycle& state, uint64_t now) {
	const auto& strings = Strings::Current();
	EntityRadar::Entity entity;
	if (g_tracker.Locked()) entity = g_target.entity;
	else if (Identified(g_offer.entity) && g_offer.level == state.level) {
		// Named any time ago: another player, an NPC or a monster has walked on since (a tester, 2026-10-19).
		auto offer = g_offer;
		if (Refresh(offer, state, now)) g_offer.entity = offer.entity;
		entity = g_offer.entity;
	}
	else { ScreenReader::Speak(strings.beaconNothing, true); return; }
	TutorialService::Routed(entity);
	const auto route = PlanRoute(state, entity, now);
	if (!route.read) {
		AsyncLog::InfoF(g_context, "[route] world unreadable name=%s", entity.name.c_str());
		Announce(strings.routeNone, entity.name);
		return;
	}
	if (route.legs.empty()) {
		AsyncLog::InfoF(g_context, "[route] none name=%s here=%u map=%u restricted=%u", entity.name.c_str(), route.here ? 1u : 0u,
			route.map ? 1u : 0u, route.restricted ? 1u : 0u);
		if (!route.here) { Announce(route.restricted ? strings.beaconKnownRouteOnly : strings.routeNone, entity.name); return; }
		char text[256]{};
		std::snprintf(text, sizeof text, strings.surveyBearing, entity.name.c_str(), strings.scanAdjacent);
		ScreenReader::Speak(text, true);
		return;
	}
	const RouteLegs::Wording wording{g_routeTotal.load(std::memory_order_relaxed), g_routeLegs.load(std::memory_order_relaxed)};
	const auto text = RouteLegs::Speak(entity.name, route.legs, route.guess, wording, strings);
	ScreenReader::Speak(text, true);
	AsyncLog::InfoF(g_context, "[route] from=%.0f,%.0f to=%.0f,%.0f cells=%zu doors=%zu legs=%zu guess=%u restricted=%u -> %s",
		route.world.player.x, route.world.player.y, route.place.x, route.place.y, route.cells, route.doors, route.legs.size(),
		route.guess ? 1u : 0u, route.restricted ? 1u : 0u, text.c_str());
	// The ground the route was laid on, to replay a leg the game would not walk (docs/route-description.md).
	RadarTrace::Collision(g_context, route.world, RouteCollisionRadius, now);
	if (!g_routePrompts.load(std::memory_order_relaxed)) return;
	g_followed = {entity, state.level, state.session, now, now + MovedCheckMs, g_tracker.Locked()};
	g_follower.Start(route.world.player, route.legs, route.takeAt, StairArrivedUnits);
}
// "Now east, 21"; a shut door is said with the leg past it: "Now door; then north, 16".
std::string NowText(const std::vector<RouteLegs::Leg>& legs, size_t leg, const Strings::Table& strings) {
	std::string said = RouteLegs::Say(legs[leg], strings);
	if (legs[leg].door && leg + 1 < legs.size()) said += strings.routeThen + RouteLegs::Say(legs[leg + 1], strings);
	char text[320]{};
	std::snprintf(text, sizeof text, strings.routeNow, said.c_str());
	return text;
}
bool Walks(const EntityRadar::Entity& entity) {
	return entity.kind == EntityRadar::Kind::Player || entity.kind == EntityRadar::Kind::Npc || entity.kind == EntityRadar::Kind::Enemy;
}
// A followed target that has walked on is planned for again from where the player
// stands; the leg to walk is said only when it is not the one walked now.
// docs/route-description.md#following-it
void FollowMovedTarget(const Lifecycle& state, uint64_t now) {
	if (!Walks(g_followed.entity) || now < g_followed.movedMs) return;
	g_followed.movedMs = now + MovedCheckMs;
	Target target{g_followed.entity, state.level};
	if (g_followed.ofLock) target.entity = g_target.entity;
	else if (!Refresh(target, state, now)) return;
	const auto was = g_followed.entity.position, is = target.entity.position;
	if (std::hypot(is.x - was.x, is.y - was.y) <= MovedUnits) return;
	const auto route = PlanRoute(state, target.entity, now);
	if (route.here) {
		AsyncLog::InfoF(g_context, "[route] follow moved name=%s to=%.0f,%.0f -> here", target.entity.name.c_str(), is.x, is.y);
		g_follower.Stop();
		// A locked beacon says its own arrival.
		if (!g_tracker.Locked()) AnnounceArrival(target.entity.name);
		return;
	}
	if (route.legs.empty()) return; // the way known is still the best guess
	const auto style = SpokenDirection::CurrentStyle();
	const auto& walking = g_follower.Legs()[g_follower.Walking()];
	const auto& next = route.legs.front();
	const bool same = walking.door == next.door
		&& (next.door || SpokenDirection::Bucket(walking.delta, style) == SpokenDirection::Bucket(next.delta, style));
	const auto& strings = Strings::Current();
	const auto text = same ? std::string{} : NowText(route.legs, 0, strings);
	g_followed.entity = target.entity;
	g_follower.Start(route.world.player, route.legs, route.takeAt, StairArrivedUnits);
	AsyncLog::InfoF(g_context, "[route] follow moved name=%s to=%.0f,%.0f legs=%zu -> %s", target.entity.name.c_str(), is.x, is.y,
		route.legs.size(), same ? "(same leg)" : text.c_str());
	if (!same) ScreenReader::Speak(text, true);
}
// The route asked for last, its next leg said at each turn. docs/route-description.md#following-it
void FollowRoute(const Lifecycle& state, uint64_t now) {
	if (!g_follower.Active() || now < g_followed.nextMs) return;
	g_followed.nextMs = now + FollowMs;
	if (!g_routePrompts.load(std::memory_order_relaxed) || !state.ready || state.level != g_followed.level
		|| state.session != g_followed.session) {
		AsyncLog::InfoF(g_context, "[route] follow stopped name=%s", g_followed.entity.name.c_str());
		g_follower.Stop();
		return;
	}
	if (!Playing()) return;
	FollowMovedTarget(state, now);
	if (!g_follower.Active()) return;
	Radar::World world;
	if (!NativeWorld::Read(state.player, state.session, state.level, world)) return;
	const auto legs = g_follower.Legs();
	// A room is reached anywhere in it, as the beacon's, not only at the way's end (a tester, 2026-10-20).
	const bool inRoom = InRoom(state, g_followed.entity, world.player);
	if (inRoom) g_follower.Stop();
	const auto step = inRoom ? RouteFollow::Step{RouteFollow::Event::End} : g_follower.Tick(world.player, now);
	const auto& strings = Strings::Current();
	const auto& name = g_followed.entity.name;
	std::string text;
	if (step.event == RouteFollow::Event::Turn) {
		text = NowText(legs, step.leg, strings);
	} else if (step.event == RouteFollow::Event::Off) {
		text = Named(strings.routeOff, name);
	} else if (step.event == RouteFollow::Event::End && !g_tracker.Locked()) {
		// A locked beacon says its own arrival.
		text = Named(strings.beaconArrived, name);
	}
	if (step.event != RouteFollow::Event::None)
		AsyncLog::InfoF(g_context, "[route] follow %s leg=%zu at=%.0f,%.0f name=%s -> %s",
			step.event == RouteFollow::Event::Turn ? "turn" : step.event == RouteFollow::Event::Off ? "off" : "end", step.leg,
			world.player.x, world.player.y, name.c_str(), text.c_str());
	if (step.event == RouteFollow::Event::End && !text.empty()) AnnounceArrival(name);
	else if (!text.empty()) ScreenReader::Speak(text, true);
}
}

void Offer(const EntityRadar::Entity& entity, int level, uint64_t now) {
	g_offer = Identified(entity) ? Target{entity, level, now, now} : Target{};
	++g_offers;
}

bool FollowsScan() { return g_followScan.load(); }
void SetFollowsScan(bool enabled) { g_followScan = enabled; }

bool Offered(EntityRadar::Entity& entity, int level) {
	if (!Identified(g_offer.entity) || g_offer.level != level) return false;
	entity = g_offer.entity;
	return true;
}

std::optional<LevelRoute::Area> PlaceBorder(uint32_t player, uint64_t session, int level, const Radar::World& world,
	EntityRadar::Entity& entity) {
	const Lifecycle state{true, player, session, level};
	const auto border = ToCrossing(state, world, entity);
	if (border.kind != Border::Kind::Unknown) return std::nullopt;
	return GoalArea(state, entity, border);
}

bool Register(const D2RL::PluginContext* context) {
	g_context = context;
	NavigationMode::SetFullAssistance(RadarConfig::ReadNavigation(context).fullAssistance);
	g_settings.requireKnownRoute = !NavigationMode::FullAssistance();
	if (!context || context->QueryService(&g_lifecycle) != D2RL::ServiceQueryResult::Success
		|| !D2RL::HasLifecycleServiceField(g_lifecycle, D2RL::LifecycleServiceRequiredSize)) { Unregister(); return false; }
	for (auto kind : {Kind::GameJoined, Kind::GameLeft, Kind::LocalPlayerReady, Kind::ActChanged, Kind::LevelChanged}) {
		const D2RL::Lifecycle::GameplayEventListener listener{.structSize = D2RL::Lifecycle::GameplayEventListenerSize, .kind = kind, .callback = OnGameplay};
		D2RL::Lifecycle::ListenerHandle handle = D2RL::Lifecycle::InvalidHandle;
		if (g_lifecycle->registerGameplayEventListener(context, &listener, &handle) != D2RL::Lifecycle::Result::Success) { Unregister(); return false; }
		g_listeners.push_back(handle);
	}
	if (context->QueryService(&g_input) == D2RL::ServiceQueryResult::Success
		&& D2RL::HasInputServiceField(g_input, D2RL::InputServiceRequiredSize)) {
		// Keyboard equivalent of BACK+LB.
		const D2RL::Input::ActionRegistration action{.structSize = D2RL::Input::ActionRegistrationSize,
			.logicalId = "beacon-toggle", .displayName = "Follow or release the scanned target", .category = "Accessibility",
			.defaultPrimary = {D2RL::Input::Key::B, D2RL::Input::Modifier::Control}, .callback = Action,
			.userData = reinterpret_cast<void*>(Command::Toggle)};
		D2RL::Input::ActionHandle handle = D2RL::Input::InvalidHandle;
		if (InputActions::Register(g_input, context, &action, &handle) == D2RL::Input::Result::Success) g_actions.push_back(handle);
		// Keyboard equivalent of BACK + right stick down.
		const D2RL::Input::ActionRegistration route{.structSize = D2RL::Input::ActionRegistrationSize,
			.logicalId = "route-describe", .displayName = "Describe the route to the scanned target", .category = "Accessibility",
			.defaultPrimary = {D2RL::Input::Key::E, D2RL::Input::Modifier::Control}, .callback = Action,
			.userData = reinterpret_cast<void*>(Command::Route)};
		handle = D2RL::Input::InvalidHandle;
		if (InputActions::Register(g_input, context, &route, &handle) == D2RL::Input::Result::Success) g_actions.push_back(handle);
		// Keyboard equivalent of BACK+A.
		const D2RL::Input::ActionRegistration follow{.structSize = D2RL::Input::ActionRegistrationSize,
			.logicalId = "beacon-follow-scan", .displayName = "Guidance follows the scanner, or stops following it", .category = "Accessibility",
			.defaultPrimary = {D2RL::Input::Key::B, D2RL::Input::Modifier::Alt}, .callback = Action,
			.userData = reinterpret_cast<void*>(Command::FollowScan)};
		handle = D2RL::Input::InvalidHandle;
		if (InputActions::Register(g_input, context, &follow, &handle) == D2RL::Input::Result::Success) g_actions.push_back(handle);
	}
	(void)context->RegisterConsoleCommand("access-beacon", Console,
		"Target beacon: lock|clear|status|exploration|full|sounds-on|sounds-off|route. BACK+LB or Ctrl+B requests a route; exploration uses visited areas only.");
	const auto tuning = RadarConfig::ReadBeacon(context);
	g_supported = BeaconAudio::Start(context, static_cast<double>(RadarConfig::Read(context).volume) / RadarConfig::MaxVolume,
		RadarConfig::StrengthScale(tuning.panStrength), RadarConfig::StrengthScale(tuning.pitchStrength));
	AsyncLog::InfoF(context, "[beacon] Registered; audio=%u full_assistance=%u.", g_supported ? 1u : 0u,
		NavigationMode::FullAssistance() ? 1u : 0u);
	return true;
}

namespace {
// BACK + right stick up: the hand-written words of the area the player is in (a tester, 2026-10-16).
void DescribeArea(const D2RL::PluginContext* context, int level) {
	const auto name = level > 0 ? NativeEntities::LevelName(static_cast<uint32_t>(level)) : std::string{};
	std::string text = Descriptions::FindArea(level);
	if (text.empty()) {
		char none[300]{};
		std::snprintf(none, sizeof none, Strings::Current().noAreaDescription, name.c_str());
		text = none;
	}
	// While the Tainted Sun runs, Act II lies in darkness; the words written for its sunlit land
	// do not say so (a tester, 2026-11-02).
	const bool eclipsed = QuestService::Eclipsed(level);
	if (eclipsed) {
		const char last = text.empty() ? '.' : text.back();
		text += last == '.' || last == '!' || last == '?' || (last & 0x80) ? " " : ". ";
		text += Strings::Current().questEclipse;
	}
	AsyncLog::InfoF(context, "[descriptions] BACK+up in \"%s\" (level %d)%s", name.c_str(), level, eclipsed ? ", eclipse" : "");
	ScreenReader::Speak(text, true);
}
}

void Tick(const D2RL::PluginContext* context) {
	if (!g_context) return;
	const auto command = g_command.exchange(Command::None);
	const bool clicked = InputDirection::TakeBackWithLb();
	const bool followPress = InputDirection::TakeBackWith(InputDirection::FaceButton::A);
	const auto chord = InputDirection::TakeBackWithRightStick();
	const uint64_t now = GetTickCount64();
	Lifecycle state;
	{ std::lock_guard lock(g_mutex); state = g_state; }
	// Guidance's controls are play's alone: in a menu BACK+LB is the menu's
	// and guidance ignores it, as it ignores Ctrl+B and the console's lock and
	// clear (the user, 2026-09-21: "ignore guidance while menu is open").
	const bool playing = Playing();
	const bool inPlay = state.ready && playing;
	if (g_wasPlaying && !playing) BeaconAudio::Silence("ui-blocked");
	g_wasPlaying = playing;
	// The mod's BACK combinations are play's alone; in a menu the game has them.
	PadFilter::Claim(context, inPlay);
	if (state.revision != g_revision) {
		g_revision = state.revision;
		OnLifecycle(state, now);
		Descriptions::NoteLevel(state.level);
		AudioDescription::NoteLevel(context, static_cast<int>(state.level));
	}
	CarryOn(state, now);
	if (command == Command::Exploration || command == Command::FullAssistance) {
		Release("navigation-mode");
		g_offer = g_parked = {};
		NavigationMode::SetFullAssistance(command == Command::FullAssistance);
		g_settings.requireKnownRoute = !NavigationMode::FullAssistance();
		const auto& strings = Strings::Current();
		ScreenReader::Speak(NavigationMode::FullAssistance() ? strings.navigationFullAssistance : strings.navigationExploration, true);
		AsyncLog::InfoF(context, "[beacon] full_assistance=%u", NavigationMode::FullAssistance() ? 1u : 0u);
	}
	if (command == Command::SoundsOn || command == Command::SoundsOff) {
		g_sounds = command == Command::SoundsOn;
		if (!g_sounds) BeaconAudio::Silence("sounds-off");
		const auto& strings = Strings::Current();
		ScreenReader::Speak(g_sounds ? strings.beaconSoundsOn : strings.beaconSoundsOff, true);
		AsyncLog::InfoF(context, "[beacon] sounds=%u", g_sounds ? 1u : 0u);
	}
	if (!inPlay && (clicked || command == Command::Toggle || command == Command::Clear)) {
		AsyncLog::InfoF(context, "[beacon] %s ignored: not in play", clicked ? "BACK+LB" : "command");
	} else if (command == Command::Clear && (g_tracker.Locked() || Parked())) {
		g_parked = {};
		Release("cancelled");
		Cue(BeaconAudio::Sound::Cleared);
		ScreenReader::Speak(Strings::Current().beaconCleared, true);
	} else if (command == Command::Toggle || clicked) {
		Toggle(state, now);
	}
	if (inPlay && (followPress || command == Command::FollowScan)) {
		const bool on = !g_followScan.load();
		g_followScan = on;
		const auto& strings = Strings::Current();
		ScreenReader::Speak(on ? strings.beaconFollowScanOn : strings.beaconFollowScanOff, true);
		AsyncLog::InfoF(context, "[beacon] follow_scan=%u", on ? 1u : 0u);
	}
	if (inPlay) FollowScanned(state, now);
	if (command == Command::Route || chord == InputDirection::StickPush::Down) {
		if (!inPlay) AsyncLog::InfoF(context, "[route] %s ignored: not in play", chord != InputDirection::StickPush::None ? "BACK+down" : "command");
		else DescribeRoute(state, now);
	} else if (chord == InputDirection::StickPush::Up) {
		if (inPlay) DescribeArea(context, state.level);
	} else if (chord != InputDirection::StickPush::None) {
		AsyncLog::InfoF(context, "[route] BACK+right stick %s: nothing bound", InputDirection::PushName(chord));
	}
	if (command == Command::Status) {
		const auto& strings = Strings::Current();
		std::string text = NavigationMode::FullAssistance() ? strings.navigationFullAssistance : strings.navigationExploration;
		text += ". ";
		if (!g_tracker.Locked()) text += strings.beaconNothing;
		else {
			char following[256]{};
			std::snprintf(following, sizeof following, strings.beaconFollowing, g_target.entity.name.c_str());
			text += following;
		}
		ScreenReader::Speak(text, true);
	}
	FollowRoute(state, now);
	if (!g_tracker.Locked() || g_relay.lock || !state.ready || now < g_nextUpdate) return;
	g_nextUpdate = now + UpdateMs;
	Update(context, state, now);
}

void Unregister() {
	Release("unregister");
	BeaconAudio::Stop();
	if (g_context && g_lifecycle) for (const auto handle : g_listeners) (void)g_lifecycle->unregisterGameplayEventListener(g_context, handle);
	if (g_context && g_input) for (const auto handle : g_actions) (void)InputActions::Unregister(g_input, g_context, handle);
	g_listeners.clear();
	g_actions.clear();
	{ std::lock_guard lock(g_mutex); g_state = {}; }
	g_context = nullptr;
	g_lifecycle = nullptr;
	g_input = nullptr;
	g_offer = g_target = g_parked = {};
	g_seen = {};
	g_supported = false;
	g_sounds = true;
	g_revision = 0;
	g_nextUpdate = g_lastLog = 0;
	g_wasPlaying = false;
	g_command = Command::None;
	g_graph = {};
	g_graphLevel = 0;
	g_graphSession = 0;
	g_follower.Stop();
	g_followed = {};
	g_routePrompts = true;
	g_routeTotal = true;
	g_routeLegs = true;
	g_routeLongLegs = true;
	NavigationMode::SetFullAssistance(false);
}

// For the keyboard's settings list (settings_list.h): the switch as it stands,
// and the same change the console command makes.
void SetFullAssistance(bool enabled) { g_command = enabled ? Command::FullAssistance : Command::Exploration; }
bool Sounds() { return g_sounds; }
bool RoutePrompts() { return g_routePrompts.load(std::memory_order_relaxed); }
void SetRoutePrompts(bool enabled) { g_routePrompts.store(enabled, std::memory_order_relaxed); }
bool RouteTotal() { return g_routeTotal.load(std::memory_order_relaxed); }
void SetRouteTotal(bool enabled) { g_routeTotal.store(enabled, std::memory_order_relaxed); }
bool RouteLegsSaid() { return g_routeLegs.load(std::memory_order_relaxed); }
void SetRouteLegsSaid(bool enabled) { g_routeLegs.store(enabled, std::memory_order_relaxed); }
bool RouteLongLegs() { return g_routeLongLegs.load(std::memory_order_relaxed); }
void SetRouteLongLegs(bool enabled) { g_routeLongLegs.store(enabled, std::memory_order_relaxed); }
void SetSounds(bool enabled) { g_command = enabled ? Command::SoundsOn : Command::SoundsOff; }
}
