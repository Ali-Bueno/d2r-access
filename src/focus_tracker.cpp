#include "async_log.h"
#include "auto_detail.h"
#include "control_hints.h"
#include "focus_tracker.h"

#include "generated/panel_titles.h"
#include "generated/panel_widgets.h"
#include "character_saves.h"
#include "click_words.h"
#include "control_state.h"
#include "controller_text.h"
#include "display_modes.h"
#include "frontend_native_fallback.h"
#include "input_direction.h"
#include "localization.h"
#include "native_memory.h"
#include "native_ui.h"
#include "native_value_controls.h"
#include "native_value_controls.h"
#include "native_widgets.h"
#include "native_focus.h"
#include "native_skill_navigation.h"
#include "panel_state.h"
#include "interaction_reader.h"
#include "screen_reader.h"
#include "speech_strings.h"
#include "widgets.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace D2RAccess::FocusTracker {

namespace {

// Layout facts (game-data/global/ui/Layouts/Controller/FocusManagerHD.json):
// full-screen root, unanchored, one child "FocusIndicator".
constexpr const char*   FocusManagerPanelNames[] = { "FocusManager", "Controller/FocusManager" };
constexpr Widgets::Step FocusManagerRoot {};
constexpr Widgets::Step FocusIndicatorPath[] = { { "FocusIndicator", 0.0f, 0.0f } };

// Minimum share of a candidate's area the indicator must cover to count as a match.
constexpr double MinimumCoverage = 0.5;

// The indicator is polled at most this often: resolving it costs four loader
// calls, and menus do not move faster than this.
constexpr unsigned long long PollIntervalMs = 33;
constexpr unsigned long long NativeFallbackPollMs = 100;
// After a scroll message the game either moves the highlight (the indicator
// moves: cached rects stay valid) or, at the edge of the window, scrolls the
// rows under a still indicator. The rows have settled after this long; only
// then, and only if the indicator has not moved, are the nearby rects
// re-read (each read is a loader call that has cost up to 50 ms).
constexpr unsigned long long ScrollSettleMs = 120;
// When a list scrolls, the row now under the indicator came from one row
// away, so only cached rects within this many indicator heights of it are
// refreshed (each refresh is a loader tree walk); a miss refreshes them all.
constexpr int NearbyIndicatorHeights = 3;
// An indicator that matches nothing is usually in transition (moving between
// rows, a panel swapping in); only when it stays unmatched this long are all
// rects re-read, once. Every rect read is a loader tree walk, and re-reading
// a hundred widgets three times over stalled the game's UI thread for a
// second (measured 2026-09-15).
constexpr unsigned long long MissRetryMs = 300;
// Misses reported per run of misses. The tracker keeps retrying after
// this; it just stops saying so, so a page it cannot match costs a few
// lines rather than one per retry until the panel closes.
constexpr unsigned            MaxMissLogs = 4;
// A tick longer than this is logged with its cost, to catch such stalls.
constexpr double SlowTickMs = 30.0;

// Value controls declare no children in their layout, but the engine creates
// some at runtime. Measured 2026-09-14: a SettingsSliderWidget owns a child
// "Indicator" (the handle) whose x runs from the slider's left edge (0%) to
// slider.width - indicator.width (100%): Music at 187/417 = 45%, the advanced
// volumes at 417/417 = 100%. Toggles exposed no child.
constexpr const char* SliderWidgetType     = "SettingsSliderWidget";
constexpr const char* SliderIndicatorChild = "Indicator";

// Still probed once per control on its first update message, for the types
// whose state is not readable yet (toggles, dropdowns).
constexpr const char* ValueChildProbes[] = { "Indicator", "Handle", "Knob", "ValueText", "Value", "Text", "Label", "Toggle", "Checkbox", "Icon", "Image", "Selected", "Current", "Option", "Item", "List" };

// A value message is handled one UI update later: sliders so the layout has
// moved the handle, toggles/carousels so InputDirection::Poll has seen the
// press that caused the message (it happens in the same frame, before our tick).
struct PendingValue {
	const Generated::PanelWidgets* panel  = nullptr;
	const Generated::WidgetEntry*  widget = nullptr;
	std::optional<int>             before; // state index when the message arrived
};

// A dropdown opens a popup panel whose rows are clones of one template, all
// with the same name (DropdownListContentsHD.json). The highlighted option is
// the row under the focus indicator: its index is the indicator's distance
// from the first row in row heights.
constexpr const char* DropdownPopupPanel  = "DropdownListContents";
// A dropdown whose options are built at runtime declares this placeholder.
constexpr const char* DynamicStatesMarker = "?";
// The one runtime list we can rebuild: the display's modes (VideoOptionsPanel).
constexpr const char* ScreenResolutionWidget = "ScreenResolution";
// DropdownListContentsHD.json: rows live in ListWidget "Items", scrolled by
// ScrollControllerWidget "ScrollController". Measured 2026-09-15: the game
// clones ItemTemplate into 13 children of Items named "ListItem0".."ListItem12"
// (one per VISIBLE slot, recycled as the list scrolls), so no rect reveals
// which option a slot shows: the slot's own text is read from its native
// "TextBox" child (native_widgets.h). The press-tracked scroll below only
// keeps the option index for the dropdown's value when the text cannot be
// read: one press that left the indicator on the same row scrolled the list
// by one. It must follow within one update.
constexpr unsigned    PopupDirectionMaxAgeMs = 400;
constexpr const char* PopupSlotFormat        = "ListItem%d";
constexpr const char* PopupSlotItems         = "Items";
constexpr const char* PopupSlotTextBox       = "TextBox";
// Character list rows are the same kind of slots, with "Name" and
// "Level&Class" text boxes ("yarkey", "Bárbaro de niv. 1").
constexpr const char* CharacterListWidget    = "CharacterList";
constexpr const char* CharacterRowName       = "Name";
constexpr const char* CharacterRowDetail     = "Level&Class";
// Above the name once a difficulty is beaten ("Slayer"; a tester, 2026-10-30).
constexpr const char* CharacterRowTitle      = "Title";

// CharacterSelectPanelHD.json: the character list's rows are clones of one
// ListItemWidget template whose texts are set at runtime. Native focus supplies
// the actual clone; geometry and save order are the fallback.
constexpr const char* CharacterSelectPanelName = "CharacterSelectPanel";
constexpr const char* CharacterRowWidget       = "CharacterTemplate";
// The controller legend under the list (filled at runtime, unreadable) shows
// play on the A face button and delete on X (observed on an Xbox pad,
// 2026-09-15); the layout's QuickPlayButton text and DeleteCharacter tooltip
// name the actions.
struct LegendAction {
	const char* button;
	const char* textKey;
};
constexpr LegendAction CharacterRowActions[] = {
	{ "A", "PlayTab" },
	{ "X", "strDelete" },
};

// Screen hints, spoken once per visit. The glyphs are font codes: the index in
// Strings::Table::controllerButtons ("Menu" 5, "Y" 18) added to the first one.
constexpr uint32_t FirstControlGlyph = 0xE000;
constexpr uint32_t MenuGlyph         = FirstControlGlyph + 5;
constexpr uint32_t AGlyph            = FirstControlGlyph + 15;
constexpr uint32_t XGlyph            = FirstControlGlyph + 17;
constexpr uint32_t YGlyph            = FirstControlGlyph + 18;
constexpr const char* CharacterCreatePanelName = "CharacterCreatePanel";
// The list's first row is announced as the panel opens; the hint waits behind it.
// After this long on one character (a tester, 2026-10-15: for players still deciding).
constexpr uint64_t SelectHintDelayMs = 5000;

std::atomic<bool> g_screenHints { true };
std::string       g_hintPanel;
uint64_t          g_selectHintAt = 0; // when the character-select hint falls due, 0 when none
bool              g_nameHintSpoken = false;
bool              g_selectOpen = false;   // the character list is among the open panels
bool              g_selectHintSpoken = false; // since the list last opened
// What may be in front of the list while its hint is due: the link bar and the ribbon open over it.
constexpr std::string_view SelectScreenPanels[] = { "CharacterSelectPanel", "MainMenuLinks", "MainMenuButtonRibbon" };

std::string HintText(const char* format, uint32_t glyph) {
	const std::string_view button = ControllerText::Button(glyph);
	char                   phrase[200] {};
	std::snprintf(phrase, sizeof(phrase), format, std::string(button).c_str());
	return button.empty() ? std::string {} : std::string(phrase);
}

// Play, create and delete, in the tester's order (2026-10-14: nothing said what X and
// Start do; 2026-10-16: A first); with no character saved, only how to make one.
std::string SelectControls(bool none) {
	const auto& strings = Strings::Current();
	std::string hint;
	const auto add = [&hint](std::string part) {
		if (part.empty()) return;
		if (!hint.empty()) hint += ". ";
		hint += part;
	};
	if (!none) add(HintText(strings.hintPlayCharacter, AGlyph));
	add(HintText(none ? strings.hintNoCharacters : strings.hintNewCharacter, MenuGlyph));
	if (!none) add(HintText(strings.hintDeleteCharacter, XGlyph));
	return hint;
}

// Called every tick: speaks the character-select hint when due, only while the list is
// in front (a tester, 2026-10-17: it was heard in the lobby and in the game). Each
// character row arms it as it is read; an empty list, once as it opens. With
// characters it points to right stick up, where a row keeps the controls.
void TickScreenHints(const D2RL::PluginContext* context) {
	const std::string active(PanelState::Active());
	if (active != g_hintPanel) {
		g_hintPanel = active;
		if (active != CharacterCreatePanelName) g_nameHintSpoken = false;
	}
	const auto& open = PanelState::OpenPanels();
	const bool selectOpen = std::find(open.begin(), open.end(), CharacterSelectPanelName) != open.end();
	if (selectOpen != g_selectOpen) {
		g_selectOpen = selectOpen;
		g_selectHintSpoken = false;
		g_selectHintAt = selectOpen && CharacterSaves::Load(context).empty() ? GetTickCount64() + SelectHintDelayMs : 0;
	}
	const bool inFront = std::find(std::begin(SelectScreenPanels), std::end(SelectScreenPanels), active) != std::end(SelectScreenPanels);
	if (g_selectHintAt && (!inFront || g_selectHintSpoken)) g_selectHintAt = 0;
	if (g_selectHintAt == 0 || GetTickCount64() < g_selectHintAt) return;
	g_selectHintAt = 0;
	// The screen hints name controller buttons; keyboard mode navigates directly.
	if (!g_screenHints.load() || !selectOpen || ClickWords::Keyboard()) return;
	g_selectHintSpoken = true;
	const bool none = CharacterSaves::Load(context).empty();
	const std::string hint = none ? SelectControls(true) : std::string(Strings::Current().hintMoreControls);
	if (!hint.empty()) {
		D2RAccess::AsyncLog::InfoF(context, "[hint] %s", hint.c_str());
		ScreenReader::Speak(hint, false);
	}
}

// The name box on the create screen gets its hint the first time it has focus.
void NameFieldHint(const D2RL::PluginContext* context, const char* panel) {
	if (g_nameHintSpoken || !g_screenHints.load() || std::strcmp(panel, CharacterCreatePanelName) != 0) return;
	g_nameHintSpoken = true;
	if (const std::string hint = HintText(Strings::Current().hintRandomName, YGlyph); !hint.empty()) {
		D2RAccess::AsyncLog::InfoF(context, "[hint] %s", hint.c_str());
		ScreenReader::Speak(hint, false);
	}
}


// Widgets the game announces itself through a UI message that carries the
// selection (CharacterCreate:Hover <ClassKey>), so the focus tracker stays
// quiet on them instead of speaking their panel's title.
constexpr const char* MessageAnnouncedTypes[] = { "HDCharacterSelectorWidget" };
constexpr const char* DropdownPopupItem   = "ItemTemplate";
constexpr const char* DropdownWidgetType  = "DropdownListWidget";
constexpr const char* TextInputWidgetType = "InputTextBoxWidget";
constexpr const char* ToggleWidgetType    = "ToggleButtonWidget";
constexpr const char* CarouselWidgetType  = "CarouselWidget";
// A tab bar carries no label of its own in the layouts. What the player is
// standing on when focus lands there is a tab, so its text is the name --
// read live, the same way TabReader reads it.
constexpr const char* TabBarWidgetType    = "TabBarWidget";
constexpr const char* ButtonWidgetType    = "ButtonWidget";
// The Orifice in Tal Rasha's Chamber is the Imbue panel retitled; its button puts the staff in.
constexpr const char* OrificeTitleKey     = "OrificePanelTitle";
// Scroll plumbing: its layout name is not something to say aloud.
constexpr const char* InternalWidgetTypes[] = { "ScrollControllerWidget", "ScrollViewWidget", "ScrollSpeechWidget", "ScrollingSpeechWidget" };

// Controls the game disables depending on another control's state. The SDK
// cannot read the enabled flag, so the dependency observed in the game is
// recorded here (indices refer to the controlling widget's `states`).
struct DisabledWhen {
	const char* panel;
	const char* widget;
	const char* controller; // widget in the same panel whose state decides
	int         controllerIndex;
};
constexpr DisabledWhen DisabledWhenRules[] = {
	{ "VideoOptionsPanel", "ScreenResolution", "WindowMode", 1 }, // resolution is fixed in Fullscreen
};

// The popup shows a window of rows: once the highlight reaches the last
// visible row the list scrolls under a still indicator, so the option index is
// the visible row plus how far the list has scrolled.
struct DropdownSession {
	const Generated::PanelWidgets* panel      = nullptr;
	const Generated::WidgetEntry*  widget     = nullptr;
	std::string                    id;
	std::optional<int>             popupIndex;   // last option highlighted in the popup
	std::optional<int>             visibleRow;   // row under the indicator when it was read
	int                            scrollOffset = 0;
};
DropdownSession g_dropdown;
bool            g_popupWasActive = false;

// Widget type (from the layout JSON) -> spoken control role. Types not listed
// are spoken by label alone.
struct RoleMapping {
	const char* type;
	const char* Strings::Table::*role;
};
constexpr RoleMapping RoleMappings[] = {
	{ "ButtonWidget", &Strings::Table::roleButton },
	{ "ToggleButtonWidget", &Strings::Table::roleCheckbox },
	{ "DropdownListWidget", &Strings::Table::roleDropdown },
	{ "CarouselWidget", &Strings::Table::roleDropdown },
	{ "SettingsSliderWidget", &Strings::Table::roleSlider },
	{ "SliderWidget", &Strings::Table::roleSlider },
	{ "InputTextBoxWidget", &Strings::Table::roleTextField },
	{ "TabBarWidget", &Strings::Table::roleTabs },
	{ "FocusableListContainerWidget", &Strings::Table::roleList },
};

// A list the game names only internally, and the mod's word for it: the Chronicle's categories
// (ChronicleBaseListPanelHD.json, TabScrollViewContainer). No game string says "Categories".
struct ModLabel {
	const char* widget;
	const char* Strings::Table::* text;
};
constexpr ModLabel ModLabels[] = {
	{ "TabScrollViewContainer", &Strings::Table::categories },
};

struct Match {
	const Generated::PanelWidgets* panel  = nullptr;
	const Generated::WidgetEntry*  widget = nullptr;
	double                         score  = 0.0;
	// How much of the winning panel could be located at all. A miss with
	// few widgets resolved is a different fault from one with all of them.
	uint32_t                       resolved = 0, total = 0;
};

const char*                  g_focusManagerName = nullptr;
const Generated::PanelWidgets* g_lastMatchedPanel = nullptr; // checked first: focus usually stays in one panel
std::unordered_map<std::string, std::optional<Widgets::Rect>> g_rectCache; // widget id -> resolved rect (or failure)
std::optional<Widgets::Rect> g_lastIndicator;
unsigned long long           g_missSince   = 0;     // first tick the indicator matched nothing (0: matched)
bool                         g_missRetried = false; // the full re-read for this miss already happened
unsigned                     g_missLogged  = 0;     // misses reported since the last successful match
uintptr_t                    g_nativeMissWidget = 0; // last widget whose identity lookup was reported
std::string                  g_nativeMissPanel;      // last panel reported as having no focus at all
bool                         g_diagnostics = false; // see SetDiagnosticsEnabled
bool                         g_forceResolve = false; // content moved under a still indicator (scroll, panel change)
unsigned long long           g_scrollAt      = 0;     // tick of the last scroll message not yet settled (0: none)
std::optional<Widgets::Rect> g_indicatorAtScroll;      // where the indicator was when that message arrived
int                          g_scrollInputs = 0;     // ManualScrollInput messages since the last popup read
unsigned long long           g_lastPollTick = 0;
std::string                  g_lastAnnounced;
std::string                  g_lastNativeFallbackContext;
uintptr_t                    g_lastNativeToggleFocus = 0;
std::optional<bool>          g_lastNativeToggleState;
// A cataloged checkbox Settings.json does not hold (the Videos list's classic videos): its native
// state, said again when it changes while focused.
struct { uintptr_t widget = 0; bool toggled = false; } g_catalogToggle;
uintptr_t                    g_lastNativeValueFocus = 0;
std::string                  g_lastNativeValue;
uintptr_t                    g_lastNativeFallbackFocus = 0;
unsigned long long           g_lastNativeFallbackPoll = 0;
PendingValue                 g_pendingValue; // read on the next UI tick, after the layout updated

std::string WidgetId(const Generated::PanelWidgets& catalog, const Generated::WidgetEntry& widget) {
	return std::string(catalog.panel) + "/" + widget.name;
}

const Generated::WidgetEntry* FindWidget(const Generated::PanelWidgets& catalog, const char* name) {
	for (uint32_t i = 0; i < catalog.count; ++i) {
		if (std::strcmp(catalog.widgets[i].name, name) == 0) {
			return &catalog.widgets[i];
		}
	}
	return nullptr;
}

std::optional<Widgets::Rect> IndicatorRect() {
	if (g_focusManagerName != nullptr) {
		return Widgets::AbsoluteRect(g_focusManagerName, FocusManagerRoot, FocusIndicatorPath);
	}
	for (const char* name : FocusManagerPanelNames) {
		auto rect = Widgets::AbsoluteRect(name, FocusManagerRoot, FocusIndicatorPath);
		if (rect) {
			g_focusManagerName = name;
			return rect;
		}
	}
	return std::nullopt;
}

double Coverage(const Widgets::Rect& indicator, const Widgets::Rect& candidate) {
	if (candidate.width <= 0 || candidate.height <= 0) {
		return 0.0;
	}
	const int32_t left   = std::max(indicator.x, candidate.x);
	const int32_t top    = std::max(indicator.y, candidate.y);
	const int32_t right  = std::min(indicator.x + indicator.width, candidate.x + candidate.width);
	const int32_t bottom = std::min(indicator.y + indicator.height, candidate.y + candidate.height);
	if (right <= left || bottom <= top) {
		return 0.0;
	}
	const double overlap = static_cast<double>(right - left) * static_cast<double>(bottom - top);
	return overlap / (static_cast<double>(candidate.width) * static_cast<double>(candidate.height));
}

const Generated::PanelWidgets* Catalog(std::string_view panel) {
	for (const auto& entry : Generated::PanelCatalog) {
		if (panel == entry.panel) {
			return &entry;
		}
	}
	return nullptr;
}

// Screen-space rect of a catalog widget, applying the panel root's and each
// step's layout anchor. Resolving walks the widget tree by name through the
// loader on every call, so results are cached until the UI changes.
std::optional<Widgets::Rect> WidgetRect(const Generated::PanelWidgets& catalog, const Generated::WidgetEntry& widget) {
	const std::string id = WidgetId(catalog, widget);
	if (const auto cached = g_rectCache.find(id); cached != g_rectCache.end()) {
		return cached->second;
	}
	std::vector<Widgets::Step> steps;
	steps.reserve(widget.pathLength);
	for (uint32_t i = 0; i < widget.pathLength; ++i) {
		steps.push_back({ widget.path[i].name, widget.path[i].anchorX, widget.path[i].anchorY });
	}
	const Widgets::Step root { nullptr, catalog.rootAnchorX, catalog.rootAnchorY };
	const auto          rect = Widgets::AbsoluteRect(catalog.panel, root, steps);
	g_rectCache[id]          = rect;
	return rect;
}

double ElapsedMs(LARGE_INTEGER start) {
	static LARGE_INTEGER frequency = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f; }();
	LARGE_INTEGER        now;
	QueryPerformanceCounter(&now);
	return 1000.0 * static_cast<double>(now.QuadPart - start.QuadPart) / static_cast<double>(frequency.QuadPart);
}

