# duplicates

Command-line tool that scans directories for duplicate files, identified by SHA-256 hash, and lets you delete them interactively or automatically.

## How it works

1. Scans all specified directories recursively and builds a file list.
2. Groups files with identical SHA-256 hashes.
3. For each duplicate group, decides what to delete based on configured keep/delete path rules.
4. If no automatic rule applies, prompts interactively, or skips the group with `--rules-only`.

```mermaid
flowchart TD
    scan["Scan directories"] --> size["Group by size<br/>drop unique sizes"]
    scan -.-> all[("all.txt")]
    size --> prefix["Hash the first 16 KiB<br/>drop unique hashes"]
    prefix --> full["Hash the full file (SHA-256)<br/>drop unique hashes"]
    full --> links["Collapse hard links<br/>to the same file"]
    links --> groups["Duplicate groups<br/>largest files first"]
    groups -.-> dup[("duplicates.txt")]
    groups --> decide["Decide what to delete<br/>in each group"]
    decide -- "normal run" --> backup["Move to the trash<br/>and record in the journal"]
    decide -- "--dry-run" --> dry["Only log what would be deleted"]
    backup -. "--restore" .-> restore["Move back to<br/>the original path"]
```

Each step only looks at files that survived the previous one, so files with
no duplicate are rarely read in full.

Files outside the configured size range and files in the trash are skipped.

Files that belong to a program are skipped too, because deleting one can break it:

- `.git`, `.svn`, `.hg` and `node_modules` directories
- `.app` and `.photoslibrary` directories on macOS
- `.DS_Store`, `Thumbs.db` and `desktop.ini` files

