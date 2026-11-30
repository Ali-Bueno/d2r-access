# Teleport

How the game takes a Teleport, and how a blind player aims one.

## Toward the scanner's thing (2026-11-29)

With Teleport in a hand, that hand's key (A left, W right) casts it once toward what the scanner
names, as Shift+Home walks there: as far along the straight line as `TeleportAim::Range` (55), on a
cell whose eight neighbours are open, up to `Slack` (3) cells beside the line, stepping back toward
the player until one is found (`src/teleport_aim.cpp`, `tests/teleport_aim_tests.cpp`). Walls between
do not count, as they do not for the skill. Each press is one hop; pressing again goes on.

The user chose this over a facing direction, which the game does not expose (the user, 2026-11-29:
"just teleport toward scanner"). No setting.

Said: "Nothing selected to teleport to"; "%s is right here" within `MinHop` (3); "No open ground
toward %s". Log: `[teleport] toward NAME at x,y from x,y: aim|close|no ground x,y`.

**Not yet: Quick Cast.** With the game's Quick Cast Skills on, an F key casts Teleport itself, at
the parked pointer, the screen corner. The quick-cast hook (`0x149550`) sees the key, but the cast
leaves on a later frame from the pointer's ground cell; aiming it needs that conversion found and
held, as `NativeHover::Hold` holds a unit ([skill hotkeys](skill-hotkeys.md#quick-cast)).

## What is known

- A sighted player puts Teleport on a mouse button and clicks the ground; the character appears
  there, over walls and gaps. General Diablo II knowledge, **not measured** here.
- The mod can send it without the pointer: `PlayerCommand` 0x05 / 0x0C, left / right skill at a cell
  (`NativeActions::SkillAt`, [keyboard actions](keyboard-actions.md)). The command carries no skill;
  the hand's selected one is cast.
- Before 2026-11-29 the skill key cast Teleport on the player's own cell (`SkillHere`, it is no
  attack); a quick cast still goes to the parked pointer's corner.
- Skill id 54 (`generated/skill_tree.h`). MEASURED from an item's skill too: the user's item read 54
  in the log (`[skill-hotkey] slot=7 skill=54`).

## The probe

In the developer console (`Ctrl+`` in game), with Teleport selected in either hand (right first):

- `access-actions teleport up 10 20 40`: one cast per number, that many subtiles in that screen
  direction (`up`, `down`, `left`, `right`), each sent after the last landing was read.
- `access-actions teleport <dx> <dy>`: one cast at that subtile offset.
- `access-actions teleport range 30 40 ...`: one cast per number at open ground that far away (its
  eight neighbours open too), the first such of 64 headings from screen up; none found is skipped.
- `access-actions teleport clear`: drop what is queued.

Log lines, `[teleport]`:

- sent: `from x,y at x,y (+dx,+dy), right hand; aim cell open|blocked|unknown|..., walkable straight
  line|a wall or gap between; handed over 1`
- 1.5 s later: `landed x,y; moved M of A asked; along L, beside B, D from the aim`

`access-actions log on` also logs the game's own commands, to compare with a cast the game sends.

## Measured, 2026-11-29 (Cold Plains, level 3, right hand, the user's item)

| shot | aim cell | landed | reading |
|---|---|---|---|
| up 10 | open, straight line clear | exactly on the aim | taken as given |
| up 20 | open, straight line clear | exactly on the aim | taken as given |
| up 40 | blocked, wall or gap between | 33.8 of 39.6 out, 9 cells from the aim | a blocked aim is moved to open ground near it; it still jumped |
| right 80 | blocked, wall or gap between | did not move | refused: too far, off the loaded map, or no open cell near; **not told apart** |

`SkillAt` with Teleport in the right hand works without the pointer.

## Measured: range, 2026-11-29 (Cold Plains, open aims with open neighbours)

| shot | offset (subtiles) | landed |
|---|---|---|
| range 30 | -21,-21 | on the aim |
| range 40 | -28,-28 | on the aim, across a wall or gap |
| range 50 | -35,-35 | 1 cell off the aim |
| range 60 | -42,-42 | on the aim, across a wall or gap |
| range 70 | -65,+27 | refused, did not move |

**The limit lies between 60 and 70 subtiles.** Not told apart: a limit on the distance, or on one
axis (the 70 had 65 on x; the 60 had 42 on each), as the click code's per-axis test is
(keyboard-actions.md). Still open: that, and whether the refused cast cost mana or a charge.

## Open questions

1. Range: answered, 60 to 70 subtiles (above); distance or one axis still open.
2. A blocked aim: answered, moved to open ground near it.
3. Across a wall: answered, lands on the far side.
4. Charges: the id is the same (54); whether a refused cast spends one is not measured.