// Drops cached rects near the indicator so the next Resolve re-reads them.
void RefreshNear(const Widgets::Rect& indicator) {
	const int32_t band    = std::max<int32_t>(indicator.height, 1) * NearbyIndicatorHeights;
	const int32_t centerY = indicator.y + indicator.height / 2;
	for (auto it = g_rectCache.begin(); it != g_rectCache.end();) {
		const auto& rect = it->second;
		if (!rect || std::abs((rect->y + rect->height / 2) - centerY) <= band) {
			it = g_rectCache.erase(it);
		} else {
			++it;
		}
	}
}

std::string Describe(const std::optional<Widgets::Rect>& rect) {
	char text[64] {};
	if (rect) {
		std::snprintf(text, sizeof(text), "%d,%d %dx%d", rect->x, rect->y, rect->width, rect->height);
	} else {
		std::snprintf(text, sizeof(text), "unresolved (%s)", Widgets::LastError());
	}
	return text;
}

int64_t Distance(const Widgets::Rect& a, const Widgets::Rect& b) {
	const int64_t dx = (a.x + a.width / 2) - (b.x + b.width / 2);
	const int64_t dy = (a.y + a.height / 2) - (b.y + b.height / 2);
	return dx * dx + dy * dy;
}

// Best-covered focusable widget across the open panels, most recent panel
// first. With `diagnostics`, logs per panel how many candidates resolved, the
// nearest one, and the first resolution error.
Match Resolve(const D2RL::PluginContext* context, const Widgets::Rect& indicator, bool diagnostics) {
	Match best;
	const auto& open = PanelState::OpenPanels();
	std::vector<const Generated::PanelWidgets*> order;
	// An open panel drawing nothing (the emote wheel, all game) cannot be under the highlight.
	const auto drawn = [](const Generated::PanelWidgets* catalog) {
		return !NativeUi::DrawsNothing(NativeWidgets::FindPanel(catalog->panel));
	};
	if (g_lastMatchedPanel != nullptr && std::find(open.begin(), open.end(), g_lastMatchedPanel->panel) != open.end()
		&& drawn(g_lastMatchedPanel)) {
		order.push_back(g_lastMatchedPanel);
	}
	for (auto it = open.rbegin(); it != open.rend(); ++it) {
		const Generated::PanelWidgets* catalog = Catalog(*it);
		if (catalog != nullptr && catalog != g_lastMatchedPanel && drawn(catalog)) {
			order.push_back(catalog);
		}
	}
	for (const Generated::PanelWidgets* catalog : order) {
		uint32_t                      resolved        = 0;
		const Generated::WidgetEntry* nearest         = nullptr;
		Widgets::Rect                 nearestRect {};
		int64_t                       nearestDistance = INT64_MAX;
		char                          firstError[160] {};
		for (uint32_t i = 0; i < catalog->count; ++i) {
			const Generated::WidgetEntry& widget = catalog->widgets[i];
			const auto                    rect   = WidgetRect(*catalog, widget);
			if (!rect) {
				if (firstError[0] == '\0') {
					std::snprintf(firstError, sizeof(firstError), "%s", Widgets::LastError());
				}
				continue;
			}
			++resolved;
			const int64_t distance = Distance(indicator, *rect);
			if (distance < nearestDistance) {
				nearestDistance = distance;
				nearest         = &widget;
				nearestRect     = *rect;
			}
			// A stacked layout (options table) lays out visible rows only:
			// when two siblings end up on the same spot, the earlier one was
			// hidden, so on a tie within a panel the later widget wins.
			const double score = Coverage(indicator, *rect);
			if (score > best.score || (score == best.score && score > 0.0 && best.panel == catalog)) {
				best = { catalog, &widget, score };
			}
		}
		if (diagnostics) {
			D2RAccess::AsyncLog::InfoF(context, "[focus]   %s (root %s, anchor %.1f,%.1f): %u/%u resolved; nearest %s at %d,%d %dx%d; first error: %s", catalog->panel,
				Describe(Widgets::PanelRect(catalog->panel)).c_str(), catalog->rootAnchorX, catalog->rootAnchorY, resolved, catalog->count,
				nearest != nullptr ? nearest->name : "-", nearestRect.x, nearestRect.y, nearestRect.width, nearestRect.height, firstError[0] != '\0' ? firstError : "none");
		}
		if (best.panel == catalog) {
			best.resolved = resolved;
			best.total    = catalog->count;
		}
		if (best.score >= MinimumCoverage) {
			break;
		}
	}
	return best;
}

