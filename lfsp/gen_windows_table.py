"""Makes windows_table.h from the patch "Window Opener" (owindow = open, cwindow = original).

Per car and style the last value of geometry 35/47 is taken (the engine overwrites
earlier entries, FENSTER-VERDECK.md §2). Only what differs from the original is written.
Usage: python -I gen_windows_table.py <Mod-Window Opener/GameData> <windows_table.h>
"""
import re
import sys
from pathlib import Path

PARTS = ("35", "47")


def window_values(text):
    styles = {}
    for sec in re.split(r"\n(?=\[)", text.replace("\r\n", "\n")):
        m = re.match(r"\[style(\d+)\]", sec)
        if not m:
            continue
        geo = dict(re.findall(r"^geometry(\d+)=(\d+)", sec, re.M))
        typ = dict(re.findall(r"^type(\d+)=(\d+)", sec, re.M))
        name = re.search(r"^name=(.*)$", sec, re.M)
        vals = {}
        for idx in sorted(geo, key=int):
            if geo[idx] in PARTS:
                vals[geo[idx]] = int(typ.get(idx, 0))
        styles[int(m.group(1))] = (name.group(1).strip() if name else "", vals)
    return styles


def main(src, dst):
    src = Path(src)
    lines = []
    for f in sorted((src / "owindow").glob("*.tpg")):
        car = f.stem.lower()
        opened = window_values(f.read_text(encoding="latin-1"))
        closed = window_values((src / "cwindow" / f.name).read_text(encoding="latin-1"))
        for style in sorted(opened):
            name, ov = opened[style]
            cv = closed.get(style, ("", {}))[1]
            if all(ov.get(p, 0) == cv.get(p, 0) for p in PARTS):
                continue
            outer, inner = (ov.get(p, cv.get(p, 0)) for p in PARTS)
            key = f'"{car}.{style}",'
            lines.append(f"    {{ {key:<14} {outer}, {inner} }}, // {name}")

    head = """// Made with gen_windows_table.py from "Mod-Window Opener" (owindow vs. cwindow), do not change by hand.
// Mesh variant of the side windows when open: car.N = outer (part 35), inner (part 47),
// N as [styleN] in the .tpg; 0 = do not change the part. lfsp.ini [Windows] can replace single entries.
#pragma once

struct WindowTableEntry
{
    const char * key;
    int outer;
    int inner;
};

constexpr WindowTableEntry kWindowTable[] = {
"""
    Path(dst).write_text(head + "\n".join(lines) + "\n};\n", encoding="utf-8")
    print(f"{len(lines)} entries -> {dst}")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
