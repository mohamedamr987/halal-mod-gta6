# Halal Mod (`v0.7.4`)

A **non-destructive**, offline single-player modesty and content-filter mod for **Grand Theft Auto VI (Series X `1.0.2.1`)** running on **Vodka-RDNA** with **[VISE](https://github.com/letilav0/VISE)**.

It pairs:
1. A **top-left in-game overlay menu** (`mods/halal_mod.dll`) anchored beneath the Vodka-RDNA FPS counter that blocks game keyboard/mouse input while open and auto-hides when the game loses focus.
2. A **live VISE Luau script** (`scripts/halal_mod.luau`) that dresses underdressed NPCs in full-coverage outfits matched to their model, protects animals and uniformed personnel, respects normal shorts for men, and warns on cutscenes.

---

## Features

- **Modest NPC Clothing (Women & Men)**
  - Covers women wearing revealing beachwear/bikinis/crops/mini skirts/shorts with full-length hoodies/sweatshirts and jeans/cargos/sweatpants.
  - Covers shirtless/briefs/short-swimwear men with full-length modest tops and bottoms.
  - **Normal male shorts are kept modest** — cargo, chino, board, baggy denim, basketball/sports, track, and classic swim shorts are kept untouched. Only bottoms shorter than normal shorts (briefs, boxers, bath towel, short/mid-thigh/split-hem swim shorts, cutoffs) are replaced. If a man wears normal shorts without a shirt, only a modest top is added.
  - Closest-first NPC processing (`256` pool scan, `10` concurrent outfit jobs, inspection capped at `3` per scan tick to prevent frame hitches).
  - Removes known revealing items before applying modest clothing (`MISC::_REMOVE_OUTFIT_COLLECTION_ITEM`) and never clones the player's outfit or hides NPCs.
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

## Requirements

- **Grand Theft Auto VI** — Xbox Series X build **`1.0.2.1`** (offline single-player)
- **Vodka-RDNA** (or compatible Americas Launcher runner loading `mods/*.dll`)
- **[VISE v1.2.1+](https://github.com/letilav0/VISE)** installed in the runner directory (with `plugins/vise-luau.asi` active; keep `vise-mnk.asi` disabled if you prefer Vodka-RDNA's own M&K controls)

---

## Installation

1. **Back up** your runner's `mods/`, `scripts/`, and save folder first.
2. Download **`HalalMod-v0.7.4-win64.zip`** from the [Releases](../../releases) page (verify against `SHA256SUMS.txt` if desired).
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

- GTA VI's public hash lists do not yet name most **ambient NPC garment hashes** (nor roughly half of ambient ped model hashes). Known normal-length male shorts (from `items.tsv`) and known casual/street male models (from `game_data.tsv`) are left untouched; **unnamed** ambient male NPCs are currently covered conservatively with a modest top + long pants so briefs/swim-briefs don't slip through.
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
