#pragma once

#include <cstdint>

// A way out used again before the game has finished taking the first one closed the
// game (a tester, 2026-12-13: a town portal pressed twice). docs/keyboard-actions.md
namespace D2RAccess::WarpGuard {
inline constexpr uint64_t WaitMs = 5000;   // the longest a use waits for its level change
inline constexpr uint64_t SettleMs = 3000; // after a level or act change, before another way out is taken

// A way out was used at `usedMs` (0: none yet); the level or act last changed at `changedMs`.
constexpr bool Busy(uint64_t now, uint64_t usedMs, uint64_t changedMs) {
	if (changedMs && now < changedMs + SettleMs) return true;
	if (!usedMs) return false;
	return changedMs < usedMs && now < usedMs + WaitMs;
}
}