std::vector<Widgets::Step> Steps(const Generated::WidgetEntry& widget) {
	std::vector<Widgets::Step> steps;
	steps.reserve(widget.pathLength + 1);
	for (uint32_t i = 0; i < widget.pathLength; ++i) {
		steps.push_back({ widget.path[i].name, widget.path[i].anchorX, widget.path[i].anchorY });
	}
	return steps;
}

// 0-100 from the handle position, or nothing when the control is not a slider
// or its handle cannot be resolved.
std::optional<int> SliderPercent(const Generated::PanelWidgets& catalog, const Generated::WidgetEntry& widget) {
	if (std::strcmp(widget.type, SliderWidgetType) != 0) {
		return std::nullopt;
	}
	const Widgets::Step        root { nullptr, catalog.rootAnchorX, catalog.rootAnchorY };
	std::vector<Widgets::Step> steps = Steps(widget);
	const auto                 track = Widgets::AbsoluteRect(catalog.panel, root, steps);
	steps.push_back({ SliderIndicatorChild, 0.0f, 0.0f });
	const auto handle = Widgets::AbsoluteRect(catalog.panel, root, steps);
	if (!track || !handle) {
		return std::nullopt;
	}
	const int32_t range = track->width - handle->width;
	if (range <= 0) {
		return std::nullopt;
	}
	const int32_t offset  = std::clamp(handle->x - track->x, 0, range);
	const double  percent = 100.0 * static_cast<double>(offset) / static_cast<double>(range);
	return static_cast<int>(percent + 0.5);
}

