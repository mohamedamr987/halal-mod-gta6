# Non-Destructive Modesty Asset Overrides (`mods/stream/` & `textures/`)

Drop custom cover assets here when using **VISE** (`vise-vfs.asi` and `vise-textures.asi`).
Nothing inside `C:\Games\Grand Theft Auto VI\game\*.rpf` is ever modified.

## Planned Cover Workflow
1. Export target bikini / swimwear / minimal-clothing drawable or texture names using **TTPF Studio** or **vicerpf** (read-only).
2. Run `python tools/halal_tool.py scan-list <exported_names.txt>` to flag matching bikini / swimwear / lingerie / nude assets.
3. For each flagged texture:
   - Create a covered/modest replacement texture (e.g., matching jacket/shirt/leggings color) and export to `.dgtex` using the VISE texture tool.
   - Place the `.dgtex` file in the `vise-textures` directory so it overlays cleanly at runtime.
4. For ped model or drawable overrides:
   - Place replacement `.zdr` / `.ztd` files in `mods/stream/`.
5. To revert completely, simply delete the files from `mods/stream/` or disable Halal Mod in Americas Launcher.
