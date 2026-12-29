#!/usr/bin/env python3
"""Builds Halal Mod v0.7.7 (halal_mod.luau) with verified data tables from:
  - deps/peds.json        (261 exact animal MM3-64 model hashes)
  - deps/game_data.tsv    (1,060 named ped models: service/uniform, male casual, male swim, male naked)
  - deps/items.tsv        (gender-split modest vs revealing garments; normal male shorts = modest)

Uses verified MISC::_REMOVE_OUTFIT_COLLECTION_ITEMS_WITH_TAG (per VISE luau-cookbook.md)
to:
  1. Strip old clothes/dresses/skirts/bikinis/bodysuits/fishnets BEFORE applying modest
     garments so two outfits never stack or clip.
  2. Probe unnamed/swim male NPCs for Speedo/briefs/underwear/boxers/swimsuit/thong/towel
     tags — catching men in Speedos while keeping men in normal shorts untouched.

Always writes UTF-8 WITHOUT BOM (required by VISE Luau hot-reload).
"""
from __future__ import annotations

import argparse
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEPS = ROOT / "deps"
OUT_SCRIPT = ROOT / "vise_mod" / "scripts" / "halal_mod.luau"


def mm3_64(data: bytes, seed: int = 0) -> int:
    c1 = 0x87C37B91114253D5
    c2 = 0x4CF5AD432745937F
    mask = 0xFFFFFFFFFFFFFFFF

    def rotl(x: int, r: int) -> int:
        return ((x << r) | (x >> (64 - r))) & mask

    def fmix64(k: int) -> int:
        k ^= k >> 33
        k = (k * 0xFF51AFD7ED558CCD) & mask
        k ^= k >> 33
        k = (k * 0xC4CEB9FE1A85EC53) & mask
        k ^= k >> 33
        return k

    length = len(data)
    h1 = seed & mask
    h2 = seed & mask
    nblocks = length // 16
    for i in range(nblocks):
        k1 = int.from_bytes(data[i * 16 : i * 16 + 8], "little")
        k2 = int.from_bytes(data[i * 16 + 8 : i * 16 + 16], "little")
        k1 = (k1 * c1) & mask
        k1 = rotl(k1, 31)
        k1 = (k1 * c2) & mask
        h1 ^= k1
        h1 = rotl(h1, 27)
        h1 = (h1 + h2) & mask
        h1 = (h1 * 5 + 0x52DCE729) & mask
        k2 = (k2 * c2) & mask
        k2 = rotl(k2, 33)
        k2 = (k2 * c1) & mask
        h2 ^= k2
        h2 = rotl(h2, 31)
        h2 = (h2 + h1) & mask
        h2 = (h2 * 5 + 0x38495AB5) & mask
    tail = data[nblocks * 16 :]
    k1 = 0
    k2 = 0
    for i in range(len(tail) - 1, -1, -1):
        if i >= 8:
            k2 = (k2 << 8) | tail[i]
        else:
            k1 = (k1 << 8) | tail[i]
    if len(tail) > 8:
        k2 = (k2 * c2) & mask
        k2 = rotl(k2, 33)
        k2 = (k2 * c1) & mask
        h2 ^= k2
    if len(tail) > 0:
        k1 = (k1 * c1) & mask
        k1 = rotl(k1, 31)
        k1 = (k1 * c2) & mask
        h1 ^= k1
    h1 ^= length
    h2 ^= length
    h1 = (h1 + h2) & mask
    h2 = (h2 + h1) & mask
    return (fmix64(h1) + fmix64(h2)) & mask


def load_animal_hashes() -> list[str]:
    peds = json.loads((DEPS / "peds.json").read_text(encoding="utf-8"))
    out: set[str] = set()
    for p in peds:
        nm = (p.get("Name") or "").strip()
        if not nm:
            continue
        low = nm.lower()
        frag = (p.get("FragName") or "").lower()
        br = (p.get("BreathingSettingsName") or "").lower()
        comp = (p.get("PedComponentSetName") or "").lower()
        is_animal = (
            low.startswith(("cra_", "crb_", "crc_", "crf_", "cri_", "crm_", "crr_"))
            or frag.startswith(("cra_", "crb_", "crc_", "crf_", "cri_", "crm_", "crr_"))
            or (bool(br) and br != "human")
            or (bool(comp) and comp not in ("none", "standard_zombie"))
        )
        if is_animal:
            out.add(f"0x{mm3_64(low.encode('ascii', 'ignore')):016X}")
    return sorted(out)


def load_game_data_ped_sets() -> tuple[list[str], list[str], list[str], list[str]]:
    """Returns (service_uniform_models, male_casual_models, male_swim_models, male_naked_models)."""
    gd = DEPS / "game_data.tsv"
    if not gd.exists():
        return [], [], [], []
    service: set[str] = set()
    male_casual: set[str] = set()
    male_swim: set[str] = set()
    male_naked: set[str] = set()

    service_kw = (
        "emt", "coastguard", "securityguard", "prison_guard", "medicalstaff",
        "parkranger", "fastfood", "alderneyjoes", "frankswaffles", "homeslice",
        "scooterbros", "tacobomb", "fire_marshal", "parole_officer", "dirtycop",
    )
    male_casual_kw = (
        "_casual_", "_genpop_", "_golfer_", "_hiker_", "_hiphop_",
        "_shopping_", "_scubadiving_", "_rydemedriver_", "_vagrant_",
        "_trailerpark_", "_mudpark_", "_tourist_mixed_", "_tourist_nightlife_",
        "_activewear_", "_fitness_", "_sports_", "_yoga_",
    )
    male_naked_names = {
        "cs_naked_john", "cs_lance_the_dancer", "cs_lucky_the_dancer", "cs_mario_the_dancer",
    }

    for line in gd.read_text(encoding="utf-8", errors="replace").splitlines()[1:]:
        p = line.split("\t")
        if len(p) < 4 or p[1] != "ped":
            continue
        nm = (p[2].strip() or p[3].strip()).lower()
        if not nm:
            continue
        h = f"0x{mm3_64(nm.encode('ascii', 'ignore')):016X}"
        if (nm.startswith(("s_m_", "s_f_")) and any(k in nm for k in service_kw)) or any(
            k in nm for k in ("fire_marshal", "parole_officer", "dirtycop")
        ):
            service.add(h)
        elif nm in male_naked_names:
            male_naked.add(h)
        elif nm.startswith("a_m_") and "_swim_" in nm:
            male_swim.add(h)
        elif nm.startswith("a_m_") and "_swim_" not in nm and any(k in nm for k in male_casual_kw):
            male_casual.add(h)

    return sorted(service), sorted(male_casual), sorted(male_swim), sorted(male_naked)


