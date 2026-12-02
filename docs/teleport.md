# Teleport

How the game takes a Teleport, and how a blind player aims one.

## Toward the scanner's thing (2026-11-29)

With Teleport in a hand, that hand's key (A left, W right) casts it once toward what the scanner
names, as Shift+Home walks there (an area border at its crossing, `BeaconService::PlaceBorder`): to
the cell nearest it within `TeleportAim::AxisReach` (48 on either axis), in the player's room or
one on its near list, where the player's body fits as the game tests it (`TeleportAim::Lands`: the
five-cell cross on the live grid, mask 0x1C09, units' NO_PATH included), and in Duriel's Lair with
nothing between (`TeleportAim::ClearLine`); on a tie the one nearer the straight line, then the
shorter hop (`src/teleport_aim.cpp`, `tests/teleport_aim_tests.cpp`; the server's rule below).
Walls and water between do not count, as they do not for the skill. A hop that brings the player less than `MinHop` (3) nearer is "No open
ground". Each press is one hop; pressing again goes on.

Until 2026-12-02 only cells up to 3 beside the straight line were looked at, stepping back toward the
player: in the user's log (Black Marsh, Monastery Gate, a river across the line) every hop was 5 to 14
steps along the near bank, each landing exactly on its aim. Now the whole square in reach is searched.

The user chose this over a facing direction, which the game does not expose (the user, 2026-11-29:
"just teleport toward scanner"). No setting.

A cast that leaves the player within `MinHop` of where they stood, read 1.5 s later as the probe reads
a landing, says "Teleport did not move you" (log `[teleport] toward NAME: landed …`).

Said: "Nothing selected to teleport to"; "%s is right here" within `MinHop` (3); "No open ground
toward %s". Log: `[teleport] toward NAME at x,y from x,y: aim|close|no ground x,y (+dx,+dy), L left of D`.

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

**The limit is on either axis, not the distance** (2026-12-02): a hop toward Monastery Gate from
Tamoe Highland, -8,-54 (54.6 out, under the old 55 distance cap), was refused five times in the
user's log, while -42,-42 (60 out) landed. It fits the server's cap READ for a corpse cast, 50 subtiles
on either axis ([keyboard actions](keyboard-actions.md)). The aim now keeps each axis within 48, so a
diagonal hop reaches farther than one along an axis. Still open: whether a refused cast costs mana
or a charge; and no refusal is said (the player not moving is not checked).

## Measured: only the near rooms, 2026-12-02 (Black Marsh, the user's logs)

Three casts toward the Forgotten Tower at +48,-48 made Teleport's sound and left the player where
they stood; a -48,+48 hop had landed seconds before. Every hop that landed that day (eleven) ended
in the player's room or one beside it (rooms 8 by 8 tiles, 40 subtiles); the three at +48,-48 aimed
two rooms east (room 2960,1066 from 2944,1074). The aim is kept to the player's room and its near
list (`RoomGrid::nearPlayer`, set by `NativeWorld::Read`). READ since, below.

## Run live, 2026-12-02 17:14-17:16 (Black Marsh)

The near-room aim on loader 1.4.0-beta, from the user's log: 17 casts toward Dark Wood, Tamoe
Highland, the Forgotten Tower and Monastery Gate, and **every one moved the player**; no "Teleport
did not move you". Each `landed` was the aim or one cell short of it (the server's free-cell pick),
each next `from` was that landing, and `left` fell every hop (Dark Wood 242, 180, 125, 80, 40, 0).
Dark Wood, Tamoe Highland and the Forgotten Tower were reached and their crossings hopped onto.

Hops of 41 instead of 48 (toward Tamoe Highland, x 14838 to 14879, 14878 to 14919, 14918 to 14959)
end on the last cell before a room edge (multiples of 40): the near rooms run out there, and a cell
past it would be the old cast that goes off and leaves the player in place. Three presses one cell
from the target gave `close` and cast nothing.

## The server's rule, READ in D2MOO (2026-12-02)

From D2MOO (github.com/ThePhrozenKeep/D2MOO, master), the open-source D2Game/D2Common rebuild of
1.10-1.14d; D2R's own code is not read (no Ghidra on this machine), and every measurement here
agrees with it.

1. **The packet: 50 subtiles on either axis.** The cast-at-a-place packets (0x0C right, and the
   left) go through `sub_6FC82D10` (`PlrMsg.cpp`), which drops the cast when `sub_6FC83C60(pUnit,
   x, y, 50)` finds either axis more than 50 from the player's server position: no cast at all. The
   unit-target packets use the same test. Hence `AxisReach` 48, two under it.
2. **The room: the player's or one on its near list.** `SKILLS_SrvDo027_Teleport` (`SkillSor.cpp`)
   calls `SUNIT_TeleportUnit` (`SUnit.cpp`), which finds the target's room with
   `D2GAME_GetRoom_6FC52070` = `DUNGEON_GetRoomAtPosition` (inline, `D2Dungeon.h`): the caster's room,
   then only its `ppRoomList` (the near list, built from the DRLG room's `nRoomsNear`). None → return
   0: the cast went off (sound, animation), the player stays. **No distance test of its own.**
3. **The landing.** `COLLISION_GetFreeCoordinates(room, &coords, size, 0x1C09, 0)` →
   `COLLISION_GetFreeCoordinatesImpl(..., 50, 1)` (`D2Collision.cpp`): the target itself when
   `COLLISION_CheckMaskWithSize` is clear (a player is size small: the cell and its four
   neighbours, `COLLISION_CheckCollisionMaskWithAdjacentCells`, mask WALL|NOPLAYER|OBJECT|DOOR|NO_PATH);
   else rings outward up to 50, cells looked up from that room's near list. None → no move.
4. **The level.** `levels.txt` `Teleport`: 0 refuses (towns); 2 also wants
   `UNITS_TestCollisionByCoordinates(..., COLLIDE_MASK_PLAYER_FLYING)` clear from the player to the
   target, so no Teleport through walls there. Checked by the aim since: below.

So the farthest hop is 50 on each axis, inside the 3 by 3 rooms round the player's (outdoors 40
subtiles each): from a room's edge it is the 50, from its middle about 60 diagonally (the 2026-11-29
"range 60" landing). The aim tests the game's cross on the live grid (`Lands`) since 2026-12-02;
before, a 3 by 3 square on the terrain layer, which let a monster's cell through and refused cells
beside a diagonal block.

The level's `Teleport` is read from `Generated::LevelFlags::teleport` (`tools/gen_level_flags.py`,
Levels.txt `Teleport`): 1 everywhere but the Null row (0) and **Duriel's Lair (73), 2**; towns are
1 (the skill's own town rule keeps it out of them). Where it is 2 the aim must also pass
`TeleportAim::ClearLine`, a copy of the server's trace: `UNITS_TestCollision` draws both ends 2 cells
in along the longer axis, then `COLLISION_RayTrace` steps the line (the longer axis a cell at a time)
and stops on DOOR|MISSILE_BARRIER (`0x0804`) or a cell outside the rooms; a plain wall does not stop
it. 0 gives "No open ground".

## Open questions

1. Range: answered, 50 on either axis and the near rooms (READ in D2MOO, above).
2. A blocked aim: answered, moved to open ground near it.
3. Across a wall: answered, lands on the far side.
4. Charges: the id is the same (54); whether a refused cast spends one is not measured.
