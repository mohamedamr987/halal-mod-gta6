# Changelog

All notable changes to **Halal Mod** are documented here.

## `v0.7.7` — 2026-12-29
- **Full pool scan:** Raised `World.get_all_peds(256)` → `World.get_all_peds(1024)` so nearby beach/club NPCs past arbitrary pool slot 256 are never missed.
- **Cooldown retries & appearance fallback:** Replaced permanent 4-try give-up with cooldown retries (up to 12 attempts, `6s` load timeout, bottoms kept on female retries through try 6), added `MISC::_COPY_APPEARANCE_OF_PED_TO_OUTFIT_COLLECTION` fallback when `_COPY_PED_OUTFIT_TO_COLLECTION` returns 0 items, and added explicit `JOB_FAIL` + `POOL` diagnostic logs.
- **Speedo / briefs tag probe for men:** Probes unnamed/swim male NPCs for `speedo(s)`, `briefs`, `swimbrief(s)`, `underwear`, `undies`, `boxers`, `panties`, `lingerie`, `bikini`, `bikinibottom(s)`, `thong(s)`, `towel(s)`, `jockstrap`, `swimsuit(s)`, `swimwear`, `swim`, `monokini`, `micro` (never probing `short`/`shorts`/`bottoms`/`pants`). Covers matches in hoodie + long pants while keeping men in normal shorts untouched.
- **Expanded clubwear/bikini strip tags:** Added `bodysuit`, `catsuit`, `leotard`, `monokini`, `fishnet(s)`, `stockings`, `swim`, `thong(s)`, `speedo(s)`, `swimbriefs`, `halter(top)`, `tubetop`, `tube`, `strapless`, `cropped`, `tanktop`.
- **Docs:** Added multi-runner/platform Compatibility table to `README.md`.

## `v0.7.6` — 2026-12-29
- **Tag-based clean replacement (no outfit stacking):** Uses `MISC::_REMOVE_OUTFIT_COLLECTION_ITEMS_WITH_TAG` (`"i32,u32->b"`, looped per tag until `false`) to remove old dresses, skirts, swimsuits, bikinis, bras, shorts, and tops before inserting modest clothes — while keeping body/identity tags (`head`, `hair`, `eyes`, `skin`, `teeth`, `stubble`) and shoes/accessories intact with a `< 4` item safety latch. Confirmed live removing `tops`, `shirt`, `bottoms`, `short`, `swimsuit`, `dress`, and `fullbody`.

## `v0.7.5` — 2026-12-29
- **Male shorts & casual outfits preserved:** Stopped the unnamed-male `need_bot = true` fallback from replacing normal shorts with hoodies + long pants. Kept `a_m_*_swim_*` top-only and expanded `MALE_CASUAL_MODELS` to 30 models (including `activewear`, `fitness`, `sports`, `yoga`).

## `v0.7.4` — 2026-12-29
- **Male normal shorts kept modest (`halal_mod.luau`):** Split garment rules by gender. Cargo, chino, board, baggy denim, basketball/sports, track, pajama, work, and classic swim shorts are kept untouched on men; only bottoms shorter than normal shorts (briefs, boxers, bath towel, short/mid-thigh/split-hem swim shorts, cutoffs) are replaced. Shirtless men in normal shorts receive a modest top only.
- **Model-aware male & service filtering (`game_data.tsv`):** Left 26 known casual/street male models untouched unless wearing a revealing item; added 28 uniformed/service models (EMTs, coast guard, security/prison guards, park rangers, medical/food service) to the exclusion list.
- **Fixed garment substring false positives:** `bra` no longer matches bracelets, and `mesh`/`thong` no longer match sneakers, caps, or flip-flops (`0` overlaps, `0` false positives).
- **Performance fix:** Capped outfit inspections to 3 per scan tick (`MAX_STARTS_PER_SCAN = 3`) to remove the 48 ms `vise-luau` frame hitch seen in `vise.log`.
- **First public release:** Added MIT `LICENSE`, `.gitignore`, updated `README.md`, release zip packaging, and `SHA256SUMS.txt`.

## `v0.7.3` — 2026-12-29
- **3-layer animal exclusion:** Added `PED::IS_PED_HUMAN`, `ENTITY::GET_IS_ANIMAL`, and 261 animal/bird/fish/dog MM3-64 model hashes from `peds.json` (verified skipping 20 distinct wildlife species on Vice Beach).
- **Police/law & uniform protection:** Added relationship group filtering (including `0xA49E591C` `cop`), `LAW::_GET_LAW_FACTION_OF_PED` with baseline sentinel guard, and 36 uniform/tactical/law garment hashes inspected via `VISE::_GET_OUTFIT_COLLECTION_ITEM`.
- **Already-modest & revealing-item handling:** Skips NPCs already wearing modest full-length garments; removes known revealing items via `MISC::_REMOVE_OUTFIT_COLLECTION_ITEM` before dressing.
- **Female fallback fix:** Switched retry fallback top from male t-shirt (`0x42A8120A`) to female hoodie (`0x2F617C6D`).

## `v0.7.2` — 2026-12-29
- Sorted nearby NPCs closest-first, expanded scan pool to 256 and concurrent jobs to 10.
- Removed cropped Eris hoodies (`0x17DBE602`, `0xC3B33DB2`) from the female pool.
- Removed faulting `MISC::_REMOVE_CONFLICTING_OUTFIT_COLLECTION_ITEMS` call.

## `v0.7.0` — 2026-12-29 (`halal_mod.dll`)
- Native top-left Win32 layered overlay anchored at `(20, 130)` below the Vodka-RDNA FPS counter (no D3D12 hooks).
- Changed menu hotkey from `F9` to `Home` (`0x24`), kept `F11` Skip / `F12` Dismiss, and added `WH_KEYBOARD_LL` + `WH_MOUSE_LL` input blocking while the overlay is open and focused.
- Live atomic config bridge from `mods/halal_mod.ini` to `scripts/halal_mod_cfg.luau` (`vise.events.emit("halal_mod:config", cfg)`).
- Simplified **Modesty & Cover** submenu to working ON/OFF toggles (no placeholder or player-outfit-cloning options).
- Added 5-second in-world loading-screen guard and boot `CAMERA::_REVOKE_SCREEN_FADE_OUT`.
