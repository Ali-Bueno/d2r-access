# Diablo II Resurrected Access

## Mod overview and control summary

### Mod by Alisson, documentation written by BFBeast666

### Conventions

Every table gives the button on a standard Xbox One/Series pad, the button on a PlayStation 4/5 pad,
and the key on the keyboard.

| Xbox | PlayStation | What it is |
|---|---|---|
| Directional pad | Directional buttons | the cross-shaped pad under the left thumb |
| Left stick/Right stick | Left stick/Right stick | The joysticks, abbreviated LS/RS |
| A, B, X, Y | Cross, Circle, Square, Triangle | the so-called "face buttons" on the right side of the controller |
| RB/LB | R1/L1 | the upper two shoulder buttons, used to tab through various menus |
| RT/LT | R2/L2 | the lower two, curved shoulder buttons, also used to tab through various menus |
| L3 | L3 | pressing in the left joystick |
| R3 | R3 | pressing in the right joystick |
| Menu | Options | The small button in the right half of the controller's center |
| View | Create (PS5), Share (PS4) | The small button in the left half of the controller's center |

"Press" means a normal, quick tap of the button.

"Long-press" means "hold until the game does something". Long-press actions are usually confirmed
with some audio feedback, like the clink of coins when selling an item for example.

The keyboard has no Mod key and no long presses: each mod command has a key of its own, mostly with
Ctrl or Shift, and in menus the A key is the mouse's left click and D its right click, with Shift,
Ctrl or Alt where the game asks for a modified click. Every key is listed in the Keyboard section
of the package's `README.html`.

### General menu navigation

| Action | Xbox | PlayStation | Keyboard |
|---|---|---|---|
| Move cursor/focus | Directional pad | Directional buttons | Arrows |
| Accept | A button | Cross button | A |
| Cancel | B button | Circle button | Esc |
| Main mod function key (labeled "Mod" from now on) | View | Create/Share | — |
| Mod settings | Mod+RB | Mod+R1 | Ctrl+S |
| Move inside the mod settings menu | Right stick up/down | Right stick up/down | Page Up/Page Down |
| Enter sub-menu, switch setting | Right stick right | Right stick right | Space |
| Adjust slider | LB/RB | L1/R1 | Shift+Space/Space |
| Leave a sub-menu | Right stick left | Right stick left | Backspace |

### Mod commands

| Action | Xbox | PlayStation | Keyboard | What it does |
|---|---|---|---|---|
| Vitals readout | Mod+X | Mod+Square | Z (life), X (mana) | Reads life, mana, experience to next level, active skills, ammo counts, worn-out equipment and usable corpses in range. On the keyboard Z says life and X mana only; Ctrl+S `life-experience` (Alerts, off) makes Z say the experience after the life |
| Party vitals | Mod+RT | Mod+R2 | Shift+Z | Each press cycles through your current party, announcing their life percentage or head count (for summons). Party in this context refers to mercenaries, summons and human players (in multiplayer) |
| Read skill bar 1 | Mod+LT | Mod+L2 | — | Lists your currently equipped skills on your first skill bar by button |
| Read skill bar 2 | Hold LT | Hold L2 | — | Lists your currently equipped skills on your second skill bar by button |
| List passages | Mod+Y | Mod+Triangle | Ctrl+Y | Announces available passages from the current area (only in dungeons) |
| Area scanner | Mod+B | Mod+Circle | Ctrl+O | Gives a rough overview of your current location, reading explored areas in each direction as well as discovered exits and landmarks |
| Area descriptions | Mod+RS up | Mod+RS up | Shift+Y | Reads a short description of the current area |
| Forget explored areas | — | — | Shift+O, twice | Forgets what you explored in the current area, so every room is unexplored again; the exits and waypoints found stay known. Press twice within three seconds |
| Scanner | Right stick | Right stick | Ctrl+Page Up/Page Down, Page Up/Page Down | RS up/down (Ctrl+Page Up/Page Down) cycles categories (doors, items, enemies), RS left/right (Page Up/Page Down) cycles entries in each category. The scanner is updated with things you encounter. On the keyboard, Home repeats the entry |
| Set beacon | Mod+LB | Mod+L1 | Ctrl+B | Places an audio beacon on the currently selected scanner target |
| Beacon follows the scanner | Mod+A | Mod+Cross | Alt+B | Turns on or off: each thing the scanner names gets the beacon at once, and scanning something else moves it. Also in the settings, Navigation group. With "Route on BACK+A" turned on, this is Mod+RS down |
| Route finder | Mod+RS down | Mod+RS down | Ctrl+E | Speaks the route to the current scanner target. With "Route on BACK+A" turned on (mod settings/Controller), it moves to Mod+A (Mod+Cross) |
| Toggle audio loot filter | LB when not in a menu | L1 when not in a menu | Ctrl+S, then "Loot filter" in the Loot filter group | Engages/disengages the audio loot filter. It does not "hide" items, it just keeps them from repeating their drop sounds. See "The audio loot filter" below for a more detailed explanation and how to set it. |

