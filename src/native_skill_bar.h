#pragma once
#include "attack_reach.h"
#include <vector>
#include <D2RLPlugin/api.h>
#include <array>
#include <optional>
#include <string>

// The controller skill bindings of D2R 3.3.93787, read-only. See docs/skill-bar.md.
namespace D2RAccess::NativeSkillBar {
// HUD SkillButton1..6; the LT bar is the next six records of the same table.
inline constexpr int Buttons = 6;

bool Initialize(const D2RL::PluginContext* context);
// True once the fingerprints matched and the readers below work.
bool Ready();
// The skill bound to a keyboard binding slot (0 to 15), none in controller mode or when it cannot be read.
// Safe on any thread.
std::optional<int> KeyboardSkill(int slot) noexcept;

struct Binding { bool bound = false; int skill = -1; std::string name; };
// The LT bar of the current weapon set in SkillButton order, or with `main` the
// bar shown without LT. The name is the game's own, "" when its table row
// cannot be read. UI thread only.
std::optional<std::array<Binding, Buttons>> AlternateBar(bool main = false);

// The game's condition for drawing the LT bar on the HUD (0x2399F0).
bool BackBarShown() noexcept;

// A skill's name in the game's language, by skill id; "" when its table row
// cannot be read or it has no description. UI thread only.
std::string SkillName(int skill);
using Bars = std::array<std::array<int, Buttons>, 2>;
// Both controller bars on the current weapon set, without resolving captions.
std::optional<Bars> ControllerSkills();
std::optional<std::vector<AttackReach::Skill>> BoundSkills();
struct ClassSkill {
	std::string name;
	std::vector<std::string> prerequisites; // localized names of the skills it needs a point in
};
ClassSkill ClassSkillAt(int page, int row, int column);
std::string ClassSkillName(int page, int row, int column);
}
