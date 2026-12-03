#!/usr/bin/env python3
"""Generate the embedded time zone catalog from an IANA tz database.

Usage:
    python3 tools/generate_zones.py [--zoneinfo /usr/share/zoneinfo]
    python3 tools/generate_zones.py --check

Reads zone.tab (zone names, ISO 3166 country codes and reference city
coordinates) and the POSIX TZ rule at the end of each compiled TZif file, and
writes src/app/zones.inc. The tz database is in the public domain.

A rule is kept only in the subset that valid_zone_rule() accepts and the
device C library parses: alphabetic or <quoted> names (quoted names become
alphabetic labels, which are never displayed), offsets up to 14 hours and
Mm.w.d transitions at 0 to 167 hours. A zone is marked irregular when its
compiled transitions over the five years after the reference date differ from
the transitions its rule predicts (for example, changes tied to Ramadan); the
UI then asks the user to check the clock.
"""
from __future__ import annotations

import argparse
import calendar
import datetime as dt
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "src/app/zones.inc"
NAME_CAPACITY = 32   # kZoneNameCapacity, including the terminator
RULE_CAPACITY = 64   # kZoneRuleCapacity, including the terminator
WINDOW_YEARS = 5


def read_tzif(path: Path) -> tuple[list[int], str]:
    """Returns the 64-bit transition times and the POSIX footer of a TZif file."""
    data = path.read_bytes()
    if data[:4] != b"TZif" or data[4] < ord("2"):
        raise ValueError(f"{path}: TZif version 2 or later required")

    def counts(offset: int) -> tuple[int, ...]:
        return struct.unpack(">6l", data[offset + 20:offset + 44])

    isut, isstd, leap, times, types, chars = counts(0)
    offset = 44 + times * 5 + types * 6 + chars + leap * 8 + isstd + isut
    isut, isstd, leap, times, types, chars = counts(offset)
    offset += 44
    transitions = list(struct.unpack(f">{times}q", data[offset:offset + times * 8]))
    offset += times * 9 + types * 6 + chars + leap * 12 + isstd + isut
    footer = data[offset:].strip(b"\n").decode("ascii")
    return transitions, footer


class Rule:
    """The POSIX TZ subset used by the firmware."""

    NAME = r"(?:[A-Za-z]{3,10}|<[-+0-9A-Za-z]{1,10}>)"
    OFFSET = r"[-+]?\d{1,2}(?::\d{2})?"
    WHEN = r"M(\d{1,2})\.(\d)\.(\d)(?:/(\d{1,3})(?::(\d{2}))?)?"
    PATTERN = re.compile(rf"^({NAME})({OFFSET})(?:({NAME})({OFFSET})?,{WHEN},{WHEN})?$")

    def __init__(self, text: str):
        match = self.PATTERN.match(text)
        if not match:
            raise ValueError(f"unsupported rule {text!r}")
        groups = match.groups()
        self.std = self.offset_minutes(groups[1])
        self.dst = None
        self.text = self.alphabetic(groups[0], "LST") + groups[1]
        if groups[2]:
            self.dst = self.offset_minutes(groups[3]) if groups[3] else self.std - 60
            self.start = self.when(groups[4:9])
            self.end = self.when(groups[9:14])
            self.text += self.alphabetic(groups[2], "LDT") + (groups[3] or "")
            self.text += "," + text.split(",", 1)[1]
        limits = [self.std] + ([self.dst] if self.dst is not None else [])
        if any(value < -14 * 60 or value > 12 * 60 for value in limits) or self.dst == self.std:
            raise ValueError(f"offset out of range in {text!r}")
        if len(self.text) >= RULE_CAPACITY:
            raise ValueError(f"rule too long: {text!r}")

    @staticmethod
    def alphabetic(name: str, label: str) -> str:
        return label if name.startswith("<") else name

    @staticmethod
    def offset_minutes(text: str) -> int:
        sign = -1 if text.startswith("-") else 1
        hours, _, minutes = text.lstrip("+-").partition(":")
        if int(hours) > 14 or (minutes and int(minutes) > 59):
            raise ValueError(f"offset {text!r}")
        return sign * (int(hours) * 60 + int(minutes or 0))

    @staticmethod
    def when(parts: tuple[str | None, ...]) -> tuple[int, int, int, int]:
        month, week, day = int(parts[0]), int(parts[1]), int(parts[2])
        minutes = int(parts[3] or 2) * 60 + int(parts[4] or 0)
        if not (1 <= month <= 12 and 1 <= week <= 5 and 0 <= day <= 6 and 0 <= minutes <= 167 * 60):
            raise ValueError("transition out of range")
        return month, week, day, minutes

    @staticmethod
    def local_instant(year: int, when: tuple[int, int, int, int]) -> int:
        month, week, day, minutes = when
        first = (calendar.weekday(year, month, 1) + 1) % 7  # 0 = Sunday
        mday = 1 + (day - first) % 7 + (week - 1) * 7
        while mday > calendar.monthrange(year, month)[1]:
            mday -= 7
        return calendar.timegm((year, month, mday, 0, 0, 0)) + minutes * 60

    def transitions(self, year: int) -> list[int]:
        if self.dst is None:
            return []
        # POSIX offsets are west-positive: UTC = local + offset.
        return sorted([self.local_instant(year, self.start) + self.std * 60,
                       self.local_instant(year, self.end) + self.dst * 60])