These are the default exclusion patterns, and `--exclude` adds to them. To remove any of them,
edit `exclusion_patterns` in a [preset](#presets), or use `--clear-exclusions` and give the
patterns you want with `--exclude`. To scan such a directory once, give it to `--scan-dir`
directly.

Deleted files are moved to the trash (Recycle Bin) of the drive they are on, so nothing is copied between drives. As long as you don't empty the trash, they can be [restored](#restoring-deleted-files). If a drive has no trash, its files are not deleted and the tool shows an error. On Windows this includes network drives, USB sticks, drives with the Recycle Bin turned off, and files too big for the Recycle Bin. When the Recycle Bin gets full, Windows permanently deletes the oldest files in it, so after a very large cleanup some files may not be restorable. On Linux, the trash follows the [freedesktop.org specification](https://specifications.freedesktop.org/trash/latest/), so the files are also visible in the file manager. The home trash is always `~/.local/share/Trash`, even if `XDG_DATA_HOME` is set.

## Presets

Everything can be given on the command line. A preset is a TOML file that keeps the
settings of one task, such as cleaning up photos, so you don't have to repeat them:

```bash
# Save the settings, nothing is scanned or deleted
duplicates --scan-dir ~/Photos --scan-dir ~/Backup --delete-path ~/Backup --save-preset photos.toml

# Try it, then do it for real
duplicates --preset photos.toml --dry-run
duplicates --preset photos.toml

# Add one more directory to the preset
duplicates --preset photos.toml --scan-dir ~/Downloads --save-preset photos.toml
```

The settings of a run are the defaults, then the preset, then the flags. Sizes, threads and
the progress frequency given by a flag replace the ones of the preset. Directories and
exclusion patterns are added to them.

What is saved, and when:

- **Flags** are only for the current run, unless `--save-preset` is given.
- **Rules changed in the menu** (keep, delete and ignore) are saved in the preset right
  away, even during a dry run. So you can try the rules until they do what you want.
- **`--dry-run`** is never saved. A command without it deletes files for real.
- **`--rules-only`** is never saved either. A command without it asks when in doubt.
- Without a preset, nothing is remembered when the tool exits.

Each setting in the file has a comment that explains it. To see all of them with their
defaults, run `duplicates --save-preset example.toml`. All settings are optional, so a preset
written by hand can be as short as this:

```toml
scan_directories = [ '/Users/me/Photos', '/Users/me/Backup' ]
dirs_to_delete_from = [ '/Users/me/Backup' ]
```

The tool doesn't preserve your comments when it saves a change. Use full paths, `~` is not
supported. A file with an unknown setting is refused.

## Usage

```
duplicates [options]
```

### Options

| Flag | Default | Description |
|---|---|---|
| `--preset <path>` | — | `.toml` file with the settings of a task, see [Presets](#presets) |
| `--save-preset <path>` | — | Save the settings of this command as a preset and exit. An existing file is replaced |
| `--scan-dir <path>` | — | Directory to scan (repeatable) |
| `--exclude <regex>` | — | Exclusion pattern, added to the default ones (repeatable) |
| `--clear-exclusions` | | Use only the patterns given by `--exclude`, not the default ones or the ones of the preset |
| `--keep-path <path>` | — | Prefer keeping files from this path (repeatable) |
| `--delete-path <path>` | — | Auto-delete duplicates from this path (repeatable) |
| `--remove-empty-dirs` | `false` | Remove the directories left empty by the deletion, see [Empty directories](#empty-directories) |
| `--rules-only` | `false` | Never ask, skip the duplicates that the rules don't resolve |
| `--min-size <bytes>` | `1` | Ignore files smaller than this |
| `--max-size <bytes>` | `10737418240` | Ignore files larger than this |
| `--threads <n>` | `0` | Number of threads hashing the files, up to the number of CPUs; `0` uses all |
| `--dry-run` | `false` | Preview deletions (or a restore) without performing them |
| `--update-freq <ms>` | `100` | Progress update frequency; `0` shows every update. No progress is shown when the output is redirected |
| `--list-runs` | | List the runs whose deletions can be restored |
| `--restore <run>` | | Restore a run's deletions: `latest` or a run id |
| `--verbose` | | Show all log messages on the console; the log file always has them |
| `-v, --version` | | Print version, commit and build time |
| `-h, --help` | | Print usage |

Every directory given on the command line must exist, and also the ones to scan in the
preset; otherwise the tool exits with code `1` before scanning. A missing keep or delete
directory in the preset is only a warning, it may be on a drive that is not connected.

### Examples

```bash
# Scan two directories and ask what to delete
duplicates --scan-dir ~/Photos --scan-dir ~/Backup

# Dry run with a preset
duplicates --preset photos.toml --dry-run

# Delete what the rules resolve without asking, e.g. in a scheduled job
duplicates --preset photos.toml --rules-only

# Everything via command line, prefer keeping files from ~/Photos
duplicates \
  --scan-dir ~/Photos \
  --scan-dir ~/Backup \
  --keep-path ~/Photos \
  --delete-path ~/Backup \
  --exclude "\\.log$"
```

## Deletion behaviour

- **`dirs_to_keep_from`** / `--keep-path`: if a duplicate group has exactly one file matching a keep path, the rest are deleted automatically.
- **`dirs_to_delete_from`** / `--delete-path`: files inside a delete path are deleted automatically, as long as the group also has a file outside those paths. If all of them are inside, this rule deletes nothing and the other rules decide.
- If a file is in both a keep path and a delete path, the tool doesn't delete it by
  these rules, it prompts instead.
- If neither rule matches but all the others are clearly copies of one file, such as
  `photo (1).jpg` and `photo_copy.jpg` next to `photo.jpg`, the original is kept and the
  copies are deleted **without asking**. They must be in the same directory, have the
  same extension, and differ only by `(1)`, `copy` or `_copy` at the end of the name.
- Otherwise, the tool prompts for each group. For example, files with the same name in
  different directories are never resolved by their names.
- With `--rules-only`, the tool never prompts. It applies the rules above, skips the groups
  that still have more than one file to choose from, and shows their number at the end. Run
  it again without the flag to resolve them.
- `--dry-run` logs what *would* be deleted without deleting anything.
- At the prompt, type the number of the file to keep or the letter of an action, then
  press Enter. The directory the files have in common is displayed only once, above them.
- After the keep or delete list is edited at the prompt, the rules are applied to the
  group again. If they resolve it now, the tool moves on without asking.

How each duplicate group is resolved:

```mermaid
flowchart TD
    start(["Duplicate group"]) --> ignored["Leave out ignored files"]
    ignored --> allDel{"Are all files only<br/>in delete paths?"}
    allDel -- yes --> more
    allDel -- no --> auto["Delete the files only<br/>in delete paths"] --> more{"More than one<br/>file left?"}
    more -- no --> done(["Next group"])
    more -- yes --> both{"Is any file in both a keep<br/>and a delete path?"}
    both -- yes --> rulesOnly
    both -- no --> keep{"Is exactly one file<br/>in a keep path?"}
    keep -- yes --> keepOne["Keep it, delete the rest"] --> done
    keep -- no --> names{"Are the others clearly copies?<br/>same directory, name (1), name_copy"}
    names -- yes --> keepShort["Keep the original,<br/>delete the copies"] --> done
    names -- no --> rulesOnly{"Is --rules-only given?"}
    rulesOnly -- yes --> skip["Skip the group"] --> done
    rulesOnly -- no --> ask{"Ask the user"}
    ask -- "pick a number" --> keepPick["Keep that file,<br/>delete the rest"] --> done
    ask -- "edit the keep<br/>or delete list" --> ignored
    ask -- ignore --> ign["Add the files to<br/>the ignore rules"] --> done
    ask -- quit --> stop(["Stop"])
```

### Empty directories

With `--remove-empty-dirs`, a directory is removed at the end if the deletion left no files
in it. Then its parent is checked too, and so on.

- Directories that were already empty are not touched, and a parent that has one stays.
- The directories you scan, keep from or delete from always stay, even if they are empty.
- A directory having only a `.DS_Store` file is empty too, because Finder creates that file.
  It is deleted permanently, macOS doesn't keep it in the trash.
- `--dry-run` doesn't list the directories.
- `--restore` recreates the directories of the restored files, but not their dates,
  permissions and tags.

## Restoring deleted files

Every run that deletes something has its own directory, named after the time the run
started (`deleted_YYYYMMDD_HHMMSS`). That name is the run id. A journal inside it,
`deleted_files.log`, records where each file came from and where it is now.

```bash
duplicates --list-runs                                # restorable runs, newest first
duplicates --restore latest --dry-run                 # preview the newest run
duplicates --restore latest                           # restore the newest run
duplicates --restore deleted_20261108_141500          # restore a specific run
```

```
Run                           Time                  Entries  Status
deleted_20261109_225047       2026-11-09 22:50:47         3  pending
deleted_20261108_141500       2026-11-08 14:15:00         1  partly restored
```

Restoring never overwrites an existing file:

| Situation | Result |
|---|---|
| Original path is free | The file is moved back. Missing parent directories are recreated. |
| A file with identical content is already there | The backup is dropped. |
| A different file is there | **Conflict:** both are left untouched and listed. |
| The backup is gone, e.g. the trash was emptied | The entry is skipped and reported. |
| The drive with the backup is not connected | The entry is kept, run `--restore` again after connecting the drive. |

When everything is restored, the run's directory is removed. If conflicts, errors or
unreachable backups remain, the run is listed as *partly restored*, and
running `--restore` again retries only those entries. Resolve a conflict by
moving or removing the file at the original path.

Exit codes: `0` success (always for `--dry-run`), `1` error (e.g. unknown run
id, or the directory of the runs cannot be read), `2` the restore left conflicts,
failures or unreachable backups behind.

A run whose journal cannot be read is listed as *unreadable journal* rather than
hiding the other runs. If only some lines of the journal are unreadable, the rest is
restored and the journal is kept.

Don't restore a run while another `duplicates` session is still deleting: with
`latest`, that session's run is the one picked, and its later deletions would no
longer be recorded.

Restored files are duplicates again, so the next scan will offer them for
deletion once more.

## Output files

Written to the data directory of the application (printed with `--verbose`):

- macOS: `~/Library/Application Support/duplicates`
- Linux: `~/.local/share/duplicates`
- Windows: `%LOCALAPPDATA%\duplicates`

| File | Contents |
|---|---|
| `all.txt` | Every file path that was scanned |
| `duplicates.txt` | Duplicate groups (one group per block) |
| `logs/` | A log file for each run |
| `runs/` | What `--restore` needs, don't delete it if you want to restore files |
