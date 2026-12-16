#include "status_effects.h"

#include <algorithm>

namespace D2RAccess::StatusEffects {

template<const auto& Table>
Change StateTracker<Table>::Update(const std::vector<size_t>& active, uint64_t now) {
	Change change;
	for (size_t i = 0; i < Table.size(); ++i) {
		const bool on = std::find(active.begin(), active.end(), i) != active.end();
		if (on && !on_[i]) {
			if (endAt_[i]) endAt_[i] = 0; // back before its end was said
			else if (baseline_) change.started.push_back(i);
		} else if (!on && on_[i]) {
			endAt_[i] = baseline_ ? now + EndHoldMs : 0;
		}
		if constexpr (requires { Table[i].group; }) {
			// A replacement is intentional, even if it appears a sample later.
			const int group = Table[i].group;
			if (endAt_[i] && group && std::any_of(active.begin(), active.end(),
				[group](size_t other) { return Table[other].group == group; })) endAt_[i] = 0;
		}
		on_[i] = on;
		if (!on && endAt_[i] && now >= endAt_[i]) {
			endAt_[i] = 0;
			change.ended.push_back(i);
		}
	}
	baseline_ = true;
	return change;
}

template<const auto& Table>
std::vector<size_t> StateTracker<Table>::Active() const {
	std::vector<size_t> active;
	for (size_t i = 0; i < Table.size(); ++i) if (on_[i]) active.push_back(i);
	return active;
}

template<const auto& Table>
bool StateTracker<Table>::EndPending() const {
	return std::any_of(endAt_.begin(), endAt_.end(), [](uint64_t at) { return at != 0; });
}

template<const auto& Table>
void StateTracker<Table>::Reset() {
	on_ = {};
	endAt_ = {};
	baseline_ = false;
}

template class StateTracker<Effects>;
template class StateTracker<Generated::Buffs>;
}