def coordinates(text: str) -> tuple[float, float]:
    match = re.fullmatch(r"([-+]\d{4,6})([-+]\d{5,7})", text)
    if not match:
        raise ValueError(f"coordinates {text!r}")

    def degrees(value: str, width: int) -> float:
        sign = -1 if value[0] == "-" else 1
        digits = value[1:]
        whole, minutes, seconds = digits[:width], digits[width:width + 2], digits[width + 2:] or "0"
        return sign * (int(whole) + int(minutes) / 60 + int(seconds) / 3600)

    return degrees(match.group(1), 2), degrees(match.group(2), 3)


def generate(zoneinfo: Path) -> str:
    version = (zoneinfo / "+VERSION").read_text().strip() if (zoneinfo / "+VERSION").exists() else ""
    version = version or (zoneinfo / "tzdata.zi").read_text().split()[2]
    reference = dt.datetime(int(version[:4]) + 1, 1, 1, tzinfo=dt.timezone.utc)
    begin = int(reference.timestamp())
    end = int(reference.replace(year=reference.year + WINDOW_YEARS).timestamp())

    rows, skipped = [], []
    for line in (zoneinfo / "zone.tab").read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#"):
            continue
        country, position, name = line.split("\t")[:3]
        if len(name) >= NAME_CAPACITY:
            raise ValueError(f"zone name too long: {name}")
        transitions, footer = read_tzif(zoneinfo / name)
        try:
            rule = Rule(footer)
        except ValueError:
            skipped.append(f"{name} ({footer})")
            continue
        predicted = [t for year in range(reference.year, reference.year + WINDOW_YEARS)
                     for t in rule.transitions(year) if begin <= t < end]
        compiled = [t for t in transitions if begin <= t < end]
        # A slim TZif file stops listing transitions that its rule reproduces.
        irregular = bool(compiled) and compiled != predicted[:len(compiled)]
        latitude, longitude = coordinates(position)
        rows.append((name, rule.text, latitude, longitude, country, irregular))

    rows.sort()
    # Links (backward-compatible names) of the skipped zones, from tzdata.zi.
    omitted = sorted(entry.split(" ")[0] for entry in skipped)
    compiled_source = zoneinfo / "tzdata.zi"
    if compiled_source.exists():
        for line in compiled_source.read_text(encoding="utf-8").splitlines():
            parts = line.split()
            if len(parts) == 3 and parts[0] == "L" and parts[1] in omitted:
                omitted.append(parts[2])
    omitted = sorted(set(omitted))
    names = [row[0] for row in rows]
    if len(set(names)) != len(names):
        raise ValueError("duplicate zone names")
    lines = [
        f"// Generated by tools/generate_zones.py from IANA tzdata {version}. Do not edit.",
        "// ZONE(name, POSIX rule, reference latitude, reference longitude, ISO 3166 country, irregular)",
        f"// Irregular: compiled transitions from {reference.date()} for {WINDOW_YEARS} years differ from the rule.",
        "// OMITTED(name): a zone, or a link to one, whose rule the C library cannot apply.",
    ]
    lines += [f"// Not representable: {entry}" for entry in skipped]
    for name, rule, latitude, longitude, country, irregular in rows:
        lines.append(f'ZONE("{name}", "{rule}", {latitude:.4f}, {longitude:.4f}, "{country}", '
                     f'{"true" if irregular else "false"})')
    lines += [f'OMITTED("{name}")' for name in omitted]
    return "\n".join(lines) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--zoneinfo", type=Path, default=Path("/usr/share/zoneinfo"))
    parser.add_argument("--check", action="store_true", help="fail when src/app/zones.inc is out of date")
    args = parser.parse_args()
    text = generate(args.zoneinfo)
    if args.check:
        current = OUTPUT.read_text(encoding="utf-8") if OUTPUT.exists() else ""
        if current != text:
            print(f"{OUTPUT.relative_to(ROOT)} is out of date or uses another tzdata release", file=sys.stderr)
            return 1
        print(f"{OUTPUT.relative_to(ROOT)} is up to date")
        return 0
    OUTPUT.write_text(text, encoding="utf-8")
    print(f"wrote {OUTPUT.relative_to(ROOT)}: {text.count('ZONE(')} zones")
    return 0


if __name__ == "__main__":
    sys.exit(main())
