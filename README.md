# Miitopia 3DS Save Editor

On-device save editor for *Miitopia* on the **Nintendo 3DS** (not Nintendo Switch).

## Status

- **Milestone 1 (Read-Only Inspector) merged to `main`** ([`#1`](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/1), [`#2`](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/2), [`#3`](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/3), [`#4`](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/4), [`#12`](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/12)) and verified on real 3DS hardware (1-party Checkpoint save, 3-party Checkpoint save, and live US SD digital save).
- **Milestone 2 (Backup, Restore & Recovery) merged to `main`** ([`#5`](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/5), [`#6`](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/6), [`#7`](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/7)) and verified on real 3DS hardware.
- **Milestone 3 (Staged Resource Editors) merged and verified on real 3DS hardware** ([`#8`](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/8)). An edited save loaded and the values showed in game.
- **Milestone 4 (v1.0.0 Polish, Tests & Packaging) verified on real 3DS hardware & released as `v1.0.0`** ([`#9`](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/9), [`#10`](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/10)). Both `.3dsx` and `.cia` passed live-save US SD Digital QA on real 3DS hardware.

> [!IMPORTANT]
> This editor is for **Nintendo 3DS** *Miitopia* only (`00040000001B4E00` US, `00040000001B4F00` EU, `0004000000178800` JP). Nintendo Switch *Miitopia* uses a different save format and is not supported.

## Installation (Nintendo 3DS Only)

Download the latest `Miitopia_3DS_SaveEditor` build (`.3dsx` and `.cia`):

- **`.3dsx` (Homebrew Launcher):** Copy `Miitopia_3DS_SaveEditor.3dsx` to `sdmc:/3ds/` on your SD card and open it from the Homebrew Launcher.
- **`.cia` (HOME Menu via FBI):** Copy `Miitopia_3DS_SaveEditor.cia` to `sdmc:/cias/` and install it with FBI (`UniqueId: 0xf8c31`, `CTR-P-MTSE`, separate from Tomodachi Life Save Editor).

## Features and Safety Design

*Miitopia* on 3DS splits its save across 7 files (`common.sav`, `hero.sav`, `quest.sav`, `cottage.sav`, `event_flag`, `map_flag`, `stage_flag`). Out-of-sync files can make the game delete the save, so v1 puts safety ahead of features:

- **Multi-source discovery & Save Source Picker ([#2](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/2)):** Probes Cartridge, SD Digital, Checkpoint folders (`sdmc:/3ds/Checkpoint/saves/0x01B4E*`, `0x01B4F*`, `0x01788*`, skipping Demo/Casting folders), and `sdmc:/3ds/mtse/test_save/`.
- **4-gate save validation & refusal ([#3](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/3), [#12](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/12)):** Requires all 7 files, verifies `common.sav`/`hero.sav`/`quest.sav`/`cottage.sav` headers (including `0..10` early-game party counts), checks IEEE CRC32 and entry counts on `event_flag`/`map_flag`/`stage_flag`, cross-checks US/EU (`0x398`) vs JP (`0x378`) layout, and refuses mismatched or unidentified saves. JP saves open read-only in v1 until verified on a real JP save.
- **Read-only Summary & Diagnostic Log ([#4](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/4)):** Displays Gold, Game Tickets, HP Bananas, MP Candies, read-only Party Summary (`hero.sav` 10 slots), 7-file sizes/headers, and writes `sdmc:/3ds/mtse/inspect_log.txt`.
- **Whole-folder timestamped backups ([#5](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/5)):** Copies all 7 files into `sdmc:/3ds/mtse/backups/<source>_<YYYYMMDD_HHMMSS>/`, verifies every copied file against its SHA-256 hash, tags the first backup for a source as `INITIAL`, and writes `manifest.txt` with `complete=1` last. Auto-runs once per session before the first confirmed write (never on Cancel). Backups are never auto-deleted.
- **In-app Backup Browser & verified 7-file Restore ([#6](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/6)):** Lists `complete=1` compatible backups newest-first (strictly matching region, JP read-only), verifies all 7 backup SHA-256 hashes before touching the target, shows a Confirm Restore card (Cancel leaves every file untouched), writes all 7 files, and re-reads all 7 target files to prove 7/7 SHA-256 match.
- **Transactional multi-file writer & startup recovery ([#7](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/7)):** Writes `sdmc:/3ds/mtse/pending_tx.txt` before modifying any save. Checkpoint and `test_save` folders use staged `.mtse.tmp` / `.mtse.prev` atomic swaps with rollback; live Cartridge/SD Digital archives commit with a single `ARCHIVE_ACTION_COMMIT_SAVE_DATA`. On launch, leftover `pending_tx.txt` or temp files open a Startup Recovery screen comparing target files against pre-edit and post-edit SHA-256 hashes.
- **Staged Resource Editors ([#8](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/8)):** Edits only `common.sav` (leaving the other 6 files untouched on disk/archive while still verifying all 7/7 SHA-256 hashes after write). `hero.sav` remains read-only in v1.
  - **Gold** (`0x0024`, `u32`, `0..999,999`): `Left/Right` `+/-100`, `Up/Down` `+/-1,000`, `L/R` `+/-10,000`.
  - **Game Tickets** (`0x083A`, `u16`, `0..999`), **HP Bananas** (`0x0028`, `u16`, `0..999`), **MP Candies** (`0x002A`, `u16`, `0..999`): `Left/Right` `+/-1`, `Up/Down` `+/-10`, `L/R` `+/-100`.
  - Hold D-pad or `L/R` to auto-repeat. Press `X` for Max, `Y` to Revert, `A` to review `Current -> New` Confirm card, and `B` to Cancel (zero writes, zero backups).
  - Pre-existing values above the verified game cap display honestly with Confirm disabled; the first step or `X` Max clamps into range, and `Y` Revert restores the unmodified value.
- **Miitopia paper-craft storybook UI & v1.0.0 packaging ([#9](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/9), [#10](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/10)):** Original cut-paper storybook sprite atlas embedded in RomFS (`sprites.t3x`) with sage and lavender craft-paper backgrounds, smiling chibi paper-craft hero cameo banner, Miitopia-accurate resource icons, clean pill header badges, pointer cursor, `!` alert pin, HOME Menu `icon.png`/`banner.png`/`banner.wav`, and safe programmatic fallback if RomFS fails. Verified by 26 native `HOST_TEST` checks gating `.3dsx` and `.cia` CI builds.
- **Post-v1 notes ([#13](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/13)):** Verified Grub, Sprinkle (Salt Shaker), and Equipment offset notes saved for v2.

## Building and Testing on Windows (No WSL)

Requires [devkitPro](https://devkitpro.org/wiki/Getting_Started) installed to `C:\devkitPro` with `3ds-dev` (and MSYS2 `gcc` for native host tests). Optional `.cia` builds also require `bannertool` and `makerom` on `PATH` (or download the prebuilt `.cia` from GitHub Actions CI).

- **Run host unit tests (fast PC check, 26 tests):**
  ```bat
  build.bat test
  ```
- **Build `.3dsx` for 3DS:**
  ```bat
  build.bat
  ```
- **Build `.3dsx` and `.cia` (requires `bannertool` and `makerom`):**
  ```bat
  build.bat cia
  ```
- **Build and push `.3dsx` to 3DS over Wi-Fi (Homebrew Launcher NetLoader):**
  ```bat
  build.bat run <3DS_IP>
  ```
- **Regenerate procedural paper-craft UI sprites and banner audio (requires Python 3 + Pillow; pass `--icon-src` / `--banner-src` to also re-composite `icon.png`, `banner.png`, and `banner_emblem.png`):**
  ```bat
  python tools/generate_assets.py
  ```

## Project Structure

```text
├── Makefile / build.bat        # Host tests, RomFS tex3ds build, .3dsx, and .cia targets
├── app.rsf                     # 3DS CIA manifest (CTR-P-MTSE, UniqueId 0xf8c31, RomFS)
├── icon.png                    # Original 48x48 Miitopia paper-craft hero icon
├── tools/
│   └── generate_assets.py      # Reproducible Pillow + wave paper-craft asset generator
├── gfx/
│   ├── sprites.t3s             # tex3ds atlas manifest compiled to romfs/gfx/sprites.t3x
│   ├── banner.png / banner.wav # Original 256x128 HOME Menu banner and inn jingle
│   ├── bg/                     # Pastel sage & lavender craft-paper backgrounds (400x240, 320x240)
│   ├── ui/                     # Cameo banner plaque, pointer cursor, coral alert pin
│   ├── icons/                  # 12 supersampled 16x16 menu/resource icons
│   └── badges/                 # Region, source, and read-only lock pill badges
├── include/
│   ├── platform_types.h        # HOST_TEST vs libctru typedefs and input shims
│   ├── sha256.h                # Dependency-free FIPS 180-4 SHA-256 helpers
│   ├── miitopia_save.h         # Constants, 4-gate validator, parser, M3 resource model
│   ├── save_backend.h          # Archive/Checkpoint/test_save I/O and atomic swaps
│   ├── backup_manager.h        # Backups, SHA-256 manifests, restore, edits, recovery
│   └── ui_shell.h              # RomFS sprite + programmatic fallback Citro2D UI shell
├── source/
│   ├── main.cpp                # App state machine (Summary, Edit, Confirm, Backup, Recovery)
│   ├── sha256.cpp
│   ├── miitopia_save.cpp
│   ├── save_backend.cpp
│   ├── backup_manager.cpp
│   └── ui_shell.cpp
└── tests/
    └── test_miitopia_save.cpp  # Native host unit tests (26 tests, M1-M4 + UI helpers)
```

## Save Safety

Save editing always carries risk. Even with automatic SHA-256 backups, keep an independent **Checkpoint** backup of your Miitopia save and test edits on a Checkpoint copy before touching a live save.

## Troubleshooting & Bug Reports

- **Inspect log (`sdmc:/3ds/mtse/inspect_log.txt`):** Written automatically whenever you open a save (or on demand via **Write Inspect Log** / **Log SD** on a refused save). Attach this file when filing a [Bug Report](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/new/choose) — it includes 7-file sizes, headers, detected region, and refusal reasons without exposing your save files.
- **Restoring a backup:** Open the editor, select your save source, choose **Restore Backup**, and pick a verified (`complete=1`) timestamped backup from `sdmc:/3ds/mtse/backups/`.
- **Interrupted write / crash recovery:** If the 3DS powered off mid-write, relaunch the editor. It automatically detects `sdmc:/3ds/mtse/pending_tx.txt` and opens the **Startup Recovery** screen to restore your pre-edit backup safely.
- **Japanese saves:** JP saves (`0004000000178800`) intentionally open **read-only** in v1.x until the JP layout is verified on real hardware (tracked in [`#31`](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/31)).

## Credits and License

- Save structure offsets, file headers, job IDs, and the 50-level EXP threshold table were learned from [Brionjv/Miitopia-Save-Editor](https://github.com/Brionjv/Miitopia-Save-Editor) (MIT License, Copyright (c) 2017 Brionjv). See [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).
- On-device shell layout and multi-source/safety lessons build on [Tomodachi Life 3DS Save Editor](https://github.com/kiyoshithekidd/TomodachiLife_3DS_SaveEditior).
- Licensed under the MIT License. See [LICENSE](LICENSE).