// The handle's place on the track is a percentage only on a slider from 0 to 100; on any other the
// number the game shows is the value (the resolution scale at 100 had its handle a third of the way).
std::string SliderText(int percent, uintptr_t widget);

std::string PercentText(int percent) {
	char text[16] {};
	std::snprintf(text, sizeof(text), "%d%%", percent);
	return text;
}

std::string SliderText(int percent, uintptr_t widget) {
	const std::string shown = NativeValueControls::Shown(widget);
	return shown.empty() || shown == std::to_string(percent) ? PercentText(percent) : shown;
}

// Every options screen the catalog carries: Gameplay, Video, Sound, Online
// Game, Loot Filter, Character. No other panel name contains the word.
bool IsOptionsPanel(const char* panel) {
	return panel != nullptr && std::string_view(panel).find("Options") != std::string_view::npos;
}

std::string TextForKey(const char* key) {
	return key != nullptr ? Localization::Text(key) : std::string {};
}

bool IsInternalWidget(const Generated::WidgetEntry& widget) {
	return std::any_of(std::begin(InternalWidgetTypes), std::end(InternalWidgetTypes), [&](const char* type) { return std::strcmp(widget.type, type) == 0; });
}

// A string the game fills in as it shows it (CharacterGameVersionTooltip: 'Create a "%s" version of
// your character.'): the widget's own copy when the game formatted it, else the placeholder filled
// with the choice of the dropdown beside it (a tester, 2026-11-02, heard the "%s").
constexpr std::string_view Placeholder = "%s";
std::string Formatted(std::string text, uintptr_t nativeWidget) {
	const size_t at = text.find(Placeholder);
	if (at == std::string::npos || nativeWidget == 0) return text;
	const NativeMemory::ReadScope scope;
	if (const std::string own = UiText::Clean(NativeWidgets::ReadText(nativeWidget)); !own.empty() && own.find(Placeholder) == std::string::npos) return own;
	for (const uintptr_t sibling : NativeUi::Children(NativeUi::Parent(nativeWidget))) {
		if (const std::string choice = UiText::Clean(NativeUi::DropdownText(sibling)); !choice.empty()) return text.replace(at, Placeholder.size(), choice);
	}
	return text;
}

// A widget labelled with its panel's layout title says the title the game gave the panel
// instead (PanelState::Titled); the Orifice's button says what it does. "" for any other.
std::string Retitled(std::string_view panel, const Generated::WidgetEntry& widget) {
	const std::string title = panel.empty() ? std::string {} : PanelState::TitleOf(panel);
	if (title.empty()) return {};
	const auto layout = std::ranges::find_if(Generated::PanelTitles, [&](const auto& entry) { return panel == entry.panel; });
	if (layout == std::end(Generated::PanelTitles)) return {};
	const auto keyed = [&](const char* key) { return key != nullptr && std::strcmp(key, layout->stringKey) == 0; };
	if (!keyed(widget.textKey) && !keyed(widget.labelKey)) return {};
	if (std::strcmp(widget.type, ButtonWidgetType) == 0 && title == UiText::Clean(Localization::Text(OrificeTitleKey))) {
		return Strings::Current().orificeInsert;
	}
	return title;
}

// Own text, else the row label next to it, else a literal, else the tooltip
// (icon-only buttons such as DeleteCharacter carry nothing else), else the name.
std::string Label(const Generated::WidgetEntry& widget, uintptr_t nativeWidget = 0, std::string_view panel = {}) {
	if (std::string retitled = Retitled(panel, widget); !retitled.empty()) return retitled;
	std::string text = TextForKey(widget.textKey);
	if (text.empty()) {
		text = TextForKey(widget.labelKey);
	}
	if (text.empty() && widget.text != nullptr && widget.text[0] != '\0') {
		text = widget.text;
	}
	if (text.empty()) {
		text = Formatted(TextForKey(widget.tooltipKey), nativeWidget);
	}
	// The tab strips the game gives no label to -- the menu switcher across the
	// top above all, but also the lobby's and the settings' -- would otherwise
	// announce their internal name ("UISwitcherTabs, tabs", measured
	// 2026-09-19). A strip that does carry a label keeps it.
	if (text.empty() && nativeWidget != 0 && std::strcmp(widget.type, TabBarWidgetType) == 0) {
		text = UiText::Clean(NativeUi::SelectedTabText(nativeWidget));
	}
	for (const ModLabel& mod : ModLabels) {
		if (text.empty() && std::strcmp(widget.name, mod.widget) == 0) text = Strings::Current().*mod.text;
	}
	if (text.empty() && !IsInternalWidget(widget)) {
		text = widget.name;
	}
	return text;
}

const char* Role(const Generated::WidgetEntry& widget) {
	for (const RoleMapping& mapping : RoleMappings) {
		if (std::strcmp(widget.type, mapping.type) == 0) {
			return Strings::Current().*mapping.role;
		}
	}
	return nullptr;
}

// A dropdown/carousel value arrives as an index into its layout `states`; a
// slider or free value arrives as text. Either is localized when it is a key.
std::string ValueText(const Generated::WidgetEntry& widget, std::string_view raw) {
	const bool numeric = !raw.empty() && std::all_of(raw.begin(), raw.end(), [](char c) { return c >= '0' && c <= '9'; });
	if (widget.states != nullptr && numeric) {
		const unsigned long index = std::strtoul(std::string(raw).c_str(), nullptr, 10);
		if (index < widget.stateCount) {
			const std::string localized = Localization::Text(widget.states[index]);
			return localized.empty() ? std::string(widget.states[index]) : localized;
		}
	}
	const std::string localized = Localization::Text(raw);
	return localized.empty() ? std::string(raw) : localized;
}

void ProbeValueChildren(const D2RL::PluginContext* context, const Generated::PanelWidgets& catalog, const Generated::WidgetEntry& widget) {
	static std::vector<std::string> probed;
	const std::string               id = std::string(catalog.panel) + "/" + widget.name;
	if (std::find(probed.begin(), probed.end(), id) != probed.end()) {
		return;
	}
	probed.push_back(id);

	std::vector<Widgets::Step> steps = Steps(widget);
	const Widgets::Step        root { nullptr, catalog.rootAnchorX, catalog.rootAnchorY };
	const auto                 own = Widgets::AbsoluteRect(catalog.panel, root, steps);
	D2RAccess::AsyncLog::InfoF(context, "[probe] %s (%s) rect %s", id.c_str(), widget.type, Describe(own).c_str());
	for (const char* child : ValueChildProbes) {
		steps.push_back({ child, 0.0f, 0.0f });
		const auto rect = Widgets::AbsoluteRect(catalog.panel, root, steps);
		steps.pop_back();
		if (rect) {
			D2RAccess::AsyncLog::InfoF(context, "[probe]   child '%s' at %s", child, Describe(rect).c_str());
		}
	}
}

// Row highlighted in a dropdown popup: spoken as the owning dropdown's state
// name when its options are static, else as "option N of M".
bool HasStaticStates(const Generated::WidgetEntry* widget) {
	return widget != nullptr && widget->states != nullptr && widget->stateCount > 0 && std::strcmp(widget->states[0], DynamicStatesMarker) != 0;
}

// Number of options in the open dropdown's popup, when known.
std::optional<int> PopupOptionCount() {
	if (HasStaticStates(g_dropdown.widget)) {
		return static_cast<int>(g_dropdown.widget->stateCount);
	}
	if (g_dropdown.widget != nullptr && std::strcmp(g_dropdown.widget->name, ScreenResolutionWidget) == 0) {
		return static_cast<int>(DisplayModes::Modes().size());
	}
	return std::nullopt;
}