The keyboard has no skill bars: F1 to F8 choose the skill, and the mod says it when it changes.
With the game's option Quick Cast Skills on, those keys cast the skill at once instead, aimed at the
monster or corpse the skill would take, and the skill you had stays selected.

### Buff expiration

A short falling chime means a buff has worn off or a shield has broken. To hear which one,
open settings with Ctrl+S, Mod+RB on Xbox or Mod+R1 on PlayStation. In **Alerts**, find
**Buff expiration** and choose speech or chime and speech. You can also turn the alert off.
To learn the sound, open **Sound glossary** and find **Buff expired**.

Refreshing a buff or switching directly between alternatives such as Fade and Burst of Speed
stays quiet. When several buffs end together you hear one chime and, with speech on, their names.

### Keyboard-only commands

With no stick to aim, the keyboard has these commands of its own:

| Action | Keyboard |
|---|---|
| Walk to the nearest usable thing and use it | D |
| Delete the character you are on, in the character list (then hold A on Yes until the count ends) | Delete |
| Next/previous monster on screen | Tab/Shift+Tab |
| Next/previous dropped item on screen (then D picks it up) | Period/Comma |
| Next/previous object on screen: chests, shrines, doors and so on (then D uses it) | Shift+Period/Shift+Comma |
| Next/previous NPC on screen (then D talks to it) | Right bracket/Left bracket |
| Walk to the nearest unexplored room | H |
| Walk to what the scanner named (an exit is taken) | Shift+Home |
| Retreat the way you entered the level | Ctrl+R |
| Stop walking | End |
| Radar status | Ctrl+T |

### The audio loot filter:

By default, all items dropped by enemies or from chests loop their drop sound. Since loot is plentiful
in Diablo II, this can get very unwieldy very quickly. In the mod settings/Loot Filter options, you can
specify which kind of sounds are NOT looped when the filter is engaged. You can filter in broad
categories (potions, gems/runes and equipment) and further fine-tune dropped equipment loop sound
behavior based on the item's rarity. All filters are off by default and need to be manually
configured. A sensible configuration for people halfway through Act I would be "Potions: off,
equipment — magic". All rarity filters are "current rarity and everything above". Silver
(socketed/ethereal) items are never filtered. And to repeat — the "filtered" items are not hidden or
removed, you can still pick them up when walking over them. This is very useful knowledge when you're
running out of potions and can replenish your stock from the world.

### In-Game controls

