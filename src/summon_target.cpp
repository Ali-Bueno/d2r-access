#include "summon_target.h"
#include "entity_layout.h"
#include "minion_report.h"
#include "native_actions.h"
#include "native_entities.h"
#include "native_hover.h"
#include "native_skill_bar.h"
#include "speech_strings.h"

#include <algorithm>

namespace D2RAccess::SummonTarget {
namespace {
// skills.txt *Id and pettype.txt row in the RotW bank.
constexpr int Unsummon = 3, BindDemon = 382, BoundDemon = 21;

bool Slotted(int type) {
	const auto matches = [type](int skill) {
		return skill == Unsummon || (type == BoundDemon && skill == BindDemon);
	};
	if (const auto bars = NativeSkillBar::ControllerSkills()) {
		for (const auto& bar : *bars) if (std::any_of(bar.begin(), bar.end(), matches)) return true;
		return false;
	}
	return matches(NativeActions::SelectedSkill(NativeActions::Hand::Left))
		|| matches(NativeActions::SelectedSkill(NativeActions::Hand::Right));
}
}

std::optional<Target> Read(uint32_t player) {
	const auto hover = NativeHover::Read();
	if (!hover || hover->type != EntityLayout::MonsterType) return std::nullopt;
	const auto pets = NativePets::All();
	if (!pets) return std::nullopt;
	const auto own = [player](const NativePets::Pet& pet) { return pet.owner == player && !pet.deadHireling; };
	const auto target = std::find_if(pets->begin(), pets->end(), [&](const auto& pet) { return own(pet) && pet.id == hover->id; });
	if (target == pets->end() || !Slotted(target->type)) return std::nullopt;
	const auto kind = NativePets::KindOf(target->type);
	if (!kind || !kind->unsummon) return std::nullopt;
	const auto loaded = NativePets::Lookup(target->id, hover->type);
	if (!loaded) return std::nullopt;
	const auto individual = NativeEntities::SummonName(loaded->unit, *target);
	if (!individual) return std::nullopt;
	const auto base = NativePets::ClassName(target->classId);
	std::string name = individual->empty() ? base : *individual;
	if (name.empty()) name = kind->name;
	if (name.empty()) return std::nullopt;

	// Follow the portrait list's newest-first order even for a counted group.
	if (individual->empty() || *individual == base) {
		int total = 0, number = 0;
		for (const auto& pet : *pets) {
			if (!own(pet) || pet.type != target->type || pet.classId != target->classId) continue;
			++total;
			if (pet.id == target->id) number = total;
		}
		name = MinionReport::Numbered(Strings::Current().minionNumbered, name, number, total);
	}
	return Target{target->id, loaded->position, std::move(name)};
}
}
