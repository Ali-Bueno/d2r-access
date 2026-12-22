#include "native_skill_navigation.h"
#include "native_memory.h"
#include "native_cursor_gesture.h"
#include "native_widgets.h"
#include "async_log.h"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <vector>

namespace D2RAccess::NativeSkillNavigation {
namespace {
// D2R 3.3.93787. Native cursor update/reset, cursor positioning, and the
// FocusableWidget selection contract are derived in docs/controller-navigation.md.
constexpr uintptr_t CursorUpdateRva = 0x234820, CursorResetRva = 0x2347B0;
constexpr uintptr_t CursorPositionRva = 0x14F690, SelectRva = 0x876CA0;
constexpr uintptr_t RefreshHoverRva = 0x8676E0; // stock cursor commit 0x2346C0 calls this after positioning
// Native window mouse event queue (0x120A2F0, identical in 1.3.0-beta and 1.3.1-beta 3.4.95041 dumps).
constexpr uintptr_t WindowEventRva = 0x120A2F0;
constexpr size_t WindowEventSize = 392;
constexpr uint64_t WindowEventHash = 0x3DA43F85ADF4A221ULL;
constexpr uint32_t MouseDownEvent = 0x0A, MouseMoveEvent = 0x0B, MouseWheelEvent = 0x0C, MouseUpEvent = 0x0E;
// UpdateMousePos (0x14FAE0, identical in 1.3.0-beta and 1.3.1-beta 3.4.95041 dumps) clamps
// [0x2A886F0]/[0x2A886F4] to the client rect even after 0x7F350 leaves canvas coordinates intact.
constexpr uintptr_t MousePosUpdateRva = 0x14FAE0;
constexpr size_t MousePosUpdateSize = 161;
constexpr uint64_t MousePosUpdateHash = 0xC8469BCED48CB931ULL;
constexpr uint8_t MousePosUpdatePrefix[] = {
	0x48, 0x83, 0xEC, 0x28, 0x8B, 0x05, 0x06, 0x8C, 0x93, 0x02,
	0x44, 0x8B, 0x05, 0x03, 0x8C, 0x93, 0x02
};
constexpr size_t MouseLoadXDisp = 0x06, MouseLoadXEnd = 0x0A;
constexpr size_t MouseLoadYDisp = 0x0D, MouseLoadYEnd = 0x11;
constexpr size_t MouseStoreXDisp = 0x13, MouseStoreXEnd = 0x17;
constexpr size_t MouseStoreYDisp = 0x19, MouseStoreYEnd = 0x1D;
constexpr size_t FocusManagerOffset = 0xD0; // 0x846020
constexpr size_t FocusRectSlot = 0x80, SelectSlot = 0xA0, OwnerPanelOffset = 0x550;
constexpr uint8_t UpdatePrefix[] = {0x40, 0x53, 0x57, 0x48, 0x83, 0xEC, 0x48, 0x48, 0x8B, 0xDA, 0x48, 0x8B, 0xF9};
struct Rect { int x, y, width, height; };
struct Point { int x, y; };
uintptr_t g_base = 0;
uintptr_t g_activeInput = 0;
uintptr_t g_windowEvent = 0;
uintptr_t g_mouseX = 0, g_mouseY = 0;
void* g_origMousePos = nullptr;
std::atomic<int> g_directCanvasW{0}, g_directCanvasH{0};
// Begin-edit, what the game's own A on a focused text box calls (0x88BDC5): it makes the
// box the active editor and opens the game's text entry panel. docs/multiplayer.md
constexpr uintptr_t BeginEditRva = 0x88C810, IsEditingRva = 0x88B180;
constexpr size_t BeginEditStoreDisplacement = 0x31, BeginEditStoreEnd = 0x35;
constexpr size_t FocusedWidgetOffset = 0x190; // FocusManager's focused widget (HasFocus 0x876160)
constexpr size_t InputEnabledOffset = 0x589;  // a text box's input switch, 1 from its constructor (0x886E20)
uintptr_t g_beginEdit = 0;
void* g_original = nullptr;
std::atomic<bool> g_hold{false};

bool Verify(uintptr_t base, uintptr_t rva, size_t size, uint64_t expected) {
	std::vector<uint8_t> bytes(size);
	if (!NativeMemory::Copy(base + rva, bytes.data(), bytes.size())) return false;
	// FNV-1a of each complete function in the analyzed live image.
	uint64_t hash = 14695981039346656037ULL;
	for (const auto byte : bytes) hash = (hash ^ byte) * 1099511628211ULL;
	return hash == expected;
}

void UpdateCursor(uintptr_t cursor, uint64_t now) {
	if (NativeCursorGesture::Intercept(cursor, g_hold.load(),
		reinterpret_cast<NativeCursorGesture::ResetFn>(g_base + CursorResetRva))) return;
	if (g_original) reinterpret_cast<void(*)(uintptr_t, uint64_t)>(g_original)(cursor, now);
}
bool ReadRectAt(uintptr_t widget, uint64_t selection, Rect& rect) noexcept {
	uintptr_t vtable = 0, function = 0;
	if (!NativeMemory::Peek(widget, vtable) || !NativeMemory::Peek(vtable + FocusRectSlot, function)
		|| !NativeMemory::Executable(function)) return false;
	__try {
		reinterpret_cast<Rect*(*)(uintptr_t, Rect*, uint64_t)>(function)(widget, &rect, selection);
		return rect.width > 0 && rect.height > 0;
	} __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool ReadRect(uintptr_t widget, Rect& rect) noexcept {
	uintptr_t vtable = 0, function = 0;
	if (!NativeMemory::Peek(widget, vtable) || !NativeMemory::Peek(vtable + FocusRectSlot, function)
		|| !NativeMemory::Executable(function)) return false;
	__try {
		reinterpret_cast<Rect*(*)(uintptr_t, Rect*, uint64_t)>(function)(widget, &rect, NativeUi::FocusSelection(widget));
		return rect.width > 0 && rect.height > 0;
	} __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool SelectNative(uintptr_t widget, const Rect& rect, uint64_t selection) noexcept {
	uintptr_t manager = 0;
	const auto panels = NativeWidgets::PanelManager();
	if (!panels || !NativeMemory::Peek(panels + FocusManagerOffset, manager) || !manager) return false;
	__try {
		const Point center{rect.x + rect.width / 2, rect.y + rect.height / 2};
		reinterpret_cast<void(*)(Point)>(g_base + CursorPositionRva)(center);
		// Match the stock cursor commit: recompute hover and its notifications,
		// so tooltips/actions follow this target even while cursor travel is held.
		reinterpret_cast<void(*)(uintptr_t, bool)>(g_base + RefreshHoverRva)(manager, false);
		return reinterpret_cast<bool(*)(uintptr_t, uint64_t)>(g_base + SelectRva)(widget, selection);
	} __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool SendWindowEvent(void* window, uint32_t type, int64_t param, NativeUi::Cell point) noexcept {
	if (!g_windowEvent || !window) return false;
	__try {
		reinterpret_cast<void(*)(HWND, uint32_t, int64_t, int64_t, int64_t, uint64_t)>(g_windowEvent)(
			static_cast<HWND>(window), type, param, static_cast<int64_t>(point.x), static_cast<int64_t>(point.y), 0);
		return true;
	} __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void UpdateMousePos(int x, int y) {
	if (g_origMousePos) reinterpret_cast<void(*)(int, int)>(g_origMousePos)(x, y);
	const int w = g_directCanvasW.load(std::memory_order_relaxed);
	const int h = g_directCanvasH.load(std::memory_order_relaxed);
	if (w > 0 && h > 0 && g_mouseX && g_mouseY) {
		*reinterpret_cast<int32_t*>(g_mouseX) = std::clamp(x, 0, w - 1);
		*reinterpret_cast<int32_t*>(g_mouseY) = std::clamp(y, 0, h - 1);
	}
}
}
bool Initialize(const D2RL::PluginContext* context) {
	g_base = 0;
	g_activeInput = 0;
	g_windowEvent = 0;
	g_mouseX = 0;
	g_mouseY = 0;
	g_origMousePos = nullptr;
	g_directCanvasW = 0;
	g_directCanvasH = 0;
	g_hold = false;
	NativeCursorGesture::ResetTracking();
	if (!context || !NativeWidgets::SupportsTree()) return false;
	const auto base = context->exeBase;
	int32_t loadXDisp = 0, loadYDisp = 0, storeXDisp = 0, storeYDisp = 0;
	const bool mouseCodeOk = Verify(base, WindowEventRva, WindowEventSize, WindowEventHash)
		&& Verify(base, MousePosUpdateRva, MousePosUpdateSize, MousePosUpdateHash)
		&& NativeMemory::Peek(base + MousePosUpdateRva + MouseLoadXDisp, loadXDisp)
		&& NativeMemory::Peek(base + MousePosUpdateRva + MouseLoadYDisp, loadYDisp)
		&& NativeMemory::Peek(base + MousePosUpdateRva + MouseStoreXDisp, storeXDisp)
		&& NativeMemory::Peek(base + MousePosUpdateRva + MouseStoreYDisp, storeYDisp);
	uintptr_t mouseX = 0, mouseY = 0;
	bool mouseHookOk = false;
	if (mouseCodeOk) {
		mouseX = base + MousePosUpdateRva + MouseLoadXEnd + loadXDisp;
		mouseY = base + MousePosUpdateRva + MouseLoadYEnd + loadYDisp;
		const uintptr_t storeX = base + MousePosUpdateRva + MouseStoreXEnd + storeXDisp;
		const uintptr_t storeY = base + MousePosUpdateRva + MouseStoreYEnd + storeYDisp;
		if (storeX == mouseX && storeY == mouseY && mouseY == mouseX + sizeof(int32_t)) {
			mouseHookOk = context->InstallInlineHook(MousePosUpdateRva, MousePosUpdatePrefix, sizeof(MousePosUpdatePrefix),
				reinterpret_cast<void*>(&UpdateMousePos), &g_origMousePos) && g_origMousePos != nullptr;
		}
	}
	if (mouseHookOk) {
		g_windowEvent = base + WindowEventRva;
		g_mouseX = mouseX;
		g_mouseY = mouseY;
		AsyncLog::Info(context, "[menu-mouse] Verified native window mouse event dispatch and canvas unclamping.");
	} else {
		g_windowEvent = 0;
		g_mouseX = 0;
		g_mouseY = 0;
		g_origMousePos = nullptr;
		AsyncLog::Warn(context, "[menu-mouse] Native window mouse dispatch/unclamping unavailable; off-window controls stay out of reach.");
	}
	// D2RLoader 1.4.1-beta sends one call in each of CursorUpdate (+0x1A) and RefreshHover (+0x2B)
	// to its own D2RCore replacement of the game's 0x14E5C0 (a mode-flag test); nothing else differs
	// (2026-12-07, live bytes against the 1.3.1 dump). Hashes are those of the shipped loader.
	if (!Verify(base, CursorUpdateRva, 758, 0x8FACED44F48A9C99ULL)
		|| !Verify(base, CursorResetRva, 110, 0xC61EB6D7B85C9703ULL)
		|| !Verify(base, CursorPositionRva, 142, 0x516E55B8938F9F06ULL)
		|| !Verify(base, RefreshHoverRva, 2050, 0x92FFBAF6AFA0AB6CULL)
		|| !Verify(base, SelectRva, 209, 0xDBCE05A4C6AE6ED0ULL)) {
		AsyncLog::Warn(context, "[skill-grid] Native code mismatch; cursor navigation retained.");
		return false;
	}
	g_base = base;
	// InputTextBoxWidget's edit callback reads the active editor through this
	// RIP-relative load. Evidence and full-function fingerprint: docs/multiplayer.md.
	constexpr uintptr_t EditCallbackRva = 0x88C7C0;
	constexpr size_t EditLoadEnd = 18, EditDisplacement = 14;
	int32_t displacement = 0;
	if (Verify(base, EditCallbackRva, 70, 0xE6E4FE9DF7F4CE48ULL)
		&& NativeMemory::Peek(base + EditCallbackRva + EditDisplacement, displacement))
		g_activeInput = base + EditCallbackRva + EditLoadEnd + displacement;
	// Begin-edit stores the box into the same global: it must be the one read above.
	g_beginEdit = 0;
	if (g_activeInput && Verify(base, BeginEditRva, 997, 0x61E9713CE040AFD3ULL) && Verify(base, IsEditingRva, 93, 0xBB13CB571829536CULL)
		&& NativeMemory::Peek(base + BeginEditRva + BeginEditStoreDisplacement, displacement)
		&& base + BeginEditRva + BeginEditStoreEnd + displacement == g_activeInput)
		g_beginEdit = base + BeginEditRva;
	AsyncLog::InfoF(context, "[typing] Begin-edit %s.", g_beginEdit ? "verified" : "unavailable");
	if (!context->InstallInlineHook(CursorUpdateRva, UpdatePrefix, sizeof(UpdatePrefix), reinterpret_cast<void*>(&UpdateCursor), &g_original)) {
		g_base = 0;
		AsyncLog::Warn(context, "[skill-grid] Cursor hook unavailable; cursor navigation retained.");
		return false;
	}
	AsyncLog::Info(context, "[skill-grid] Verified cursor adapter installed.");
	return true;
}
bool Available() { return g_base != 0 && g_original != nullptr; }
void HoldCursor(bool hold) { g_hold = hold && Available(); }
NativeUi::Cell Position(uintptr_t widget) {
	Rect rect{};
	if (!Available() || !NativeUi::Visible(widget) || !ReadRect(widget, rect)) return {};
	return {rect.x + rect.width / 2, rect.y + rect.height / 2};
}
std::optional<NativeUi::Rect> FocusRect(uintptr_t widget) {
	uintptr_t vtable = 0, select = 0;
	Rect rect{};
	if (!Available() || !NativeUi::Visible(widget)
		|| !NativeMemory::Peek(widget, vtable) || !NativeMemory::Peek(vtable + SelectSlot, select)
		|| select != g_base + SelectRva || !ReadRect(widget, rect)) return std::nullopt;
	return NativeUi::Rect{rect.x, rect.y, rect.width, rect.height};
}
std::optional<NativeUi::Rect> RectAt(uintptr_t widget, uint64_t selection) {
	uintptr_t vtable = 0, select = 0;
	Rect rect{};
	if (!Available() || !NativeUi::Visible(widget)
		|| !NativeMemory::Peek(widget, vtable) || !NativeMemory::Peek(vtable + SelectSlot, select)
		|| select != g_base + SelectRva || !ReadRectAt(widget, selection, rect)) return std::nullopt;
	return NativeUi::Rect{rect.x, rect.y, rect.width, rect.height};
}
uintptr_t Owner(uintptr_t widget) {
	uintptr_t owner = 0;
	if (!widget || !NativeMemory::Peek(widget + OwnerPanelOffset, owner) || !NativeUi::Visible(owner)) return 0;
	return owner;
}
bool PlacePointer(NativeUi::Cell point) noexcept {
	if (!Available()) return false;
	// READ, 3.3.93787: out of controller mode 0x14F690 clamps nothing. It keeps the
	// point as the game's mouse position, turns it into window pixels (0x7F210)
	// and moves the real pointer there (0x120A280: ClientToScreen, SetCursorPos).
	// Then hover is recomputed from it, as the stock cursor commit 0x2346C0 does:
	// without that the game went on showing the tooltip of what the mouse was
	// last over (MEASURED 2026-09-28 09:08: "Kashya" on the list of skills, and
	// no skill's own tooltip, name only, the nudge sent every time).
	uintptr_t manager = 0;
	const auto panels = NativeWidgets::PanelManager();
	if (panels) (void)NativeMemory::Peek(panels + FocusManagerOffset, manager);
	__try {
		reinterpret_cast<void(*)(Point)>(g_base + CursorPositionRva)(Point{point.x, point.y});
		if (manager) reinterpret_cast<void(*)(uintptr_t, bool)>(g_base + RefreshHoverRva)(manager, false);
		return true;
	} __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool CanDispatchMouse() {
	return g_windowEvent != 0 && g_origMousePos != nullptr && g_mouseX != 0 && g_mouseY != 0;
}
void SetDirectMouseCanvas(NativeUi::Cell bounds) noexcept {
	const bool valid = bounds.x > 0 && bounds.y > 0;
	g_directCanvasW.store(valid ? bounds.x : 0, std::memory_order_relaxed);
	g_directCanvasH.store(valid ? bounds.y : 0, std::memory_order_relaxed);
}
bool DispatchMouseMove(void* window, NativeUi::Cell point) noexcept {
	return SendWindowEvent(window, MouseMoveEvent, 0, point);
}
bool DispatchMouseButton(void* window, bool right, bool down, NativeUi::Cell point) noexcept {
	return SendWindowEvent(window, down ? MouseDownEvent : MouseUpEvent, right ? 2 : 1, point);
}
bool DispatchMouseWheel(void* window, int notches, NativeUi::Cell point) noexcept {
	return SendWindowEvent(window, MouseWheelEvent, static_cast<int64_t>(notches) * WHEEL_DELTA, point);
}
std::optional<bool> TextEditing() {
	uintptr_t editor = 0;
	if (!Available() || !g_activeInput || !NativeMemory::Peek(g_activeInput, editor)) return std::nullopt;
	return editor != 0;
}
uintptr_t ActiveTextInput(uintptr_t panel) {
	uintptr_t editor = 0, owner = 0;
	if (!Available() || !g_activeInput || !panel || !NativeMemory::Peek(g_activeInput, editor) || !editor
		|| !NativeMemory::Peek(editor + OwnerPanelOffset, owner) || owner != panel || !NativeUi::Visible(editor)) return 0;
	return editor;
}
uintptr_t AnyActiveTextInput(uintptr_t& owner) {
	uintptr_t editor = 0;
	owner = 0;
	if (!Available() || !g_activeInput || !NativeMemory::Peek(g_activeInput, editor) || !editor
		|| !NativeMemory::Peek(editor + OwnerPanelOffset, owner) || !owner || !NativeUi::Visible(editor)) return 0;
	return editor;
}
namespace {
bool CallBeginEdit(uintptr_t box) noexcept {
	__try {
		reinterpret_cast<void(*)(uintptr_t)>(g_beginEdit)(box);
		return true;
	} __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
}
const char* BeginEdit(uintptr_t box) {
	if (!Available() || !g_beginEdit) return "begin-edit unavailable";
	uintptr_t editor = 0, manager = 0, focused = 0;
	uint8_t enabled = 0;
	const auto panels = NativeWidgets::PanelManager();
	if (!box || !NativeMemory::Peek(g_activeInput, editor)) return "unreadable";
	if (editor) return "another box is edited";
	if (!panels || !NativeMemory::Peek(panels + FocusManagerOffset, manager) || !manager
		|| !NativeMemory::Peek(manager + FocusedWidgetOffset, focused) || focused != box) return "the box does not have the game's focus";
	if (!NativeMemory::Peek(box + InputEnabledOffset, enabled) || !enabled) return "the box takes no input";
	if (!CallBeginEdit(box)) return "begin-edit faulted";
	return NativeMemory::Peek(g_activeInput, editor) && editor == box ? nullptr : "begin-edit left no editor";
}
bool SelectAt(NativeUi::Focus focus, uint64_t selection) {
	if (!Available() || !NativeUi::Visible(focus.panel) || !NativeUi::Visible(focus.widget)) return false;
	uintptr_t owner = 0, vtable = 0, select = 0;
	Rect rect{};
	if (!NativeMemory::Peek(focus.widget + OwnerPanelOffset, owner) || owner != focus.panel
		|| !NativeMemory::Peek(focus.widget, vtable) || !NativeMemory::Peek(vtable + SelectSlot, select)
		|| select != g_base + SelectRva || !ReadRectAt(focus.widget, selection, rect)) return false;
	return SelectNative(focus.widget, rect, selection);
}
bool Select(NativeUi::Focus focus) {
	if (!Available() || !NativeUi::Visible(focus.panel) || !NativeUi::Visible(focus.widget)) return false;
	uintptr_t owner = 0, vtable = 0, select = 0;
	Rect rect{};
	if (!NativeMemory::Peek(focus.widget + OwnerPanelOffset, owner) || owner != focus.panel
		|| !NativeMemory::Peek(focus.widget, vtable) || !NativeMemory::Peek(vtable + SelectSlot, select)
		|| select != g_base + SelectRva || !ReadRect(focus.widget, rect)) return false;
	return SelectNative(focus.widget, rect, NativeUi::FocusSelection(focus.widget));
}
}