| Action | Xbox | PlayStation | Keyboard | Notes |
|---|---|---|---|---|
| Move your character | Left stick | Left stick | Arrows, held | Many games allow you to use the left stick and directional pad interchangeably. Diablo II does not. It is good practice to think of the D-pad as reserved for menu navigation and potion use while the left stick is your movement input |
| Attack/use skills on skill bar 1 | A, B, X, Y, RB and RT | Cross, Circle, Square, Triangle, R1 and R2 | A, held (left skill), W, held (right skill) | Can be freely rebound through the player menu/skills page, see below. On the keyboard, Shift+A, held, attacks in place |
| Use skills on skill bar 2 | Hold LT+A, B, X, Y, RB and RT | Hold L2+Cross, Circle, Square, Triangle, R1 and R2 | F1 to F8 choose the skill | Can be freely rebound through the player menu/skills page, see below |
| Interact | A button | Cross button | D | Use this outside of combat to talk to NPCs, pick up items, open chests or perform other interactions with the world |
| Walk to your target, like the mouse | Mod+RB, Controller group | Mod+R1, Controller group | Ctrl+S, Controller group | Off at first. A melee attack walks to its target, around walls too, and A walks up to an NPC anywhere on screen, the one you aim at first. Anything else at hand keeps its usual priority |
| Use belt slot 1 | Directional pad left | Left button | 1 | |
| Use belt slot 2 | Directional pad up | Up button | 2 | |
| Use belt slot 3 | Directional pad down | Down button | 3 | |
| Use belt slot 4 | Directional pad right | Right button | 4 | Uses potions from the respective belt slot. See "Potions and the belt" |
| Open player menu | Press Menu | Press Options | I, C, T, Q | Opens the player menu. Normally defaults to the inventory screen, but if pressed directly after leveling up or receiving a quest update, the game takes you to the menu it wants you to see (stats/skills/quest). On the keyboard each page has its key: I inventory, C character, T skills, Q quests |
| Page through player menu | LB/RB | L1/R1 | Home/End | Opens the various pages in the player menu. LB moves left, RB moves right and the menu wraps at the end |
| Page through sub-windows | LT/RT | L2/R2 | Page Up/Page Down | Several windows have more windows in them, most prominently the skills and options pages. LT/RT switches through them. |
| Move cursor/focus | Directional pad | Directional buttons | Arrows | Your main way of interacting with menu screens, this lets you "see" what's in each. On the keyboard an arrow goes to the nearest thing that way; Ctrl+S `menu-arrow-return` (Items and menus, off) makes the opposite arrow go back to where you came from |
| Next / previous item or skill | | | Tab / Shift+Tab | On the keyboard, in the inventory, stash, shop and skill tree: the items (empty cells skipped) and skills one after another as a list, panel by panel from the left, each in reading order, going round at the end. Ctrl+S `menu-tab-list` (Items and menus, on) |
| Press buttons/adjust sliders in menus | A button and directional pad | Cross button and directional buttons | A, and Left/Right on a slider | |
| Read tool tips/info windows | Right stick up | Right stick up | J | Many things in Diablo II have more info than can be crammed into a quick focus window. RS up reads, for example, full item descriptions. On the keyboard, Shift+Up/Down read the tooltip line by line |
| Read character information | Right stick down | Right stick down | Shift+Down (Shift+Up goes back) | Works both on the "Character" and "Mercenary" pages of the player menu and will read your vital statistics line by line |

### Potions and the belt

The keyboard cursor enters the belt on row 1, the bottom row. Keys 1 through 4 drink from that
row. Press Up to reach the reserve rows. With hand speech on, placing a potion above an empty
bottom slot triggers a warning on both keyboard and controller. Move it to row 1 to use it.

The belt initially holds 4 potions of any kind and items for the "Belt" equipment slot bought from
vendors can add more rows. That means you still only have four belt slots, but each slot can have up
to four total uses. The game groups similar potions together per slot. So if you have a health potion
in slot 1 and room for more, the game will put the next healing potion you decide to pick up into slot
one as well. The game fills empty belt slots with the next potion you pick up, no matter if it's an
antidote, a stamina potion or a precious Full Rejuvenation potion.

### Player menu/Skill trees:

| Action | Xbox | PlayStation | Keyboard |
|---|---|---|---|
| Move through skill nodes | Directional pad | Directional buttons | Arrows |
| Select a skill to learn | Long-press the A button | Long-press the Cross button | A |
| Assign to skill bar | Long-press the X button | Long-press the Square button | S or Shift+S opens the right or left skill list, then F1 to F8 on the skill |

Diablo II Resurrected has a very flexible controller layout — you can freely decide which of your
buttons fire off which skills. After learning a new active skill, you NEED to assign it to one of the
available skill bar buttons. Long-pressing X (Square) on an active skill opens a new window and by
pressing any of the A, B, X, Y, RB or RT buttons (Cross, Circle, Square, Triangle, R1 or R2) you will
assign the skill to that button which represent your first skill bar. Some builds, especially those
using summons, often need more buttons. D2R has a second skill bar, accessible when holding LT (L2).
Skills on Bar 2 are used by holding LT and pressing the A, B, X, Y, RB and RT buttons.

To identify a summon before dismissing it, put **Unsummon** from page 4 (General Skills)
on either bar and aim at your summon. You hear its name as the target changes. Two of
the same kind can sound like “Goatman 1” and “Goatman 2”. The numbers follow your
current group and can change when a summon joins or leaves. A Warlock with **Bind Demon**
on either bar can also hear the bound demon's own name when the game provides it.

On the keyboard there are no skill bars: A on a skill in the tree learns it, and in a skill list
(S for the right hand, Shift+S for the left) F1 to F8 bind the skill under the cursor to that key.
In play those keys choose the skill, and A (left) or W (right) uses it.

Skills that need a corpse (Raise Skeleton, Corpse Explosion, Revive, the Barbarian's Find Potion and
Find Item and others) go on the nearest usable corpse on screen. If there is none the mod says so.

