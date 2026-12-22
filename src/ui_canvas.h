#pragma once

#include <algorithm>

// D2R clamps its internal UI layout dimensions to at least 1280x720 (0x846230).
// On smaller windows, controls near the right or bottom edge still exist on the
// canvas outside the physical client rect; when native window mouse dispatch is
// verified, MenuMouse can address the full clamped canvas without moving the
// system pointer outside the game window.
namespace D2RAccess::UiCanvas {
inline constexpr int MinWidth = 1280;
inline constexpr int MinHeight = 720;

struct Size {
	int width = 0;
	int height = 0;
};

inline constexpr Size Bounds(Size client, bool canDispatchDirect) {
	if (client.width <= 0 || client.height <= 0) return {};
	if (!canDispatchDirect) return client;
	return {std::max(client.width, MinWidth), std::max(client.height, MinHeight)};
}

inline constexpr bool Contains(Size bounds, int x, int y) {
	return x >= 0 && y >= 0 && x < bounds.width && y < bounds.height;
}

inline constexpr bool Clipped(Size client) {
	return client.width > 0 && client.height > 0 && (client.width < MinWidth || client.height < MinHeight);
}
}
