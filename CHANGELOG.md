# Changelog

All notable changes to cnotes. Versions follow [semantic versioning](https://semver.org).

## [Unreleased]

### Added
- **Getting deleted notes back.** `u` undoes the last delete. `T` opens the
  trash: deleted notes, newest first, with the selected one in the preview;
  Enter puts it back where it was (a box shows the path, which can be changed,
  with Tab completing folders), and `D` deletes it for good after asking.
  Restoring a note makes the links to it work again.
- **Reading and copying in the preview.** `→` (or `l`) moves into the note's
  text, which scrolls with the arrow keys, PgUp/PgDn or Space, and Home/End;
  `←` or Esc goes back. `y` copies the whole note, as in its file; `v` selects
  lines for `y` to copy. `z` makes the note fill the window, without panes or
  borders, so the mouse can select text cleanly. Copying uses the new
  `clipboard` setting, else wl-copy, xclip or xsel, else the terminal (OSC 52).
- **Line numbers and picking lines.** `#` numbers the preview's lines (the
  file's numbering, as in Vim) and turns them off again; `line_numbers = on`
  (or Obsidian's *Show line number*) starts with them on. Vim follows: cnotes
  passes the choice as `CNOTES_LINE_NUMBERS` and the plugin sets `number` to
  match. In the preview a bar marks the current line, `v` selects from it,
  `:20` jumps to line 20 and `:5-15` selects lines 5 to 15; `y` copies
  selected lines as written in the file.
- **Copying several chunks at once.** In the preview `+` keeps the selection
  (or the current line) as a chunk, in its own colour, and `y` copies all
  kept chunks top to bottom with a blank line between them. `+` on a kept
  chunk drops it, Esc drops them all; `:5-15 20-25 40` keeps several at once.
- **Notes while you SSH.** `cnotes ssh HOST [ssh args]` opens the session in
  tmux with cnotes beside it, on the host's note (`hosts/HOST`, made on the
  first visit with `host` and `last_connected` properties); every visit adds a
  dated heading. `cnotes ssh` alone lists the hosts in `~/.ssh/config` and the
  ones with notes, and Tab completes them in bash and zsh. Beside the session,
  `c` adds its screen to the host's note as a code block, and `!` runs the code
  block under the bar (or the selected lines) in the session, after showing
  the commands and the host. `--record` (or `ssh_record = on`) keeps the whole
  session as plain text in a note under `hosts/logs`, linked from the visit.
  The session is on the right of the notes (`ssh_side = left` swaps them),
  and if ssh can't connect its side stays open with the error until Enter.
  New settings: `ssh_folder`, `ssh_command`, `ssh_record`, `ssh_side`.
- **The mouse.** Drag over the note's text to select exactly those characters;
  they are copied when you let go, and the bottom line shows what. A
  double-click copies a word (a path or an address counts as one). Click a
  note to show it, double-click to open it; the wheel scrolls the pane under
  the pointer. Shift+drag still gives the terminal's own selection, and
  `mouse = off` leaves the mouse to the terminal. Drags work in terminals that report
  only where the button went down and came up, too. `Ctrl-C` or a
  right-click copies the selection again (`Ctrl-C` with nothing selected
  still quits), and when only the terminal could be asked to copy, the
  message names the tool to install: wl-clipboard on Wayland, xclip on X11.
- `cnotes trash [--json]` lists deleted notes; `cnotes restore NOTE [AS]
  [--dry-run]` puts one back. Both are in the shell completion.

### Changed
- The key list (`?`) shows as much as fits, and Space shows the rest, instead
  of cutting off the bottom in a short window.
- `Tab` now also stops at the note's text: notes, text, backlinks, links.
- After a delete, the message says how to undo it rather than where the file
  went.

## [0.8.0] - 2026-11-29

### Added

**Links**
- **Heading and block links.** Following `[[Note#Heading]]` or `[[Note#^id]]`
  opens the note at that heading or line; `[[#Heading]]` jumps within the
  note. The Links pane lists each heading as its own entry.
- **Embeds.** A line that is just `![[Note]]`, `![[Note#Heading]]` or
  `![[Note#^id]]` shows that text in the preview, nested up to three deep.
- **Unlinked mentions.** Under the backlinks, the Backlinks pane lists places
  that name the note in plain text without linking to it (its title or an
  alias, as a whole word, ignoring case; not in code, links or tags). Enter
  shows the mention in its note, highlighted; `L` turns it into a link,
  keeping the words (`[[plan]]`, or `[[Plan|Big Plan]]` for an alias).
- `cnotes check` reports links to headings and blocks that don't exist.

**Search**
- **Search operators**, as in Obsidian, in the `/` prompt and `cnotes search`:
  `"exact phrase"`, `-word`, `OR`, parentheses, `tag:`, `file:`, `path:`,
  `content:`, `line:(…)`, `task:`, `task-todo:` and `task-done:`. Every word
  of the query is highlighted.
- **Property search**: `[type]`, `[type:place]`, `[status:Draft OR
  Published]` (values take any query), `[due:null]` for an empty property.

**Properties**
- Every frontmatter property is read with Obsidian's types: text, number,
  checkbox, date, date & time, list (both YAML styles) and empty; quoted
  values are text; nested maps are kept as written; JSON frontmatter works.
  Types set in Obsidian (`.obsidian/types.json`) win.
- Quoted `"[[links]]"` in properties count as links, and date properties link
  to that day's daily note.
- The preview opens with a table of the note's properties (☑/☐ for
  checkboxes, lists with commas, — when empty). The new
  `properties = visible | hidden | source` setting, or Obsidian's "Properties
  in document", changes that.