Besides each character's three skill trees, D2R also has a fourth page where you can find so-called
"general" skills like Basic Attack and Open Town Portal. These general skills can be rebound at any
time. Some only work with particular pieces of equipment — setting "Throw" to a button and not having
a throwable weapon equipped does nothing, also "Loot to Cube" only works when you have a Horadric
Cube in your inventory.

### Player menu/Character screen

| Action | Xbox | PlayStation | Keyboard |
|---|---|---|---|
| Read player info/attributes/attack data/resistances | Right stick down, one line at a time | Right stick down, one line at a time | Shift+Down, one line at a time |
| Read advanced stats | Press View, then right stick down as above | Press Create/Share, then right stick down as above | A on the Advanced Stats button, then Shift+Down as above |

With stat points remaining:

| Action | Xbox | PlayStation | Keyboard |
|---|---|---|---|
| Select attribute to increase | Directional pad up/down | Up/down buttons | Up/Down arrows |
| Add one stat point | Long-press A button on attribute | Long-press Cross button on attribute | A on the attribute's plus button |
| Add five stat points | Long-press X button on attribute | Long-press Square button on attribute | — |
| Add all remaining stat points | Long-press R3 (right stick button) | Long-press R3 (right stick button) | — |

Careful! Stat point allocation is permanent, there is no "subtract stat point" command and you only
get three respec offers for each character (after clearing a certain quest early on in each of the
three difficulties).

### Player menu/inventory, shop and stash management

The player inventory contains two sections — the equipment portion which holds equipment slots
(weapons, armor, head gear, belt, boots, two rings and one amulet) and a 4 rows by 10 columns sized
inventory which holds unequipped items, charms and certain consumables.

Shopkeepers and the stash have several pages of windows, use RT and LT (R2 and L2; Page Up and Page
Down on the keyboard) when paging through their stock or the different stash tabs. These windows
behave exactly like the player inventory, only they are substantially larger at 10 rows by 10
columns.

#### In player inventory:

| Action | Xbox | PlayStation | Keyboard |
|---|---|---|---|
| Move focus | Directional pad | Directional buttons | Arrows |
| Pick up, put down item | Press A button on item/another item/inventory/stash/vendor cell | Press Cross button on item/another item/inventory/stash/vendor cell | A |

Putting down an item in an equipment slot equips it, removing it unequips. Putting down an item in an
occupied equipment slot or inventory slot exchanges what you are currently "holding" with the item
you're hovering over. You can manually place potions of any kind in any belt slot. Picking up an item
in your inventory and moving into a shop window and putting it down will sell it. Picking up a gem,
jewel or rune and placing it in an item with open sockets will socket it. THIS IS IRREVERSIBLE (short
of a very expensive late-game recipe which only leaves the base item, BUT NOT THE SOCKETABLES behind).

| Action | Xbox | PlayStation | Keyboard |
|---|---|---|---|
| Quick Equip (in inventory)/Quick Unequip (in Equipment) | Long-press A button | Long-press Cross button | Shift+A |
| Drop gold | Press A on the gold field, type in the amount you want to drop and confirm with A | Press Cross on the gold field, type in the amount you want to drop and confirm with Cross | A on the gold field, type in the amount and press Enter |
| Drop item | Press X button | Press Square button | Ctrl+A |
| Compare currently focused with equipped, similar item | Press and hold Y button | Press and hold Triangle button | Shift+Page Up (the whole item), Shift+Page Down (the equipped one) |
| Use consumable (potion, activate scroll/tome, some quest items) | Long-press A button | Long-press Cross button | D |

While holding Y (Triangle), move the left stick: left reads the focused item, right the equipped one
it compares with. To hear the equipped item as soon as you hold Y, turn on mod settings/Items and
menus/Equipped item comparison read aloud.

An activated Identify scroll requires you to move the cursor over an unidentified item. Press A
(Cross; A on the keyboard) to identify.
<!-- The original text continues "Pressing A" and stops there: to be finished by BFBeast666. -->

#### In shop windows:

| Action | Xbox | PlayStation | Keyboard |
|---|---|---|---|
| Buy items | Press A button, then confirm with A button | Press Cross button, then confirm with Cross button | D |
| Bulk buy (potions, scrolls, keys etc.), will fill applicable containers (scrolls go in tomes in stacks of 20 max, potions fill belt slots) | Long-press X on consumable | Long-press Square on consumable | Shift+D |
| Quick sell (from player inventory with shop open) | Long-press X on item | Long-press Square on item | Ctrl+A |
| Refresh available items in a "Gambling" window | Press L3 | Press L3 | — |