// Fallback option index, tracking the list's scroll from the presses: the
// popup is taken as unscrolled when it opens; afterwards every scroll input
// the game reported either moved the highlight one row or, when the
// highlight was already at the edge, scrolled the list by one. So the inputs
// not accounted for by the highlight's movement are the rows scrolled. A
// highlight that moved against the pressed direction wrapped around.
int PopupTrackedOption(int visibleRow) {
	const auto count     = PopupOptionCount();
	const auto direction = InputDirection::LastVertical(PopupDirectionMaxAgeMs);
	const int  inputs    = g_scrollInputs;
	g_scrollInputs       = 0;
	if (!g_dropdown.visibleRow) {
		g_dropdown.scrollOffset = 0;
	} else if (direction == InputDirection::Vertical::Down && visibleRow < *g_dropdown.visibleRow) {
		g_dropdown.scrollOffset = 0; // wrapped to the top
	} else if (direction == InputDirection::Vertical::Up && visibleRow > *g_dropdown.visibleRow && count) {
		g_dropdown.scrollOffset = *count - 1 - visibleRow; // wrapped to the bottom
	} else {
		const int moved    = std::abs(visibleRow - *g_dropdown.visibleRow);
		const int scrolled = std::max(0, inputs - moved);
		if (direction == InputDirection::Vertical::Down) {
			g_dropdown.scrollOffset += scrolled;
		} else if (direction == InputDirection::Vertical::Up) {
			g_dropdown.scrollOffset -= scrolled;
		}
	}
	g_dropdown.scrollOffset = std::max(0, g_dropdown.scrollOffset);
	if (count) {
		g_dropdown.scrollOffset = std::min(g_dropdown.scrollOffset, std::max(0, *count - 1 - visibleRow));
	}
	g_dropdown.visibleRow = visibleRow;
	return visibleRow + g_dropdown.scrollOffset;
}

// A popup row's text, spoken as "W by H" when it is a resolution.
std::string SpokenRowText(const std::string& text) {
	unsigned          width = 0, height = 0;
	char              trailing = '\0';
	if (sscanf_s(text.c_str(), "%ux%u%c", &width, &height, &trailing, 1) == 2) {
		char spoken[64] {};
		std::snprintf(spoken, sizeof(spoken), Strings::Current().resolution, width, height);
		return spoken;
	}
	return text;
}

// Displayed text of the popup slot `visibleRow`; "" when native access is unavailable.
std::string PopupSlotText(int visibleRow) {
	char slot[32] {};
	std::snprintf(slot, sizeof(slot), PopupSlotFormat, visibleRow);
	const std::string path[] = { PopupSlotItems, slot, PopupSlotTextBox };
	return SpokenRowText(NativeWidgets::TextAt(DropdownPopupPanel, path));
}

// The row the game focuses in the popup and its text; empty when it is not a popup row. Exact
// whatever the list's scroll, which the row-and-scroll count below only estimates.
struct FocusedRow { uintptr_t widget = 0; std::string text; };
FocusedRow PopupFocusedRow() {
	const NativeMemory::ReadScope scope;
	const uintptr_t row = NativeUi::CurrentFocus().widget;
	if (row == 0 || !NativeWidgets::ReadName(row).starts_with("ListItem")) return {};
	return { row, SpokenRowText(UiText::Clean(NativeWidgets::ReadText(NativeWidgets::FindChild(row, PopupSlotTextBox)))) };
}
FocusedRow g_popupRow; // the last row said

// The popup captures focus while open: the highlighted row is the indicator's
// distance from the first row (all rows share the template's name and size).
void AnnouncePopupRow(const D2RL::PluginContext* context, const Generated::PanelWidgets& popup, const Widgets::Rect& indicator) {
	const Generated::WidgetEntry* rowTemplate = nullptr;
	for (uint32_t i = 0; i < popup.count; ++i) {
		if (std::strcmp(popup.widgets[i].name, DropdownPopupItem) == 0) {
			rowTemplate = &popup.widgets[i];
		}
	}
	if (rowTemplate == nullptr) {
		return;
	}
	const auto row = WidgetRect(popup, *rowTemplate);
	if (!row || row->height <= 0) {
		return;
	}
	const int visibleRow = static_cast<int>(std::lround(static_cast<double>(indicator.y - row->y) / static_cast<double>(row->height)));
	if (visibleRow < 0) {
		return;
	}
	const int index = PopupTrackedOption(visibleRow);
	// The focused row said once per row and text: the game reports scroll inputs that move
	// nothing, so the counted index alone repeated a row (the user, DLSS, 2026-11-01).
	if (FocusedRow focused = PopupFocusedRow(); !focused.text.empty()) {
		g_dropdown.popupIndex = index;
		if (focused.widget == g_popupRow.widget && focused.text == g_popupRow.text) return;
		g_popupRow = std::move(focused);
		D2RAccess::AsyncLog::InfoF(context, "[focus] popup row -> \"%s\" (counted option %d)", g_popupRow.text.c_str(), index);
		ScreenReader::Speak(g_popupRow.text, true);
		return;
	}
	if (g_dropdown.popupIndex && *g_dropdown.popupIndex == index) {
		return;
	}
	g_dropdown.popupIndex = index;

	std::string phrase = PopupSlotText(visibleRow);
	if (!phrase.empty()) {
		// The game's own text for the slot: exact whatever the scroll.
	} else if (HasStaticStates(g_dropdown.widget) && index < static_cast<int>(g_dropdown.widget->stateCount)) {
		phrase = Localization::Text(g_dropdown.widget->states[index]);
		if (phrase.empty()) {
			phrase = g_dropdown.widget->states[index];
		}
	} else {
		char text[64] {};
		const auto& modes = DisplayModes::Modes();
		if (g_dropdown.widget != nullptr && std::strcmp(g_dropdown.widget->name, ScreenResolutionWidget) == 0 && index < static_cast<int>(modes.size())) {
			std::snprintf(text, sizeof(text), Strings::Current().resolution, modes[static_cast<size_t>(index)].width, modes[static_cast<size_t>(index)].height);
		} else {
			// Other runtime lists have no known content or count.
			std::snprintf(text, sizeof(text), Strings::Current().optionIndex, index + 1);
		}
		phrase = text;
	}
	D2RAccess::AsyncLog::InfoF(context, "[focus] popup option %d (row %d + scroll %d) -> \"%s\"", index, visibleRow, g_dropdown.scrollOffset, phrase.c_str());
	ScreenReader::Speak(phrase, true);
}

// Index of the character list row under the indicator, or -1 when the
// matched widget is not that list's row template.
int CharacterRowIndex(const Match& match, const Widgets::Rect& indicator) {
	if (std::strcmp(match.panel->panel, CharacterSelectPanelName) != 0 || std::strcmp(match.widget->name, CharacterRowWidget) != 0) {
		return -1;
	}
	const auto row = WidgetRect(*match.panel, *match.widget);
	if (!row || row->height <= 0) {
		return -1;
	}
	return std::max(0, static_cast<int>(std::lround(static_cast<double>(indicator.y - row->y) / static_cast<double>(row->height))));
}

// "Slayer TankMan", or the title alone when it already holds the name.
std::string Titled(std::string name, const std::string& title) {
	if (title.empty()) return name;
	if (title.find(name) != std::string::npos) return title;
	return title + " " + name;
}

std::string CharacterRowText(uintptr_t row) {
	if (row == 0) return {};
	std::string name = NativeWidgets::ReadText(NativeWidgets::FindChild(row, CharacterRowName));
	if (name.empty()) return {};
	name = Titled(std::move(name), NativeWidgets::ReadText(NativeWidgets::FindChild(row, CharacterRowTitle)));
	if (const std::string detail = NativeWidgets::ReadText(NativeWidgets::FindChild(row, CharacterRowDetail)); !detail.empty()) {
		name += ", " + detail;
	}
	return name;
}

// The actual focused clone owns the current runtime text. The indexed path is
// retained for the geometry fallback, where no native row object is available.
std::string CharacterRowPhrase(const D2RL::PluginContext* context, int rowIndex, uintptr_t nativeRow) {
	if (std::string text = CharacterRowText(nativeRow); !text.empty()) return text;
	char slot[32] {};
	std::snprintf(slot, sizeof(slot), PopupSlotFormat, rowIndex);
	const std::string namePath[]   = { CharacterListWidget, slot, CharacterRowName };
	const std::string detailPath[] = { CharacterListWidget, slot, CharacterRowDetail };
	const std::string titlePath[]  = { CharacterListWidget, slot, CharacterRowTitle };
	if (std::string name = NativeWidgets::TextAt(CharacterSelectPanelName, namePath); !name.empty()) {
		name = Titled(std::move(name), NativeWidgets::TextAt(CharacterSelectPanelName, titlePath));
		if (const std::string detail = NativeWidgets::TextAt(CharacterSelectPanelName, detailPath); !detail.empty()) {
			name += ", " + detail;
		}
		return name;
	}
	const std::vector<CharacterSaves::Character> characters = CharacterSaves::Load(context);
	if (rowIndex >= static_cast<int>(characters.size())) {
		char text[64] {};
		std::snprintf(text, sizeof(text), Strings::Current().optionIndex, rowIndex + 1);
		return text;
	}
	const CharacterSaves::Character& character = characters[static_cast<size_t>(rowIndex)];
	std::string                      phrase    = character.name;
	if (const char* classKey = CharacterSaves::ClassKey(character.classIndex); classKey != nullptr) {
		const std::string className = Localization::Text(classKey);
		phrase += ", ";
		phrase += className.empty() ? classKey : className;
	}
	char level[32] {};
	std::snprintf(level, sizeof(level), Strings::Current().characterLevel, character.level);
	phrase += ", ";
	phrase += level;
	return phrase;
}