- `p` lists all properties with counts and types; Enter shows the notes with
  one, `R` renames it in every note.
- `cnotes check` flags `tag:`, `alias:` and `cssclass:`, which Obsidian 1.9
  stopped reading.

**Tasks**
- **Things that repeat.** `[repeat:: every day]`, or `🔁 every day` as
  Obsidian's Tasks plugin writes it.
  - A **repeating task** has a due date: ticking it off marks it done with
    `✅ date` and adds the next occurrence above it, as Obsidian does. Missed
    dates are skipped; `when done` counts from the day it is finished.
  - A **routine** has no due date, like
    `- [ ] Gym [remind:: 17:30] [repeat:: mon, wed, fri]`: a desktop reminder
    at that time on each matching day, never ticked off.
  - Schedules: days, weekdays, weekends, named weekdays, every N weeks,
    monthly on a day (or the last day), yearly.

**Completion**
- **Vim.** `make install-vim` (no sudo) installs a Vim plugin: typing `[[`
  lists notes (and aliases, written `[[Title|Alias]]`), `[[Note#` its
  headings, `[[Note#^` its block ids, `[[#` the current note's headings, and
  `#` after a space your tags. Between the `---` lines it offers property
  names and, after `name: ` or `- `, the values in use (true/false for
  checkboxes, today for dates). Active in notes cnotes opens and in Markdown
  files inside a vault; `:help cnotes`.
- **Shell.** Tab completion in bash and zsh for commands, options, note names
  (with or without their folder, ignoring case), templates, tags, properties
  and search operators. `make install` installs it.
- **TUI.** Tab in the search and new-note boxes completes tags, operators,
  `[property:` names and values, `path:` folders, `file:` names and folders
  for a new note; further Tabs go through the choices.

**Command line**
- `cnotes mentions NOTE` lists unlinked mentions.
- `cnotes headings NOTE` lists a note's headings and block ids.
- `cnotes properties [NOTE]` lists every property with its type, count and
  values in use, or one note's values.
- `cnotes rename-property OLD NEW [--dry-run]` renames a property in every
  note, and its type in `.obsidian/types.json`.
- `cnotes done NOTE LINE` completes a task, repeating ones included.
- All of them take `--json`. cnotes sets `CNOTES_VAULT` for the editor it
  starts, so editor plugins know the vault.

**Documentation**
- The beginner's guide covers every new feature with tested examples, its
  script examples include the new commands, troubleshooting covers Vim and
  shell completion, search and properties, and the screenshots show the
  current program.

### Changed
- Searching for several words now finds notes containing all of them in any
  order, as Obsidian does, instead of only that exact phrase; put the words in
  quotes for the old behaviour.
- `tag:` and `alias:` no longer add tags and aliases, matching Obsidian 1.9;
  use `tags:` and `aliases:` (`cnotes check` lists any left).
- New note (`n`, `N`) and rename (`R`) ask in a box in the middle of the
  screen, like delete, instead of on the bottom line. Rename says how many
  notes link to the note before you confirm.

## [0.7.0] - 2026-11-28

### Added
- **Tasks.** Any `- [ ]` line in any note is a task. Give it a due date with
  `[due:: 2026-12-01]` or `📅 2026-12-01` (the Obsidian Tasks format, so
  tasks work in both programs), and a reminder time on that day with
  `[remind:: 14:30]`.
- **Task list.** `a` lists open tasks: overdue, today's, upcoming and
  undated, with their times. `x` ticks a task off in its file, `Enter` opens
  its note. cnotes says on startup when tasks are due.
- `cnotes tasks [--all] [--json]` lists tasks on the command line.
- **Desktop reminders.** `make install-reminder VAULT=~/notes` (no sudo)
  sets up notifications at each task's reminder time and a morning summary of
  tasks due today or overdue (`remind_at` in the settings, default 08:00).
  Each reminder fires once, and reminders missed while the computer was off
  or asleep arrive when it wakes. Uses a systemd user timer and `notify-send`.
- `cnotes remind` shows today's summary on demand.
- An icon (`docs/icon`), shown at the top of the README, used for
  notifications and installed by `make install`.

### Changed
- Deleting (`D`) now asks in a box in the middle of the screen, showing the
  note's name, how many notes link to it and where it goes. The question used
  to appear only on the bottom line, where it was easy to miss.
- Builds always stop on a call to an undeclared function, which in C can
  silently break pointers.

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

[0.8.0]: https://github.com/rlaroseII/cnotes/releases/tag/v0.8.0
[0.7.0]: https://github.com/rlaroseII/cnotes/releases/tag/v0.7.0
[0.6.1]: https://github.com/rlaroseII/cnotes/releases/tag/v0.6.1
[0.6.0]: https://github.com/rlaroseII/cnotes/releases/tag/v0.6.0
