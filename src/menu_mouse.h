#pragma once

#include "native_ui.h"

#include <cstdint>

// The mouse as the keyboard's hand in a menu. In keyboard mode every act in a
// menu is a mouse act to the game: a click on a button or a tab, a click on an
// item to pick it up, a click with Shift or Ctrl held to equip or sell it. The
// mod puts the pointer on what its own cursor is on and clicks there, as the
// user's Diablo mod does (the user, 2026-09-27). docs/keyboard-play.md
//
// A click is a press and a release some frames apart, and a pointer that was
// just moved is clicked only after the game has seen the move: the steps are
// kept in a short queue that Tick works through. UI thread only.
namespace D2RAccess::MenuMouse {
enum class Button { Left, Right };

// True when a point of the game's UI canvas lies within the addressable bounds (the window's client
// rect, or D2R's clamped 1280x720 UiCanvas when native window mouse dispatch is verified) and the game
// window is in front: the real pointer never leaves the window.
bool Within(NativeUi::Cell point);
// The foreground game window's client size in physical pixels; zero while not in front.
NativeUi::Cell ClientSize();
// True when the last Place targeted a clipped UiCanvas control through native window mouse dispatch.
bool Direct();
// A small rectangle in the client's bottom-left corner; no size while the game is not in front.
NativeUi::Rect BottomCorner();
// True when the pointer stands on a point of the game's client pixels.
bool At(NativeUi::Cell point);
// Whether the game moves the pointer when asked: put a step beside `point`, then back on it.
// For a pointer that may stand on the point already where the layout's units are not pixels
// (legacy graphics, docs/legacy-graphics.md). The pointer ends on the point.
bool Answers(NativeUi::Cell point);
// The pointer on the middle of the rectangle, now, or on the part of it nearest the middle that a
// screen shows: a window can hang off the screen (2026-11-03, a game at 307,133 and 2560 wide).
// When the control lies outside the client rect on a window smaller than D2R's 1280x720 UiCanvas,
// falls back to native window mouse dispatch when verified. False when none of it can be reached.
bool Place(const NativeUi::Rect& rect);
// A move of two pixels and back, as a hand on the mouse makes: Place moves the
// pointer without an input event, and the game kept its hover where it was.
// MEASURED 2026-09-28: skills showed no tooltip and took no F-key until this
// (the user: "key binding is working now"); a waypoint was read with the Close
// button's tooltip. A relative move of one count changed nothing (03:25).
// Given after every landing of the cursor.
void Nudge();
// A click where the pointer is. With a key, the button stays down until that key is let go:
// the game's press-and-hold buttons see the hold (deleting a character).
void Click(Button button, int heldBy = 0);
// The pointer on the rectangle, a click there, and the pointer back on
// `after` when that has any size: a key that presses a button for the player.
void ClickAt(const NativeUi::Rect& rect, Button button, const NativeUi::Rect& after = {}, int heldBy = 0);
// The pointer on the rectangle and the wheel turned there, up for a positive number of notches.
void WheelAt(const NativeUi::Rect& rect, int notches);
// The pointer on the rectangle once every step that waits is done.
void PlaceAfter(const NativeUi::Rect& rect);
// True while steps wait: what the pointer is on is about to change.
bool Busy();
void Tick(uint64_t now);
void Reset();
}
