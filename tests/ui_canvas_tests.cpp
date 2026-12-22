#include "ui_canvas.h"
#include "test_support.h"

using namespace D2RAccess;

int main() {
	// 1024x768 with direct dispatch enabled: canvas widens to 1280x768.
	const UiCanvas::Size small{1024, 768};
	const auto directBounds = UiCanvas::Bounds(small, true);
	Check(directBounds.width == 1280 && directBounds.height == 768, "1024x768 direct bounds expand width to 1280");
	Check(UiCanvas::Clipped(small), "1024x768 is clipped");
	Check(UiCanvas::Contains(small, 961, 45), "notification button inside 1024x768 client");
	Check(UiCanvas::Contains(directBounds, 1137, 666), "CreateCharacter center inside 1280x768 canvas");
	Check(UiCanvas::Contains(directBounds, 1097, 719), "DeleteCharacter center inside 1280x768 canvas");
	Check(UiCanvas::Contains(directBounds, 1176, 719), "ConvertCharacter center inside 1280x768 canvas");
	Check(!UiCanvas::Contains(directBounds, 1137, -130), "negative y outside 1280x768 canvas");
	Check(!UiCanvas::Contains(directBounds, 1280, 666), "x at right edge outside 1280x768 canvas");
	Check(!UiCanvas::Contains(directBounds, 1137, 2343), "scrolled-out y outside 1280x768 canvas");

	// 1024x768 without direct dispatch: stays clamped to physical client rect.
	const auto plainBounds = UiCanvas::Bounds(small, false);
	Check(plainBounds.width == 1024 && plainBounds.height == 768, "1024x768 without direct dispatch keeps client bounds");
	Check(!UiCanvas::Contains(plainBounds, 1137, 666), "CreateCharacter outside 1024x768 without direct dispatch");

	// 800x600 with direct dispatch enabled: both axes expand to 1280x720.
	const UiCanvas::Size tiny{800, 600};
	const auto tinyBounds = UiCanvas::Bounds(tiny, true);
	Check(tinyBounds.width == 1280 && tinyBounds.height == 720, "800x600 direct bounds expand to 1280x720");
	Check(UiCanvas::Clipped(tiny), "800x600 is clipped");

	// Normal sizes at or above 1280x720 are unclipped and unchanged.
	for (const UiCanvas::Size normal : {UiCanvas::Size{1280, 720}, UiCanvas::Size{1920, 1080}, UiCanvas::Size{2560, 1440}}) {
		const auto bounds = UiCanvas::Bounds(normal, true);
		Check(bounds.width == normal.width && bounds.height == normal.height, "normal size keeps exact bounds");
		Check(!UiCanvas::Clipped(normal), "normal size is not clipped");
	}

	// Degenerate sizes produce empty bounds and are not reported as clipped.
	for (const UiCanvas::Size invalid : {UiCanvas::Size{0, 0}, UiCanvas::Size{-100, 768}, UiCanvas::Size{1024, -1}}) {
		const auto boundsOn = UiCanvas::Bounds(invalid, true);
		const auto boundsOff = UiCanvas::Bounds(invalid, false);
		Check(boundsOn.width == 0 && boundsOn.height == 0, "degenerate size with direct dispatch returns empty bounds");
		Check(boundsOff.width == 0 && boundsOff.height == 0, "degenerate size without direct dispatch returns empty bounds");
		Check(!UiCanvas::Clipped(invalid), "degenerate size is not clipped");
		Check(!UiCanvas::Contains(boundsOn, 0, 0), "empty bounds contain nothing");
	}

	Passed();
	return 0;
}
