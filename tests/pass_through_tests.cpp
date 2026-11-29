#include "pass_through.h"
#include "crossing_memory.h"
#include "test_support.h"

using namespace D2RAccess;

int main() {
	CrossingMemory::Clear();
	constexpr uint64_t Game = 3;
	constexpr uint32_t BlackMarsh = 6, Tamoe = 7, Gate = 26, Cloister = 27;
	// Levels.txt: the Gate at tile 3000,1000, 64x18; the Cloister 40 tiles north of it, 56 wide;
	// Tamoe Highland, 80x80, below the Gate with the monastery at its north-east.
	const std::vector<NativeLevelAreas::Area> areas{{Gate, 3000, 1000, 64, 18}, {Cloister, 3000, 960, 56, 40},
		{Tamoe, 2984, 1018, 80, 80}, {BlackMarsh, 2904, 1098, 80, 80}};
	Check(PassThrough::Onward(Gate) == Cloister && !PassThrough::Onward(Tamoe) && !PassThrough::Onward(Cloister),
		"the Monastery Gate is only passed through, to the Outer Cloister");

	Check(PassThrough::Relay(Tamoe, Gate, Gate, true) == Cloister, "into the Gate from Tamoe, the way to it goes on to the Cloister");
	Check(!PassThrough::Relay(Cloister, Gate, Gate, true), "into the Gate from the Cloister, the way back ends there");
	Check(PassThrough::Relay(Gate, Tamoe, Cloister, true) == Gate, "a step out onto Tamoe on the way to the gate leads back in");
	Check(!PassThrough::Relay(Gate, Tamoe, Cloister, false), "a warp out of the Gate ends the way to its gate");
	Check(!PassThrough::Relay(Gate, Cloister, Cloister, true), "through the gate the way ends");
	Check(!PassThrough::Relay(Gate, Tamoe, Tamoe, true), "the way to Tamoe ends on Tamoe");
	Check(!PassThrough::Relay(Tamoe, BlackMarsh, Gate, true), "a step into another area is no pass-through's affair");

	const auto edge = PassThrough::Gate(Game, areas, Gate, {15200, 5200});
	Check(edge && edge->x == 15140 && edge->y == 5000, "a gate never seen is the middle of the edge the Gate shares with the Cloister");
	const auto toward = PassThrough::Toward(Game, Tamoe, areas, {15200, 5200});
	Check(toward.size() == 1 && toward[0].level == Gate && toward[0].position.x == 15140, "from Tamoe the Gate's border is led toward its gate");
	Check(PassThrough::Toward(Game, Cloister, areas, {15140, 4990}).empty(), "from the Cloister the Gate is an ordinary border");
	Check(PassThrough::Toward(Game, Gate, areas, {15140, 5080}).empty(), "in the Gate its own borders are ordinary");

	// The east entrance opens into an alcove; the middle one is in front of the gate (docs/beacon.md).
	CrossingMemory::Note(Game, Tamoe, {{{15265, 5090}, Gate}, {{15150, 5090}, Gate}});
	const Radar::Position far{15300, 5300};
	const auto nearest = CrossingMemory::Find(Game, Tamoe, Gate, far);
	const auto onTheWay = CrossingMemory::Find(Game, Tamoe, Gate, far, *edge);
	Check(nearest && nearest->x == 15265 && onTheWay && onTheWay->x == 15150, "of the Gate's entrances the one before the gate is led to");
	CrossingMemory::Note(Game, Gate, {{{15150, 5075}, Cloister}});
	const auto seen = PassThrough::Gate(Game, areas, Gate, far);
	Check(seen && seen->x == 15150 && seen->y == 5075, "a gate seen this game is where it was walked through");
	// Beside an entrance far from the gate, on or off the strip, the way in is still the one before the
	// gate: the crossing beside the player led to the border there (a tester, 2026-11-29).
	CrossingMemory::Note(Game, Tamoe, {{{15245, 5090}, Gate}});
	const auto back = CrossingMemory::Find(Game, Tamoe, Gate, {15245, 5091}, *seen);
	Check(back && back->x == 15150, "beside an entrance away from the gate, the one before the gate is led to");

	const auto onEdge = PassThrough::OnEdge({15000, 5090}, {15319, 5090}, {15140, 5000});
	Check(onEdge.x == 15140 && onEdge.y == 5090, "a border never crossed is led to the edge before the gate");
	Check(PassThrough::OnEdge({15000, 5090}, {15100, 5090}, {15140, 5000}).x == 15100, "within the edge's own ends");
	Passed();
	return 0;
}
