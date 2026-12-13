# Accessibility Modding — Playbook (CLAUDE.md)

> The manual for building accessibility mods (screen reader via **PRISM** + audio cues), applied game
> by game, section by section. It rides on every request, so it holds only routing and hard rules; the
> *how* lives in [the reference library](reference/README.md) and the engineering ground rules in
> [`PRINCIPLES.md`](PRINCIPLES.md). Other docs cite these sections by number (§1–§12): keep them stable.

## Goal

Make **Diablo II: Resurrected** completable start to finish by a blind player, with the same mechanical and
narrative experience as a sighted player: screen-reader output through **PRISM**
(https://github.com/ethindp/prism), audio cues **only** where text can't convey spatial orientation or
immediate feedback, gameplay faithful to the original, and clean, modular code.

## 1. Development flow

Build section by section, testing with the screen reader at every step:

0. **Open the mod's `STATUS.md` first** (§11); on a fresh mod, create it from
   [the status template](reference/_mod-status-template.md).
1. Identify the engine and the modding framework (§2).
2. Identify the critical screens and states, then the methods/data to hook or read.
3. **Adapter + speech first:** `Speak("test", interrupt)` through PRISM plus one simple state
   (position/heading) on a key — this validates the whole pipeline.
4. Minimal hooks (no logic) that delegate to accessibility services.
5. Test with the screen reader and tune verbosity and timing; add audio cues only where they add value.

Navigation mods: section order and per-section reading list in
[the audio-navigation guide](reference/audio-navigation/README.md).

## 2. Investigate the engine BEFORE assuming anything

**Do NOT assume the modding framework.** Identify the engine and framework of THIS game before writing a
line; if it is still unclear after investigating, **ask the user**. Match the clue in the install
folder, then read [the SR integration index](reference/screen-reader-integration/README.md) plus the
docs in the last column:

| Clue in install folder | Engine | Framework | SR transport | Read before coding |
|---|---|---|---|---|
| Native C/C++/VB6 exe, no managed runtime | native | **D2RLoader + PluginSDK** | native hook `LoadLibrary("prism.dll")` | — |

- The adapter contract is identical everywhere (§4); native engines use their framework's own hooks.

## 3. Dependencies

The framework per the §2 table, plus **PRISM** — the only screen-reader
library on every target (no Tolk fallback). Its official bindings are **Prismatoid**: .NET (NuGet,
targets **.NET 10**), Python
(PyPI, for tooling) and Godot; the core is a stable C API.

## 4. PRISM — integrating the prebuilt RELEASE

Download `prism-windows-x64.zip`, `LoadLibrary("prism.dll")` + `GetProcAddress` by name (x64 exports are
undecorated) and ship **only** `prism.dll` next to the mod: the release's `tolk.dll` is not needed
(NVDA/JAWS/SAPI are built in). No x86 build exists. The verified details — exports, runtime deps, the
`prism_init → … → prism_shutdown` sequence, what to ship — are in
[prism-prebuilt.md](reference/screen-reader-integration/prism-prebuilt.md); read it once per mod and
don't re-investigate or compile the PRISM repo.

## 5. Reference library and section-by-section build

Read the relevant section of [the reference library](reference/README.md) before implementing it.

- **Audio navigation** — [the guide](reference/audio-navigation/README.md) has the decision guide, the
  per-section reading list and the convention differences behind mirrored-direction bugs. Pick one or
  more styles: reactive radar ([`a-heros-call/`](reference/audio-navigation/a-heros-call/), doc 02),
  polar scan radar ([`swamp/navigation-spec.md`](reference/audio-navigation/swamp/navigation-spec.md)
  §3), wall sonification ([`wall-sonification/`](reference/audio-navigation/wall-sonification/)). An
  obstacle is anything impassable: walls, rocks, trees, invisible barriers.
- **UI** — §8.
- **Studying a new engine:** copy [the engine-study template](reference/_engine-study-template.md) into
  `reference/<topic>/<game>/`, identify the engine first (§2), and note confidence per section.

## 6. Code architecture and best practices

- Decoupled services: `AccessibilityManager`, `ScreenReaderService` (PRISM), `AudioCueService`,
  `GameStateTracker`. **No accessibility logic inside patches** — they delegate to a service.
- **Engine adapter:** accessibility logic is written against a minimal interface (`PlayerPosition`,
  `HeadingDegrees`, `Raycast(...)`, `Speak(...)`, `PlaySound(...)`), never against the engine.
- Every feature toggles on/off. Accessible constants and strings live in one layer; offsets and names
  are derived from real game data, never hardcoded (PRINCIPLES §5).

## 7. Patches / Hooks

Hook **only** what you need and never alter the original logic unless strictly necessary. Use the
framework's own hooks, same minimalism. Every hook delegates to an accessibility service.

## 8. Accessibilizing UI (menus, inventories)

Read [the generic UI strategy](reference/ui-accessibility/generic-strategy.md) **first**. Classify
**widgets, never screens**: reusable archetype readers cover every screen (unseen ones included),
per-screen overrides only for genuine quirks, a generic tree-walk fallback and fault isolation. **Never
implement UI screen by screen.** Menus are a fixed-cost phase: build the shared pipeline once, validate
on 2–3 representative screens, sweep the critical path — 100% readable in the least time.

- **"accessibilize menus" / "accesibilizar menús"** → [the menus spec](reference/ui-accessibility/menus.md)
  (entering screens, tabs, vertical lists, sliders/checkboxes/dropdowns, popups and confirmations).
- **"accessibilize the inventory" / "accesibilizar inventario"** →
  [the inventories spec](reference/ui-accessibility/inventories.md) (item readout, subsections, crafting
  have/needed); builds on the menu rules.
- Context change → `interrupt=true`; a value change reads only what changed; follow the on-screen order.

## 9. Speech, audio cues and state tracking

- **Speech:** init PRISM on load, release on shutdown, log the backend (`prism_registry_name`). One sink
  for all output, so a backend swap or a test mock happens in one place. Concise announcements;
  `interrupt=true` only on context change (new menu, region, state), `false` for incremental info.
- **Audio cues:** only where text has no clear equivalent or spatial/immediate feedback is needed;
  simple, distinguishable, reusable. **Silence all cues during NPC dialogue and menus that pause the
  game** (keep them running if that menu doesn't pause it) and resume on close, driven from the
  centralized state — the same way the wall-sonification bed goes quiet in menus.
- **State:** one centralized accessible state (menu, submenu, combat, interaction/dialogue).
  **Diff-gate:** announce only real changes. All spoken text in one translatable layer.

## 10. Conventions, logging and publishing

- Code, comments, logs and commits in **English**; short commits (`Add screen reader support for main menu`).
- Framework logger for init, important states and patch errors; **never log every frame**.
- **Project knowledge goes in the repo, never in assistant memory** (auto-memory included):
  [PRINCIPLES §3](PRINCIPLES.md#project-knowledge-lives-in-the-repository). Mods built from this template
  and how to sync them: [`MODS.md`](<D:/code/modding projects/MODS.md>).
- Plan for game updates: no fragile offsets or names, constants centralized.
- Publishing: English `README.md` (what is accessible, requirements: framework, PRISM, screen reader); no
  unnecessary binaries; **no releases unless the user asks**.

## 11. Per-mod status ledger

Each mod keeps a short `STATUS.md` at its root ([template](reference/_mod-status-template.md)): identity
(from the §2 table), a section table (`done`/`wip`/`todo`), derived facts with their source so nothing is
re-RE'd, a *Code map*, the single next step and known issues. Open it first; update the next step and the
table whenever a chunk is done. A dashboard, not documentation — the *how* lives in `reference/`.

## 12. Working model: expensive model as director

The orchestration rules live in the user-level `~/.claude/CLAUDE.md`, which loads in every repo and wins
on conflict. For modding they mean: the Opus/Fable main session forms the RE hypotheses, decides the
architecture (adapter, services, hooks), writes the critical code and the `STATUS.md` update. Bulk output
— decompiler dumps, game-data/layout sweeps, engine-folder sweeps, build logs, web research — goes to
subagents that return `path:line` / RVA / symbol + conclusion, so the director's context stays small.
Pick the cheapest tier that gets it right: Haiku 5.5+ for simple tasks (build/test errors only, D2RLoader log
filtering, game-data/layout dump sweeps, file and symbol lists); Sonnet for reasoning (call-flow
tracing, subsystem summaries, `reference/` drafts); Opus for the hard separable parts (gnarly decompiled
functions, struct/vtable layouts, crashes and hangs in the injected mod). Independent investigations go
out in parallel in one message.

### Token efficiency

Every message re-sends the whole context, so its size is what costs. The agent-neutral rules (repo as
memory, narrow search, record findings exactly) are [PRINCIPLES §11](PRINCIPLES.md); below are the
Claude Code specifics. Evidence and settings: [token efficiency](reference/token-efficiency/README.md).
Other agents (GPT/Codex, Antigravity, Copilot, Cursor) enter through `AGENTS.md`, which points here.

- **Short sessions:** one task per session; resume from `STATUS.md` and its *Code map*; `/clear` between
  unrelated tasks.
- **Narrow search:** `Grep`/`Glob` and `Read` with line ranges; broad sweeps go to the Sonnet `Explore`
  agent ([setup](templates/claude-code/README.md)).
- **Delegate only bulk:** a subagent starts with a cold cache and reloads every `CLAUDE.md`; a known
  lookup is cheaper done directly. Always pass `model` — without it the subagent runs on the main model.
- **No code-index tooling:** graphify, Serena and vector-search MCPs were rejected, LSP plugins deferred.
- **Measure** with `/usage` (`w` = last 7 days) and `/context`.

## Notes migrated from AGENTS.md

The mod-specific quick guide that used to live in AGENTS.md (now a pointer to this file).

### What this is

A **D2RLoader plugin** (`d2rl-d2r-access.dll`, C++20, PluginSDK API v4 as a git submodule in
`external/PluginSDK`) that speaks through **PRISM** (`third_party/prism`, `prism.dll` shipped next
to the plugin in `plugins/d2r-access/`). Target: a blind player using **NVDA and an Xbox-style
controller**, game in **Spanish**. Front-end menus are done. In-game text is implemented and built,
awaiting live NVDA/controller validation (`docs/test-ingame-text.md`).

### Build, deploy, test

- Build: `.\build.ps1` (vcvars64 + CMake/Ninja Release). The POST_BUILD step copies the DLL and
  `prism.dll` into `D:\games\steam\steamapps\common\Diablo II Resurrected\d2rloader\plugins\`.
  Build only while the game is closed.
- User-led tests use controller button sequences. The user also authorized local computer-use
  setup/testing on 2026-09-15: `tools/computer_use/README.md` documents the working capture/input
  tools and game bindings. Inspect screenshots between short actions; do not assume keyboard
  movement validates analog controller behavior or audible cues. Verify from screenshots and
  the plugin log: `D:\games\steam\steamapps\common\Diablo II Resurrected\d2rloader\logs\d2r-access.log`.
  The last session starts at the last line containing `d2r-access loaded.`; ignore `MonsterHealth`
  lines (per-frame noise). Useful line prefixes: `[ui]` (game UI messages), `[focus]` (what was
  announced and why), `[value]`, `[popup]`/`popup option`, `[modal]`, `[native]` (native widget
  probes), `[saves]`, `[pump]` (tick rate / longest gap), `slow tick`.
- Console (Ctrl+` in game): `access-say <text>`, `access-trace on|off` (log every UI message +
  per-panel focus diagnostics), `access-probe Panel/Child/Child` (log the strings inside a native
  widget), `access-dump-code`, `access-text on|off|repeat|dump`.
- Automated tests: `ctest --test-dir build --output-on-failure --timeout 20`.
  Latest full run: 67/67 suites pass (2026-09-23), including belt assignments,
  corpse ownership, quest-packet correlation and combat status policy.
  Item volume/landing follow-up: 5 affected suites / 341 checks pass.
  Radar suites account for 1439 checks (engine, passage, structure, snapshot, audio, readout) against the 2026-09-16 confirm-by-travel engine.
  Read the build coordination block in `STATUS.md` before compiling shared sources.
- Character panel: every `<name>Title` row of `CharacterStatsPanel` reads its label
  and value through the focusable `Tooltip` child the controller layout adds; header
  (panel, character, class, level) once on entry. Mini-menu opener buttons are named
  from the game's `minipanel*` keys, mapped in `tools/gen_panel_widgets.py`.
  `docs/character-panel.md`.
- Equipment slots keep the last location seen under each slot widget name, so a
  missed native read no longer drops the slot name; releasing a carried item names
  where it landed. Belt cells now name the native D-pad binding, row, potion
  and physical column count; automatic inventory potions are identified separately.
  The mouse `ContextMenu` rows remain unread. `docs/belt.md`.
- Life, mana and broken equipment: enabled by default; `access-vitals on|off|status`.
  Steps 75/50, 40/30/20/10, 5/4/3/2/1; crossing one speaks the real percentage,
  interrupting on downward crossings at or below 10%. Simultaneous changes
  combine with life first. Values read from the HUD orbs' own `ValueDisplay`
  text, so the game's "show life/mana orb text" options must be on (the mod says
  so once, identifying either missing orb). Worn items that reach zero durability
  are announced with their slot. Verified native readers add poison transitions
  and mercenary life; these and broken equipment queue behind player alerts.
  `[vitals]` logs, `docs/vitals.md`; live NVDA check pending.
- Quest announcements: enabled by default; `access-quests on|off|status`.
  Journal selection reads current objective/progress without a duplicated title;
  empty detail panes explicitly report missing objective text in all 13 locales.
  Update/primary-goal events speak even if journal text is absent. Identified
  objective changes speak their current text; dialogue/UI defer speech.
  `[quest]` logs, `docs/quests.md`; live NVDA check pending.
- Ground items: Ctrl+I toggles proximity speech; Ctrl+L toggles spatial loops;
  `access-items on|off|sound-on|sound-off|status`. Fixed screen axes, rear pitch
  0.94. Nine item OGG assets require FFmpeg at build time, no runtime decoder DLL.
  Quest items and nine quest-item interactions (including Inifuss) use the
  supplied quest cue, sharing Ctrl+L; two quest voices get priority. Quest cues
  repeat about every 700 ms with 45-subtile reach. All neutral Cairn Stones
  qualify; scan/catalogue/beacon identify their fixed symbols. Only opening
  the deciphered scroll reads its sequence. Preserve the player's choice;
  never select the correct stone or label it with its solution rank.
  Nearby loaded rooms only. `docs/ground-items.md`, `docs/cairn-stones-re.md`.
  User reported silence in the first live test: raw loops were much too quiet.
  User now confirms audibility but requested quieter loops and silence while
  falling. Installed: gain 0.4, pile cap 0.5 (about 3.5 dB lower), and native
  OnGround-only playback. Follow-up listening remains pending. Read
  `docs/ground-items.md`; `[item-audio] progress` records actual sample advancement.
- Entity scan: right-stick push speaks the nearest visible entity in that screen
  direction with its distance; repeat cycles. Ctrl+Numpad 8/4/6/2 and Ctrl+E;
  `access-scan on|off|status|up|left|right|down|range <subtiles>`; log `[scan]`.
  Sources: monsters/NPCs/objects (`native_entities.cpp`, `docs/entity-units-re.md`)
  and ground items. `docs/entity-scan.md`.
  Fixed stairs/level passages also use existing logical-room presets and bypass
  ordinary range/walls; stable identity survives unit unloading. Never-generated
  positions remain unknown. Only scan/beacon request distant presets, not ambient
  loops or NPC proximity. `docs/distant-exits.md`.
- Sonar radar (2026-09-16 redesign): enabled by default, Ctrl+R toggle / Ctrl+T
  status; `access-radar on|off|status|dump|test`. Still the **four** left-stick
  screen cardinals (up/left/right/down) with the original tin/tock sound
  design (120 ms cue, ±0.9 pan, 1100/260 Hz, Down 14% lower) — a review
  attempt at eight directions and a new sound design was tried live and
  reverted at the user's request after listening. What changed and stayed:
  one confirm-by-travel state machine per direction, built on the
  connected-passage/object-filtering scan; no more ray/geometry/memory
  classifiers or retries. A forensic analysis of an 18:10 live session found
  the route search's lateral tolerance (was 3 cells) and the clutter filter's
  removable span (was up to 20 cells) were hiding walls and deleting real
  obstacles; both are narrowed now (1-cell tolerance, 5-cell clutter cap),
  and openDepth/close moved to 10/7. Log prefixes: `[radar]`
  (lifecycle/status/generated cues, now with `stick=<x>,<y>`),
  `[radar-direction]`/`[radar-collision]` (rate-limited snapshots),
  `[radar-state]`/`[radar-map]`/`[radar-motion]` (Ctrl+T/dump), `[radar-audio]`
  (queue lifecycle). Full model, parameters and validation checklist:
  `docs/radar-redesign.md`. Live listening validation of this build is the
  current next step; `docs/sonar-radar.md` and its listed follow-ups describe
  the superseded pre-redesign classifier, retained as history.
- HD local footsteps: Ctrl+F / `access-footsteps on|off|status`. Repeated stationary walking
  events are suppressed; any native fractional movement restores them. Three whole-function
  fingerprints guard the hook. `[footsteps]` logs state changes/counters; `docs/footsteps.md`.
  The 23:19–23:22 reproduction confirms up-left wall sliding while held-up clearance stays
  blocked: 328 allowed footfalls, no stalled/read-failure/unresolved-foreign events. Footfalls
  stopped being recorded once the final position became fixed. Keep sliding audible; a blocked
  straight ray does not prove total immobility. The later 23:52 case likewise shows real world-X
  travel with up/right blocked; Ctrl+T now includes actual recent movement feedback.
  Five-second active-event summaries expose mode, movement and reset reasons for any different
  failure. Actual repeated-stall suppression remains unverified. User chose to test while
  playing; do not take control or mix desktop inputs with their movements.
- User prefers cue logging before audio capture. `docs/radar-event-log.md` describes automatic
  generated/queued/submitted/completed/cancelled records. Join event_ms + direction in the latest
  load session, using monotonic timing instead of the delayed SDK prefix. Eight navigation chains
  were verified in the latest run; submission is not proof of speaker output or navigation accuracy.
- Loader config `d2rloader/config/d2rloader.toml` must keep `text_locale = "esES"`,
  `audio_locale = "esES"`, `enable_console = true`.

### Rules

- Commit (English, short) and push to `origin main` after each fix the user asked for; the repo is
  the deliverable. **Never create GitHub releases** unless explicitly asked.
- PRISM is the only screen-reader library. No Tolk.
- No magic numbers: every offset/constant is named and documented with its source (layout JSON,
  log measurement, RE evidence). Derive from game data at runtime when possible.
- Never block the game's UI thread: all PRISM calls run on the speech thread
  (`screen_reader.cpp`); loader widget calls are cheap but must stay on the UI thread.
- Temporary files go to the session scratchpad, never into the repo.
- Keep `STATUS.md` current (section table, derived facts with sources, next step) whenever a chunk
  is finished; update `README.md` when user-facing behaviour changes.
- Record user confirmations in `STATUS.md`. The user retired `GEMINI.md` on 2026-09-15:
  ignore it and do not update it, overriding the earlier Gemini tracking instructions.

### Architecture (src/)

| Module | Role |
|---|---|
| `plugin.cpp` | D2RLoader entry points, console commands, per-tick order: input, `GameTextReader::Tick`, old `FocusTracker::Tick` when text does not own focus, UI messages, native probes |
| `ui_message_monitor.cpp` | Listens to the game's UI message bus (`PanelManager:OpenPanel`, `FrontEndNavigation:To*`, `CharacterCreate:Hover`, `OptionsPanelMessage:Set*`, `ScrollController:ManualScrollInput`); announces panels, navigation, class hover + description, modal prompts (native text, 120 ms after open) |
| `panel_state.cpp` | Open-panel stack (reset on `ToFrontEnd`: preloaded in-game panels like EmoteWheelPanel are invisible) |
| `focus_tracker.cpp` | Controller focus: polls the game's `FocusManager/FocusIndicator` rect (self-requeued `runOnUiThread` pump), matches it against `generated/panel_widgets.h`, speaks label/role/value/tooltip; dropdown popup rows and character rows from native text |
| `native_focus.cpp`, `skill_navigation.cpp`, `native_skill_navigation.cpp`, `native_cursor_gesture.cpp`, `skill_grid.cpp` | Native catalog identity fixes silent menu actions; D-pad selects once per full press/release and refreshes stock hover for matching skill descriptions. Native action legends/current bindings and branch counts: `native_controller_help.cpp`, `controller_text.cpp`, `native_progression.cpp`. Fourteen UI suites / 435 checks pass; user confirmed descriptions and binding/action hints. Live spend-point hint awaits an available point. `access-skill-grid on\|off`; `docs/skill-actions.md` |
| `widgets.cpp` | SDK WidgetService wrapper: handles cached for the plugin's lifetime (they are name paths), anchors applied against the 3840x2160 canvas for 0x0 parents, per-poll rect memo |
| `game_text_reader.cpp`, `ui_text.cpp` | Gameplay text context, lifecycle and testable reading policy; runs before the old focus reader and owns NPC/dialogue/tutorial focus while active |
| `ui_notifications.cpp` | Visible HUD notification rows and temporary informational prompts; text diffing and noninterrupting speech, without reading chat history |
| `native_memory.cpp`, `native_ui.cpp` | Guarded copies, native visible tree, class ancestry, actual focus, button captions/help/legends and equipment locations; evidence in `docs/native-ui.md` and `docs/native-tooltips.md` |
| `native_tooltips.cpp`, `interaction_reader.cpp` | One verified tooltip draw hook copies primary target/item/action descriptions; shared action/grid/equipment reader with selected tabs, coordinates, slot names, stale-description filtering and target-name HUD; `docs/native-tooltips.md` |
| `native_widgets.cpp` | Game widget objects via D2RCore.dll's slot table (PanelManager global, FindPanel, FindChildWidget, SetText); engine string reader; `TextAt(panel, path)`; probes |
| `control_state.cpp`, `settings_file.cpp`, `input_direction.cpp`, `display_modes.cpp`, `character_saves.cpp` | Toggle/carousel/dropdown values (Settings.json baseline + input direction), display modes for the resolution list, offline character saves (fallback) |
| `async_log.cpp` | Bounded background queue for runtime SDK logging; loader flushes disk per line, so UI callbacks only enqueue |
| `tab_reader.cpp` | Shared selected-tab state across visible panels, including controller overlay and unfocused stash; inventory consumes the same state |
| `screen_reader.cpp` | PRISM on a dedicated speech thread; `Speak(text, interrupt)` only queues |
| `footsteps.cpp`, `native_footsteps.cpp`, `footstep_service.cpp` | Pure stalled-motion policy, verified HD footfall hook, local identity/position reads, toggle and event-only diagnostics |
| `ground_items.cpp`, `native_ground_items.cpp`, `ground_item_service.cpp`, `ground_item_text.cpp` | Nearby ground snapshots, diff-gated localized speech, separate toggles and lifecycle/UI handling |
| `item_audio.cpp`, `item_spatial.cpp`, `item_wave.cpp` | Peak-normalized PCM loops, dedicated XAudio2 worker, X3DAudio stereo positioning and rear pitch |
| `speech_strings.*`, `strings/<locale>.h`, `localization.cpp` | Plugin phrases in all 13 game locales (one header per locale, picked by probing a game string) and the game's own string tables via the SDK |
| `tools/` | CASC extraction, layout indexer, catalog generators (`gen_panel_widgets.py`, `gen_panel_titles.py`) → `src/generated/` |

### Hard-won facts (details and sources in STATUS.md)

- SDK widget handles are **name paths**, not objects; there is no text, focus or enabled getter.
  Native objects come from D2RCore's resolved game functions; widget name at `+0x8`, a text box's
  displayed text at `+0x88` (UTF-8).
- Dropdown popups show 13 recycled slots (`Items/ListItem0..12`): read each slot's `TextBox`
  text, do not infer options from rects.
- PRISM/NVDA `speak` blocks 300-800 ms → speech thread. Re-reading many rects per press through
  the loader also stalls; refresh only near the indicator after a settled scroll.
- Class selectors, hidden table rows (VoiceLanguage), the game version dropdown, save file v105
  header, and the text-language locale order all have documented handling in STATUS.md.
