#include "status_effects.h"
#include "test_support.h"

#include <algorithm>
#include <set>

using namespace D2RAccess::StatusEffects;

namespace {
size_t IndexOf(int state) {
	for (size_t i = 0; i < Effects.size(); ++i) if (Effects[i].state == state) return i;
	return Effects.size();
}
}

int main() {
	// The table: each state once, each named exactly one way.
	std::set<int> states;
	for (const auto& effect : Effects) {
		states.insert(effect.state);
		const int ways = (effect.condition >= 0) + (effect.skill >= 0) + (effect.curseName >= 0);
		Check(ways == 1, "an effect is named by a condition, a skill or a curse name");
		Check(effect.condition < static_cast<int>(Condition::Count) && effect.curseName < static_cast<int>(CurseName::Count),
			"its name is within its list");
	}
	Check(states.size() == Effects.size(), "no state is listed twice");
	for (const int buff : {89, 128, 141, 156}) Check(!states.contains(buff), "curse=1 buffs and shrines are not harmful states");
	Check(!Effects[IndexOf(2)].Curse() && Effects[IndexOf(9)].Curse() && Effects[IndexOf(9)].skill == 66,
		"poison is a condition, Amplify Damage a curse named by its skill");

	const size_t poison = IndexOf(2), cold = IndexOf(11), amplify = IndexOf(9);
	Tracker tracker;
	Check(tracker.Update({poison}, 1000).Empty(), "entering a game takes a silent baseline");
	auto change = tracker.Update({poison, amplify}, 1100);
	Check(change.started == std::vector<size_t>{amplify} && change.ended.empty(), "a new curse begins");
	change = tracker.Update({amplify}, 1200);
	Check(change.Empty(), "an end waits");
	Check(tracker.EndPending(), "a fortifying potion's notice waits behind it");
	Check(tracker.Update({amplify}, 1200 + EndHoldMs - 1).Empty(), "until the hold is over");
	change = tracker.Update({amplify}, 1200 + EndHoldMs);
	Check(change.ended == std::vector<size_t>{poison}, "then it is said");
	Check(!tracker.EndPending(), "and nothing waits any more");
	Check(tracker.Active() == std::vector<size_t>{amplify}, "the effects on the player now");

	// A chill renewed by the next hit is one chill.
	change = tracker.Update({amplify, cold}, 5000);
	Check(change.started == std::vector<size_t>{cold}, "a chill begins");
	(void)tracker.Update({amplify}, 5100);
	change = tracker.Update({amplify, cold}, 5100 + EndHoldMs - 1);
	Check(change.Empty(), "a chill back within the hold neither ended nor began");
	(void)tracker.Update({amplify}, 7000);
	change = tracker.Update({amplify}, 7000 + EndHoldMs);
	Check(change.ended == std::vector<size_t>{cold}, "a chill gone for good ends once");
	Check(tracker.Update({amplify}, 9000).Empty(), "and only once");

	tracker.Reset();
	Check(tracker.Update({cold}, 10000).Empty() && tracker.Update({}, 10100).Empty(), "a reset takes a new baseline");
	Check(tracker.Update({}, 10100 + EndHoldMs).ended == std::vector<size_t>{cold}, "an effect on at the baseline still ends");

	// skills.txt rows for the cast buffs and absorption shields (docs/status-effects.md).
	std::set<int> skills, buffStates;
	const auto& buffs = D2RAccess::Generated::Buffs;
	for (const auto& buff : buffs) {
		Check(!buff.entry.aura && buff.entry.charges < 0, "aura and charge changes stay quiet");
		Check(buffStates.insert(buff.entry.state).second, "each buff state appears once");
		const int state = buff.entry.state;
		Check(state != StaminaPotionState && std::ranges::find(FortifyStates, state) == FortifyStates.end(),
			"stamina, antidote and thawing potions have their own alerts");
		Check(IndexOf(state) == Effects.size() && std::ranges::find(ShrineStates, state) == ShrineStates.end(),
			"buff expiration never duplicates harmful state or shrine alerts");
		skills.insert(buff.entry.skill);
	}
	Check(skills == std::set<int>{40, 46, 50, 52, 57, 58, 60, 68, 117, 138, 147, 149, 155, 223, 228, 232, 233,
		235, 249, 250, 258, 264, 267, 277, 278, 381, 385, 386, 387, 389}, "all cast buffs, no passives");
	const auto group = [&](int skill) {
		for (const auto& buff : buffs) if (buff.entry.skill == skill) return buff.group;
		return -1;
	};
	Check(group(40) > 0 && group(40) == group(50) && group(40) == group(60), "cold armors replace one another");
	Check(group(258) > 0 && group(258) == group(267), "Fade replaces Burst of Speed");
	Check(group(223) > 0 && group(223) == group(228) && !group(232) && !group(233), "forms can outlast melee buffs");
	BuffTracker powers;
	for (size_t i = 0; i < buffs.size(); ++i) {
		powers.Reset();
		Check(powers.Update({i}, 0).Empty(), "an already active buff starts silently");
		Check(powers.Update({}, 100).Empty(), "hold a possible recast");
		Check(powers.Update({i}, 200).Empty(), "refreshing does not announce an end");
		powers.Update({}, 300);
		Check(powers.Update({}, 300 + EndHoldMs).ended == std::vector<size_t>{i}, "the buff ends once");
		Check(powers.Update({}, 1000).Empty(), "no repeat");
		for (size_t j = i + 1; j < buffs.size(); ++j) {
			powers.Reset();
			powers.Update({i}, 0);
			powers.Update({}, 100);
			powers.Update({j}, 200);
			const bool replacement = buffs[i].group && buffs[i].group == buffs[j].group;
			Check(powers.Update({j}, 100 + EndHoldMs).ended.empty() == replacement,
				"only another cast in the same group cancels an end");
		}
	}
	powers.Reset();
	powers.Update({0, 1}, 0);
	powers.Update({}, 100);
	Check(powers.Update({}, 100 + EndHoldMs).ended == std::vector<size_t>{0, 1}, "one batch for simultaneous ends");
	powers.Update({0}, 1000);
	powers.Update({}, 1100);
	powers.Reset();
	Check(powers.Update({}, 1100 + EndHoldMs).Empty(), "losing the player cancels pending ends");
	Passed();
	return 0;
}
