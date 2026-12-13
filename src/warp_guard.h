#pragma once

#include <cstdint>

// A way out used again before the game has finished taking the first one closed the
// game (a tester, 2026-12-13: a town portal pressed twice). docs/keyboard-actions.md
namespace D2RAccess::WarpGuard {
inline constexpr uint64_t WaitMs = 5000;   // the longest a use waits for its level change
inline constexpr uint64_t SettleMs = 1500; // after the change, before another way out is taken

// A way out was used at `usedMs` (0: none yet); the level last changed at `changedMs`.
constexpr bool Busy(uint64_t now, uint64_t usedMs, uint64_t changedMs) {
	if (!usedMs) return false;
	return changedMs >= usedMs ? now < changedMs + SettleMs : now < usedMs + WaitMs;
}
}
