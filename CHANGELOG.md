# Changelog

All notable changes to cnotes. Versions follow [semantic versioning](https://semver.org).

## [Unreleased]

### Added
- Tasks: any `- [ ]` line in any note is a task, with an optional due date
  `[due:: 2026-12-01]` or `📅 2026-12-01` (Obsidian Tasks format). `a` opens
  a task list (overdue, today, upcoming, undated); `x` ticks a task off in its
  file, `Enter` opens its note. cnotes says on startup when tasks are due.
- `cnotes tasks [--all] [--json]` lists them on the command line.
- `cnotes remind` shows a desktop notification of tasks due today or overdue,
  and `make install-reminder` runs it every morning with a systemd user timer
  (`REMIND_AT=` sets the time; it catches up at login).
- Reminder times: `[remind:: 14:30]` on a task notifies you at that time on
  its due date. The reminder timer now checks every minute, so each task's
  time and the morning summary (`remind_at`, default 08:00) each fire once;
  today's missed ones arrive when the computer wakes. Times show in the task
  list and in `cnotes tasks`.
- `make install` also installs the icon, used by the notification.

### Changed
- Builds always stop on a call to an undeclared function, which in C
  silently breaks pointers (it found a real crash while times were added).
- Deleting (`D`) now asks in a box in the middle of the screen, showing the
  note's name, how many notes link to it and where it goes. The question used
  to appear only on the bottom line, where it was easy to miss, so pressing
  Enter cancelled the delete without the user noticing.
- The `cnotes` icon (`docs/icon`) and a README header.

## [0.6.1] - 2026-11-27

### Fixed
- Emoji and East Asian (CJK) characters take two columns on screen. They now
  wrap correctly in the preview instead of spilling into the note list and
  other panes, and long names are cut cleanly at the pane edge. Combining
  accents display on their letter, and control characters in a note show as
  `?` instead of reaching the terminal.
- Ignoring case now works in every script with case, not only English:
  links (`[[café]]` finds `Café.md`), search and its highlighting, tags
  (`#Été` and `#été` are one tag), the quick switcher, rename and sorting.
  It uses Unicode simple case folding, so `ß` does not match `SS` and
  Turkish dotless `ı` stays distinct; `tools/gen_casefold.py` regenerates
  the table.

## [0.6.0] - 2026-11-27

First public release.

### Terminal interface
- Note list, Markdown preview (headings, bold, italic, code, lists, quotes,
  links) and backlinks and links panes.
- Quick switcher (`o` or `Ctrl-P`) that fuzzy-finds notes by title, folder or
  alias, and creates the note when nothing matches.
- Search (`/`) for text or `#tag`: matches are counted per note, highlighted
  in the preview, and the preview jumps to the first one.
- Tag pane (`t`), new notes (`n`), notes from templates (`N`), daily notes
  (`d`), rename with link updates (`R`), delete to the vault's trash (`D`),
  and a key help screen (`?`).
- Notes are edited in your own editor; with none set, nano is used if
  installed.

### Command line
- `list`, `search`, `links`, `backlinks`, `tags`, `daily`, `new`, `rename`,
  `delete`, `check` and `config`, all with `--json` output.
- `check` reports broken links with line numbers, and orphan notes; it exits
  1 when a link is broken, for use in git hooks.

### Obsidian compatibility
- Reads the vault's `.obsidian` settings for daily notes, templates, where new
  notes go and what deleting does.
- `[[Note]]`, `[[Note|alias]]`, `[[Note#Heading]]`, `[[folder/Note]]`, the
  table form `[[Note\|alias]]`, frontmatter tags and aliases, and links to
  attachments. Links inside code are ignored, as in Obsidian.
- Daily note names and template dates use moment.js date formats.

### Docs and packaging
- Beginner's guide (`docs/GUIDE.md`), man page, `make install`.
- CI on Ubuntu and Fedora runs unit, command-line, terminal UI and guide
  walkthrough tests with AddressSanitizer and UBSan.

### Known limits
- Markdown links of the form `[text](Note.md)` are not followed or updated.
- Case-insensitive matching is ASCII only.
- Wide characters (CJK, emoji) can misalign wrapping in the preview.

[0.6.1]: https://github.com/rlaroseII/cnotes/releases/tag/v0.6.1
[0.6.0]: https://github.com/rlaroseII/cnotes/releases/tag/v0.6.0
