#include "summon_target.h"
#include "native_actions.h"
#include "native_entities.h"
#include "native_hover.h"
#include "native_skill_bar.h"
#include "test_support.h"

using namespace D2RAccess;

namespace {
constexpr uint32_t Player = 10, Other = 11;
// pettype.txt rows and skills.txt *Id, RotW.
constexpr int Mage = 5, Hireling = 7, Raven = 10, Wolf = 11, Demon = 20, Bound = 21;
constexpr int Unsummon = 3, BindDemon = 382;
std::optional<NativeSkillBar::Bars> bars = NativeSkillBar::Bars{};
int selected = -1;
std::optional<NativeHover::Target> hover;
std::optional<std::vector<NativePets::Pet>> pets;
bool loaded = true;
std::string personal;

std::string Aim(uint32_t id, uint32_t type = 1) {
	hover = NativeHover::Target{type, id};
	const auto target = SummonTarget::Read(Player);
	return target ? target->name : "";
}
}

namespace D2RAccess::NativeHover {
std::optional<Target> Read() noexcept { return hover; }
}
namespace D2RAccess::NativeSkillBar {
std::optional<Bars> ControllerSkills() { return bars; }
}
namespace D2RAccess::NativeActions {
int SelectedSkill(Hand hand) { return hand == Hand::Right ? selected : -1; }
}
namespace D2RAccess::NativePets {
std::optional<std::vector<Pet>> All() { return pets; }
std::optional<Loaded> Lookup(uint32_t id, uint32_t) {
	if (!loaded) return std::nullopt;
	return Loaded{id, {12, 14}};
}
std::optional<Kind> KindOf(int type) {
	return Kind{1, true, "Demon", type != Hireling && type != Raven};
}
std::string ClassName(uint16_t id) {
	switch (id) {
	case 742: return "Goatman";
	case 364: return "Skeletal Mage";
	case 420: return "Spirit Wolf";
	default: return "Minion of Destruction";
	}
}
}
namespace D2RAccess::NativeEntities {
std::optional<std::string> SummonName(uintptr_t unit, const NativePets::Pet& pet) {
	Check(unit == pet.id, "only the hovered unit supplies the name");
	return pet.type == Bound ? personal : "";
}
}

int main() {
	pets = std::vector<NativePets::Pet>{{1, Player, 742, Demon}, {2, Other, 742, Demon}, {3, Player, 742, Demon},
		{4, Player, 364, Mage}, {5, Player, 420, Wolf}, {6, Player, 338, Hireling}, {7, Player, 419, Raven},
		{8, Player, 570, Bound}};
	Check(Aim(1).empty(), "ordinary loadouts retain the existing HUD policy");
	personal = "Lister the Tormentor";
	for (auto& bar : *bars) {
		bar.back() = Unsummon;
		Check(Aim(1) == "Goatman 1" && Aim(3) == "Goatman 2", "Warlock numbering follows own portraits");
		Check(Aim(8) == personal, "a bound unique is not reduced to its monster class");
		Check(Aim(4) == "Skeletal Mage", "a Necromancer's counted mage is an individual target");
		Check(Aim(5) == "Spirit Wolf", "a Druid's wolf is named on either bar");
		Check(Aim(2).empty() && Aim(6).empty() && Aim(7).empty(), "foreign pets, mercenaries and non-dismissable pets stay out");
		Check(Aim(1, 2).empty() && Aim(99).empty(), "objects and non-pet monsters retain their labels");
		bar.back() = BindDemon;
		Check(Aim(8) == personal && Aim(1).empty(), "Bind Demon by itself identifies only the bound demon");
		bar.back() = 0;
	}
	bars.reset(); selected = Unsummon;
	Check(Aim(4) == "Skeletal Mage", "keyboard hover with Unsummon selected");
	loaded = false;
	Check(Aim(4).empty(), "no stale name after the unit unloads");
	loaded = true; pets.reset();
	Check(Aim(4).empty(), "no guess when ownership cannot be read");
	Passed();
}
