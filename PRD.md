# Miitopia 3DS Save Editor: v1 PRD

Status: shipped (`v1.0.0`, verified on real 3DS hardware).
Main persona: The Builder-Player (see PERSONAS.md). When a scope choice is unclear, his needs win.

## Problem

Miitopia on the 3DS already has a save editor, Brionjv's, but it is a PC tool. Editing means extracting the save with a save manager, moving it to a computer, editing, and re-importing the whole folder. The gap is the same one the Tomodachi Life editor filled: edit on the 3DS itself, in plain language, without the export shuffle.

## Goal

Open the editor on the 3DS, see your Miitopia save, make a small set of safe edits, and get back into the game with the save intact. No PC in the loop.

## Non-goals for v1

- No Switch Miitopia support. Different version, different save.
- No raw offset or hex editing. The PC Power Editor is an anti-persona.
- No unlock-everything buttons. The Tomodachi editor's history shows mass-unlock features are where save corruption reports come from.
- No party location, dragon, villa, encyclopedia, medal, or music editing.
- No Mii import or export, and no relationship editing, in v1. Both touch more of the save than a first release should.
- No editing a save the editor cannot identify. Unknown region, version, or file layout means read-only or refuse, never guess.

## Save safety requirements

These outrank every feature.

1. Miitopia's save is multi-file: common.sav, hero.sav, quest.sav, cottage.sav, event_flag, map_flag, and stage_flag. The editor treats the folder as one save. It never writes one file without knowing the state of the rest, because out-of-sync files can make the game delete the save.
2. Before the first write in a session, the editor makes a timestamped backup of the entire save folder and shows where it put it.
3. The editor can restore its own backups from inside the app. A backup the user cannot restore on the device is only half a safety net.
4. Every edit screen shows the current value, the new value, and a plain-language confirm before writing. Cancel always means nothing was written.
5. Values are capped at the game's real maximums. The editor never writes a value it has not verified the game accepts.
6. Region and version are detected before editing, including the Japanese save layout, which differs. If detection is unsure, the editor says so and stops.
7. A read-only summary comes first in development: prove the editor can find, identify, and correctly display a save before it is allowed to write anything.

## v1 feature scope

### Save handling

- Find the Miitopia save on the device, including a Checkpoint-style exported folder if that is where the save lives.
- Identify region and version, and show them on the summary screen.
- Show a read-only summary: party members, gold, tickets, HP bananas, MP candies.
- Automatic timestamped backup of the whole save folder before writing, plus in-app restore.

### Resource edits

The grind-wall edits, matching what players already use the PC editor for:

- Gold
- Game tickets
- HP bananas
- MP candies

Each with current value shown, sensible step sizes, hard caps at verified game maximums, and a confirm screen.

### Party Mii basics (stretch, only if the save structure proves clean)

- View party Miis with name, class, and level.
- Edit name and war cry.
- Edit class and level, only with verified caps and only if class changes do not desync other files.

If any of these turns out to touch quest, cottage, or flag state in ways that are not fully understood, it drops out of v1 without debate. Resources plus safe save handling is a complete v1 on its own.

## Explicitly later

- Relationships, grub and food unlocks, salt shakers, equipment, encyclopedia, medals, music, party location, dragon and villa unlocks, Mii rescued state, Mii import and export.
- Each of these is a candidate for a later version once v1 has proven the backup, write, and restore loop on real saves.

## Reuse and references

- The Tomodachi Life editor's on-device shell (rendering, input, file browsing, list and edit screens) is the starting point. What exactly gets pulled from it is Antigravity's call during the build.
- Brionjv's Miitopia Save Editor (PC, MIT licensed) documents the save structure and feature set players expect. Structure facts and offsets can be learned from it. If any code is borrowed, its MIT copyright notice goes in with it, and Brionjv gets credited in the README either way.
- The Tomodachi editor's corruption bug reports are the design input for the safety requirements above: mass edits, wrong-region saves, and edits landing on the wrong save are the known failure modes.

## Acceptance criteria for v1

1. On the Builder-Player's own 3DS and save, the editor finds the save, identifies it correctly, and displays values that match the game.
2. A backup is created before any write, and restoring it returns the game to the exact pre-edit state.
3. Each resource edit lands in the game at the value shown on the confirm screen, with no other values changed.
4. Cancelling at any point leaves every save file byte-identical to before the session, apart from the backup folder.
5. An unidentified or wrong-region save is refused with a clear message, not edited.
6. The whole flow, open to back in game, works in one sitting on the device with no PC involved.

## Open questions

- How are checksums or integrity values handled across the multi-file save, and which files must change together for a resource edit?
- Which save locations must v1 support: installed title save data, Checkpoint folders, cartridge saves, or all three?
- What are the verified maximums for gold, tickets, HP bananas, and MP candies on 3DS?
- Does the Japanese layout change offsets for the v1 fields, or only file sizes?
- Is class or level editing clean enough for v1, or does it wait?
