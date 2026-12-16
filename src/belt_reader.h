#pragma once
#include "native_ui.h"
#include <string>
namespace D2RL { struct PluginContext; }
// What a belt cell says: its D-pad button, or its key while the keyboard has the menu, its row and
// how many items its column holds. docs/belt.md
namespace D2RAccess::BeltReader {
// BeltWidget's position routine divides the slot by four (0x22708A..0x22709A).
inline constexpr int Columns = 4, Rows = NativeUi::BeltSlots / Columns;
struct Readout {
	NativeUi::BeltSlot item;
	uintptr_t automatic = 0; // the inventory potion drawn in an empty bottom cell
	std::string location, summary;
};
std::string Location(int slot);
// Said as an item is put into a cell no key reaches: above the bottom row, in a column whose bottom
// cell is empty. Empty otherwise, and while either cell cannot be read.
std::string OutOfReach(uintptr_t widget);
Readout Read(const D2RL::PluginContext* context, uintptr_t widget);
}
