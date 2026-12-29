#!/usr/bin/env python3
"""
Halal Mod (v0.1.0-test) - Rule Validator & Safe Texture Override Planner
========================================================================
Strictly read-only against game files, saves, and launcher configs.
Run inside the HalalMod directory (or pass --root <path>).
"""

import argparse
import configparser
import os
import sys
from pathlib import Path


def read_ini(path: Path) -> configparser.ConfigParser:
    cfg = configparser.ConfigParser(interpolation=None)
    cfg.optionxform = str  # preserve case
    if not path.is_file():
        raise FileNotFoundError(f"Missing required config file: {path}")
    cfg.read(path, encoding="utf-8")
    return cfg


def validate_project(root: Path) -> list[str]:
    errors: list[str] = []

    main_ini = read_ini(root / "halal_mod.ini")
    if main_ini.get("safety", "read_only_saves", fallback="0") != "1":
        errors.append("safety.read_only_saves must remain 1 during testing.")

    mission_action = main_ini.get("mission_filter", "action", fallback="")
    if mission_action not in {"log_only", "fade_and_mute", "skip_cutscene", "notify_prompt"}:
        errors.append(f"Invalid mission_filter.action: {mission_action!r}")

    modesty_action = main_ini.get("modesty_cover", "action", fallback="")
    if modesty_action not in {"dress_modest", "swap_outfit", "copy_player_outfit", "hide_flagged", "hide_all_female_npcs", "log_only"}:
        errors.append(f"Invalid modesty_cover.action: {modesty_action!r}")

    if (not main_ini.has_section("hotkeys") or not main_ini.get("hotkeys", "menu_vk", fallback="").strip()):
        errors.append("hotkeys.menu_vk must be set (e.g. 0x78 for F9).")

    if main_ini.has_section("warnings"):
        timeout_act = main_ini.get("warnings", "default_on_timeout", fallback="dismiss")
        if timeout_act not in {"dismiss", "skip"}:
            errors.append(f"Invalid warnings.default_on_timeout: {timeout_act!r}")

    disabled_keys = set()
    if main_ini.has_section("disabled_rules"):
        for k, v in main_ini["disabled_rules"].items():
            if v.strip() not in {"0", ""}:
                disabled_keys.add(k.lower())

    missions = read_ini(root / "rules" / "missions.ini")
    if not missions.has_section("rules") or len(missions["rules"]) == 0:
        errors.append("rules/missions.ini must define at least one rule in [rules].")
    else:
        for rid, raw in missions["rules"].items():
            parts = [p.strip() for p in raw.split("|")]
            if len(parts) < 4:
                errors.append(f"Mission rule {rid!r} needs at least 4 pipe-separated fields.")

    locations = read_ini(root / "rules" / "locations.ini")
    if not locations.has_section("locations") or len(locations["locations"]) == 0:
        errors.append("rules/locations.ini must define at least one rule in [locations].")
    else:
        for lid, raw in locations["locations"].items():
            parts = [p.strip() for p in raw.split("|")]
            if len(parts) < 5:
                errors.append(f"Location rule {lid!r} needs at least 5 pipe-separated fields.")

    outfits = read_ini(root / "rules" / "outfits.ini")
    if not outfits.has_section("keywords") or len(outfits["keywords"]) == 0:
        errors.append("rules/outfits.ini must define at least one keyword in [keywords].")

    return errors


def match_test(root: Path, text: str) -> dict:
    if (not main_ini.has_section("hotkeys") or not main_ini.get("hotkeys", "menu_vk", fallback="").strip()):
        errors.append("hotkeys.menu_vk must be set (e.g. 0x78 for F9).")

    if main_ini.has_section("warnings"):
        timeout_act = main_ini.get("warnings", "default_on_timeout", fallback="dismiss")
        if timeout_act not in {"dismiss", "skip"}:
            errors.append(f"Invalid warnings.default_on_timeout: {timeout_act!r}")

    disabled_keys = set()
    if main_ini.has_section("disabled_rules"):
        for k, v in main_ini["disabled_rules"].items():
            if v.strip() not in {"0", ""}:
                disabled_keys.add(k.lower())

    missions = read_ini(root / "rules" / "missions.ini")
    outfits = read_ini(root / "rules" / "outfits.ini")
    low = text.lower()

    mission_matches = []
    disabled_keys = set()
    main_ini = read_ini(root / "halal_mod.ini")
    if main_ini.has_section("disabled_rules"):
        disabled_keys = {k.lower() for k, v in main_ini["disabled_rules"].items() if v.strip() not in {"0", ""}}
    if missions.has_section("rules"):
        for rid, raw in missions["rules"].items():
            if f"mission_{rid}".lower() in disabled_keys:
                continue
            parts = [p.strip() for p in raw.split("|")]
            if len(parts) >= 4:
                cat, mtype, pat, act = parts[:4]
                hit = low.startswith(pat.lower()) if mtype == "script_prefix" else (pat.lower() in low)
                if hit:
                    mission_matches.append((rid, cat, act))

    outfit_matches = []
    if outfits.has_section("keywords"):
        for name, kw in outfits["keywords"].items():
            if f"outfit_{name}".lower() in disabled_keys:
                continue
            if kw.strip().lower() in low:
                outfit_matches.append((name, kw.strip()))

    return {"input": text, "mission_matches": mission_matches, "outfit_matches": outfit_matches}


def scan_texture_names(root: Path, names_file: Path) -> list[tuple[str, str]]:
    outfits = read_ini(root / "rules" / "outfits.ini")
    kws = [(n, k.strip().lower()) for n, k in outfits["keywords"].items()] if outfits.has_section("keywords") else []
    flagged: list[tuple[str, str]] = []
    with names_file.open("r", encoding="utf-8", errors="ignore") as f:
        for line in f:
            item = line.strip()
            if not item:
                continue
            low = item.lower()
            for name, kw in kws:
                if kw in low:
                    flagged.append((item, name))
                    break
    return flagged


def main() -> int:
    parser = argparse.ArgumentParser(description="Halal Mod rule validator & safe asset list scanner")
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parent.parent)
    sub = parser.add_subparsers(dest="cmd", required=True)

    sub.add_parser("validate", help="Validate halal_mod.ini and rules/*.ini")

    p_match = sub.add_parser("match", help="Test a mission/cutscene/outfit label against active rules")
    p_match.add_argument("label")

    p_scan = sub.add_parser("scan-list", help="Flag bikini/swimwear asset names from an exported text list")
    p_scan.add_argument("names_file", type=Path)

    args = parser.parse_args()
    root: Path = args.root

    if args.cmd == "validate":
        errors = validate_project(root)
        if errors:
            for e in errors:
                print(f"[ERROR] {e}", file=sys.stderr)
            return 1
        print(f"[OK] Halal Mod config & rules validated cleanly at {root}")
        return 0

    if args.cmd == "match":
        res = match_test(root, args.label)
        print(f"Input: {res['input']}")
        print(f"  Mission matches: {res['mission_matches']}")
        print(f"  Outfit matches : {res['outfit_matches']}")
        return 0

    if args.cmd == "scan-list":
        if not args.names_file.is_file():
            print(f"[ERROR] Not found: {args.names_file}", file=sys.stderr)
            return 1
        flagged = scan_texture_names(root, args.names_file)
        print(f"Flagged {len(flagged)} item(s):")
        for item, kw in flagged:
            print(f"  {item}  ->  {kw}")
        return 0

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
