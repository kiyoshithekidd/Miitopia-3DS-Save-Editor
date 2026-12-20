# 3DS Screenshot Checklist (Universal-DB & GameBrew)

Capture clean top+bottom PNGs on real 3DS hardware using Luma3DS Rosalina:

1. Press `L + Down + Select` to open the **Rosalina menu**.
2. Select **Take screenshot**.
3. Copy the resulting PNGs from `sdmc:/luma/screenshots/` into `docs/screenshots/` using these exact filenames so [universal-db-entry.json](universal-db-entry.json) links resolve automatically:

| Filename | Screen to Capture |
| --- | --- |
| `docs/screenshots/summary.png` | Main **Summary** screen showing region/source badges, Gold, Tickets, Bananas, Candies, and paper-craft UI |
| `docs/screenshots/edit_resource.png` | **Resource Editor** screen (e.g. Gold or Game Tickets with staged value changed) |
| `docs/screenshots/confirm_edit.png` | **Confirm Edit** card showing `Current -> New` before saving |
| `docs/screenshots/backup_browser.png` | **Backup Browser** showing a timestamped `complete=1` / `INITIAL` backup (optional 4th shot for GameBrew) |

## Submission Steps (After Adding Screenshots)

1. **Universal-DB (Universal Updater):**
   - Fork `Universal-Team/db`, add an app folder referencing [universal-db-entry.json](universal-db-entry.json) (or follow their current `apps/` submission template), and open a PR.
2. **GameBrew:**
   - Create/edit the `Miitopia 3DS Save Editor` page on `wiki.gamebrew.org` using [gamebrew-wiki.mediawiki](gamebrew-wiki.mediawiki), upload the screenshots + `gfx/banner.png`, and fill in the `universaldb` infobox field once Universal-DB merges.
