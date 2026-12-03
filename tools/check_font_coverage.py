#!/usr/bin/env python3
"""Report UI characters that are missing from the embedded LVGL font subset.

Usage: python3 tools/check_font_coverage.py
Exits with status 1 and lists the missing characters when coverage is incomplete.
"""
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
FONTS = [ROOT / "src/ui/nuros_font_20.c", ROOT / "src/ui/nuros_font_28.c"]
SOURCES = [ROOT / "src/ui/messages.inc", ROOT / "src/ui/strings.cpp"]
# LVGL's default font supplies symbols; control characters need no glyph.
IGNORED = {"\n", "\t", "\r"}


def font_codepoints() -> set[int]:
    """Characters present in every multilingual font."""
    sets = [{int(code, 16) for code in re.findall(r"/\* U\+([0-9A-Fa-f]+) ", font.read_text(encoding="utf-8"))}
            for font in FONTS]
    return set.intersection(*sets)


def string_literals(text: str) -> str:
    return "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', text))


def main() -> int:
    available = font_codepoints()
    missing: dict[str, set[str]] = {}
    for source in SOURCES:
        for char in string_literals(source.read_text(encoding="utf-8")):
            if char in IGNORED or ord(char) < 0x20:
                continue
            # Arabic is shaped at runtime into presentation forms. The generator
            # embeds the complete Arabic and presentation-form ranges.
            if ord(char) not in available:
                missing.setdefault(source.name, set()).add(char)
    for name, chars in sorted(missing.items()):
        listing = " ".join(f"{c} (U+{ord(c):04X})" for c in sorted(chars))
        print(f"{name}: {listing}")
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
