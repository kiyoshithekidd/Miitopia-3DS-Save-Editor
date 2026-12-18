# Miitopia 3DS Save Editor

On-device save editor for *Miitopia* on the **Nintendo 3DS** (not Nintendo Switch).

## Status

**Milestone 1 (Read-Only Inspector) implemented** ([`#1`](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/1), [`#2`](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/2), [`#3`](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/3), [`#4`](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/4), [`#12`](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/12)).
No public write release exists yet. Milestone 1 is strictly read-only and does not write to any save file or save archive.

> [!IMPORTANT]
> This editor is for **Nintendo 3DS** *Miitopia* only (`00040000001B4E00` US, `00040000001B4F00` EU, `0004000000178800` JP). Nintendo Switch *Miitopia* uses a different save format and is not supported.

## Planned v1 Scope and Safety Design

*Miitopia* on 3DS splits its save across 7 files (`common.sav`, `hero.sav`, `quest.sav`, `cottage.sav`, `event_flag`, `map_flag`, `stage_flag`). Out-of-sync files can make the game delete the save, so v1 puts safety ahead of features:

- **Multi-source discovery & Save Source Picker ([#2](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/2)):** Probes Cartridge, SD Digital, Checkpoint folders (`sdmc:/3ds/Checkpoint/saves/0x01B4E*`, `0x01B4F*`, `0x01788*`, skipping Demo/Casting folders), and `sdmc:/3ds/mtse/test_save/`.
- **4-gate save validation & refusal ([#3](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/3), [#12](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/12)):** Requires all 7 files, verifies `common.sav`/`hero.sav`/`quest.sav`/`cottage.sav` headers (including `0..10` early-game party counts), checks IEEE CRC32 and entry counts on `event_flag`/`map_flag`/`stage_flag`, cross-checks US/EU (`0x398`) vs JP (`0x378`) layout, and refuses mismatched or unidentified saves. JP saves open read-only in v1 until verified on a real JP save.
- **Read-only Summary & Diagnostic Log ([#4](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/4)):** Displays Gold, Game Tickets, HP Bananas, MP Candies, read-only Party Summary (`hero.sav` 10 slots), 7-file sizes/headers, and writes `sdmc:/3ds/mtse/inspect_log.txt`.
- **Upcoming milestones:**
  - **M2 ([#5](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/5)-[#7](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/7)):** Whole-folder timestamped backup with SHA-256 manifest, in-app verified 7-file restore, and crash recovery journal.
  - **M3 ([#8](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/8)):** Staged resource edits in `common.sav` only (Gold `0..999,999`, Game Tickets `0..999`, HP Bananas `0..999`, MP Candies `0..999`) with Confirm and byte-identical Cancel. `hero.sav` remains read-only in v1.
  - **M4 ([#9](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/9)-[#10](https://github.com/kiyoshithekidd/Miitopia-3DS-Save-Editor/issues/10)):** Expanded host tests, original Warm Miitopia Inn UI artwork, `.cia` packaging, and live-save QA.

## Building and Testing on Windows (No WSL)

Requires [devkitPro](https://devkitpro.org/wiki/Getting_Started) installed to `C:\devkitPro` with `3ds-dev` (and MSYS2 `gcc` for native host tests).

- **Run host unit tests (fast PC check):**
  ```bat
  build.bat test
  ```
- **Build `.3dsx` for 3DS:**
  ```bat
  build.bat
  ```
- **Build and push `.3dsx` to 3DS over Wi-Fi (Homebrew Launcher NetLoader):**
  ```bat
  build.bat run <3DS_IP>
  ```

## Project Structure

```text
├── Makefile / build.bat        # Host test runner and 3DS .3dsx build
├── include/
│   ├── platform_types.h        # HOST_TEST vs libctru typedefs
│   ├── miitopia_save.h         # Constants, 4-gate validator, parser, inspect log
│   ├── save_backend.h          # Read-only archive, Checkpoint, and test_save discovery
│   └── ui_shell.h              # Programmatic Warm Miitopia Inn Citro2D UI shell
├── source/
│   ├── main.cpp                # M1 read-only screen state machine
│   ├── miitopia_save.cpp
│   ├── save_backend.cpp
│   └── ui_shell.cpp
└── tests/
    └── test_miitopia_save.cpp  # Native host unit tests
```

## Save Safety

Save editing always carries risk. Even though Milestone 1 is strictly read-only, keep an independent **Checkpoint** backup of your Miitopia save before testing any homebrew.

## Credits and License

- Save structure offsets, file headers, job IDs, and the 50-level EXP threshold table were learned from [Brionjv/Miitopia-Save-Editor](https://github.com/Brionjv/Miitopia-Save-Editor) (MIT License, Copyright (c) 2017 Brionjv). See [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).
- On-device shell layout and multi-source/safety lessons build on [Tomodachi Life 3DS Save Editor](https://github.com/kiyoshithekidd/TomodachiLife_3DS_SaveEditior).
- Licensed under the MIT License. See [LICENSE](LICENSE).
