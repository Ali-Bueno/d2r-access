#include "menu_cursor.h"
#include "generated/skill_tree.h"
#include "test_support.h"

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

using namespace D2RAccess;
using MenuCursor::Direction;
using MenuCursor::Place;
using MenuCursor::Rect;
using MenuCursor::Target;

namespace {
// A grid filled at random with items up to 2 by 4, the largest the game has.
GridJump::Grid Random(uint32_t& seed, int width, int height) {
	const auto next = [&seed] { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
	GridJump::Grid grid{width, height, {}};
	std::vector<uint8_t> taken(static_cast<size_t>(width) * height, 0);
	for (int y = 0; y < height; ++y) {
		for (int x = 0; x < width; ++x) {
			if (taken[static_cast<size_t>(y) * width + x] || next() % 3 == 0) continue;
			int w = std::min(1 + static_cast<int>(next() % 2), width - x), h = std::min(1 + static_cast<int>(next() % 4), height - y);
			bool fits = true;
			for (int dy = 0; dy < h && fits; ++dy)
				for (int dx = 0; dx < w && fits; ++dx) fits = !taken[static_cast<size_t>(y + dy) * width + x + dx];
			if (!fits) w = h = 1;
			for (int dy = 0; dy < h; ++dy)
				for (int dx = 0; dx < w; ++dx) taken[static_cast<size_t>(y + dy) * width + x + dx] = 1;
			grid.items.push_back({x, y, w, h});
		}
	}
	return grid;
}

// The shape of the inventory: equipment around a figure, a grid of items
// under it, the gold and a close button at the foot. Cells are 100 across.
enum : uintptr_t { Head = 1, Amulet, Right, Torso, Left, RingRight, Belt, RingLeft, Gloves, Boots, Items, Gold, Close, Stash };
std::vector<Target> Inventory(GridJump::Grid items) {
	return {
		{Head, {450, 0, 200, 200}, {}}, {Amulet, {700, 50, 100, 100}, {}},
		{Right, {100, 100, 200, 400}, {}}, {Torso, {450, 250, 200, 300}, {}}, {Left, {800, 100, 200, 400}, {}},
		{RingRight, {330, 600, 100, 100}, {}}, {Belt, {450, 600, 200, 100}, {}}, {RingLeft, {670, 600, 100, 100}, {}},
		{Gloves, {100, 550, 200, 200}, {}}, {Boots, {800, 550, 200, 200}, {}},
		{Items, {50, 800, 1000, 400}, std::move(items)},
		{Gold, {100, 1250, 300, 60}, {}}, {Close, {900, 1250, 100, 60}, {}},
	};
}

bool AllReached(const std::vector<Target>& targets, const std::vector<MenuCursor::Link>& links = {}) {
	const auto all = MenuCursor::Everything(targets);
	for (const auto& from : all) {
		const auto reached = MenuCursor::Reachable(targets, from, links);
		if (reached.size() != all.size()) return false;
		for (const auto& place : all)
			if (std::find(reached.begin(), reached.end(), place) == reached.end()) return false;
	}
	return true;
}

// One page of a class's skill tree as the panel draws it: the rows and columns
// of the mouse layout (SkillsTreePanelHD.json, skillRow and skillColumn), a
// skill `size` across, the three tabs over them and the close button. A
// skill's widget is its skill id.
constexpr int SkillRows[] = {296, 478, 654, 834, 1014, 1190}, SkillColumns[] = {253, 515, 775};
constexpr uintptr_t FirstTab = 1000, CloseTree = 2000, Skills = 1;
std::vector<Target> SkillPage(int playerClass, int page, int size) {
	std::vector<Target> targets;
	for (const auto& skill : Generated::SkillTree)
		if (skill.playerClass == playerClass && skill.page == page)
			targets.push_back({skill.skill, {SkillColumns[skill.column - 1], SkillRows[skill.row - 1], size, size}, {}, Skills});
	for (int tab = 0; tab < 3; ++tab) targets.push_back({FirstTab + tab, {130 + tab * 298, 160, 294, 99}, {}});
	targets.push_back({CloseTree, {1075, 9, 60, 60}, {}});
	return targets;
}
uintptr_t Step(const std::vector<Target>& targets, uintptr_t from, Direction direction) {
	return MenuCursor::Move(targets, {from, {}, {}}, direction, false).widget;
}
}

int main() {
	{
		// The attributes: a row, its "+" gone, and the next column a little higher and a little lower.
		constexpr uintptr_t Strength = 41, Damage = 42, Rating = 43, Close = 44;
		std::vector<Target> sheet{{Strength, {222, 403, 158, 33}}, {Damage, {509, 358, 205, 57}}, {Rating, {509, 420, 205, 57}}, {Close, {874, 410, 55, 56}}};
		sheet.back().aside = true;
		const Rect plus{448, 392, 55, 56};
		Check(MenuCursor::OnRow(sheet, plus).widget == Strength, "a \"+\" that went leaves the cursor on its own row");
		Check(!MenuCursor::OnRow(std::span<const Target>{}, plus).widget, "with nothing left there is no row to stay on");
		sheet[0].aside = sheet[1].aside = sheet[2].aside = true;
		Check(!MenuCursor::OnRow(sheet, plus).widget, "a way out is not a row");
	}
	{
		// Four "+" in a column; the column beside it is nearer than the next "+".
		constexpr uintptr_t Plus = 50, Beside = 60;
		std::vector<Target> sheet;
		for (int i = 0; i < 4; ++i) { sheet.push_back({Plus + i, {448, 392 + 171 * i, 55, 56}}); sheet.back().group = 1; }
		sheet.push_back({Beside, {509, 494, 205, 57}});
		Check(MenuCursor::Move(sheet, {Plus, {}, {}}, Direction::Down, false).widget == Plus + 1, "a step from a \"+\" goes to the next \"+\", not the column beside it");
		Check(MenuCursor::Move(sheet, {Plus + 3, {}, {}}, Direction::Up, false).widget == Plus + 2, "and back up the same way");
	}
	{
		// The belt under the backpack, three rows drawn in full: the keys 1 to 4 drink from the bottom one only.
		constexpr uintptr_t Backpack = 70, Potions = 71, Beside = 72;
		std::vector<Target> menu{{Backpack, {0, 0, 400, 400}, {4, 4, {}}}, {Potions, {0, 500, 400, 300}, {4, 3, {}}}, {Beside, {500, 500, 100, 100}}};
		menu[1].fromBottom = true;
		for (const bool holding : {false, true}) {
			const auto in = MenuCursor::Move(menu, {Backpack, {2, 3}, {2, 3}}, Direction::Down, holding);
			Check(in == Place{Potions, {2, 2}, {2, 2}}, "the belt is entered at its bottom row, in the column the step came from");
			const auto above = MenuCursor::Move(menu, in, Direction::Up, holding);
			Check(above == Place{Potions, {2, 1}, {2, 1}}, "the rows above it are a step up");
			const auto top = MenuCursor::Move(menu, above, Direction::Up, holding);
			Check(MenuCursor::Move(menu, top, Direction::Up, holding) == Place{Backpack, {2, 3}, {2, 3}}, "and past the top one is the backpack again");
			Check(MenuCursor::Move(menu, {Beside, {}, {}}, Direction::Left, holding) == Place{Potions, {3, 2}, {3, 2}}, "from the side it is the bottom row as well");
		}
		Check(AllReached(menu, MenuCursor::Mend(menu)), "every cell of the belt is still within reach");
		Check(MenuCursor::First(std::span(menu).subspan(1, 1)) == Place{Potions, {0, 2}, {0, 2}}, "alone in a menu it is entered at the bottom too");
	}
	{
		// Columns 0..9, rows 0..3: an armour at columns 1-2, rows 0-1, a spear at column 3, rows 0-2.
		const auto targets = Inventory({10, 4, {{1, 0, 2, 2}, {3, 0, 1, 3}}});
		Check(MenuCursor::First(targets) == Place{Head, {}, {}}, "a menu is entered at its top-most control");
		const auto* grid = MenuCursor::Find(targets, Items);
		Check(grid && MenuCursor::RectOf(*grid, {Items, {1, 0}, {2, 1}}) == Rect{150, 800, 200, 200}, "an item is drawn over all of its cells");
		Check(MenuCursor::RectOf(*grid, {Items, {9, 3}, {9, 3}}) == Rect{950, 1100, 100, 100}, "an empty cell is drawn as itself");
		Check(MenuCursor::RectOf(targets[0], {Head, {}, {}}) == Rect{450, 0, 200, 200}, "a control is drawn as itself");

		const auto onto = MenuCursor::Move(targets, {Items, {0, 0}, {0, 0}}, Direction::Right, false);
		Check(onto == Place{Items, {1, 0}, {1, 0}}, "inside a grid a step lands on the next item");
		const auto past = MenuCursor::Move(targets, onto, Direction::Right, false);
		Check(past == Place{Items, {3, 0}, {3, 0}}, "and the next passes over the rest of its cells");
		const auto cell = MenuCursor::Move(targets, {Items, {0, 0}, {0, 0}}, Direction::Right, true);
		Check(cell == Place{Items, {1, 0}, {1, 0}}, "with an item in hand a step is one cell");
		Check(MenuCursor::Move(targets, cell, Direction::Right, true) == Place{Items, {2, 0}, {2, 0}}, "and the next is the next cell, item or no item");

		const auto up = MenuCursor::Move(targets, {Items, {1, 0}, {2, 0}}, Direction::Up, false);
		Check(up.widget == Gloves, "a step up from the top row leaves the grid for what is above it");
		const auto down = MenuCursor::Move(targets, {Gloves, {}, {}}, Direction::Down, false);
		Check(down.widget == Items && down.anchor == GridJump::Cell{1, 0}, "a step down into the grid lands on what stands under the control");
		Check(down.travel.y == 0 && down.travel.x >= 1 && down.travel.x <= 2, "and enters it on the top row");
		const auto foot = MenuCursor::Move(targets, {Items, {3, 0}, {3, 2}}, Direction::Down, false);
		Check(foot == Place{Items, {3, 3}, {3, 3}}, "a step down from a tall item lands under it");
		Check(MenuCursor::Move(targets, foot, Direction::Down, false).widget == Gold, "a step down from the bottom row leaves the grid");
		const auto back = MenuCursor::Move(targets, {Close, {}, {}}, Direction::Up, false);
		Check(back == Place{Items, {9, 3}, {9, 3}}, "a step up into the grid enters it on the bottom row, above the control");
		Check(MenuCursor::Move(targets, {Head, {}, {}}, Direction::Up, false) == Place{Head, {}, {}}, "nothing lies past the top of the menu");
		Check(MenuCursor::Move(targets, {99, {}, {}}, Direction::Down, false) == MenuCursor::First(targets), "a cursor on nothing enters the menu");
	}
	{
		auto targets = Inventory({10, 4, {{1, 0, 2, 2}}});
		const Place on{Items, {1, 0}, {2, 1}};
		Check(MenuCursor::Settle(targets, on) == on, "a place that still stands is kept");
		const Place lower{Items, {2, 1}, {2, 1}};
		Check(MenuCursor::Settle(targets, lower, true) == lower, "with an item in hand the cell inside an item is kept");
		Check(MenuCursor::Settle(targets, lower) == Place{Items, {1, 0}, {2, 1}}, "with none, the item covering it is the place");
		targets[10].grid.items.clear();
		Check(MenuCursor::Settle(targets, on) == Place{Items, {2, 1}, {2, 1}}, "with the item gone the cursor is on the cell it stood on");
		targets[10].grid = {3, 1, {}};
		Check(MenuCursor::Settle(targets, on) == Place{Items, {2, 0}, {2, 0}}, "in a smaller grid it is on the nearest cell there is");
		targets.erase(targets.begin() + 10);
		Check(MenuCursor::Settle(targets, on).widget == 0, "with the grid gone the cursor is on nothing");
	}
	{
		// Two grids side by side, as the inventory beside the stash.
		uint32_t seed = 20260927;
		bool reached = true, unmended = true;
		for (int round = 0; round < 60; ++round) {
			auto targets = Inventory(Random(seed, 10, 4));
			targets.push_back({Stash, {1200, 200, 1000, 1000}, Random(seed, 10, 10)});
			reached &= AllReached(targets);
			unmended &= MenuCursor::Mend(targets).empty();
		}
		Check(reached, "every control, item and empty cell is reached from every other, in sixty menus filled at random");
		Check(unmended, "and none of them is given a step it does not need");
		const auto targets = [&] { auto made = Inventory({10, 4, {}}); made.push_back({Stash, {1200, 200, 1000, 1000}, {10, 10, {}}}); return made; }();
		const auto across = MenuCursor::Move(targets, {Items, {9, 1}, {9, 1}}, Direction::Right, false);
		Check(across == Place{Stash, {0, 7}, {0, 7}}, "a step from one grid into another keeps the height it was made at");
	}
	{
		// The shape of a skill tree: three columns with gaps, tabs beside them.
		std::vector<Target> targets;
		const int cells[][2] = {{0, 0}, {2, 0}, {1, 1}, {0, 2}, {2, 2}, {1, 3}, {2, 3}, {0, 4}, {1, 5}, {2, 5}};
		uintptr_t id = 1;
		for (const auto& cell : cells) targets.push_back({id++, {100 + cell[0] * 300, 100 + cell[1] * 250, 150, 150}, {}});
		for (int tab = 0; tab < 3; ++tab) targets.push_back({id++, {1100, 400 + tab * 300, 200, 250}, {}});
		targets.push_back({id++, {1150, 50, 80, 80}, {}});
		Check(AllReached(targets), "every skill, tab and button of a skill tree is reached from every other");
	}
	{
		// The Paladin's combat skills (class 3, page 1), where the first row has a
		// skill in columns 1 and 3 and the second row one in column 2.
		enum : uintptr_t { Sacrifice = 96, Smite = 97, HolyBolt = 101, Zeal = 106, Charge = 107, Vengeance = 111, BlessedHammer = 112,
			Conversion = 116, HolyShield = 117, FistOfTheHeavens = 121 };
		const auto targets = SkillPage(3, 1, 120);
		Check(targets.size() == 14, "a page of a skill tree has ten skills");
		Check(Step(targets, Sacrifice, Direction::Right) == HolyBolt,
			"a step to the right from row 1, column 1 lands on row 2, column 2 when row 1 has no skill in column 2");
		// Row 3 is drawn a little nearer to row 2 than row 1 is (176 against 182).
		Check(Step(targets, HolyBolt, Direction::Right) == Charge, "and the next lands in column 3, on the nearer of the two beside it");
		Check(Step(targets, Smite, Direction::Left) == HolyBolt && Step(targets, HolyBolt, Direction::Left) == Zeal,
			"and a step to the left lands in the column before in the same way");
		Check(Step(targets, Charge, Direction::Up) == Smite && Step(targets, Zeal, Direction::Up) == Sacrifice,
			"a step up keeps to the column");
		Check(Step(targets, Sacrifice, Direction::Down) == Zeal && Step(targets, Smite, Direction::Down) == Charge,
			"a step down keeps to the column that has a skill further down");
		Check(Step(targets, HolyBolt, Direction::Down) == BlessedHammer, "and passes a row that has none in that column");
		Check(Step(targets, BlessedHammer, Direction::Down) == FistOfTheHeavens && Step(targets, FistOfTheHeavens, Direction::Down) == FistOfTheHeavens,
			"down to the last row, past which nothing lies");
		Check(Step(targets, HolyShield, Direction::Left) == BlessedHammer || Step(targets, HolyShield, Direction::Left) == FistOfTheHeavens,
			"a step to the left from a row with no skill in column 2 lands in column 2");
	}
	{
		// Every page of every class, at each size a skill may be drawn at.
		bool reached = true, unmended = true;
		int pages = 0;
		for (const int size : {60, 96, 120, 160}) {
			for (int playerClass = 0; playerClass < Generated::SkillTreeClasses; ++playerClass) {
				for (int page = 1; page <= Generated::SkillTreePages; ++page) {
					const auto targets = SkillPage(playerClass, page, size);
					++pages;
					unmended &= MenuCursor::Mend(targets).empty();
					reached &= AllReached(targets);
				}
			}
		}
		Check(pages == 96, "eight classes have three pages each");
		Check(reached, "every skill of every page of every class is reached from every other, with the tabs and the close button");
		Check(unmended, "and by the arrows as they are: no page needs a step made for it");
	}
	{
		// Controls strewn at random: what the arrows alone miss is put within
		// their reach, and nothing they reached is lost by it.
		uint32_t seed = 927;
		const auto next = [&seed] { seed = seed * 1664525u + 1013904223u; return static_cast<int>((seed >> 8) % 2000); };
		int missing = 0, mended = 0;
		for (int round = 0; round < 400; ++round) {
			std::vector<Target> targets;
			const int count = 3 + next() % 12;
			for (int i = 0; i < count; ++i)
				targets.push_back({static_cast<uintptr_t>(i + 1), {next(), next(), 20 + next() % 200, 20 + next() % 100}, {},
					static_cast<uintptr_t>(next() % 3)});
			const auto all = MenuCursor::Everything(targets);
			const auto first = MenuCursor::First(targets);
			if (MenuCursor::Reachable(targets, first).size() == all.size()) continue;
			++missing;
			if (AllReached(targets, MenuCursor::Mend(targets))) ++mended;
		}
		Check(mended == missing, "in every menu laid out at random every place is reached from every other once it is mended");
	}
	{
		// A button in the middle of four skills: every step from a skill that
		// could land on it lands on a skill, so the arrows alone pass it by.
		enum : uintptr_t { TopLeft = 1, TopRight, LowLeft, LowRight, Button };
		const std::vector<Target> targets{{TopLeft, {0, 0, 50, 50}, {}, Skills}, {TopRight, {200, 0, 50, 50}, {}, Skills},
			{LowLeft, {0, 200, 50, 50}, {}, Skills}, {LowRight, {200, 200, 50, 50}, {}, Skills}, {Button, {100, 100, 50, 50}, {}}};
		Check(MenuCursor::Reachable(targets, MenuCursor::First(targets)).size() == 4, "a place the arrows alone do not reach");
		const auto links = MenuCursor::Mend(targets);
		Check(links.size() == 3, "is put within their reach by three steps made for it");
		Check(AllReached(targets, links), "and then every place is reached from every other");
		Check(MenuCursor::Move(targets, {TopLeft, {}, {}}, Direction::Right, false, links).widget == Button,
			"the step of the place nearest to it lands on it");
		Check(MenuCursor::Move(targets, {Button, {}, {}}, Direction::Right, false, links).widget == TopRight,
			"the same step again lands where that step landed before");
		Check(MenuCursor::Move(targets, {Button, {}, {}}, Direction::Left, false, links).widget == TopLeft, "and the step back returns");
	}
	{
		// The Warcries page as the live log drew it (2026-11-01): down from Howl
		// landed on the footer, put there by Mend because the tabs' down step
		// passed over the skills to the footer, a thing of no group like a tab.
		enum : uintptr_t { Cancel = 1, Tab0, Tab1, Tab2, Footer, Tree = 100 };
		std::vector<Target> targets{{Cancel, {2347, 144, 55, 56}, {}}, {Tab0, {1717, 244, 196, 66}, {}},
			{Tab1, {1916, 244, 196, 66}, {}}, {Tab2, {2113, 244, 196, 66}, {}}, {Footer, {1691, 1063, 648, 40}, {}}};
		const int column[] = {1799, 1974, 2147};
		const std::pair<int, int> cells[] = {{0, 335}, {2, 335}, {0, 456}, {1, 456}, {2, 574}, {0, 694}, {1, 814}, {2, 814}, {0, 931}, {1, 931}};
		uintptr_t skill = 10;
		for (const auto& [x, y] : cells) targets.push_back({skill++, {column[x], y, 86, 86}, {}, Tree});
		constexpr uintptr_t Howl = 10, FindPotion = 12, GrimWard = 18;
		Check(MenuCursor::Move(targets, {Tab0, {}, {}}, Direction::Down, false).widget == Howl, "down from a tab lands on the skill under it");
		const auto links = MenuCursor::Mend(targets);
		Check(MenuCursor::Move(targets, {Howl, {}, {}}, Direction::Down, false, links).widget == FindPotion,
			"down from the first skill lands on the skill below it, not on the footer");
		Check(MenuCursor::Move(targets, {GrimWard, {}, {}}, Direction::Down, false, links).widget == Footer, "the footer is below the last row");
		Check(AllReached(targets, links), "and every place of the page is reached from every other");
	}
	{
		enum : uintptr_t { Top = 1, Low, Hidden };
		const std::vector<Target> targets{{Top, {0, 0, 100, 100}, {}}, {Low, {0, 200, 100, 100}, {}}, {Hidden, {0, 0, 0, 0}, {}}};
		Check(MenuCursor::Mend(targets).empty(), "a thing that is not drawn is no place, and is not missed");
	}
	{
		// The options as the game draws them: rows run far below the screen, past the footer, behind a frame.
		enum : uintptr_t { Close = 1, Tabs, Accept, Default, Cancel, List = 50, Row = 100 };
		constexpr int Rows = 30, Pitch = 66, Scrolled = 10 * Pitch;
		const auto page = [&](int scroll) {
			std::vector<Target> targets{{Close, {1875, 90, 55, 56}, {}}, {Tabs, {1013, 188, 625, 80}, {3, 1, {}}},
				{Accept, {790, 1201, 313, 78}, {}}, {Default, {1123, 1201, 313, 78}, {}}, {Cancel, {1457, 1201, 313, 78}, {}}};
			targets[0].aside = true;
			for (int row = 0; row < Rows; ++row) {
				Target target{Row + static_cast<uintptr_t>(row), {1395, 348 + row * Pitch - scroll, 416, 48}, {}, List};
				target.frame = {1395, 270, 416, 837};
				targets.push_back(target);
			}
			return targets;
		};
		const auto top = page(0);
		const auto* first = MenuCursor::Find(top, Row);
		const auto* last = MenuCursor::Find(top, Row + Rows - 1);
		Check(first && MenuCursor::Beyond(*first) == 0, "a row inside its frame is in view");
		Check(last && MenuCursor::Beyond(*last) > 0, "a row under its frame lies beyond it, as a positive distance");
		const auto scrolled = page(Scrolled);
		const auto* gone = MenuCursor::Find(scrolled, Row);
		Check(gone && MenuCursor::Beyond(*gone) < 0, "a row over its frame lies beyond it, as a negative distance");
		Check(MenuCursor::First(top).widget == Tabs, "a menu is not entered on its way out");
		Check(MenuCursor::First(std::span(top).subspan(5)).widget == Row, "a list is entered on its first row");
		Check(MenuCursor::First(std::span(scrolled).subspan(5)).widget == Row + 9, "a scrolled list on its first row in view");
		std::vector<Target> onlyAside{top[0]};
		Check(MenuCursor::First(onlyAside).widget == Close, "a way out is entered when nothing else is there");
		// The row in view at the frame's foot, and the first one past it.
		uintptr_t foot = Row;
		for (const auto& target : top) if (target.group == List && MenuCursor::Beyond(target) == 0) foot = target.widget;
		Check(MenuCursor::Move(top, {foot, {}, {}}, Direction::Down, false).widget == foot + 1, "down from the last row in view goes on along the list");
		Check(MenuCursor::Move(top, {Tabs, {0, 0}, {0, 0}}, Direction::Down, false).widget == Row, "down from the tabs lands on the first row");
		Check(MenuCursor::Move(top, {Row, {}, {}}, Direction::Up, false).widget == Tabs, "up from the first row lands on the tabs");
		Check(MenuCursor::Move(top, {Default, {}, {}}, Direction::Up, false).widget == foot, "up from the footer lands on the last row in view, not on one under it");
		Check(MenuCursor::Move(top, {Row + 3, {}, {}}, Direction::Right, false).widget == Row + 3, "a row does not step aside to what lies more up or down than that way");
		// The end of the list, scrolled in: the footer is under it.
		const auto end = page((Rows - 12) * Pitch);
		Check(MenuCursor::Move(end, {Row + Rows - 1, {}, {}}, Direction::Down, false).widget < List,
			"down from the end of the list leaves it");
		Check(MenuCursor::Move(top, {Row + Rows - 1, {}, {}}, Direction::Down, false).widget == Cancel, "and from the end out of view, from the frame, to what lies under it");
		for (const auto& targets : {top, scrolled, end}) {
			const auto links = MenuCursor::Mend(targets);
			Check(links.empty(), "the arrows reach every row by themselves");
			Check(AllReached(targets, links), "and every place of the page from every other");
		}
	}
	{
		// The options' key list: three columns, rows drawn taller than they are apart, so each touches the next.
		enum : uintptr_t { List = 50, Name = 100, First = 200, Second = 300 };
		constexpr int Rows = 20, Pitch = 33;
		std::vector<Target> targets;
		const auto column = [&](uintptr_t id, int x, int width) {
			for (int row = 0; row < Rows; ++row) {
				Target target{id + static_cast<uintptr_t>(row), {x, 327 + row * Pitch, width, 38}, {}, List};
				target.frame = {x, 270, width, 800};
				targets.push_back(target);
			}
		};
		column(Name, 750, 340);
		column(First, 1090, 333);
		column(Second, 1431, 300);
		for (const uintptr_t start : {uintptr_t{Name}, uintptr_t{First}, uintptr_t{Second}})
			Check(MenuCursor::Move(targets, {start + 3, {}, {}}, Direction::Down, false).widget == start + 4
				&& MenuCursor::Move(targets, {start + 3, {}, {}}, Direction::Up, false).widget == start + 2, "up and down keep to a column of rows that touch");
		Check(MenuCursor::Move(targets, {Name + 3, {}, {}}, Direction::Right, false).widget == First + 3, "right keeps to the row");
		Check(MenuCursor::Move(targets, {Second + 3, {}, {}}, Direction::Left, false).widget == First + 3, "and left");
		// A heading across the three columns, as "Accessibility" among the keys: past it the walk stays in the first.
		constexpr uintptr_t Heading = 400;
		const int below = 327 + Rows * Pitch;
		Target heading{Heading, {737, below, 996, 33}, {}, List};
		heading.frame = {737, 270, 996, 800};
		targets.push_back(heading);
		Target under{Name + Rows, {750, below + Pitch, 340, 38}, {}, List}, key{First + Rows, {1090, below + Pitch, 333, 38}, {}, List};
		under.frame = {750, 270, 340, 800};
		key.frame = {1090, 270, 333, 800};
		targets.push_back(under);
		targets.push_back(key);
		Check(MenuCursor::Move(targets, {Heading, {}, {}}, Direction::Down, false).widget == Name + Rows, "down from a heading lands on the first column");
	}
	{
		// Tab's list: the stash's items first (its panel is further left), then the equipment worn
		// row by row, then the inventory's items in reading order; what holds nothing is skipped.
		constexpr uintptr_t InvPanel = 900, StashPanel = 901;
		auto targets = Inventory({10, 4, {{3, 0, 1, 3}, {1, 0, 2, 2}, {0, 2, 1, 1}}});
		for (auto& target : targets) {
			target.panel = InvPanel;
			target.listed = target.widget == Head || target.widget == ::Right || target.widget == Torso || target.widget == Belt || target.widget == Items;
		}
		Target stash{Stash, {-1200, 100, 1000, 1000}, {10, 10, {{2, 1, 1, 1}}}};
		stash.listed = true;
		stash.panel = StashPanel;
		targets.push_back(stash);
		const std::vector<Place> expected{{Stash, {2, 1}, {2, 1}}, {Head, {}, {}}, {::Right, {}, {}}, {Torso, {}, {}}, {Belt, {}, {}},
			{Items, {1, 0}, {1, 0}}, {Items, {3, 0}, {3, 0}}, {Items, {0, 2}, {0, 2}}};
		Check(MenuCursor::List(targets) == expected, "Tab's list is panel by panel, row by row, items in reading order");
		Check(MenuCursor::ListStep(targets, {Head, {}, {}}, 1) == Place{::Right, {}, {}}, "Tab goes to the next on the list");
		Check(MenuCursor::ListStep(targets, {Torso, {}, {}}, -1) == Place{::Right, {}, {}}, "Shift+Tab to the one before");
		Check(MenuCursor::ListStep(targets, {Items, {0, 2}, {0, 2}}, 1) == expected.front(), "past the last it goes round to the first");
		Check(MenuCursor::ListStep(targets, expected.front(), -1) == expected.back(), "and before the first to the last");
		Check(MenuCursor::ListStep(targets, {Gold, {}, {}}, 1) == expected.front()
			&& MenuCursor::ListStep(targets, {Gold, {}, {}}, -1) == expected.back(), "from what is not on the list, the first or the last");
		Check(MenuCursor::ListStep(targets, {Items, {2, 1}, {2, 1}}, 1) == expected.front(), "an empty cell is not on the list");
		const std::vector<Target> none{{Gold, {100, 1250, 300, 60}, {}}};
		Check(MenuCursor::ListStep(none, {Gold, {}, {}}, 1) == Place{Gold, {}, {}}, "with nothing listed the cursor stays");
	}
	{
		// Skills drawn a few pixels off their row still read as one row, left first.
		constexpr uintptr_t A = 950, B = 951, C = 952, D = 953;
		std::vector<Target> tree{{C, {300, 210, 60, 60}}, {B, {300, 0, 60, 60}}, {A, {100, 8, 60, 60}}, {D, {100, 200, 60, 60}}};
		for (auto& skill : tree) { skill.listed = true; skill.group = 1; skill.panel = 1; }
		const std::vector<Place> read{{A, {}, {}}, {B, {}, {}}, {D, {}, {}}, {C, {}, {}}};
		Check(MenuCursor::List(tree) == read, "a skill tree is listed row by row, left first");
	}
	{
		// Empty character list (issue #17, measured 2026-12-20): drop the panel's idle scrollbar
		// so entering CharacterSelectPanel lands on CreateCharacter and every arrow path reaches it.
		constexpr uintptr_t MainPanel = 1, RibbonPanel = 2, SelectPanel = 3, StatsPanel = 4;
		constexpr uintptr_t QuickPlay = 10, LoaderSettings = 11, Tcp = 12, Notification = 13;
		constexpr uintptr_t SettingsBtn = 20, Cinematics = 21, Credits = 22, ExitBtn = 23;
		constexpr uintptr_t CreateChar = 30, DeleteChar = 31, ConvertChar = 32;
		constexpr uintptr_t Bar = 33, UpBtn = 34, DownBtn = 35;
		const auto make = [](uintptr_t w, Rect r, uintptr_t panel, bool aside = false, bool bar = false) {
			Target t{w, r, {}};
			t.panel = panel;
			t.aside = aside;
			t.scrollBar = bar;
			return t;
		};
		std::vector<Target> menu{
			make(QuickPlay, {807, 1243, 406, 96}, MainPanel),
			make(LoaderSettings, {978, 1345, 61, 58}, MainPanel, true),
			make(Tcp, {1347, 1243, 406, 96}, MainPanel),
			make(Notification, {1920, 43, 85, 85}, MainPanel, true),
			make(SettingsBtn, {110, 547, 313, 78}, RibbonPanel),
			make(Cinematics, {110, 640, 313, 78}, RibbonPanel),
			make(Credits, {110, 733, 313, 78}, RibbonPanel),
			make(ExitBtn, {110, 827, 313, 78}, RibbonPanel),
			make(CreateChar, {2136, 1210, 313, 78}, SelectPanel),
			make(DeleteChar, {2186, 1320, 61, 58}, SelectPanel),
			make(ConvertChar, {2335, 1320, 62, 58}, SelectPanel),
			make(Bar, {2489, 68, 16, 1105}, SelectPanel, false, true),
			make(UpBtn, {2489, 52, 17, 16}, SelectPanel, false, true),
			make(DownBtn, {2489, 1173, 17, 16}, SelectPanel, false, true),
		};
		const auto drop = MenuCursor::IdleScrollBars(menu);
		Check(drop.size() == menu.size(), "IdleScrollBars matches target count");
		std::vector<Target> clean;
		for (size_t i = 0; i < menu.size(); ++i) {
			Check(drop[i] == (menu[i].widget == Bar || menu[i].widget == UpBtn || menu[i].widget == DownBtn),
				"only empty character list's scrollbar and arrows are dropped");
			if (!drop[i]) clean.push_back(menu[i]);
		}
		std::vector<Target> selectOwn;
		for (const auto& t : clean) if (t.panel == SelectPanel && !t.aside) selectOwn.push_back(t);
		Check(MenuCursor::First(selectOwn).widget == CreateChar, "empty character list enters on CreateCharacter");
		Check(AllReached(clean, MenuCursor::Mend(clean)), "every place on empty main menu is reachable");
		Check(Step(clean, ExitBtn, Direction::Right) == QuickPlay, "Exit right reaches QuickPlay");
		Check(Step(clean, QuickPlay, Direction::Right) == Tcp, "QuickPlay right reaches TCP");
		Check(Step(clean, Tcp, Direction::Right) == CreateChar, "TCP right reaches CreateCharacter");
		Check(Step(clean, Notification, Direction::Down) == CreateChar, "Notification down reaches CreateCharacter");
		Check(Step(clean, Notification, Direction::Right) == CreateChar, "Notification right reaches CreateCharacter");

		// Advanced Stats has only its scrollbar and an aside Close button, so its bar is kept.
		std::vector<Target> stats{
			make(100, {765, 160, 36, 1233}, StatsPanel, false, true),
			make(101, {791, 10, 60, 60}, StatsPanel, true, false),
		};
		const auto statsDrop = MenuCursor::IdleScrollBars(stats);
		Check(statsDrop == std::vector<bool>{false, false}, "scrollbar kept when it is the panel's only non-aside control");
	}
	Passed();
	return 0;
}