// Identity resolution is the authoritative path, and geometry is only its
// fallback -- one a scrolled list defeats, because a row moves on screen
// without moving in the layout the rects are computed from. So when identity
// misses, the reason matters more than the miss: name it once per focused
// widget, with the ancestry the game actually has, rather than silently
// dropping to a match that cannot work on that page.
void LogNativeMiss(const D2RL::PluginContext* context, NativeUi::Focus focus) {
	if (focus.widget == 0) {
		// No focused widget at all, which is not the same fault as one whose
		// ancestry did not match -- a modal that opens without the game giving
		// anything focus reads as silence either way, so name it. Once per
		// panel, because it stays true for as long as that panel is up.
		std::string active(PanelState::Active());
		if (active == g_nativeMissPanel) return;
		g_nativeMissPanel = active;
		D2RAccess::AsyncLog::InfoF(context, "[focus] no focused widget while \"%s\" is active", active.c_str());
		return;
	}
	g_nativeMissPanel.clear();
	if (focus.widget == g_nativeMissWidget) return;
	g_nativeMissWidget = focus.widget;
	std::string chain;
	uintptr_t   at = focus.widget;
	for (int depth = 0; depth < 8 && at != 0; ++depth) {
		if (!chain.empty()) chain += " < ";
		chain += NativeWidgets::ReadName(at);
		at = NativeUi::Parent(at);
	}
	D2RAccess::AsyncLog::InfoF(context, "[focus] native identity missed: panel=\"%s\" widget=\"%s\" visible=%d/%d ancestry: %s",
		NativeWidgets::ReadName(focus.panel).c_str(), NativeWidgets::ReadName(focus.widget).c_str(),
		NativeUi::Visible(focus.panel) ? 1 : 0, NativeUi::Visible(focus.widget) ? 1 : 0, chain.c_str());
}

// The focused widget itself: the resolved one, else the game's focus.
uintptr_t LiveWidget(uintptr_t nativeWidget) {
	return nativeWidget != 0 ? nativeWidget : NativeUi::CurrentFocus().widget;
}

// The state a value control shows, read from the widget; each reader checks the widget's class,
// so a mismatch or a changed build gives "" and Settings.json answers instead (docs/native-ui.md).
std::string NativeState(const Generated::WidgetEntry& widget, uintptr_t live) {
	if (live == 0) return {};
	const NativeMemory::ReadScope scope;
	// A message can name a control other than the focused one: never read a neighbour's value.
	if (NativeWidgets::ReadName(live) != widget.name) return {};
	if (std::strcmp(widget.type, DropdownWidgetType) == 0) return UiText::Clean(NativeUi::DropdownText(live));
	if (std::strcmp(widget.type, ToggleWidgetType) == 0) {
		const auto toggled = NativeUi::Toggled(live);
		return !toggled ? std::string{} : *toggled ? Strings::Current().checked : Strings::Current().unchecked;
	}
	if (std::strcmp(widget.type, CarouselWidgetType) == 0) return NativeValueControls::Shown(live);
	return {};
}

void SpeakCatalogToggleChange(const D2RL::PluginContext* context, uintptr_t nativeWidget) {
	if (g_catalogToggle.widget == 0) return;
	const NativeMemory::ReadScope scope;
	if (LiveWidget(nativeWidget) != g_catalogToggle.widget) return;
	const auto toggled = NativeUi::Toggled(g_catalogToggle.widget);
	if (!toggled || *toggled == g_catalogToggle.toggled) return;
	g_catalogToggle.toggled = *toggled;
	const char* state = *toggled ? Strings::Current().checked : Strings::Current().unchecked;
	D2RAccess::AsyncLog::InfoF(context, "[focus] %s -> \"%s\"", g_lastAnnounced.c_str(), state);
	ScreenReader::Speak(state, false);
}

void Announce(const D2RL::PluginContext* context, const Match& match, const Widgets::Rect& indicator, uintptr_t nativeWidget = 0) {
	const int   characterRow = CharacterRowIndex(match, indicator);
	std::string id           = std::string(match.panel->panel) + "/" + match.widget->name;
	std::string characterPhrase;
	if (characterRow >= 0) {
		nativeWidget = NativeFocus::SelectedCharacterRow(nativeWidget);
		characterPhrase = CharacterRowPhrase(context, characterRow, nativeWidget);
		// Runtime rows are clones with one authored name. Their live text is the
		// stable identity that changes as controller focus moves or a slot recycles.
		if (nativeWidget != 0) id += "@" + std::to_string(nativeWidget);
		id += "#" + (characterPhrase.empty() ? std::to_string(characterRow) : characterPhrase);
	}
	if (id == g_lastAnnounced) {
		SpeakCatalogToggleChange(context, nativeWidget);
		return;
	}
	g_catalogToggle = {};
	g_lastAnnounced = std::move(id);
	g_lastMatchedPanel = match.panel;
	ControlHints::Offer({}); // a new focus: the last one's controls no longer apply
	InteractionReader::OfferDetail(g_lastAnnounced, {}); // nor its detail
	for (const char* type : MessageAnnouncedTypes) {
		if (std::strcmp(match.widget->type, type) == 0) {
			return;
		}
	}
	if (characterRow >= 0) {
		D2RAccess::AsyncLog::InfoF(context, "[focus] %s row %d -> \"%s\"", g_lastAnnounced.c_str(), characterRow, characterPhrase.c_str());
		g_selectHintAt = GetTickCount64() + SelectHintDelayMs;
		g_selectHintSpoken = false; // each character the player rests on gets it (a tester, 2026-10-18)
		ScreenReader::Speak(characterPhrase, true);
		InteractionReader::OfferDetail(g_lastAnnounced, SelectControls(false)); // a row: a character exists
		std::string legend;
		for (const LegendAction& action : CharacterRowActions) {
			if (const std::string text = TextForKey(action.textKey); !text.empty()) {
				legend += legend.empty() ? "" : ", ";
				legend += std::string(action.button) + ": " + text;
			}
		}
		ControlHints::Offer(legend);
		ControlHints::SpeakAfter(context, legend);
		return;
	}
	if (std::strcmp(match.widget->type, DropdownWidgetType) == 0) {
		g_dropdown = { match.panel, match.widget, g_lastAnnounced };
	}

	const std::string label  = Label(*match.widget, nativeWidget, match.panel ? match.panel->panel : "");
	std::string       phrase = label;
	if (const char* role = Role(*match.widget); role != nullptr) {
		phrase += phrase.empty() ? "" : ", ";
		phrase += role;
	}
	if (phrase.empty()) {
		return;
	}
	// A text box is named, then its role, then what it holds, in one phrase.
	if (std::strcmp(match.widget->type, TextInputWidgetType) == 0) {
		const NativeMemory::ReadScope scope;
		const uintptr_t field = nativeWidget != 0 ? nativeWidget : NativeUi::CurrentFocus().widget;
		if (const std::string contents = UiText::Clean(NativeUi::InputText(field)); !contents.empty()) {
			phrase += ", ";
			phrase += contents;
		}
	}
	if (const auto percent = SliderPercent(*match.panel, *match.widget); percent) {
		phrase += ", ";
		phrase += SliderText(*percent, nativeWidget != 0 ? nativeWidget : NativeUi::CurrentFocus().widget);
	}
	// The widget's own state first; Settings.json only when it cannot be read.
	const uintptr_t live = LiveWidget(nativeWidget);
	std::string state = NativeState(*match.widget, live);
	const char* stateSource = "widget";
	if (state.empty()) {
		state       = ControlState::Describe(*match.widget, g_lastAnnounced);
		stateSource = "settings";
	}
	// A checkbox the game sends no update message for: its changes are watched here.
	if (std::strcmp(match.widget->type, ToggleWidgetType) == 0 && match.widget->updateCommand == nullptr) {
		const NativeMemory::ReadScope scope;
		if (const auto toggled = NativeUi::Toggled(live)) g_catalogToggle = { live, *toggled };
	}
	if (!state.empty()) {
		phrase += ", ";
		phrase += state;
	}
	bool unavailable = false;
	for (const DisabledWhen& rule : DisabledWhenRules) {
		if (std::strcmp(rule.panel, match.panel->panel) != 0 || std::strcmp(rule.widget, match.widget->name) != 0) {
			continue;
		}
		const Generated::WidgetEntry* controller = FindWidget(*match.panel, rule.controller);
		if (controller != nullptr && ControlState::Index(*controller, WidgetId(*match.panel, *controller)) == rule.controllerIndex) {
			unavailable = true;
		}
	}
	// A control the game itself disabled (a video not unlocked yet in the Videos list).
	if (!unavailable && nativeWidget != 0) {
		const NativeMemory::ReadScope scope;
		unavailable = NativeUi::Enabled(nativeWidget) == false || NativeUi::ButtonDisabled(nativeWidget) == true;
	}
	if (unavailable) {
		phrase += ", ";
		phrase += Strings::Current().unavailable;
	}
	// A control of the game's own class (a Chronicle reward's entry) draws words its layout leaves
	// empty, such as how complete it is: they follow its name.
	if (nativeWidget != 0 && !std::string_view(match.widget->type).ends_with("Widget")) {
		const NativeMemory::ReadScope scope;
		const std::string drawn = FrontendNativeFallback::DescribeRow(NativeUi::Snapshot(nativeWidget, nativeWidget)).text;
		if (!drawn.empty() && drawn != label) phrase += ", " + drawn;
	}
	const std::string tooltip = Formatted(TextForKey(match.widget->tooltipKey), nativeWidget);
	// An options row explains itself in a paragraph. Spoken on arrival it is
	// heard on every move down the list, so on an options panel it waits to be
	// asked for -- right stick up, the gesture an item's properties already
	// use. Elsewhere a tooltip is short and is the only thing some icon-only
	// buttons have, so it still follows the name.
	const bool options = IsOptionsPanel(match.panel->panel);
	const bool extra = !tooltip.empty() && tooltip != label;

	D2RAccess::AsyncLog::InfoF(context, "[focus] %s/%s (%s) -> \"%s\"%s coverage=%.2f%s%s", match.panel->panel, match.widget->name, match.widget->type, phrase.c_str(), extra ? (options ? " +detail" : " +tooltip") : "", match.score,
		state.empty() ? "" : " state=", state.empty() ? "" : stateSource);
	ScreenReader::Speak(phrase, true);
	if (std::strcmp(match.widget->type, TextInputWidgetType) == 0) NameFieldHint(context, match.panel->panel);
	if (options) {
		InteractionReader::OfferDetail(WidgetId(*match.panel, *match.widget), extra ? tooltip : std::string {});
		if (extra && AutoDetail::Enabled()) ScreenReader::Speak(tooltip, false);
	} else if (extra) {
		ScreenReader::Speak(tooltip, false);
	}
}

}