def load_garment_sets() -> tuple[
    list[int], list[int], list[int], list[int], list[int], list[int], list[int]
]:
    """Returns:
      (uniform_items,
       female_revealing_items,
       male_revealing_top_items,
       male_revealing_bot_items,
       modest_top_items,
       female_modest_bot_items,
       male_modest_bot_items)
    """
    lines = (DEPS / "items.tsv").read_text(encoding="utf-8", errors="replace").splitlines()[1:]

    uniform_pat = re.compile(
        r"armortorsolaw|armortorsoswat|armorarmswat|beltattachmentpolice|hatuniform|"
        r"helmetfirefighter|dressuniform|gilettactical|pantstactical|shirttactical|"
        r"shirtduty|glovestactical|bootstactical|law|police|swat|sheriff|"
        r"patrol|duty|uniform|firefighter|paramedic|medic|security|badge|lifeguard"
    )
    female_rev_pat = re.compile(
        r"bikini|swim|undies|lingerie|thong|briefs|boxers|panties|gstring|bustier|"
        r"corset|brabalcony|brabikini|brasports|tshirtcrop|tanktopcropped|croptop|"
        r"crop_top|dressmini|skirtmini|skirtpencil|bodysuit|fishnet|mesh|shortsswim|"
        r"shortsjeans|shortssports|shortsbooty|shortsmicro|shortshot|shortscargo|"
        r"tanktopcasual|tanktopsports|halter|tube|strapless"
    )
    female_rev_label_kw = (
        "bikini", "swim", "thong", "bustier", "corset", "lingerie", "cropped",
        "crop top", "mini skirt", "mini dress", "fishnet", "mesh", "tank top",
        "sports bra", "bralette", "micro", "hot pants", "booty", "shorts",
    )
    male_rev_top_pat = re.compile(
        r"tanktop|tshirtcrop|croptop|crop_top|bustier|corset|lingerie|bikini|"
        r"(?:^|_)bra(?:bikini|balcony|sports|lette|_)|mesh|sheer"
    )
    accessory_exclude_pat = re.compile(
        r"bracelet|shoes|flipflops|slippers|sandals|boots|sneakers|hat|cap|"
        r"helmet|watch|glasses|shades|earring|necklace|nail|hair|bag|backpack"
    )
    male_rev_top_label_kw = ("tank top", "cropped", "crop top", "mesh", "sheer", "sleeveless")

    male_too_short_pat = re.compile(
        r"undiesswimming|undiesboxers|towelshower|shortsswim_mr1_000|shortsswim_mr1_010"
    )
    male_normal_shorts_cat = re.compile(
        r"shortsboard|shortscargo|shortschinos|shortspajama|shortsports|"
        r"shortssports|shortstactical|shortstrack|shortswork"
    )
    modest_top_pat = re.compile(
        r"hoodie|sweatshirt|sweater|jacket|coat|blazer|cardigan|flannel|overshirt|"
        r"longsleeve|tunic|parka|windbreaker|trench|poncho|shirtbutton|shirtcasual|"
        r"tshirtcrewneck|shirtformal|polo"
    )
    modest_top_exclude = re.compile(
        r"crop|short|bikini|bra|swim|tank|tube|halter|strapless|mesh|sheer|lace|sleeveless|open"
    )
    long_bot_pat = re.compile(
        r"pantsjeans|pantscargo|pantschinos|pantstrack|pantsdress|pantssweat|"
        r"pantsutility|pantsleather|pantswork|trousers|joggers|sweatpants|leggings|"
        r"skirtmaxi|skirtmidi|dressmaxi|dressmidi"
    )
    long_bot_exclude = re.compile(r"short|mini|micro|swim|bikini|fishnet|mesh|sheer")

    uniform: set[int] = set()
    female_rev: set[int] = set()
    male_rev_top: set[int] = set()
    male_rev_bot: set[int] = set()
    modest_top: set[int] = set()
    female_modest_bot: set[int] = set()
    male_modest_bot: set[int] = set()

    for line in lines:
        parts = line.split("\t")
        if len(parts) < 4:
            continue
        h, name, _conf, label = (
            parts[0].strip().lower(),
            parts[1].strip().lower(),
            parts[2].strip(),
            parts[3].strip().lower(),
        )
        ev = parts[8].lower() if len(parts) >= 9 else ""
        if not name.startswith("garment_") or not re.fullmatch(r"[0-9a-f]{8}", h):
            continue
        hv = int(h, 16)
        is_mr1 = "_mr1_" in name

        if (
            uniform_pat.search(name)
            or (
                ("in police" in ev or "police," in ev or "swat" in ev or "firefighter" in ev)
                and "headphones" not in name
                and "bootscombat_fr1" not in name
            )
        ) and "bootscombat_fr1" not in name:
            uniform.add(hv)
            continue

        # Modest tops (shared, strict no-crop/no-tank)
        if modest_top_pat.search(name) and not modest_top_exclude.search(name) and not any(
            k in label for k in ("crop", "cropped", "mesh", "sheer", "sleeveless", "tank")
        ):
            modest_top.add(hv)

        # Female classification (strict: bikinis, crops, mini, shorts, tanks, swim all covered)
        if not is_mr1:
            if not accessory_exclude_pat.search(name) and (
                female_rev_pat.search(name) or any(k in label for k in female_rev_label_kw)
            ):
                female_rev.add(hv)
            elif long_bot_pat.search(name) and not long_bot_exclude.search(name) and not any(
                k in label for k in ("short", "mini", "micro", "fishnet", "mesh")
            ):
                female_modest_bot.add(hv)
        else:
            # Male classification:
            #   * Normal-length shorts = MODEST (do NOT replace!)
            #   * Shorter than normal shorts (briefs, boxers, towel, short/mid-thigh/split-hem
            #     swim shorts, denim cutoffs) = REVEALING (cover!)
            if male_too_short_pat.search(name) or "cutoff" in label:
                male_rev_bot.add(hv)
            elif "shortsswim_mr1_001" in name:
                if "short swim" in label:
                    male_rev_bot.add(hv)
                else:
                    male_modest_bot.add(hv)
            elif "shortsswim_mr1_002" in name or "shortsswim_mr1_004" in name:
                if "mid thigh" in label:
                    male_rev_bot.add(hv)
                else:
                    male_modest_bot.add(hv)
            elif "shortsswim_mr1_003" in name:
                male_modest_bot.add(hv)
            elif "shortsjeans" in name:
                male_modest_bot.add(hv)  # baggy denim shorts (cutoffs already caught above)
            elif male_normal_shorts_cat.search(name) or (
                long_bot_pat.search(name) and not long_bot_exclude.search(name)
            ):
                male_modest_bot.add(hv)

            if (
                not accessory_exclude_pat.search(name)
                and "short" not in name
                and "pant" not in name
                and (
                    male_rev_top_pat.search(name)
                    or any(k in label for k in male_rev_top_label_kw)
                )
            ):
                male_rev_top.add(hv)

    return (
        sorted(uniform),
        sorted(female_rev),
        sorted(male_rev_top),
        sorted(male_rev_bot),
        sorted(modest_top),
        sorted(female_modest_bot),
        sorted(male_modest_bot),
    )


def fmt_str_set(name: str, values: list[str], per_line: int = 4, tag: str = "") -> str:
    suffix = f" -- {tag}" if tag else ""
    if not values:
        return f"local {name}: {{ [string]: boolean }} = {{}}"
    rows = []
    for i in range(0, len(values), per_line):
        chunk = values[i : i + per_line]
        rows.append("    " + " ".join(f'["{v}"] = true,' for v in chunk) + suffix)
    return f"local {name}: {{ [string]: boolean }} = {{\n" + "\n".join(rows) + "\n}"


def fmt_u32_set(name: str, values: list[int], per_line: int = 6) -> str:
    if not values:
        return f"local {name}: {{ [number]: boolean }} = {{}}"
    rows = []
    for i in range(0, len(values), per_line):
        chunk = values[i : i + per_line]
        rows.append("    " + " ".join(f"[0x{v:08X}] = true," for v in chunk))
    return f"local {name}: {{ [number]: boolean }} = {{\n" + "\n".join(rows) + "\n}"


