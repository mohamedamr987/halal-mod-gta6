# Halal Mod (`v0.7.7`)

A **non-destructive**, offline single-player modesty and content-filter mod for **Grand Theft Auto VI (Series X `1.0.2.1`)** running on **Vodka-RDNA** with **[VISE](https://github.com/letilav0/VISE)**.

It pairs:
1. A **top-left in-game overlay menu** (`mods/halal_mod.dll`) anchored beneath the Vodka-RDNA FPS counter that blocks game keyboard/mouse input while open and auto-hides when the game loses focus.
2. A **live VISE Luau script** (`scripts/halal_mod.luau`) that dresses underdressed NPCs in full-coverage outfits matched to their model, protects animals and uniformed personnel, respects normal shorts for men, and warns on cutscenes.

---

## Features

- **Modest NPC Clothing (Women & Men)**
  - Covers women wearing revealing beachwear/bikinis/crops/mini skirts/shorts/clubwear with full-length hoodies/sweatshirts and jeans/cargos/sweatpants — cleanly **replacing** old clothes by outfit tag (`MISC::_REMOVE_OUTFIT_COLLECTION_ITEMS_WITH_TAG`) instead of stacking two outfits on top of each other.
  - **Normal male shorts are kept modest** — cargo, chino, board, baggy denim, basketball/sports, track, and classic swim shorts are kept untouched. Men wearing **Speedos, briefs, boxers, underwear, towels, swimsuits, or cutoffs** (detected via `items.tsv` and tag probing on `MALE_TOO_SHORT_TAG_NAMES`) are replaced with a hoodie + long pants; known `a_m_*_swim_*` beach swimmers without Speedo/briefs tags get a modest top only.
  - **Full pool scan & cooldown retries** — scans up to `1,024` live peds (instead of truncating at arbitrary slot `256`), sorts closest-first, keeps `10` concurrent jobs, caps inspections at `4` per scan tick, retries failed/streaming NPCs with cooldowns (up to `12` attempts), and falls back to `MISC::_COPY_APPEARANCE_OF_PED_TO_OUTFIT_COLLECTION` when `_COPY_PED_OUTFIT_TO_COLLECTION` returns `0` items.
  - Never clones the player's outfit and never hides NPCs.
- **Animal & Wildlife Protection (3 Layers)**
  - Uses `PED::IS_PED_HUMAN`, `ENTITY::GET_IS_ANIMAL`, and **261 exact animal/bird/fish/dog MM3-64 model hashes** from `peds.json` so seagulls, crows, dogs, iguanas, pelicans, and wildlife are never dressed.
- **Police, Emergency & Uniform Protection**
  - Skips law enforcement and emergency/service workers via relationship group hashes (including `cop` `0xA49E591C`), `LAW::_GET_LAW_FACTION_OF_PED`, **28 service/uniform ped models** (EMTs, coast guard, security/prison guards, park rangers, medical/food service), and **36 uniform/armor/tactical garment hashes** from `items.tsv`.
- **Content Filter & Cutscene Warning Banner**
  - Toggleable categories for nudity/adult content, strip clubs, alcohol, gambling, drugs, profanity, haram music, and violence/crimes (`log_only` by default; optional fade/mute).
  - Non-focus-stealing floating warning banner with countdown and `F11` (Skip) / `F12` (Dismiss) shortcuts.
- **Safety Guarantees**
  - **Zero edits** to game `.rpf` archives, launcher settings, or save files.
  - **Zero D3D12/swapchain hooking** (compatible with FSR/XeSS frame generation, Vodka `F10`, WorldSmith `F8`, and VISE `Insert`).
  - **5-second in-world boot guard** and automatic `CAMERA::_REVOKE_SCREEN_FADE_OUT` on boot/unload so startup loading screens are never blocked.

---

## Compatibility

Built for **Grand Theft Auto VI build `1.0.2.1`** (`game_scarlett_master.exe` / Xbox Series X `1.0.2.1` VISE profile).

| Runner / Platform | `scripts/halal_mod.luau` | `mods/halal_mod.dll` Overlay | Notes |
| :--- | :---: | :---: | :--- |
| **Vodka-RDNA** (Windows) | Live-tested | Live-tested | Primary test environment (Borderless mode, `Home` key) |
| **Vodka / Vodka Continued / LarpCity / CNF-Larp / Larp-AMD / Tequila / VIctory / Darner** (Windows) | Expected (VISE) | Expected (`mods/*.dll`) | Requires VISE `1.2.1+` (`xinput1_4.dll`); overlay offset `Y=130` was tuned for Vodka's FPS box |
| **Coroq (`v1.5.1+`) / Kelvaroq** (Windows) | Expected (VISE-Kelvaroq) | Not supported directly | Use `vise_kelvaroq_hook.dll` script-hook mode; configure via `scripts/halal_mod_cfg.luau` |
| **Linux (`PengVIn` / `xmem` / Vesper)** | Expected (VISE Linux) | Windows-only | Configure via `scripts/halal_mod_cfg.luau` |
| Other game builds (non-`1.0.2.1`) | Needs matching profile | — | Safe no-op until VISE adds a profile for that build |

---

## Requirements

- **Grand Theft Auto VI** — Xbox Series X build **`1.0.2.1`** (offline single-player)
- **Vodka-RDNA** (or compatible Americas Launcher runner loading `mods/*.dll`)
- **[VISE v1.2.1+](https://github.com/letilav0/VISE)** installed in the runner directory (with `plugins/vise-luau.asi` active; keep `vise-mnk.asi` disabled if you prefer Vodka-RDNA's own M&K controls)

---

## Installation

1. **Back up** your runner's `mods/`, `scripts/`, and save folder first.
2. Download **`HalalMod-v0.7.7-win64.zip`** from the [Releases](../../releases) page (verify against `SHA256SUMS.txt` if desired).
3. Extract the zip contents into your Vodka-RDNA runner root (the folder containing `vodka.exe`, `mods/`, and `scripts/`):
   ```text
   <runner-root>/
     mods/
       halal_mod.dll
       halal_mod.ini
       rules/
         locations.ini
         missions.ini
         outfits.ini
     scripts/
       halal_mod.luau
       halal_mod_cfg.luau
   ```
4. Launch the game in **Borderless** mode. The overlay starts hidden and loads silently in the background.

### Uninstall

Delete `mods/halal_mod.dll`, `mods/halal_mod.ini`, `mods/rules/`, `scripts/halal_mod.luau`, and `scripts/halal_mod_cfg.luau`.

---

## In-Game Controls

Chosen to avoid conflicts with Vodka-RDNA (`F5`, `F6`, `F8`, `F10`), VISE (`F7`, `Insert`), and `F9`:

| Key | Action |
| :--- | :--- |
| **`Home`** | Open / close the top-left overlay menu *(blocks game keyboard/mouse input while open)* |
| **`Up` / `Down`** | Navigate rows *(or hover with mouse)* |
| **`Left` / `Right` / `Enter`** | Toggle `ON`/`OFF`, cycle options, or enter submenu *(or click)* |
| **`Backspace`** | Back / close menu |
| **`Shift + Home`** | Quick-toggle Halal Mod master `ON`/`OFF` |
| **`Ctrl + Home`** | Emergency pause for the current session |
| **`F11`** | Skip active warning banner |
| **`F12`** | Dismiss active warning banner |

Menu changes save atomically to `mods/halal_mod.ini` and live-sync to `scripts/halal_mod_cfg.luau` via `vise.events.emit("halal_mod:config", cfg)`.

---

## Known Limitations

- GTA VI's public hash lists do not yet name most **ambient NPC garment hashes** (nor roughly half of ambient ped model hashes). Outfit-tag removal (`MISC::_REMOVE_OUTFIT_COLLECTION_ITEMS_WITH_TAG`) handles dresses, swimsuits, tops, bottoms, shorts, and Speedos dynamically without relying solely on `items.tsv`. Any unnamed male NPC carrying no Speedo/briefs/underwear/swimsuit tag is left untouched to preserve normal shorts.
- Mission auto-pass/skipping is intentionally off by default (`allow_mission_auto_pass = 0`, `action = log_only`) to avoid breaking story progression or saves.
- Cutscene warnings currently trigger via `ANIMSCENE::_IS_CUTSCENE_PLAYING` and subtitle notifications.

---

## Building From Source

### Native Overlay (`mods/halal_mod.dll`)
Built with MinGW-w64 `gcc`:
```sh
gcc -Wall -Wextra -Werror -O2 -shared -o dist/halal_mod.dll native/halal_mod.c -lgdi32 -luser32
```

### Luau Script (`scripts/halal_mod.luau`)
Requires Python 3 and upstream data files placed in `deps/` (`peds.json` and `game_data.tsv`/`items.tsv`):
```sh
python tools/build_halal_luau.py
# Optional: also deploy straight to your runner's scripts folder
python tools/build_halal_luau.py --deploy "path/to/runner/scripts/halal_mod.luau"
```
Always keep `.luau` files encoded as **UTF-8 without BOM** (enforced automatically by `build_halal_luau.py`).

Validate config and rules:
```sh
python tools/halal_tool.py validate
```

---

## Credits & Acknowledgments

- **[VISE](https://github.com/letilav0/VISE)** (`letilav0/VISE`) — script extender, Luau runtime, and GTA VI `1.0.2.1` native/outfit documentation.
- **[DurtyFree/gta-vi-data-dumps](https://github.com/DurtyFree/gta-vi-data-dumps)** — `peds.json` metadata used to exclude animal/bird/fish/dog models.
- **[NotHGM/gta6-hash-database](https://github.com/NotHGM/gta6-hash-database)** — `items.tsv` and `game_data.tsv` used to classify garments and ped archetypes.

---

## License

Released under the [MIT License](LICENSE). Third-party tools and datasets listed above remain under their respective licenses and are not redistributed in this repository or release archive.