void Tick(const D2RL::PluginContext* context) {
	if (context == nullptr || !Widgets::IsAvailable()) {
		return;
	}
	TickScreenHints(context);
	LARGE_INTEGER tickStart;
	QueryPerformanceCounter(&tickStart);
	struct SlowTickReport {
		const D2RL::PluginContext* context;
		LARGE_INTEGER              start;
		~SlowTickReport() {
			if (const double ms = ElapsedMs(start); ms > SlowTickMs) {
				const Widgets::PollStats& stats = Widgets::Stats();
				D2RAccess::AsyncLog::WarnF(context, "[focus] slow tick: %.1f ms; loader: %u lookups + %u rects = %.1f ms (cached rects %zu, miss since %llu)", ms, stats.lookups, stats.rects, stats.ms, g_rectCache.size(), g_missSince);
			}
		}
	} slowTickReport { context, tickStart };
	// A value change is read one update after its message so the layout has
	// moved the handle; it must not wait for the focus indicator to move.
	if (g_pendingValue.widget != nullptr) {
		const PendingValue pending = g_pendingValue;
		g_pendingValue             = {};
		const std::string id       = WidgetId(*pending.panel, *pending.widget);
		if (std::strcmp(pending.widget->type, SliderWidgetType) == 0) {
			if (const auto percent = SliderPercent(*pending.panel, *pending.widget); percent) {
				D2RAccess::AsyncLog::InfoF(context, "[value] %s -> %d%%", id.c_str(), *percent);
				ScreenReader::Speak(SliderText(*percent, NativeUi::CurrentFocus().widget), true);
			}
		} else {
			// A dropdown takes the row picked in its popup; toggles and
			// carousels step from the player's last horizontal input.
			const bool dropdown = std::strcmp(pending.widget->type, DropdownWidgetType) == 0;
			if (dropdown && g_dropdown.id == id && g_dropdown.popupIndex) {
				ControlState::SetIndex(id, *g_dropdown.popupIndex);
			} else {
				ControlState::OnUpdateMessage(*pending.widget, id, pending.before);
			}
			// The value the widget now shows; the popup's counted row or the last input only when
			// unreadable.
			std::string state = NativeState(*pending.widget, NativeUi::CurrentFocus().widget);
			const char* source = "widget";
			if (state.empty()) {
				state  = ControlState::Describe(*pending.widget, id);
				source = "settings";
			}
			D2RAccess::AsyncLog::InfoF(context, "[value] %s -> \"%s\" (%s, last input %d)", id.c_str(), state.c_str(), source, static_cast<int>(InputDirection::LastHorizontal(1000)));
			if (!state.empty()) {
				ScreenReader::Speak(state, true);
			} else {
				ProbeValueChildren(context, *pending.panel, *pending.widget);
			}
		}
	}

	const unsigned long long now = GetTickCount64();
	if (!g_forceResolve && now - g_lastPollTick < PollIntervalMs) {
		return;
	}
	g_lastPollTick = now;
	Widgets::BeginPoll();


	// When a list scrolls to keep the focused row visible, the indicator can
	// stay put while the rows move under it, so a scroll forces a re-check.
	const auto indicator = IndicatorRect();
	// Native identity is authoritative even when the ribbon moves/resizes or
	// returning from gameplay changes panel-open order. Keep popup row handling
	// below: those runtime clones have their own text/value reader.
	if (PanelState::Active() != DropdownPopupPanel) {
		NativeUi::Focus focused = NativeUi::CurrentFocus();
		// Typing goes to the game's active editor even after a form refresh moved
		// focus to its default box (docs/multiplayer.md), so that box is named.
		if (const uintptr_t editor = NativeSkillNavigation::ActiveTextInput(focused.panel)) focused.widget = editor;
		const auto native = NativeFocus::Resolve(focused, Generated::PanelCatalog);
		if (native.widget) {
			g_lastNativeFallbackContext.clear();
			g_lastNativeFallbackFocus = 0;
			g_lastNativeFallbackPoll = 0;
			g_lastNativeToggleFocus = 0;
			g_lastNativeToggleState.reset();
			g_lastNativeValueFocus = 0;
			g_lastNativeValue.clear();
			g_nativeMissWidget = 0;
			g_forceResolve = false;
			g_lastIndicator = indicator;
			g_popupWasActive = false;
			g_missSince = 0;
			Announce(context, {native.panel, native.widget, 1.0}, indicator.value_or(Widgets::Rect{}), native.nativeWidget);
			return;
		}
		if (focused.panel && focused.widget && NativeWidgets::SupportsTree()
			&& NativeUi::Visible(focused.panel) && NativeUi::Visible(focused.widget)) {
			if (focused.widget == g_lastNativeFallbackFocus && now - g_lastNativeFallbackPoll < NativeFallbackPollMs) return;
			g_lastNativeFallbackFocus = focused.widget;
			g_lastNativeFallbackPoll = now;
			const NativeMemory::ReadScope scope;
			UiText::Snapshot snapshot = NativeUi::Snapshot(focused.panel, focused.widget);
			if (PanelState::Hud(snapshot.name)) return;
			// A slider draws its number in a box of its own object, outside the tree.
			if (NativeValueControls::Of(focused.widget) == NativeValueControls::Kind::Slider)
				for (auto& node : snapshot.nodes) if (node.id == focused.widget) node.text = NativeValueControls::Shown(focused.widget);
			const auto readout = FrontendNativeFallback::Describe(snapshot);
			if (!readout.text.empty()) {
				const bool contextChanged = g_lastNativeFallbackContext != readout.context;
				const bool toggleChanged = !contextChanged && readout.toggled
					&& g_lastNativeToggleFocus == focused.widget && g_lastNativeToggleState
					&& *g_lastNativeToggleState != *readout.toggled;
				const bool valueChanged = !contextChanged && !readout.value.empty()
					&& g_lastNativeValueFocus == focused.widget && g_lastNativeValue != readout.value;
				g_lastNativeFallbackContext = readout.context;
				g_lastNativeToggleFocus = readout.toggled ? focused.widget : 0;
				g_lastNativeToggleState = readout.toggled;
				g_lastNativeValueFocus = readout.value.empty() ? 0 : focused.widget;
				g_lastNativeValue = readout.value;
				g_forceResolve = false;
				g_lastIndicator = indicator;
				g_missSince = 0;
				const char* state = readout.toggled ? (*readout.toggled ? Strings::Current().checked : Strings::Current().unchecked) : nullptr;
				std::string phrase;
				if (contextChanged && Catalog(snapshot.name) == nullptr && !readout.heading.empty()) phrase = readout.heading + ", ";
				const auto localizedLabel = Localization::Text(readout.labelKey);
				phrase += localizedLabel.empty() ? readout.text : localizedLabel;
				const char* role = nullptr;
				switch (readout.kind) {
				case UiText::Kind::Button: role = Strings::Current().roleButton; break;
				case UiText::Kind::Toggle: role = Strings::Current().roleCheckbox; break;
				case UiText::Kind::TextInput: role = Strings::Current().roleTextField; break;
				case UiText::Kind::ValueControl:
					if (readout.slider) role = Strings::Current().roleSlider;
					else if (!readout.value.empty()) role = Strings::Current().roleDropdown;
					break;
				default: break;
				}
				if (role) phrase += ", " + std::string(role);
				if (readout.slider && !readout.value.empty()) phrase += ", " + readout.value;
				if (!readout.contents.empty()) phrase += ", " + readout.contents;
				if (state) phrase += ", " + std::string(state);
				if (!readout.enabled) phrase += ", " + std::string(Strings::Current().unavailable);
				const std::string id = "native/" + readout.identity;
				if (g_lastAnnounced != id) {
					g_lastAnnounced = id;
					D2RAccess::AsyncLog::InfoF(context, "[focus] native fallback %s/%s (%s) -> \"%s\"",
						snapshot.name.c_str(), NativeWidgets::ReadName(focused.widget).c_str(), NativeUi::Classify(focused.widget).name.c_str(), phrase.c_str());
					const bool incremental = toggleChanged || valueChanged;
					ScreenReader::Speak(toggleChanged ? std::string(state) : valueChanged ? readout.value : phrase, !incremental);
				}
				return;
			}
		}
		LogNativeMiss(context, focused);
	}
	// A scroll message is settled either by the indicator moving (the
	// highlight moved: nothing else changed) or by time (the rows moved).
	bool rowsMoved = false;
	if (g_scrollAt != 0) {
		if (indicator != g_indicatorAtScroll) {
			g_scrollAt = 0;
		} else if (now - g_scrollAt >= ScrollSettleMs) {
			g_scrollAt = 0;
			rowsMoved  = true;
		}
	}
	if (indicator == g_lastIndicator && !g_forceResolve && !rowsMoved) {
		return;
	}
	g_forceResolve  = false;
	g_lastIndicator = indicator;
	if (!indicator) {
		return;
	}
	if (rowsMoved) {
		RefreshNear(*indicator);
	}

	// An open dropdown popup captures focus: read its rows, not the panels below.
	const bool popupActive = PanelState::Active() == DropdownPopupPanel;
	if (popupActive && !g_popupWasActive) {
		g_dropdown.popupIndex.reset(); // a fresh popup starts unscrolled
		g_dropdown.visibleRow.reset();
		g_dropdown.scrollOffset = 0;
	}
	g_popupWasActive = popupActive;
	if (popupActive) {
		if (const Generated::PanelWidgets* popup = Catalog(DropdownPopupPanel); popup != nullptr) {
			AnnouncePopupRow(context, *popup, *indicator);
		}
		return;
	}

	Match match = Resolve(context, *indicator, false);
	if (match.widget == nullptr || match.score < MinimumCoverage) {
		if (g_missSince == 0) {
			g_missSince   = now;
			g_missRetried = false;
			return; // most likely a transition: wait for the next tick
		}
		if (g_missRetried || now - g_missSince < MissRetryMs) {
			return;
		}
		// Persistent miss: cached rects may be stale (a row appeared, a
		// panel changed without a message): re-read everything, once.
		g_missRetried = true;
		g_rectCache.clear();
		match = Resolve(context, *indicator, false);
		if (match.widget == nullptr || match.score < MinimumCoverage) {
			// Re-arm rather than latch. A list that scrolls under a standing
			// focus moves every rect it owns, so one re-read is not enough:
			// latching here left the tracker silent for the rest of the
			// panel's life instead of recovering on the next settled frame.
			// The log is capped instead, so recovering costs a retry and not
			// a flooded log.
			g_missSince   = now;
			g_missRetried = false;
			if (g_missLogged >= MaxMissLogs) return;
			++g_missLogged;
			D2RAccess::AsyncLog::InfoF(context, "[focus] indicator at %d,%d %dx%d matched nothing (best %.2f, %s resolved %u/%u); screen root %s", indicator->x, indicator->y, indicator->width, indicator->height, match.score,
				match.panel != nullptr ? match.panel->panel : "-", match.resolved, match.total,
				Describe(Widgets::PanelRect(g_focusManagerName != nullptr ? g_focusManagerName : FocusManagerPanelNames[0])).c_str());
			if (g_diagnostics) {
				(void)Resolve(context, *indicator, true); // per-panel diagnostics: expensive, on request only
			}
			return;
		}
	}
	g_missSince  = 0;
	g_missLogged = 0;
	Announce(context, match, *indicator);
}

