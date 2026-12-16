# Personas

Who this editor is built for, in priority order. When a feature choice is unclear, the main persona wins.

## Main persona: The Builder-Player

Kiyoshi. He builds save editors when there is a gap, and Miitopia on the 3DS has one: the existing editor is a PC tool, so editing means exporting the save, editing on a computer, and importing it back. He wants the editor he wished existed, on the device, in the same style as his Tomodachi Life editor.

- Plays on a modded 3DS and is comfortable with homebrew, but does not want a research project every time he edits a save.
- Builds in short bursts around a full-time job and family life, so the editor has to be easy to pick back up: clear screens, plain language, no mystery state.
- Learned from Tomodachi editor bug reports that save corruption is the failure that matters. Backups before writes and clear confirmation screens are features, not polish.
- Cares about finishing and enjoying the game his way, not about exposing every raw value in the save file.
- Will dogfood every release on his own save first. If it is annoying or risky for him, it does not ship.

Success for him: open the editor on the 3DS, make the edit, get back into Miitopia, save intact. No PC in the loop.

## Secondary personas

### The On-Device Completionist

The player who asked for this editor after completing Tomodachi Life with the Tomodachi editor. Wants to finish Miitopia without the grind wall, on the console, with edits that are obvious and safe. Biggest fear is a wiped save, which matters more here because Miitopia's save is multi-file and the files must stay in sync.

### The Returning Tomodachi User

Already trusts the Tomodachi editor's style and expects the same shell, wording, and safety habits here. Will compare every screen to Tomodachi, so consistency is a feature.

### The Grind-Fatigued Player

Likes Miitopia, stuck on gold, gear, levels, or relationships. Wants a nudge past the wall, not a full cheat menu and not a hex editor.

### The Mii Cast Curator

The cast is the point: friends, family, and favorite characters in the party. Cares about who is in the party and how they are set up more than raw stats.

## Anti-personas

### The PC Power Editor

Wants every raw offset exposed and is happy editing on a computer. Existing PC tools already serve them. This editor will not chase raw-offset completeness at the cost of clarity or safety.

### The Switch Player

Miitopia on Switch is a different version with a different save. Not supported. The README and releases should keep saying 3DS clearly so nobody downloads this expecting Switch support.

## Prioritization rule

If it helps the Builder-Player edit safely on the device in one sitting, it goes first. If it needs a PC, exposes raw offsets, or risks the multi-file save staying in sync, it waits, no matter how interesting it is.