Careful! You can sell any item to any vendor but there is no guarantee you can buy it back if they
don't have a fitting shop window. For example, selling any item to Gheed when his Gambling window is
open is irreversibly lost.

Only at Blacksmiths (Charsi, Fara, Hratli, Halbu & Larzuk):

| Action | Xbox | PlayStation | Keyboard |
|---|---|---|---|
| Repair all equipment | Press L3 on any player equipment or inventory cell | Press L3 on any player equipment or inventory cell | Ctrl+R |

Item receptacles in the world (Charsi's Imbue window, the socket for the Horadric Staff, the Hellforge
etc.):

| Action | Xbox | PlayStation | Keyboard |
|---|---|---|---|
| Quick move item to/from window | Long-press X | Long-press Square | Ctrl+A |

#### Stash operations:

| Action | Xbox | PlayStation | Keyboard |
|---|---|---|---|
| Page through stash tabs | RT/LT | R2/L2 | Page Down/Page Up |
| Page through shared stash sub-pages | RB/LB | R1/L1 | Alt+Page Down/Alt+Page Up (Ctrl+Shift+Page Down/Up: ten pages) |
| Move focus | Directional pad | Directional buttons | Arrows |
| Pick up, drop | Press A button | Press Cross button | A |
| Quick-move item between inventory and the currently open stash window | Long-press X button | Long-press Square button | Ctrl+A |
| Quick-sort gems, runes and materials into stash | Press Y button with any open stash window | Press Triangle button with any open stash window | — |

Quick-sorted items go into their fitting tabs (gems, runes, materials, which also includes
Rejuvenation potions).

The stash is split into five distinct tabs with unique functionality. The leftmost one is the Personal
tab. Any item and gold placed in it are accessible ONLY to the character that put them there. The
Personal tab is the only one in which you can store quest items like the parts of the Horadric Staff,
Khalim's Organs or Wirt's Leg. No other stash tab will accept these items. Also, gold placed in this
stash tab (and this stash tab ONLY) will be used when buying items from shops in town. It also will be
used when a character dies and Death claims a portion of that character's wealth.

The Shared stash tab has five pages and its own, separate gold receptacle. These five pages can be
accessed from any character on the same account and it is good practice to dedicate each page to a
particular use case (one page as an item transfer space where useful items for your other chars can
be moved to and from, one page for rings, amulets and jewels, one for set items, one for other
valuable loot and so forth). Gold placed here will not be used to pay vendors in town when player gold
runs out, but it ALSO will not be taxed by Death if a character dies.

The gem, material and rune tabs hold their respective items, sorted by quality or rune type. Be aware
that there is a cap of 99 for each stack in these tabs. So you can only stash a maximum of 99 chipped
topazes, 99 minor rejuvenation potions or 99 Ral runes. Given the way D2's economy works with runes
and gems, you will rarely hit that cap aside from Rejuvenation potions, which you will amass quite
quickly if you're frugal with them. Besides allowing for quick-sorting, these three stash tabs have
built-in Horadric Cube functionality if the player has one in their inventory.

### The Horadric Cube

During the events of Act II you will receive an item called the Horadric Cube. It is one of the most
useful things a character will get their hands on. Cain will give you a basic run-down on what you
can do with it, but the crafting rabbit hole goes much, much deeper.

In general, operating the cube works much like handling the stash or a vendor window, with some
added comfort features.

#### General operations

| Action | Xbox | PlayStation | Keyboard | Notes |
|---|---|---|---|---|
| Open the cube | Long-press A button on the cube | Long-press Cross button on the cube | D on the cube | Opens the cube when it's in the player inventory |
| Move cursor | Directional pad | Directional buttons | Arrows | |
| Transmute items | Press A button on the Transmute button | Press Cross button on the Transmute button | A on the Transmute button, or Alt+T | Executes the current recipe |
| Pick up, drop | Press A button | Press Cross button | A | Just like normal inventory operation |
| Move item | Long-press X button | Long-press Square button | Ctrl+A | Moves any item to or from the cube |

#### The cube in the stash

When accessing the stash with the cube in the inventory, the gem, material and rune stash tabs will
have the cube open right on their page, facilitating quick transmutation of gems, materials and
runes.

| Action | Xbox | PlayStation | Keyboard | Notes |
|---|---|---|---|---|
| Quick-move one | Press Y button | Press Triangle button | — | Moves a gem, material or rune into or out of the cube; out of the cube, it is sorted back into its tab |
| Quick-move three | Long-press Y button | Long-press Triangle button | — | Moves three of the same gem, material or rune into the cube only |
