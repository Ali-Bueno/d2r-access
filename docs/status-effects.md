# Harmful states on the player (2026-10-14)

A tester asked for poison, freezing, chill and every curse to be spoken with high priority as
they begin ("You are poisoned", "You are frozen", "You are afflicted by Amplify Damage"). Only
poison was spoken before, queued.

## Reading

The verified state checker `0x3351B0(unit, state)` (`docs/combat-status-evidence.md`: the health
orb's poison colour calls it with state 2) takes any `states.txt` row. `NativeStatus::PlayerStates`
asks it for each listed state on the live local player, under the same fingerprints; a fault or a
dead or absent player reads nothing, which changes nothing.

## Which states

`game-data/global/excel/states.txt` (232 rows, Reign of the Warlock included; `*ID` = row) has no
debuff column, so the list is explicit (`src/status_effects.h`):

| state | row | named by |
|---|---|---|
| poison, freeze, cold, stunned, slowed | 2, 1, 11, 21, 24 | the mod's own words (no game string names them) |
| amplifydamage, weaken, dimvision, ironmaiden, terror, attract, lifetap, confuse, decrepify, lowerresist | 9, 19, 23, 55, 56, 57, 58, 59, 60, 61 | the game's name of the skill whose `auratargetstate` they are (66, 72, 71, 76, 77, 86, 82, 81, 87, 91) |
| defense_curse, blood_mana | 113, 114 | the mod's own words: skills 309 and 310 have no description |

Left out on purpose: the `curse=1` rows that are buffs or shrines (battlecry 89, shrines
128-137, bloodlust 141, cloaked 156), taunt (27, a monster cannot cast it on the player), and the
Warlock's hex debuffs (199, 201, 217), which only a Warlock casts. Unverified whether monsters
can reach a player with them; add a row once a log shows one.

## Speaking

`StatusEffects::Tracker` takes a silent baseline on entering a game. A beginning interrupts; an
end is said after `EndHoldMs` (500 ms since 2026-10-19, was 1 s) without the state, and a state back within that time is
the same one going on, so a chill renewed by each cold hit is one chill. BACK+X adds the states on
the player to the life report. Switch `status-alerts` (Alerts, on). Log: `[vitals] effect began|ended`.

How far beginnings and endings may cut in is the player's choice since 2026-10-19
([speech priority](speech-priority.md)): beginnings cannot be cut off, endings (and the shrine's)
cut in, at the tester's request to hear the end of poison or freezing at once.

## Heard first, and shrines ending (2026-10-15)

The tester heard "You are no longer chilled" but never the chill itself: a beginning that
interrupts is cut off by whatever interrupts next in a fight. `ScreenReader::Urge` now speaks it
cutting in and keeps it from being cut off for 1.5 s (now `SpeechPriority::HoldMs`): what comes meanwhile queues
behind it. Shrine blessings (states.txt `shrine_armor` 128 to `shrine_experience` 137, one at a
time) are watched the same way: when the last one leaves the player, "The shrine's blessing has
worn off" (queued; the shrine's own text already says its start). Same switch. Logs: `[vitals]
effect began`, `[vitals] shrine effect ended`.

## Stamina potions and running skills (2026-10-18)

A stamina potion's state (states.txt `staminapot` 180) holds the bar full; more potions add to its
time. Its start says "Stamina frozen at 100 percent" and its end "Stamina consumption back to
normal" (the tester's words), queued, under the same `status-alerts` switch (`[vitals] stamina
potion began|ended`). BACK+X can also say the skills running on the player (`skill-report`, on since 2026-10-18):
the states of `src/generated/skill_states.h` (`tools/gen_skill_states.py`: each class skill's
`aurastate`, not summons' and not a state two skills share), named by their skill, "aura" when
skills.txt says so.

## Antidote and thawing potions (2026-10-18)

Their states (states.txt `antidote` 178, `thawing` 179) add 50 poison or cold resistance for their
time; the game shows nothing for it. A state that begins says "You are fortified" `EndHoldMs` later
and only once no ended effect waits to be said (`Tracker::EndPending`), so "Poison has worn off"
comes first. More doses of the running potion say nothing, and the end is silent on purpose: a
sighted player gets no notice either (the tester). `[vitals] fortifying potion began`.

## Buff expiration

These are all **30 effects** that can trigger a buff expiration alert. The class
identifies the skill. You can also hear an alert when a buff an ally cast on you
wears off or when a shield breaks.

Ctrl+S or Mod+RB (Mod+R1 on PlayStation) opens settings. Alerts > Buff expiration
(`buff-end-alert`) offers off, chime (default), speech or both. It follows the master
vitals switch. The chime follows mod sounds and has a Sound glossary entry. Speech
uses the status-end priority, with the game's localized skill names.

| Class | Player effects |
|---|---|
| Assassin | Burst of Speed, Fade, Blade Shield, Cloak of Shadows, Venom |
| Barbarian | Shout, Battle Orders, Battle Command, Frenzy |
| Druid | Werewolf, Werebear, Feral Rage, Maul, Hurricane, Armageddon, Cyclone Armor |
| Necromancer | Bone Armor |
| Paladin | Holy Shield |
| Sorceress | Frozen Armor, Shiver Armor, Chilling Armor, Energy Shield, Enchant, Blaze, Thunder Storm |
| Warlock | Consume, Psychic Ward, Hex: Bane, Hex: Siphon, Hex: Purge |

**No potion triggers this alert.** With **Status effect and curse alerts** on,
a Stamina Potion announces its start and end. Antidote and Thawing Potions say
"You are fortified" when their protection starts and stay silent when it ends.
Drinking another dose while the same effect is active gives no extra alert.
Shrine blessings, harmful effects and Assassin charge-ups also have separate alerts.

The on-demand skills report checks a wider list of 62 states, including the 30
above. It never announces expirations. Bind Demon appears only in that wider
list. No Amazon skill triggers the buff expiration alert.

### How the list is built

The [generated skill table](../src/generated/skill_states.h) lists the game state
and skill IDs in `SkillStates` and selects the 30 distinct states in `Buffs`.

`tools/gen_skill_states.py` selects player casts with `auralencalc` from skills.txt,
positive timed melee effects and shields that absorb damage. Enhanced Entropy (397)
has `passive=1`, `passivestate=shadow_mastery` and no timed player state. Auras,
charge-ups, penalties, periodic attacks and effects on pets are excluded.

`VitalsService::CheckBuffs` samples the local player.
The state disappearing is what matters, so depletion or early removal also counts.
A missing player, death or failed read clears the baseline. The same 500 ms hold as
harmful effects absorbs refreshes. A replacement in the same states.txt group cancels
the pending end. Feral Rage and Maul can coexist with their forms, so they are tracked
independently. Ends confirmed together share one cue and one list of names. Ends
confirmed outside foreground play are silent.