bool AnnounceValue(const D2RL::PluginContext* context, std::string_view target, std::string_view command, std::string_view value) {
	const auto& open = PanelState::OpenPanels();
	for (auto it = open.rbegin(); it != open.rend(); ++it) {
		const Generated::PanelWidgets* catalog = Catalog(*it);
		if (catalog == nullptr) {
			continue;
		}
		for (uint32_t i = 0; i < catalog->count; ++i) {
			const Generated::WidgetEntry& widget = catalog->widgets[i];
			if (widget.updateTarget == nullptr || target != widget.updateTarget || command != widget.updateCommand) {
				continue;
			}
			// Only the focused control's changes are spoken: panels also fire
			// every control's update message when they initialize.
			if (WidgetId(*catalog, widget) != g_lastAnnounced) {
				return true;
			}
			if (!value.empty()) {
				const std::string label = Label(widget);
				const std::string text  = ValueText(widget, value);
				char              phrase[512] {};
				std::snprintf(phrase, sizeof(phrase), Strings::Current().valueChanged, label.c_str(), text.c_str());
				D2RAccess::AsyncLog::InfoF(context, "[value] %s <- \"%.*s\" -> \"%s\"", WidgetId(*catalog, widget).c_str(), static_cast<int>(value.size()), value.data(), phrase);
				ScreenReader::Speak(phrase, true);
			} else {
				g_pendingValue = { catalog, &widget, ControlState::Index(widget, g_lastAnnounced) };
			}
			return true;
		}
	}
	return false;
}

std::string CatalogLabel(NativeUi::Focus focus) {
	const auto match = NativeFocus::Resolve(focus, Generated::PanelCatalog);
	if (match.widget == nullptr) return {};
	std::string text = TextForKey(match.widget->textKey);
	if (text.empty()) text = TextForKey(match.widget->labelKey);
	return UiText::Clean(text);
}

void InvalidateRects() {
	g_scrollAt          = GetTickCount64();
	g_indicatorAtScroll = g_lastIndicator;
	g_forceResolve      = true;
}

void PanelsChanged() {
	g_rectCache.clear();
	g_forceResolve = true;
}

void Reannounce() {
	g_lastAnnounced.clear();
	g_forceResolve = true;
}

void NoteScrollInput() {
	++g_scrollInputs;
	InvalidateRects();
}

bool ScreenHints() { return g_screenHints.load(); }
void SetScreenHints(bool enabled) { g_screenHints.store(enabled); }

void CancelSelectHint() {
	g_selectHintAt = 0;
	g_selectHintSpoken = true; // until the next character row re-arms it
}

void SetDiagnosticsEnabled(bool enabled) {
	g_diagnostics = enabled;
}

void Reset() {
	g_scrollInputs = 0;
	g_missSince    = 0;
	g_scrollAt     = 0;
	g_lastIndicator.reset();
	g_lastAnnounced.clear();
	g_catalogToggle = {};
	g_lastNativeFallbackContext.clear();
	g_lastNativeToggleFocus = 0;
	g_lastNativeToggleState.reset();
	g_lastNativeValueFocus = 0;
	g_lastNativeValue.clear();
	g_lastNativeFallbackFocus = 0;
	g_lastNativeFallbackPoll = 0;
	g_lastMatchedPanel = nullptr;
	InvalidateRects();
}

}
