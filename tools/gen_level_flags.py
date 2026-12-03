#!/usr/bin/env python3
"""gen_level_flags.py -- Generates src/generated/level_flags.h, a per-level-id
table of two Levels.txt facts the plugin needs to describe a level without
reading game memory: DrlgType (the layout generator: maze/preset/outdoor) and
*IsInside (whether the level has a ceiling/is indoors), read straight off the
row so the plugin never has to guess. It also lists the monster classes the
levels name as critters (cmon1-4, the ambient rats, bats and larvae), as
monstats.txt *hcIdx, so the plugin never takes one for an enemy, and the
monster classes that never move (Velocity and Run both 0: Act V's barricades,
towers, nests), which the auto-walk treats as walls.

Levels.txt has one non-level row, "Expansion" (all columns blank, including
Id) -- a section separator Blizzard leaves in the sheet, not a real level; it
is skipped like the nameless placeholder rows in tools/objects_containers.py.
The column name is "*IsInside" (the leading "*" is D2's own txt convention for
an engine-ignored/comment column, still present as real data) -- looked up by
that exact header text, never assumed to be at a fixed index.

It carries Levels.txt Teleport too: 0 refuses the skill, 2 lets it only where nothing stands
between the player and the aim (SKILLS_SrvDo027_Teleport, docs/teleport.md).

Stdlib only. Usage (run from the repo root):
    python tools\\gen_level_flags.py
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

REQUIRED_COLUMNS = ("Id", "Name", "DrlgType", "LevelType", "*IsInside", "Teleport")


def load_rows(levels_txt: Path) -> list[dict[str, str]]:
    lines = levels_txt.read_text(encoding="utf-8-sig").splitlines()
    header = lines[0].split("\t")
    missing = [c for c in REQUIRED_COLUMNS if c not in header]
    if missing:
        raise SystemExit(f"{levels_txt}: missing expected column(s) {missing} in header {header}")
    rows = []
    for line in lines[1:]:
        if not line.strip():
            continue
        cols = line.split("\t")
        row = dict(zip(header, cols))
        if row.get("Id", "").strip() == "":
            continue  # the blank "Expansion" separator row, not a level
        rows.append(row)
    return rows


# Critters a level places in its layout instead of naming them in cmon1-4: the maggots crawling in
# Tal Rasha's chamber (monstats "maggot": AI Idle, Align 1, killable, named "Maggot"), filed as NPCs
# (bfbeast, 2026-11-02). Not every Idle monster is scenery: Act V's barricades share that AI.
PLACED_CRITTERS = ("maggot",)


def critter_classes(rows: list[dict[str, str]], monstats_txt: Path) -> list[tuple[int, str]]:
    """The cmon1-4 classes of every level plus PLACED_CRITTERS, as (*hcIdx, monstats Id), sorted by *hcIdx."""
    lines = monstats_txt.read_text(encoding="utf-8-sig").splitlines()
    header = lines[0].split("\t")
    for column in ("Id", "*hcIdx"):
        if column not in header:
            raise SystemExit(f"{monstats_txt}: missing expected column {column!r}")
    index = {}
    for line in lines[1:]:
        row = dict(zip(header, line.split("\t")))
        if row.get("*hcIdx", "").strip():
            index[row["Id"].strip()] = int(row["*hcIdx"])
    names = {row[f"cmon{i}"].strip() for row in rows for i in range(1, 5) if row.get(f"cmon{i}", "").strip()}
    names.update(PLACED_CRITTERS)
    missing = sorted(name for name in names if name not in index)
    if missing:
        raise SystemExit(f"{monstats_txt}: critter classes not found: {missing}")
    return sorted((index[name], name) for name in names)


def immobile_classes(monstats_txt: Path) -> list[tuple[int, str]]:
    """The monstats rows whose Velocity and Run are both 0, as (*hcIdx, Id), sorted by *hcIdx."""
    lines = monstats_txt.read_text(encoding="utf-8-sig").splitlines()
    header = lines[0].split("	")
    for column in ("Id", "*hcIdx", "Velocity", "Run"):
        if column not in header:
            raise SystemExit(f"{monstats_txt}: missing expected column {column!r}")
    found = []
    for line in lines[1:]:
        row = dict(zip(header, line.split("	")))
        if row.get("*hcIdx", "").strip() and row.get("Velocity", "").strip() == "0" and row.get("Run", "").strip() == "0":
            found.append((int(row["*hcIdx"]), row["Id"].strip()))
    return sorted(found)


def escape_c_string(s: str) -> str:
    return s.replace("\\", "\\\\").replace('"', '\\"')


def main() -> int:
    script_path = Path(__file__).resolve()
    default_repo_root = script_path.parent.parent

    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--repo-root", type=Path, default=default_repo_root)
    ap.add_argument("--levels-txt", type=Path, default=None)
    ap.add_argument("--monstats-txt", type=Path, default=None)
    ap.add_argument("--out-header", type=Path, default=None)
    args = ap.parse_args()

    repo_root: Path = args.repo_root
    levels_txt: Path = args.levels_txt or (repo_root / "game-data" / "global" / "excel" / "Levels.txt")
    monstats_txt: Path = args.monstats_txt or (repo_root / "game-data" / "global" / "excel" / "monstats.txt")
    out_header: Path = args.out_header or (repo_root / "src" / "generated" / "level_flags.h")

    if not levels_txt.is_file():
        print(f"ERROR: Levels.txt not found: {levels_txt}", file=sys.stderr)
        return 1

    if not monstats_txt.is_file():
        print(f"ERROR: monstats.txt not found: {monstats_txt}", file=sys.stderr)
        return 1

    rows = load_rows(levels_txt)
    critters = critter_classes(rows, monstats_txt)
    immobile = immobile_classes(monstats_txt)
    towns = {}
    for row in rows:
        level = int(row["Id"])
        act = int(row["Act"])
        if level > 0: towns[act] = min(level, towns.get(act, level))
    entries = []
    for row in rows:
        entries.append({
            "id": int(row["Id"]),
            "name": row.get("Name", "").strip(),
            "drlgType": int(row["DrlgType"]),
            "inside": row["*IsInside"].strip() == "1",
            "town": int(row["Id"]) == towns.get(int(row["Act"])),
            "levelType": int(row["LevelType"]),
            "act": int(row["Act"]),
            "teleport": int(row["Teleport"]),
        })
    entries.sort(key=lambda e: e["id"])

    out_header.parent.mkdir(parents=True, exist_ok=True)

    lines: list[str] = []
    lines.append("// generated by tools/gen_level_flags.py from game-data -- do not edit")
    lines.append("//")
    lines.append("// Per-level-id DrlgType and *IsInside, read straight off game-data/global/excel/")
    lines.append("// Levels.txt (unmodified, no interpreted meaning) so the plugin never has to")
    lines.append("// infer indoor/outdoor from anything else. *IsInside is the authoritative flag;")
    lines.append("// drlgType is carried through for callers that need the layout generator kind.")
    lines.append("#pragma once")
    lines.append("")
    lines.append("#include <cstddef>")
    lines.append("#include <cstdint>")
    lines.append("")
    lines.append("namespace D2RAccess::Generated {")
    lines.append("")
    lines.append("struct LevelFlags {")
    lines.append("\tint32_t id;")
    lines.append("\tint32_t drlgType; // Levels.txt DrlgType, unmodified")
    lines.append("\tbool inside;      // Levels.txt *IsInside")
    lines.append("\tbool town;        // the lowest non-zero Id of its Levels.txt Act")
    lines.append("\tint32_t levelType; // Levels.txt LevelType: the LvlTypes.txt row, its tile set")
    lines.append("\tint32_t act;       // Levels.txt Act, 0 for Act I")
    lines.append("\tint32_t teleport;  // Levels.txt Teleport: 0 refused, 1 anywhere, 2 only with nothing between")
    lines.append("};")
    lines.append("")
    lines.append("inline constexpr LevelFlags LevelFlagsTable[] = {")
    for e in entries:
        name_comment = f" // {escape_c_string(e['name'])}" if e["name"] else ""
        lines.append(
            f"\t{{ {e['id']}, {e['drlgType']}, {'true' if e['inside'] else 'false'}, {'true' if e['town'] else 'false'}, {e['levelType']}, {e['act']}, {e['teleport']} }},{name_comment}"
        )
    lines.append("};")
    lines.append("")
    lines.append("// Levels.txt row count (excluding the blank \"Expansion\" separator row): the")
    lines.append("// tripwire a future patch's changed level count should trip -- rerun")
    lines.append("// tools/gen_level_flags.py and diff this value before trusting the table.")
    lines.append(f"inline constexpr size_t LevelRowCount = {len(entries)};")
    lines.append("")
    lines.append("// No level with this id exists in Levels.txt: {} for drlgType/inside is not a")
    lines.append("// valid Levels.txt value, so it can't be mistaken for a real row.")
    lines.append("inline constexpr LevelFlags UnknownLevel{ -1, -1, false, false, -1, -1, -1 };")
    lines.append("")
    lines.append("inline constexpr const LevelFlags& FindLevelFlags(int32_t id) {")
    lines.append("\tfor (const auto& entry : LevelFlagsTable) {")
    lines.append("\t\tif (entry.id == id) return entry;")
    lines.append("\t}")
    lines.append("\treturn UnknownLevel;")
    lines.append("}")
    lines.append("")
    lines.append("// The monster classes (monstats.txt *hcIdx) a level names as its critters, Levels.txt")
    lines.append("// cmon1-4: ambient animals that never attack, whatever their Align.")
    lines.append("inline constexpr uint32_t CritterClasses[] = {")
    for hc, code in critters:
        lines.append(f"\t{hc}, // {code}")
    lines.append("};")
    lines.append("")
    lines.append("inline constexpr bool CritterMonster(uint32_t classId) {")
    lines.append("\tfor (const auto critter : CritterClasses) {")
    lines.append("\t\tif (critter == classId) return true;")
    lines.append("\t}")
    lines.append("\treturn false;")
    lines.append("}")
    lines.append("")
    lines.append("// The monster classes (monstats.txt *hcIdx) whose Velocity and Run are both 0: they")
    lines.append("// never move, so where one stands its stamp is a wall until it dies (Act V's barricades).")
    lines.append("inline constexpr uint32_t ImmobileClasses[] = {")
    for hc, code in immobile:
        lines.append(f"	{hc}, // {code}")
    lines.append("};")
    lines.append("")
    lines.append("inline constexpr bool ImmobileMonster(uint32_t classId) {")
    lines.append("	for (const auto immobile : ImmobileClasses) {")
    lines.append("		if (immobile == classId) return true;")
    lines.append("	}")
    lines.append("	return false;")
    lines.append("}")
    lines.append("")
    lines.append("}")
    lines.append("")

    out_header.write_text("\r\n".join(lines), encoding="utf-8", newline="")

    inside_count = sum(1 for e in entries if e["inside"])
    from collections import Counter
    drlg_counts = Counter(e["drlgType"] for e in entries)

    print(f"[gen-level-flags] {len(entries)} levels read from {levels_txt}")
    print(f"[gen-level-flags] inside: {inside_count}, outside: {len(entries) - inside_count}")
    print(f"[gen-level-flags] DrlgType counts: {dict(sorted(drlg_counts.items()))}")
    print(f"[gen-level-flags] critters: {', '.join(code for _, code in critters)}")
    print(f"[gen-level-flags] immobile monsters: {len(immobile)}")
    print(f"[gen-level-flags] wrote {out_header}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