def build_luau() -> str:
    animals = load_animal_hashes()
    service, male_casual, male_swim, male_naked = load_game_data_ped_sets()
    (
        uniform,
        female_rev,
        male_rev_top,
        male_rev_bot,
        modest_top,
        female_modest_bot,
        male_modest_bot,
    ) = load_garment_sets()
    print(
        f"Loaded data: animals={len(animals)} service={len(service)} "
        f"male_casual={len(male_casual)} male_swim={len(male_swim)} male_naked={len(male_naked)} "
        f"uniform={len(uniform)} f_rev={len(female_rev)} "
        f"m_rev_top={len(male_rev_top)} m_rev_bot={len(male_rev_bot)} "
        f"modest_top={len(modest_top)} f_mod_bot={len(female_modest_bot)} m_mod_bot={len(male_modest_bot)}"
    )

    lua_tables = "\n\n".join(
        [
            fmt_str_set("ANIMAL_MODELS", animals, per_line=4, tag="vise-validate: model-hash"),
            fmt_str_set("SERVICE_MODELS", service, per_line=4, tag="vise-validate: model-hash"),
            fmt_str_set("MALE_CASUAL_MODELS", male_casual, per_line=4, tag="vise-validate: model-hash"),
            fmt_str_set("MALE_SWIM_MODELS", male_swim, per_line=4, tag="vise-validate: model-hash"),
            fmt_str_set("MALE_NAKED_MODELS", male_naked, per_line=4, tag="vise-validate: model-hash"),
            fmt_u32_set("UNIFORM_ITEMS", uniform, per_line=6),
            fmt_u32_set("FEMALE_REVEALING_ITEMS", female_rev, per_line=6),
            fmt_u32_set("MALE_REVEALING_TOP_ITEMS", male_rev_top, per_line=6),
            fmt_u32_set("MALE_REVEALING_BOT_ITEMS", male_rev_bot, per_line=6),
            fmt_u32_set("MODEST_TOP_ITEMS", modest_top, per_line=6),
            fmt_u32_set("FEMALE_MODEST_BOT_ITEMS", female_modest_bot, per_line=6),
            fmt_u32_set("MALE_MODEST_BOT_ITEMS", male_modest_bot, per_line=6),
        ]
    )

    template = r'''--!strict
-- ============================================================================
-- Halal Mod (v0.7.7) - Full Pool Scan + Speedo Tag Probe + Cooldown Retries
-- ============================================================================
-- Fixes in v0.7.7:
--   * Scans ALL live peds (World.get_all_peds(1024) instead of truncating at
--     arbitrary slot 256) so nearby bikini/club women are never skipped!
--   * Replaces permanent 4-try give-up with cooldown retries (up to 12 tries,
--     6s stream timeout, keeps bottoms on females through try 6, falls back
--     to _COPY_APPEARANCE_OF_PED_TO_OUTFIT_COLLECTION when copy returns 0 items).
--   * Probes unnamed/swim male NPCs with MALE_TOO_SHORT_TAGS (speedo, briefs,
--     underwear, boxers, swimsuit, swimwear, bikini, thong, towel, etc.) —
--     covers Speedos/briefs/swimsuits in hoodie + long pants while keeping
--     men in normal shorts/shirts/pants untouched!
--   * Expands clubwear/bikini strip tags (bodysuit, fishnet, stockings, leotard,
--     catsuit, monokini, swim, thong, halter, tubetop, strapless, cropped).
--   * Logs exact JOB_FAIL reasons and pool counts for diagnostics.

local World = require("world_helpers")

type LiveCfg = {
    rev: number?,
    enabled: boolean,
    dry_run: boolean,
    log_verbose: boolean,
    mission_action: string,
    filter_nudity_and_adult: boolean,
    filter_strip_clubs: boolean,
    filter_alcohol_scenes: boolean,
    filter_gambling_scenes: boolean,
    filter_music_haram: boolean,
    warn_enabled: boolean,
    warn_before_cutscenes: boolean,
    warn_before_checkpoints: boolean,
    warn_auto_dismiss_s: number,
    warn_fade_during: boolean,
    modesty_enabled: boolean,
    cover_females: boolean,
    cover_males: boolean,
    modesty_action: string?,
    apply_to_player: boolean,
    scan_radius_m: number,
    scan_interval_ms: number,
    last_warning_decision: number?,
}

local cfg: LiveCfg = {
    enabled = true,
    dry_run = false,
    log_verbose = true,
    mission_action = "log_only",
    filter_nudity_and_adult = true,
    filter_strip_clubs = true,
    filter_alcohol_scenes = true,
    filter_gambling_scenes = true,
    filter_music_haram = false,
    warn_enabled = true,
    warn_before_cutscenes = true,
    warn_before_checkpoints = true,
    warn_auto_dismiss_s = 12,
    warn_fade_during = false,
    modesty_enabled = true,
    cover_females = true,
    cover_males = true,
    modesty_action = "dress_modest",
    apply_to_player = false,
    scan_radius_m = 60.0,
    scan_interval_ms = 350,
    last_warning_decision = 0,
}

local DEFAULT_OUTFIT_VARIANT = 0x44E21C90
local FEMALE_FALLBACK_TOP = 0x2F617C6D -- Key Lento Sunset Hoodie (female)
local MALE_FALLBACK_TOP = 0x33BA6DB2   -- Second-Hand Sweatshirt (male)
local MAX_STARTS_PER_SCAN = 4
local MAX_ATTEMPTS = 12
local JOB_TIMEOUT_S = 6.0

-- Female (_fr1_) full-length modest tops (cropped Eris hoodies excluded)
local FEMALE_TOPS: { number } = {
    0x2F617C6D, -- Key Lento Sunset Hoodie (Light Gray)
    0xDC3AD621, -- Key Lento Sunset Hoodie (White)
    0x0A75B296, -- Key Lento Sunset Hoodie (Pale Blue)
    0xB4468639, -- Key Lento Sunset Hoodie (Burgundy)
    0xE277629A, -- Key Lento Sunset Hoodie (Cream)
    0xB96F5915, -- San Fierro Football Sweatshirt (Gray)
    0x0BB17D98, -- Liberty City Beavers Sweatshirt (White)
    0x996C190F, -- Puerto Del Sol Sweatshirt (Gray)
}

-- Female (_fr1_) full-length bottoms (jeans, baggy cargos, sweatpants)
local FEMALE_BOTTOMS: { number } = {
    0x4A035119, -- Bootcut Jeans (Bleached Indigo)
    0x5EE07AD3, -- Bootcut Jeans (Bleached Black)
    0x2C0E1527, -- Bootcut Jeans (Light Gray Wash)
    0xD565A90C, -- Baggy Cargos (Stone)
    0xF1E96213, -- Baggy Cargos (Muted Green)
    0x5D8591E7, -- Cuffed Utility Cargos (Black)
    0xAA9A3750, -- Terry Sweatpants (White)
    0xCF91278D, -- Terry Sweatpants (Baby Blue)
}

-- Male (_mr1_) full-length modest tops (hoodies & sweatshirts)
local MALE_TOPS: { number } = {
    0x68012ED4, -- Key Lento Sunset Hoodie (Midnight Blue)
    0x8F0D2890, -- Orson Keele Pullover Hoodie (White)
    0xDC60C336, -- Shodi Logo Hoodie (Light Gray)
    0xEBC361FB, -- Shodi Pullover Hoodie (Dark Blue)
    0xBD9D85B0, -- Drip Drops Pullover Hoodie (Light Gray)
    0x57CDBA0E, -- Drip Drops Pullover Hoodie (Black)
    0xAA41DEF9, -- Drip Drops Pullover Hoodie (Forest Green)
    0x33BA6DB2, -- Sweatshirt (Gray)
}

-- Male (_mr1_) full-length bottoms (used only when shorter than normal shorts or unknown swimwear)
local MALE_BOTTOMS: { number } = {
    0xE733A197, -- Pre-Loved Slim Fit Jeans (Dark Faded Black)
    0xC5995E5F, -- Pre-Loved Slim Fit Jeans (Light Gray Wash)
    0x67D9CB18, -- Cargos (Olive)
    0x0D079399, -- Large Pocket Cargos (Khaki)
    0x278B48A0, -- Hunting Cargos (Forest Camo)
    0x08E4B12C, -- Leather Jeans (Black)
}

-- Garment-only tags for MISC::_REMOVE_OUTFIT_COLLECTION_ITEMS_WITH_TAG.
-- NEVER include body/identity tags (head, heads, hair, hairstyles, eyes, skin,
-- teeth, stubble, body, legs, torso, arms, hands, feet) or shoes/accessories!
-- Core confirmed tags from VISE docs/luau-cookbook.md:
--   tops, tshirts, bras, bikini, bottoms, shorts, skirts
local TOP_TAG_NAMES: { string } = {
    "tops", "tshirts", "bras", "bikini", "bikinitop", "bikinitops", "bratops",
    "shirts", "blouses", "sweaters", "sweatshirts", "hoodies", "jackets",
    "coats", "outerwear", "vests", "tanktops", "tanktop", "tank", "tanks",
    "croptops", "croptop", "cropped", "crops", "corsets", "bustiers",
    "coverups", "midlayer", "baselayer", "halter", "haltertop", "tubetop",
    "tube", "strapless", "top", "shirt", "bra", "bikinis",
}

local BOTTOM_TAG_NAMES: { string } = {
    "bottoms", "shorts", "skirts", "dresses", "dress", "swimwear", "swimsuits",
    "swimsuit", "swim", "underwear", "panties", "lingerie", "bodysuits",
    "bodysuit", "catsuit", "leotard", "monokini", "fishnet", "fishnets",
    "stockings", "jumpsuits", "rompers", "overalls", "leggings", "tights",
    "pants", "jeans", "trousers", "miniskirts", "minidresses", "bikinibottom",
    "bikinibottoms", "boxers", "briefs", "swimbriefs", "speedo", "speedos",
    "thong", "thongs", "trunks", "towels", "towel", "undies", "onepiece",
    "onepieces", "fullbody", "nightwear", "sleepwear", "robe", "robes",
    "pajamas", "bottom", "skirt", "short", "pant", "jean",
}

-- Tags that indicate a man is wearing something SHORTER than normal shorts
-- (strictly excludes "short", "shorts", "bottom", "bottoms", "pants", "jeans"!)
local MALE_TOO_SHORT_TAG_NAMES: { string } = {
    "speedo", "speedos", "briefs", "swimbriefs", "swimbrief",
    "underwear", "undies", "boxers", "panties", "lingerie",
    "bikini", "bikinibottom", "bikinibottoms", "thong", "thongs",
    "towel", "towels", "jockstrap", "swimsuit", "swimsuits", "swimwear",
    "swim", "monokini", "budgiesmugglers", "beachbriefs", "micro",
}

-- Standard JOAAT32 hashes for law enforcement / emergency / security groups
local LAW_REL_GROUPS: { [number]: boolean } = {
    [0xA49E591C] = true, -- cop (verified live on Vice Beach police + EMTs)
    [0x79FBB0C5] = true, -- police
    [0x9BAA707C] = true, -- sheriff
    [0x98787966] = true, -- swat
    [0x11CA4541] = true, -- law
    [0x2A318608] = true, -- rel_cop
    [0xB08D4479] = true, -- rel_police
    [0x28AE66AB] = true, -- rel_law
    [0x6AF316DB] = true, -- rel_law_enforcement
    [0xF50B51B7] = true, -- security_guard
    [0x7A9E9509] = true, -- rel_security_guard
    [0xE3D976F3] = true, -- army
    [0xAD7B8C13] = true, -- military
    [0x32E72061] = true, -- rel_army
    [0xB0423AA0] = true, -- medic
    [0xFC2CA767] = true, -- fireman
    [0xE609BB4B] = true, -- paramedic
    [0x6A7CF894] = true, -- rel_medic
    [0xDB486699] = true, -- rel_fire
}

__GENERATED_TABLES__

type OutfitJob = {
    ped: string,
    model: string,
    gender: string,
    top_hash: number,
    bot_hash: number,
    collection: number,
    elapsed: number,
}

type PedCandidate = {
    ped: string,
    dist_sq: number,
    is_male: boolean,
    model: string,
    rel: number,
    law_fac: number,
    outfit_hash: number,
}

local dressed_peds: { [string]: boolean } = {}
local skipped_peds: { [string]: boolean } = {}
local attempted_peds: { [string]: number } = {}
local next_try_at: { [string]: number } = {}
local active_peds: { [string]: boolean } = {}
local active_jobs: { OutfitJob } = {}
local pair_cache: { [number]: string } = {}
local valid_cache: { [number]: boolean } = {}
local logged_models: { [string]: boolean } = {}
local logged_model_count = 0

local scan_accum = 0.0
local total_time_s = 0.0
local world_ready_s = 0.0
local last_pool_log_s = -99.0
local revoked_on_boot = false
local was_cutscene = false
local shield_active = false
local shield_elapsed_s = 0.0
local last_decision_seen = 0

local dressed_f = 0
local dressed_m = 0
local fail_count = 0
local skip_animal = 0
local skip_law = 0
local skip_uniform = 0
local skip_modest = 0
local skip_male_casual = 0

local is_human_native_ok = true
local is_animal_native_ok = true
local law_faction_native_ok = true
local law_faction_disabled_reason = ""
local law_faction_samples: { [number]: number } = {}
local law_faction_total_seen = 0
local player_law_fac = 0
local player_law_checked = false
local rel_group_native_ok = true
local get_item_native_ok = true
local remove_tag_native_ok = true
local top_tag_entries: { { name: string, hash: number } }? = nil
local bot_tag_entries: { { name: string, hash: number } }? = nil
local male_short_tag_entries: { { name: string, hash: number } }? = nil
local logged_strip_models: { [string]: boolean } = {}
local logged_strip_count = 0
local logged_male_tag_models: { [string]: boolean } = {}
local logged_male_tag_count = 0

local function log(msg: string)
    vise.log("[HalalMod] " .. msg)
end

local function native_ok(): boolean
    return vise.native ~= nil and vise.native.available ~= nil and vise.native.available() == true
end

local function ncall(name: string, sig: string, ...: any): (boolean, any)
    return pcall(vise.native.call, name, sig, ...)
end

local function normalize_model_hex(v: any): string
    if type(v) == "string" and #v >= 3 then
        local up = string.upper(v)
        if string.sub(up, 1, 2) == "0X" then
            local hex = string.sub(up, 3)
            if #hex < 16 then
                hex = string.rep("0", 16 - #hex) .. hex
            end
            return "0x" .. hex
        end
        return v
    end
    return "unknown"
end

local function parse_item_hash32(pair_val: any): number?
    if type(pair_val) == "string" then
        local up = string.upper(pair_val)
        if string.sub(up, 1, 2) == "0X" then
            local hex = string.sub(up, 3)
            if #hex == 0 then return nil end
            local lo = if #hex > 8 then string.sub(hex, #hex - 7) else hex
            local n = tonumber(lo, 16)
            if n ~= nil and n ~= 0 then
                return n
            end
        end
    elseif type(pair_val) == "number" and pair_val ~= 0 then
        local n = pair_val % 4294967296
        if n ~= 0 then
            return n
        end
    end
    return nil
end

local function model_seed(mkey: string): number
    local acc = 0
    for i = 1, #mkey do
        acc = (acc * 31 + string.byte(mkey, i)) % 2147483647
    end
    return acc
end

local function resolve_item_pair(item_hash: number): (string?, boolean)
    if pair_cache[item_hash] ~= nil then
        return pair_cache[item_hash], valid_cache[item_hash] == true
    end
    local info = buffer.create(128)
    local ok_info, filled = ncall("ITEMDATABASE::ITEMDATABASE_FILLOUT_ITEM_INFO", "u32,buf->b", item_hash, info)
    if ok_info and filled == true then
        local kit = buffer.readu32(info, 0x18)
        if type(kit) == "number" and kit ~= 0 then
            local pair = string.format("0x%08X%08X", DEFAULT_OUTFIT_VARIANT, kit)
            pair_cache[item_hash] = pair
            valid_cache[item_hash] = true
            return pair, true
        end
    end
    pair_cache[item_hash] = ""
    valid_cache[item_hash] = false
    return nil, false
end

local function log_model_diag(
    tag: string,
    is_male: boolean,
    mkey: string,
    rel: number,
    law_fac: number,
    outfit_hash: number,
    items: { number }?
)
    local diag_key = tag .. ":" .. mkey
    if logged_models[diag_key] or logged_model_count >= 75 then
        return
    end
    logged_models[diag_key] = true
    logged_model_count += 1
    local item_str = ""
    if items ~= nil and #items > 0 then
        local parts: { string } = {}
        local lim = math.min(#items, 8)
        for i = 1, lim do
            table.insert(parts, string.format("0x%08X", items[i]))
        end
        item_str = string.format(" n=%d [%s%s]", #items, table.concat(parts, ","), if #items > lim then ",..." else "")
    end
    log(string.format(
        "SCAN [%s] %s model=%s rel=0x%08X law=0x%08X outfit=0x%08X%s",
        if is_male then "M" else "F", tag, mkey, rel, law_fac, outfit_hash, item_str
    ))
end

local function check_is_animal_or_non_human(ped: string, mkey: string): (boolean, string)
    if ANIMAL_MODELS[mkey] then
        return true, "animal_model"
    end
    if is_animal_native_ok then
        local ok_a, is_an = ncall("ENTITY::GET_IS_ANIMAL", "h->b", ped)
        if not ok_a then
            is_animal_native_ok = false
            log("Note: ENTITY::GET_IS_ANIMAL unavailable, using IS_PED_HUMAN + model set")
        elseif is_an == true then
            return true, "is_animal"
        end
    end
    if is_human_native_ok then
        local ok_h, is_hum = ncall("PED::IS_PED_HUMAN", "h->b", ped)
        if not ok_h then
            is_human_native_ok = false
            log("Note: PED::IS_PED_HUMAN unavailable, using GET_IS_ANIMAL + model set")
        elseif is_hum == false then
            return true, "not_human"
        end
    end
    return false, ""
end

local function query_rel_group(ped: string): number
    if not rel_group_native_ok then return 0 end
    local ok_r, rel = ncall("PED::GET_PED_RELATIONSHIP_GROUP_HASH", "h->u32", ped)
    if not ok_r then
        rel_group_native_ok = false
        return 0
    end
    if type(rel) == "number" then
        return rel
    end
    return 0
end

local function query_law_faction(ped: string): number
    if not law_faction_native_ok then return 0 end
    local ok_l, fac = ncall("LAW::_GET_LAW_FACTION_OF_PED", "h->u32", ped)
    if not ok_l then
        law_faction_native_ok = false
        law_faction_disabled_reason = "call_failed"
        return 0
    end
    if type(fac) ~= "number" or fac == 0 or fac == 0xFFFFFFFF then
        return 0
    end
    return fac
end

local function is_law_faction_active(fac: number): boolean
    if not law_faction_native_ok or fac == 0 or fac == 0xFFFFFFFF then
        return false
    end
    if fac == player_law_fac then
        return false
    end
    local c = law_faction_samples[fac] or 0
    if law_faction_total_seen >= 20 and c >= 15 and (c / law_faction_total_seen) > 0.75 then
        return false
    end
    return true
end

local function query_equipped_outfit(ped: string): number
    local ok_o, h = ncall("PED::_GET_EQUIPPED_OUTFIT_FOR_PED", "h->u32", ped)
    if ok_o and type(h) == "number" then
        return h
    end
    return 0
end

local function read_collection_items(c: number): { number }
    local items: { number } = {}
    if not get_item_native_ok then
        return items
    end
    for idx = 0, 63 do
        local ok_g, pair_val = ncall("VISE::_GET_OUTFIT_COLLECTION_ITEM", "i32,i32->u64", c, idx)
        if not ok_g then
            get_item_native_ok = false
            log("Note: VISE::_GET_OUTFIT_COLLECTION_ITEM unavailable, skipping item inspection")
            break
        end
        if pair_val == nil then
            break
        end
        local h = parse_item_hash32(pair_val)
        if h == nil then
            break
        end
        table.insert(items, h)
    end
    return items
end

local function ensure_tag_tables()
    if top_tag_entries ~= nil and bot_tag_entries ~= nil and male_short_tag_entries ~= nil then
        return
    end
    if vise.joaat == nil then
        remove_tag_native_ok = false
        return
    end
    local function build_list(names: { string }): { { name: string, hash: number } }
        local out: { { name: string, hash: number } } = {}
        for _, nm in ipairs(names) do
            local ok_h, h = pcall(vise.joaat, nm)
            if ok_h and type(h) == "number" and h ~= 0 then
                table.insert(out, { name = nm, hash = h })
            end
        end
        return out
    end
    top_tag_entries = build_list(TOP_TAG_NAMES)
    bot_tag_entries = build_list(BOTTOM_TAG_NAMES)
    male_short_tag_entries = build_list(MALE_TOO_SHORT_TAG_NAMES)
end

local function strip_tag_list(c: number, entries: { { name: string, hash: number } }, summary: { string }): number
    local total = 0
    for _, entry in ipairs(entries) do
        if not remove_tag_native_ok then break end
        local cnt = 0
        for _ = 1, 16 do
            local ok_r, hit = ncall("MISC::_REMOVE_OUTFIT_COLLECTION_ITEMS_WITH_TAG", "i32,u32->b", c, entry.hash)
            if not ok_r then
                remove_tag_native_ok = false
                log("Note: MISC::_REMOVE_OUTFIT_COLLECTION_ITEMS_WITH_TAG failed; disabling tag stripping")
                return total
            end
            if hit ~= true then
                break
            end
            cnt += 1
        end
        if cnt > 0 then
            total += cnt
            table.insert(summary, entry.name .. ":" .. tostring(cnt))
        end
    end
    return total
end

local function strip_clothing_by_tag(
    c: number,
    is_male: boolean,
    mkey: string,
    strip_tops: boolean,
    strip_bottoms: boolean,
    before_count: number
): boolean
    if not remove_tag_native_ok then
        return true
    end
    ensure_tag_tables()
    if not remove_tag_native_ok or top_tag_entries == nil or bot_tag_entries == nil then
        return true
    end
    local summary: { string } = {}
    local total = 0
    if strip_tops then
        total += strip_tag_list(c, top_tag_entries, summary)
    end
    if strip_bottoms then
        total += strip_tag_list(c, bot_tag_entries, summary)
    end
    local after_items = read_collection_items(c)
    local after_count = #after_items
    if not logged_strip_models[mkey] and logged_strip_count < 40 then
        logged_strip_models[mkey] = true
        logged_strip_count += 1
        log(string.format(
            "STRIP [%s] model=%s %d->%d total=%d tags=[%s]",
            if is_male then "M" else "F", mkey, before_count, after_count, total,
            if #summary > 0 then table.concat(summary, ",") else "none"
        ))
    end
    -- Safety guard: never apply if body/head/skin items were unexpectedly wiped!
    if before_count >= 10 and after_count < 4 then
        remove_tag_native_ok = false
        log(string.format(
            "SAFETY: aborted tag strip on %s (%d->%d items); disabling tag stripping to prevent missing body/head",
            mkey, before_count, after_count
        ))
        return false
    end
    return true
end

local function cancel_all_jobs()
    for _, job in ipairs(active_jobs) do
        ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", job.collection)
    end
    table.clear(active_jobs)
    table.clear(active_peds)
end

local function copy_ped_into_collection(ped: string): (number?, { number })
    local ok_req, c = ncall("MISC::_REQUEST_OUTFIT_COLLECTION", "->u32")
    if not ok_req or type(c) ~= "number" or (c % 65536) == 65535 then
        return nil, {}
    end
    local ok_cp, copied = ncall("MISC::_COPY_PED_OUTFIT_TO_COLLECTION", "h,u32->b", ped, c)
    if ok_cp and copied == true then
        local worn = read_collection_items(c)
        if #worn > 0 then
            return c, worn
        end
        -- Fallback for club/unique/preset peds where COPY_PED_OUTFIT returned 0 items
        ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c)
        local ok_r2, c2 = ncall("MISC::_REQUEST_OUTFIT_COLLECTION", "->u32")
        if ok_r2 and type(c2) == "number" and (c2 % 65536) ~= 65535 then
            local ok_ca, ca_ok = ncall("MISC::_COPY_APPEARANCE_OF_PED_TO_OUTFIT_COLLECTION", "h,u32->b", ped, c2)
            if ok_ca and ca_ok == true then
                return c2, read_collection_items(c2)
            end
            ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c2)
        end
        -- Fall back to original copy if appearance copy wasn't available
        local ok_r3, c3 = ncall("MISC::_REQUEST_OUTFIT_COLLECTION", "->u32")
        if ok_r3 and type(c3) == "number" and (c3 % 65536) ~= 65535 then
            local ok_cp3, cp3 = ncall("MISC::_COPY_PED_OUTFIT_TO_COLLECTION", "h,u32->b", ped, c3)
            if ok_cp3 and cp3 == true then
                return c3, {}
            end
            ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c3)
        end
        return nil, {}
    end
    ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c)
    return nil, {}
end

local function start_modest_outfit(cand: PedCandidate, attempt_num: number): boolean
    local ped = cand.ped
    local mkey = cand.model
    local is_male = cand.is_male
    if #active_jobs >= 10 or active_peds[ped] then
        return false
    end

    local tops = if is_male then MALE_TOPS else FEMALE_TOPS
    local bots = if is_male then MALE_BOTTOMS else FEMALE_BOTTOMS
    local seed = model_seed(mkey) + (attempt_num * 3)
    local top_hash = tops[(seed % #tops) + 1]
    local bot_hash = bots[((math.floor(seed / 5)) % #bots) + 1]

    local c_opt, worn = copy_ped_into_collection(ped)
    if c_opt == nil then
        next_try_at[ped] = total_time_s + 3.0
        return false
    end
    local c = c_opt :: number
    local has_uniform = false
    local has_modest_top = false
    local has_modest_bot = false
    local has_rev_top = false
    local has_rev_bot = false
    local revealing_to_remove: { number } = {}

    for _, ih in ipairs(worn) do
        if UNIFORM_ITEMS[ih] then
            has_uniform = true
            break
        end
        if MODEST_TOP_ITEMS[ih] then
            has_modest_top = true
        end
        if is_male then
            if MALE_MODEST_BOT_ITEMS[ih] then
                has_modest_bot = true
            end
            if MALE_REVEALING_BOT_ITEMS[ih] then
                has_rev_bot = true
                table.insert(revealing_to_remove, ih)
            end
            if MALE_REVEALING_TOP_ITEMS[ih] then
                has_rev_top = true
                table.insert(revealing_to_remove, ih)
            end
        else
            if FEMALE_MODEST_BOT_ITEMS[ih] then
                has_modest_bot = true
            end
            if FEMALE_REVEALING_ITEMS[ih] then
                has_rev_top = true
                has_rev_bot = true
                table.insert(revealing_to_remove, ih)
            end
        end
    end

    if has_uniform then
        ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c)
        skipped_peds[ped] = true
        skip_uniform += 1
        log_model_diag("SKIP_UNIFORM", is_male, mkey, cand.rel, cand.law_fac, cand.outfit_hash, worn)
        return false
    end

    local need_top = true
    local need_bot = true

    if is_male then
        local is_casual_model = MALE_CASUAL_MODELS[mkey] == true
        local is_swim_model = MALE_SWIM_MODELS[mkey] == true
        local is_naked_model = MALE_NAKED_MODELS[mkey] == true

        -- Probe unnamed/swim males for Speedo/briefs/underwear/boxers/swimsuit/thong/towel tags!
        -- (Never probes "short"/"shorts"/"bottoms"/"pants", so normal shorts remain untouched.)
        local male_tag_hits: { string } = {}
        local male_tag_removed = 0
        if not is_casual_model and not has_rev_bot and not is_naked_model and remove_tag_native_ok then
            ensure_tag_tables()
            if remove_tag_native_ok and male_short_tag_entries ~= nil then
                male_tag_removed = strip_tag_list(c, male_short_tag_entries, male_tag_hits)
                if not logged_male_tag_models[mkey] and logged_male_tag_count < 30 then
                    logged_male_tag_models[mkey] = true
                    logged_male_tag_count += 1
                    if male_tag_removed > 0 then
                        log(string.format("M_TAG_HIT [M] model=%s removed=%d tags=[%s]", mkey, male_tag_removed, table.concat(male_tag_hits, ",")))
                    else
                        log(string.format("M_TAG_MISS [M] model=%s (swim=%s n=%d)", mkey, tostring(is_swim_model), #worn))
                    end
                end
            end
        end

        if has_rev_bot or is_naked_model or male_tag_removed > 0 then
            -- Speedo / briefs / boxers / towel / swimsuit / cutoffs / naked model -> hoodie + long pants!
            need_bot = true
            need_top = true
        elseif has_rev_top then
            -- Tank/crop/mesh top: add modest top ONLY, keep his shorts/pants!
            need_bot = false
            need_top = true
        elseif is_swim_model then
            -- Beach swimwear male model without Speedo/briefs tag: keep his swim shorts, cover bare torso only!
            need_bot = false
            need_top = not has_modest_top
        elseif has_modest_bot or is_casual_model then
            ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c)
            skipped_peds[ped] = true
            skip_male_casual += 1
            log_model_diag("SKIP_MALE_MODEST", true, mkey, cand.rel, cand.law_fac, cand.outfit_hash, worn)
            return false
        else
            -- Unnamed ambient male with no Speedo/briefs/swimsuit tag: keep his shorts & outfit untouched!
            ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c)
            skipped_peds[ped] = true
            skip_male_casual += 1
            log_model_diag("SKIP_MALE_DEFAULT", true, mkey, cand.rel, cand.law_fac, cand.outfit_hash, worn)
            return false
        end

        if not need_top and not need_bot then
            ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c)
            skipped_peds[ped] = true
            skip_modest += 1
            log_model_diag("SKIP_MODEST", true, mkey, cand.rel, cand.law_fac, cand.outfit_hash, worn)
            return false
        end
    else
        -- Female: unchanged strict full-coverage rule
        if not has_rev_top and not has_rev_bot and has_modest_top and has_modest_bot then
            ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c)
            skipped_peds[ped] = true
            skip_modest += 1
            log_model_diag("SKIP_MODEST", false, mkey, cand.rel, cand.law_fac, cand.outfit_hash, worn)
            return false
        end
    end

    -- Remove known revealing items cleanly (verified safe MISC::_REMOVE_OUTFIT_COLLECTION_ITEM)
    for _, rh in ipairs(revealing_to_remove) do
        ncall("MISC::_REMOVE_OUTFIT_COLLECTION_ITEM", "u32,u32->b", c, rh)
    end

    -- Replace (don't stack!) by stripping existing clothing items via verified outfit tags.
    -- Body/identity tags (head, hair, eyes, skin, teeth, stubble) and shoes/accessories stay untouched.
    if not strip_clothing_by_tag(c, is_male, mkey, need_top, need_bot, #worn) then
        ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c)
        return false
    end

    local diag_tag = if is_male and not need_bot then "DRESS_TOP" else "DRESS"
    log_model_diag(diag_tag, is_male, mkey, cand.rel, cand.law_fac, cand.outfit_hash, worn)

    local inserted_any = false
    local used_top = 0
    local used_bot = 0

    if need_top then
        local top_pair: string? = nil
        local top_ok = false
        if attempt_num >= 6 then
            local fb = if is_male then MALE_FALLBACK_TOP else FEMALE_FALLBACK_TOP
            top_pair, top_ok = resolve_item_pair(fb)
            if top_ok then top_hash = fb end
        else
            top_pair, top_ok = resolve_item_pair(top_hash)
            if not top_ok then
                for _, cand_t in ipairs(tops) do
                    local cp, cok = resolve_item_pair(cand_t)
                    if cok and cp ~= nil then top_pair = cp; top_ok = true; top_hash = cand_t; break end
                end
            end
        end
        if top_ok and top_pair ~= nil then
            local ok_it, ins = ncall("MISC::_INSERT_OUTFIT_COLLECTION_ITEM", "u32,u64->b", c, top_pair)
            if ok_it and ins == true then
                inserted_any = true
                used_top = top_hash
            end
        end
    end

    if need_bot and attempt_num < 6 then
        local bot_pair, bot_ok = resolve_item_pair(bot_hash)
        if not bot_ok then
            for _, cand_b in ipairs(bots) do
                local bp, bok = resolve_item_pair(cand_b)
                if bok and bp ~= nil then bot_pair = bp; bot_ok = true; bot_hash = cand_b; break end
            end
        end
        if bot_ok and bot_pair ~= nil then
            local ok_ib, ins_b = ncall("MISC::_INSERT_OUTFIT_COLLECTION_ITEM", "u32,u64->b", c, bot_pair)
            if ok_ib and ins_b == true then
                inserted_any = true
                used_bot = bot_hash
            end
        end
    end

    if not inserted_any then
        ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c)
        return false
    end

    local ok_ld, loaded = ncall("VISE::_LOAD_OUTFIT_COLLECTION", "u32->b", c)
    if not ok_ld or loaded ~= true then
        ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", c)
        return false
    end

    active_peds[ped] = true
    table.insert(active_jobs, {
        ped = ped,
        model = mkey,
        gender = if is_male then "M" else "F",
        top_hash = used_top,
        bot_hash = used_bot,
        collection = c,
        elapsed = 0.0,
    })
    return true
end

local function tick_jobs(dt: number)
    local i = 1
    while i <= #active_jobs do
        local job = active_jobs[i]
        job.elapsed += dt
        local done = false

        local ok_app, req = ncall("MISC::_GET_APPEARANCE_OF_OUTFIT_COLLECTION", "u32->h", job.collection)
        if ok_app and req ~= nil and vise.native.handle_valid(req) then
            local ok_has, loaded = ncall("MISC::_HAS_OUTFIT_REQUEST_LOADED", "h->b", req)
            if ok_has and loaded == true then
                local ok_ap, applied = ncall("INVENTORY::_APPLY_INVENTORY_ITEM_TO_PED", "h,h,b->b", job.ped, req, false)
                ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", job.collection)
                if ok_ap and applied ~= false then
                    dressed_peds[job.ped] = true
                    if job.gender == "M" then dressed_m += 1 else dressed_f += 1 end
                    if (dressed_f + dressed_m) <= 30 then
                        log(string.format(
                            "DRESSED [%s] model=%s top=0x%08X bot=0x%08X (F=%d M=%d skip_an=%d skip_law=%d skip_uni=%d skip_mod=%d skip_mc=%d)",
                            job.gender, job.model, job.top_hash, job.bot_hash,
                            dressed_f, dressed_m, skip_animal, skip_law, skip_uniform, skip_modest, skip_male_casual
                        ))
                    end
                else
                    fail_count += 1
                    local tries = attempted_peds[job.ped] or 0
                    next_try_at[job.ped] = total_time_s + (if tries < 4 then 2.5 else 10.0)
                    if fail_count <= 25 then
                        log(string.format(
                            "JOB_FAIL [%s] reason=apply_false ok=%s ret=%s model=%s try=%d",
                            job.gender, tostring(ok_ap), tostring(applied), job.model, tries
                        ))
                    end
                end
                done = true
            end
        end

        if not done and job.elapsed >= JOB_TIMEOUT_S then
            ncall("MISC::_RELEASE_OUTFIT_COLLECTION", "u32->", job.collection)
            fail_count += 1
            local tries = attempted_peds[job.ped] or 0
            next_try_at[job.ped] = total_time_s + (if tries < 4 then 3.0 else 10.0)
            if fail_count <= 25 then
                log(string.format("JOB_FAIL [%s] reason=timeout model=%s try=%d", job.gender, job.model, tries))
            end
            done = true
        end

        if done then
            active_peds[job.ped] = nil
            table.remove(active_jobs, i)
        else
            i += 1
        end
    end
end

local function restore_shield()
    if shield_active then
        shield_active = false
        shield_elapsed_s = 0.0
    end
    if native_ok() then
        ncall("CAMERA::_REVOKE_SCREEN_FADE_OUT", "->")
    end
end

local function apply_config(next_cfg: any)
    if type(next_cfg) ~= "table" then return end
    for k, v in pairs(next_cfg) do
        (cfg :: any)[k] = v
    end
    log(string.format(
        "Config synced: enabled=%s dry_run=%s modesty=%s (F=%s M=%s) r=%.0fm",
        tostring(cfg.enabled), tostring(cfg.dry_run),
        tostring(cfg.modesty_enabled), tostring(cfg.cover_females), tostring(cfg.cover_males),
        cfg.scan_radius_m or 60
    ))
    if not cfg.enabled or cfg.dry_run or cfg.mission_action == "log_only" then
        restore_shield()
    end
end

vise.events.on("halal_mod:config", apply_config)

local function is_player_in_world(): (boolean, string?, number, number, number)
    local ok_p, player_ped = ncall("PLAYER::PLAYER_PED_ID", "->h")
    if not ok_p or not vise.native.handle_valid(player_ped) then
        return false, nil, 0, 0, 0
    end
    local ok_pos, px, py, pz = ncall("ENTITY::GET_ENTITY_COORDS", "h,b->v3", player_ped, true)
    if not ok_pos or type(px) ~= "number" or type(py) ~= "number" or type(pz) ~= "number" then
        return false, nil, 0, 0, 0
    end
    if math.abs(px) < 1.0 and math.abs(py) < 1.0 then
        return false, nil, 0, 0, 0
    end
    return true, player_ped, px, py, pz
end

local function check_cutscenes(dt: number, in_world: boolean)
    if shield_active then
        shield_elapsed_s += dt
        if shield_elapsed_s >= 25.0 then restore_shield() end
    end
    if not in_world or world_ready_s < 5.0 then return end
    local ok_c, playing = ncall("ANIMSCENE::_IS_CUTSCENE_PLAYING", "->b")
    if not ok_c then return end
    local is_cut = (playing == true)
    if is_cut and not was_cutscene then
        was_cutscene = true
        if cfg.warn_enabled and cfg.warn_before_cutscenes and vise.subtitle and vise.subtitle.show then
            pcall(vise.subtitle.show, "[Halal Mod] Cutscene started  |  F11: Skip  •  F12: Dismiss", 5000)
        end
        if not cfg.dry_run and cfg.filter_music_haram then
            ncall("AUDIO::_TURN_LOCAL_PLAYER_RADIO_OFF", "->")
        end
        if not cfg.dry_run and (cfg.mission_action == "fade_and_mute" or cfg.warn_fade_during) then
            local ok_f = ncall("CAMERA::_INITIATE_SCREEN_FADE_OUT", "i32->", 200)
            if ok_f then shield_active = true; shield_elapsed_s = 0.0 end
        end
    elseif not is_cut and was_cutscene then
        was_cutscene = false
        restore_shield()
    end

    local dec = cfg.last_warning_decision or 0
    if dec ~= last_decision_seen then
        last_decision_seen = dec
        if dec == 2 and shield_active then restore_shield() end
    end
end

local function scan_peds(player_ped: string, px: number, py: number, pz: number)
    if not cfg.modesty_enabled or cfg.dry_run then return end
    if not cfg.cover_females and not cfg.cover_males then return end
    if not World.pool_available() then return end

    if not player_law_checked then
        player_law_checked = true
        player_law_fac = query_law_faction(player_ped)
        local prel = query_rel_group(player_ped)
        log(string.format("Player baseline: rel=0x%08X law=0x%08X (law_ok=%s)", prel, player_law_fac, tostring(law_faction_native_ok)))
    end

    local radius = cfg.scan_radius_m or 60.0
    local r2 = radius * radius
    -- Scan ALL live peds in the pool (not truncated at arbitrary slot 256!)
    local peds = World.get_all_peds(1024)
    local candidates: { PedCandidate } = {}
    local in_radius = 0

    for _, ped in ipairs(peds) do
        local tries = attempted_peds[ped] or 0
        local ready_retry = (next_try_at[ped] or 0.0) <= total_time_s
        if ped ~= player_ped and not dressed_peds[ped] and not skipped_peds[ped] and not active_peds[ped] and tries < MAX_ATTEMPTS and ready_retry then
            local ok_e, ex, ey, ez = ncall("ENTITY::GET_ENTITY_COORDS", "h,b->v3", ped, true)
            if ok_e and type(ex) == "number" then
                local dx, dy, dz = ex - px, ey - py, ez - pz
                local d2 = dx * dx + dy * dy + dz * dz
                if d2 <= r2 then
                    in_radius += 1
                    local ok_mod, model_raw = ncall("ENTITY::GET_ENTITY_MODEL", "h->u64", ped)
                    local mkey = if ok_mod then normalize_model_hex(model_raw) else "unknown"

                    -- 1. Exclude ALL animals & non-human peds
                    local is_an, an_reason = check_is_animal_or_non_human(ped, mkey)
                    if is_an then
                        skipped_peds[ped] = true
                        skip_animal += 1
                        log_model_diag("SKIP_" .. string.upper(an_reason), false, mkey, 0, 0, 0, nil)
                    elseif SERVICE_MODELS[mkey] then
                        -- 2. Exclude uniformed service/emergency models (EMTs, coast guard, security, rangers, etc.)
                        skipped_peds[ped] = true
                        skip_uniform += 1
                        log_model_diag("SKIP_SERVICE", false, mkey, 0, 0, 0, nil)
                    else
                        -- 3. Exclude law enforcement / emergency relationship groups & active law faction
                        local rel = query_rel_group(ped)
                        local law_fac = query_law_faction(ped)
                        if law_fac ~= 0 then
                            law_faction_total_seen += 1
                            law_faction_samples[law_fac] = (law_faction_samples[law_fac] or 0) + 1
                        end

                        if LAW_REL_GROUPS[rel] or is_law_faction_active(law_fac) then
                            skipped_peds[ped] = true
                            skip_law += 1
                            local outfit_h = query_equipped_outfit(ped)
                            log_model_diag("SKIP_LAW", false, mkey, rel, law_fac, outfit_h, nil)
                        else
                            local ok_m, is_male = ncall("PED::IS_PED_MALE", "h->b", ped)
                            if ok_m and type(is_male) == "boolean" then
                                local want = (is_male == false and cfg.cover_females) or (is_male == true and cfg.cover_males)
                                if want then
                                    local outfit_h = query_equipped_outfit(ped)
                                    table.insert(candidates, {
                                        ped = ped,
                                        dist_sq = d2,
                                        is_male = is_male,
                                        model = mkey,
                                        rel = rel,
                                        law_fac = law_fac,
                                        outfit_hash = outfit_h,
                                    })
                                end
                            end
                        end
                    end
                end
            end
        end
    end

    if (#peds > 256 or in_radius > 40) and (total_time_s - last_pool_log_s) >= 20.0 then
        last_pool_log_s = total_time_s
        log(string.format("POOL live=%d pending_in_radius=%d active_jobs=%d", #peds, in_radius, #active_jobs))
    end

    table.sort(candidates, function(a, b)
        return a.dist_sq < b.dist_sq
    end)

    -- Cap per-tick outfit inspections to avoid frame hitches on crowded beaches
    local started = 0
    for _, cand in ipairs(candidates) do
        if #active_jobs >= 10 or started >= MAX_STARTS_PER_SCAN then break end
        local attempt = attempted_peds[cand.ped] or 0
        if start_modest_outfit(cand, attempt) then
            attempted_peds[cand.ped] = attempt + 1
        end
        started += 1
    end
end

vise.on_tick(function(dt: number)
    total_time_s += dt
    if not native_ok() then return end
    if not revoked_on_boot then
        revoked_on_boot = true
        restore_shield()
    end

    local in_world, player_ped, px, py, pz = is_player_in_world()
    if in_world then world_ready_s += dt else world_ready_s = 0.0 end

    tick_jobs(dt)
    if not cfg.enabled then
        if shield_active then restore_shield() end
        return
    end
    if cfg.filter_music_haram and not cfg.dry_run and in_world then
        ncall("AUDIO::_TURN_LOCAL_PLAYER_RADIO_OFF", "->")
    end
    check_cutscenes(dt, in_world)

    if not in_world or world_ready_s < 5.0 or player_ped == nil then
        return
    end

    scan_accum += dt
    local interval = math.max(0.2, (cfg.scan_interval_ms or 350) / 1000.0)
    if scan_accum >= interval then
        scan_accum = 0.0
        scan_peds(player_ped, px, py, pz)
    end
end)

vise.on_unload(function(_reason: string)
    cancel_all_jobs()
    restore_shield()
    log(string.format(
        "Unloaded cleanly (F=%d M=%d fail=%d skip_an=%d skip_law=%d skip_uni=%d skip_mod=%d skip_mc=%d law_note=%s)",
        dressed_f, dressed_m, fail_count, skip_animal, skip_law, skip_uniform, skip_modest, skip_male_casual, law_faction_disabled_reason
    ))
end)

log("Halal Mod v0.7.7 started (full pool 1024, Speedo tag probe, cooldown retries, clean tag strip)")
'''
    return template.replace("__GENERATED_TABLES__", lua_tables)


def main() -> None:
    parser = argparse.ArgumentParser(description="Build Halal Mod Luau script from deps/ data dumps.")
    parser.add_argument(
        "--deploy",
        type=Path,
        default=None,
        help="Optional path to runner's scripts/halal_mod.luau to copy the built script to.",
    )
    args = parser.parse_args()

    src = build_luau()
    data = src.encode("utf-8")
    assert not data.startswith(b"\xef\xbb\xbf"), "Refusing to write UTF-8 BOM!"
    OUT_SCRIPT.parent.mkdir(parents=True, exist_ok=True)
    OUT_SCRIPT.write_bytes(data)
    print(f"Wrote {OUT_SCRIPT} ({len(data)} bytes, no BOM)")
    if args.deploy is not None:
        if args.deploy.parent.exists():
            args.deploy.write_bytes(data)
            print(f"Deployed {args.deploy} ({len(data)} bytes, no BOM)")
        else:
            print(f"WARN: deploy dir missing: {args.deploy.parent}")


if __name__ == "__main__":
    main()
