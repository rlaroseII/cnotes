# Working on cnotes

For anyone changing cnotes, or finding out why it did something. Read
"The shape of the program" once. The rest is a reference: look up what you
need.

## The shape of the program

cnotes is about 14,000 lines of C11 with POSIX 2008, built with `make`. It
needs a C compiler and ncurses, nothing else.

There is one rule that matters most: **only the `src/ui_*.c` files use ncurses.**
Everything else (the "core") is plain C that the command line, the terminal
UI and the tests all share, so the core can be tested without a terminal.
The builds use `-Werror=implicit-function-declaration`, so a missing
`#include` fails loudly.

| File | What it does |
|---|---|
| `main.c` | Command line: options, the `COMMANDS` table, one `cmd_*` function per command, `cnotes ssh`/`connect` setup (tmux, or a detached RDP/VNC viewer) and `cnotes sftp` |
| `ui_*.c`, `ui_app.h` | The terminal UI: one `App` struct (in `ui_app.h`) holds all its state; `draw*` functions paint it, `key_*` functions change it. The files are listed below |
| `vault.c` | Loads every `.md` file into `Vault.notes` (sorted by title), builds the name indexes, resolves `[[links]]` |
| `meta.c`, `props.c` | Frontmatter: properties, their types, tags and aliases |
| `links.c` | Finding links (`[[wikilinks]]` and Markdown `[text](Note.md)`), headings and block ids, embeds (`links_expand`), backlinks, unlinked mentions |
| `search.c` | The search language (Obsidian's operators), hit positions, the quick switcher's fuzzy score, completion |
| `ops.c` | Everything that changes files: new, daily, rename, delete, trash and restore, property rename |
| `tasks.c`, `recur.c` | Checkbox tasks, due dates, reminders, repeat rules |
| `setup.c` | First-time setup without a screen: package managers, what each feature needs and its package on each system, install commands, editing one line of the config file, Obsidian's vault list |
| `hosts.c` | `cnotes ssh`: host notes and their checks (every protocol), each program's arguments (ssh, sftp, telnet, serial, RDP, VNC), visits, code blocks for runbooks, cleaning recorded sessions, running programs |
| `config.c` | Settings: defaults, then the config file, then the vault's `.obsidian` files |
| `json.c`, `datefmt.c`, `util.c` | Small helpers: a JSON reader, moment.js date formats, strings and files |
| `tutorial.c`, `tutorial_data.c` | The tutorial's practice vault, written out, and where you are in it. `tutorial_data.c` is made by `python3 tools/tutorial_vault.py` from docs/GUIDE.md and docs/tutorial/practice/: run it after changing either (`--check` says if it is behind; CI runs that) |
| `help.c`, `help_data.c`, `ui_help.c` | Help (`?`, `cnotes help`): the cards, finding and filtering them, putting an example into a note (`help_insert`), and the window. `help_data.c` is made by `python3 tools/help_cards.py` from docs/HELP.md, which says how a card is written: run it after changing the cards (`--check` says if it is behind; tests/test_help.py runs that, and checks that every example does what its card says) |
| `attach.c`, `cli_attach.c`, `ui_attach.c` | Pictures and files in notes: the attachment folder, copying one in under a free name, its link, the clipboard's picture (wl-paste, xclip, PowerShell, pngpaste: fixed words, never a shell), a picture's kind and size from its first bytes, file names in pasted text; `cnotes attach`; `Ctrl-V`, `P`, `V`, `:attach` and the paste question. `put_target`/`put_into` (ui_attach.c) put text into the note on screen for Help as well |
| `evidence.c` | What the tools share: a SHA-256 of its own (no crypto library; it names files, it protects nothing), the evidence folder, the source address for the log (a UDP connect to TEST-NET-1, which sends nothing), the activity log (`log.md`, UTC), and the job files |
| `cli_engage.c` | `cnotes engagement` (the scaffold, the report) and `cnotes loot` (the age-encrypted store: decrypted to a 0600 temp file outside the vault and removed at once, `host:` fetched and pushed over the note's ssh session) |
| `ir.c`, `cli_ir.c` | `cnotes ir`: the pieces and their sh, the script (sent on ssh's stdin; pieces come back between markers with a random token), parsing and what is worth a look in `ir.c` (no ssh there, so unit tests and the fuzzer reach it); running it, the evidence folder, the note, and `cnotes case` in `cli_ir.c` |
| `machine.c` | A machine to run one of cnotes's own scripts on (a note, an address, here): the ssh command, the script on its standard input, its note. `ir`, `baseline`, `drift`, `harden` and `patches` use it; `machines_pick` and `machines_read` are for several; `hosts_script` in `cli_inventory.c` runs one on several at once |
| `baseline.c`, `cli_baseline.c` | `cnotes baseline` and `drift`: the pieces and their sh, facts as kind, key and value, the file they are kept in, and what changed in words, in `baseline.c` (no ssh there, so unit tests and the fuzzer reach it); which machines, `last.txt`, `--accept`, the notes in `cli_baseline.c`. A piece ends with `=ok` if it could read what it reads: without it, not known, never "gone" |
| `harden.c`, `cli_harden.c` | `cnotes harden`: the pieces and their sh, the checks (`HD_CHECKS`, one `judge_` function per subject), the fix in that system's words, and the note's part, in `harden.c` (no ssh there, so unit tests and the fuzzer reach it); `harden_accept`, the overview and the notes in `cli_harden.c`. A check that could not be made is not known, never passed. A new one: its line in the table, its judging, a unit test for passing, failing and not known |
| `patches.c`, `cli_patches.c` | `cnotes patches`: the pieces and their sh (dnf 4, dnf 5 and apt; what each says when it cannot know), updates put together by source package, the file they are kept in and the note's part, in `patches.c` (no ssh there, so unit tests and the fuzzer reach it); the notes, `HOSTS/patches/HOST.txt`, the table of all hosts and the CVE lookup in `cli_patches.c`. Nothing found is "none" only if every repository was read, what waits has an advisory, and nothing is hidden; else it is not known, with why |
| `cvss.c` | CVSS 3.0, 3.1 and 4.0: a vector read strictly and scored (4.0 with FIRST's table of MacroVectors, BSD-2, in tenths and whole numbers so that every compiler rounds alike) |
| `findings.c`, `findtools.c`, `cli_finding.c`, `cli_findreport.c` | `cnotes finding`: the note's format, reading it, what a collection changes in it and its words for a report, in `findings.c`; what each tool says as findings, each with a key of its own (`harden/firewall`, `nessus/10863`), in `findtools.c` (text in, findings out: unit tests and the fuzzer reach both); the commands, the evidence folder and the hosts' names in `cli_finding.c`; the report and its page in `cli_findreport.c`. Another program's words go through `fd_words`, so they are never a heading, task, embed or one of cnotes's marks, and through `said`, which leaves out what may hold a secret. A new check in `harden.c` needs its title and why it matters in `HARDEN[]` (a unit test looks) |
| `xml.c` | A small XML reader for other tools' files (tags, attributes, CDATA, entities; control characters dropped): nmap, Nessus, Burp |
| `imports.c` | `cnotes import` for other tools: port scanners turned into nmap XML and passed to `cmd_import_nmap`; findings and web results into a marked section per host; each file kept in `evidence/TOOL/` and logged |
| `nmapxml.c`, `cli_nmap.c` | nmap: its XML read whole by a small tag reader (`xml.c`; a run cut short is read as far as it goes), a host's ports across runs (the latest run that looked at a port wins; a probed service is never replaced by a guess from the port number; a scanned port no longer listed is gone) and what changed; `cnotes nmap` (profiles, targets from notes, folders and #tags, `-oA` into the evidence folder, `--privileged` when nmap has capabilities, `--bg` jobs re-running cnotes detached with `--job`, `--resume`), `cnotes import nmap`, `cnotes jobs`, the host note's part between cnotes's markers, worked out again from every scan the note lists |
| `nettools.c`, `cli_capture.c`, `ui_net.c` | The network checks and packet captures: each check's command line (ping, mtr/traceroute, dig/host, curl; words quoted for sh, none starting with `-`), cnotes's own TCP port check, tcpdump's words, a capture's summary from `tcpdump -nn -r` (kinds by port, conversations, the first lines); `cnotes capture` (here, or over ssh with the session's port left out; the stream to a temporary file, then into the attachment folder) and `cnotes net`; `:capture`, `:ping`, `:trace`, `:dns`, `:port`, `:http` (through the `!` runner) and `V` on a capture |
| `casefold.h` | Unicode case folding table, generated by `tools/gen_casefold.py`; don't edit it by hand |
| `unorm.h` | Unicode composition and accent-removal tables, generated by `tools/gen_unorm.py`; don't edit it by hand |

Each header starts with a comment saying what its functions promise; read
it before using them.

### The terminal UI in one page

`tui_run` loads the vault, then loops: `draw()` paints everything from
`App`, `getch()` waits for a key or mouse report, and the `key_*` function
for the current `a.mode` handles it. Nothing is drawn anywhere else, so
**to change what the screen shows, change `App`, and `draw` will catch up.**

| File | What it holds |
|---|---|
| `ui_tui.c` | `tui_run`: setup, the main loop, handing each key to its mode, cleanup |
| `ui_state.c` | What is listed, selected and previewed (`refilter`, `recompute`, `build_display`), the trash list, reloading and the live-reload check |
| `ui_draw.c` | Everything drawn: `draw` and its parts, `draw_preview`'s Markdown styling, panes, boxes, the help screen (`HELP`), the status line |
| `ui_preview.c` | Reading in the preview: wrapping and positions (`wrap_row`, `wrap_pos`, `text_at`), scrolling, the cursor bar, `:5-15`, selections and kept chunks, copying |
| `ui_keys.c` | Prompts with Tab completion, the switcher, the template picker, the task list, and `key_normal` with one small function per bigger key |
| `ui_mouse.c` | Mouse reports: where one landed (`mouse_spot`), the wheel, selecting text, clicks in panes, the right-click menu (`MODE_MENU`: each item presses a key through `key_normal`) |
| `ui_notes.c` | Actions on notes: open in the editor, create, follow links, rename, delete and undo, daily notes, tasks, the clipboard |
| `ui_setup.c` | First-time setup's screens (cnotes setup) and the software check with its install offer |
| `inventory.c` | The host inventory's core: `import` (ssh-config, CSV, Ansible INI, nmap XML), choosing hosts (`inv_select`), checking ports (`inv_probe`: non-blocking connects, all at once), when each last answered, backup profiles, cleaning a configuration, and the line diff (Myers) |
| `worklog.c` | The work log (a line at the end of a note's `## Log` section, Markdown's fence rules followed), ticket notes and their entries, durations, and snippets' blanks (`snip_blanks`, `snip_fill`) |
| `clip.c` | The clipboard for the UI and the command line: the setting, wl-copy, xclip, xsel, pbcopy; OSC 52 is the caller's last resort |
| `dbs.c` | Databases, no I/O: the client's argv for a query or a schema (psql, mysql, sqlcmd, sqlite3), its CSV/TSV/sqlcmd output parsed into rows, `db_sql_reads` (does SQL change data: words outside quotes and comments), the columns and foreign-key queries for each engine, and the table note's block between `DB_MARK_START`/`DB_MARK_END` |
| `cli_db.c` | `sql` (a read-only note refuses writes; `--write`; `--save` into the note), `import schema` (a note per table, foreign keys as links, merged between the marks), a database's `schema`/`tables` snapshots; `db_run` runs a client with no terminal, a timeout and a size cap |
| `secrets.c` | A `secret:` reference to the argv of its password manager (pass, keepassxc-cli, bw, op, secret-tool), checked so a value cannot be an option; the first line of its output; which ssh prompts are the login's password |
| `cli_secret.c` | `secret` (to the clipboard, emptied after 30 s if unchanged) and ssh's askpass: cnotes run as `SSH_ASKPASS` with `CNOTES_ASKPASS` set fetches the password once per login, and asks on `/dev/tty` for anything else |
| `cli_change.c` | `change` (a change's note; `backup` and `snapshot` run on its hosts at open and close; `## Before` lines read back at close, their paths kept inside the hosts folder; `inv_diff` into `## What changed`) and `changes` |
| `publish.c` | Markdown to HTML for `publish`, no I/O: blocks (headings with ids, lists and tasks, quotes and callouts, fences, tables, rules, paragraphs) and inline marks; every byte from the note through `pub_escape`; links asked of the caller (`PubLink`), so only pages and files the site has, or http(s) and mailto, become links |
| `cli_publish.c` | `publish`: which notes (the folder, not `publish: false`), the page paths (`Index` kept apart from the site's `index.html`), backlinks, attachments copied under `_files/`, the index, and the `.cnotes-site` list that lets a second publish remove what is gone and keeps it out of folders it did not make |
| `spell.c` | Spelling, no I/O: a note's text with what is not prose turned to spaces, line for line and column for column, each line with ispell's `^`; the checker's `&`/`#` answer read back, `.spelling` words left out |
| `cli_spell.c` | `spell`: hunspell, else aspell, run on a temporary file (no pipe can fill both ways); `--add` |
| `printout.c` | A note laid out for paper as plain text, no I/O: one pass per line; inline marks dropped without searching ahead (brackets and parentheses matched once per line with a stack, a missing `]]`, `%%` or backtick closer remembered), links' words nested at most 8 deep; tables sized by the header's columns; every byte through `add_clean`, so no control byte reaches a printer |
| `cli_print.c` | `print`: `lp`, else `lpr`, else (WSL) PowerShell's `Out-Printer` reading a temporary file named by `wslpath`, once per copy; the printer's name refused if it starts with `-` or has control bytes, `'` doubled for PowerShell; `--list`; `--browser`: the page in `$XDG_RUNTIME_DIR` (0600, no symlink followed) opened apart from cnotes |
| `cli_sheets.c` | Spreadsheets: `--xlsx` for any command with `--json` (the command run with `--json`, its output read back and laid out by `json_sheets`: a column per key, a row per object, a list of objects as a row per item, dates and the state words styled), `inventory --template`, `table`, `timesheet` (from the daily notes' `## Log`, totals as SUMIF formulas), `report`, `handoff` (the same captures, one page: down, tickets, tasks due, ending, changed in 24 h, today's log) |
| `xlsx.c` | Excel workbooks with no library: sheets of cells (inline strings, numbers, dates as serials, formulas with their values, HYPERLINK), a frozen header with a filter, column widths, drop-down lists, fixed styles; a stored zip with CRC-32. Text is never a formula |
| `cli_work.c` | `log`, `ticket`, `tickets`, `snip` |
| `mdtable.c` | Markdown tables laid out for the preview: finds them (outside code fences), sizes the columns to the width as a browser does (every column its longest word, the rest shared in proportion), wraps cells, draws the box, and keeps the map from the note's offsets to the preview's (a pair per row and per cell). The UI redoes it when the width changes (`display_refit`) |
| `netcalc.c` | The subnet calculator: an address with a prefix or netmask (IPv4 or IPv6, as 16 bytes), its network and last address, what kind it is, and splitting it |
| `cli_net.c` | `cnotes subnet`, which main.c runs before loading settings or a vault |
| `cli_inventory.c`, `cli.h` | The inventory's commands (`import`, `status`, `inventory`, `fanout`, `backup`, `backups`, `backup-diff`, `scan`, `snapshot`, `snapshots`, `snapshot-diff`, `certs`); fanout and backup run ssh for many hosts at once (`run_jobs`: fork, pipes, poll, a timeout per host). `cli.h` holds what they share with main.c (`Ctx`) |
| `ui_cmd.c` | The `:` command line: a number goes to lines (`goto_lines`); a word runs `cnotes WORD ...` (no shell): `tutorial`, `guide`, `setup` with the terminal, as the editor runs; the rest captured, their output shown in `?`'s box (`a->out`), the notes read again after the commands that change them |
| `ui_tutorial.c` | `cnotes tutorial`: the lessons (each step: what it says, what shows it done, the pane and list item it is about, the keys that belong to it), the cards at a lesson's start and end, the box under the screen (`screen_size` leaves room for it), Ctrl-T's menu; `tidy` puts each lesson at a known start, `tut_after` answers a key that is not the step's, `tut_spot_*` tell ui_draw.c what to light up. During a lesson the notes list leaves out `Guide/` (`App.hide_prefix`; `select_note` drops it for a note you go to there). A lesson may start a section (`section`), make notes it needs (`prep`) and run something while it lasts (`env`: a child that ends when the pipe from cnotes closes, so a lesson change, `tut_end` or a crash all stop it); a step with `before = 2` is also checked each idle second (`tut_idle`), for what happens in another window; a step in `ACTS` does something once when it comes up (`step_acts`: lesson 40's laptop changes a note and syncs as `CNOTES_SYNC_HOST=laptop`), again harmlessly if the lesson is resumed there |
| `ui_ssh.c` | Beside a `cnotes ssh` session: `c` captures, `!` runs a block after showing it; connecting from the UI (`C`, the Sessions view `S`) by running `cnotes connect NAME`, `F` by running `cnotes sftp`, and `n` there |

`ui_app.h` declares only what one of these files calls in another; the
rest stays `static` in its file. `ui.h` is all that `main.c` sees.

The preview is the trickiest part:

- `build_display` makes `a->disp`, the text the preview shows: a properties
  table (or the raw frontmatter), then the body with embeds expanded.
  Three marker bytes travel inside that text and are never shown:
  `\x01` (`LINKS_EMBED_MARK`) starts an embedded line, `\x02` (`PROP_ROW`)
  starts a property row, `\x03` (`PROP_NAME_END`) ends its name.
- `a->dmap` maps positions in `a->disp` back to the note's text, and
  `a->lnum` gives each preview line's line number in the file (0 for lines
  only the preview has, such as embeds). Line numbers, `:5-15` and copying
  "as written in the file" all go through these.
- Text wraps by word at the pane's width: `wrap_break` (in `ui_app.h`)
  decides, for each character, whether it starts a new row, and whether it
  is a space hidden at the end of a full row. `wrap_row` (the row a
  position is drawn on), `wrap_pos` (row and column), `text_at` (which
  character is at a row and column, for the mouse) and `draw_preview` all
  ask it, so they agree exactly. If you change how something is drawn,
  check all five.
- Below `ZOOM_BELOW` (50) columns there is no room for the panes:
  `zoomed()` is then true, as with `z`, and the note fills the window.
  Anything that asks `a->zoom` about the layout asks `zoomed(a)` instead.

### Links

`links_scan_next` gives every link in a note, both kinds, skipping code.
Don't read a `LinkSpan`'s text yourself. Ask `links_span_target` and
`links_span_anchor` what it points at (they decode `%20` and drop `.md`),
and resolve it with `vault_resolve_link`, passing the note it's in:
Markdown links are looked for relative to their note first, as in
Obsidian. `Note.links` and `Note.link_md` keep each note's distinct
targets. `ops_rename` rewrites both kinds; a Markdown address is
re-encoded with `md_encode`.

### Changing notes on disk

All writes go through `write_file_atomic` (util.c). It writes a temporary
file, flushes it to disk, renames it over the note (keeping the note's
permissions), then flushes the folder, so the rename itself survives a
power cut. A note is never half-written. Anything else that creates,
renames or removes a file calls `fsync_dir` after it for the same reason.

When several notes must change together (`ops_rename`,
`ops_rename_property`), use the two halves and a journal:

1. `write_file_stage` every new text (each is flushed to disk);
2. record the steps (`journal_commit_note`, `journal_move_note`) and
   `journal_begin`, which writes `.cnotes-journal-PID-N` in the vault and
   holds a lock on it;
3. `write_file_commit_unsynced` each and do the move, then
   `fsync_dirs_of` the paths (one flush per folder, not per note: the
   journal covers them until then), then `journal_end`.

If cnotes stops between 2 and 3, the next `vault_load` finds the journal
unlocked and finishes it (`journal_recover`): every staged text was
already complete, so going forward is always safe. Recovery only touches
notes whose folder really is inside the vault (`journal_inside`), so a
journal planted beside a symbolic link to another folder does nothing. A journal still locked
belongs to a cnotes that is running, and is left alone. On a failure while
running (not a crash), end the journal, `write_file_discard` the rest and
write the old text back to those already committed.

`tests/test_crash.sh` stops each multi-file change at every step
(`CNOTES_TEST_CRASH=N` makes the Nth `cn_crash_point` exit), opens the
vault again and checks it is either untouched or fully changed. A new
multi-file change needs `cn_crash_point` between its steps and a line in
that test.

**Before rewriting a note, read it from disk again and compare it with the
text that was loaded.** The terminal UI can stay open for hours while
Obsidian or Vim edit the same files. Writing back stale text would silently
undo those edits. `ops_rename`, `ops_link_mention`, `ops_rename_property`
and the task functions all check; new code that rewrites notes must do the
same.

### Noticing changes

With `auto_reload` on, `getch` times out every second. When it does,
`check_disk` compares `vault_fingerprint` (a sum over every file's path,
size and modification time; no file is read) with `Vault.stamp`, taken at
load. It reloads only once two checks agree, so a file still being
written, such as an SSH recording, doesn't cause a reload every second.

### Running other programs

Note text never reaches a shell command line. Programs get it as separate
arguments (`hosts_run`, `execlp` with `"$1"`), as standard input (the
clipboard), or through tmux's `send-keys -l` (runbooks, and only after the
user has seen every command in full). When a shell string can't be avoided,
quote with `hosts_shell_quote`.

### Printing to a terminal

Notes may come from anywhere (a shared or synced vault, a cloned repository),
so their titles and text may contain escape sequences. In the UI, ncurses
shows control characters as `^X`. On the command line, output to a
terminal goes through `cn_safe_text`, which turns control characters into
`?`. Pipes and `--json` get the exact bytes.

## Building and testing

    make                 # ./cnotes, optimised
    make debug           # ./cnotes with AddressSanitizer and UBSan
    make test            # unit tests (core, sanitizers on) + command-line tests
    make check           # every suite there is (tests/all.sh), about 25 minutes

`make check` is what CI runs. It finds the suites by their files' names
(`tests/test_*.py`), goes on when one fails, and says at the end which failed
and which were skipped for want of a tool. `sh tests/all.sh help patches` runs
only those. A new suite needs no line in the workflow.

`sh tools/mac_check.sh` says whether everything still compiles for macOS, on
Linux (`pip install ziglang`). CI asks that too, since GitHub often has no Mac
to run the tests on.

Each suite, from the project root, after `make debug`:

| Suite | What it checks | Needs |
|---|---|---|
| `tests/unit.c` (via `make test`) | the core, function by function | |
| `tests/test_core.sh` (via `make test`) | every command, its output and exit code | |
| `python3 tests/test_access.py` | themes, `NO_COLOR`, missing links in words, key remaps | `pip install pyte` |
| `sh tests/test_policy.sh` | /etc/cnotes/config and policy: layers, locks (part of `make test`) | |
| `sh tests/test_crash.sh` | a rename stopped at every step, then reopened: never half done (part of `make test`) | |
| `python3 tests/drive_tui.py` | the UI through a pseudo-terminal, screen read back with pyte | `pip install pyte` |
| `python3 tests/test_guide.py` | that every example in docs/GUIDE.md works as written | pyte |
| `python3 tests/test_vim.py` | the Vim plugin, typed into a real Vim | vim |
| `python3 tests/test_completion.py` | Tab completion in real bash and zsh | bash, zsh |
| `python3 tests/test_ssh.py` | `cnotes ssh` in a private tmux, with a stand-in for ssh | tmux |
| `python3 tests/test_sessions.py` | Saved sessions (`S`, `C`, `n`, `F`) and every protocol, with stand-ins for ssh, sftp, telnet, picocom and xfreerdp | tmux |
| `python3 tests/test_terminal.py` | The terminal handed to the editor or a session and back (through resizes), taken back from line mode, and left clean when cnotes is killed or crashes | tmux, stty |
| `python3 tests/test_inventory.py` | `import` from each kind of file, `status` against a port that listens, one that does not and a name that is not, `inventory --csv` back into `import`, `fanout` and `backup` with a stand-in ssh (timeouts, redaction, profiles, diffs), and the Sessions view's up and DOWN | tmux (the Sessions part) |
| `python3 tests/test_helpdesk.py` | `log`, `ticket`, `tickets`, `snip` (and `:log` in a ticket, `:ticket`, `:snip`), `scan` against a loopback listener with `--add`, `snapshot`/`snapshots`/`snapshot-diff` with a stand-in ssh, `certs` against `openssl s_server`, and `:runbook` on this computer (run, skip, stop, the record) | tmux, openssl |
| `python3 tests/test_db.py` | `sql` on SQLite (read-only refused, `--write`, `--save`, `--csv`, `--xlsx`), `import schema` and again with one's notes kept, schema snapshots and `--with`, `!` sending a ```` ```sql ```` block beside sqlite3 and the capital-Y box; a real PostgreSQL when run as root with its server programs | sqlite3, tmux (PostgreSQL optional) |
| `python3 tests/test_print.py` | `print` with stand-in `lp`, `lpstat`, `lpr`, `wslpath` and `powershell.exe` on a PATH of their own: the layout, `--lines` (and bad ranges), lp's and lpr's arguments and input, `--printer` and `--copies`, no such printer, no default, nothing installed, WSL (once per copy, a quoted name), `--list`, `--browser` written and opened, worst-case lines; `:print` in the UI, whole and selected | tmux for the UI part |
| `python3 tests/test_help.py` | Help's cards match docs/HELP.md; `cnotes help` lists, finds and prints them; every example does what its card says; the window's insert, search, copy, mouse and guide paths | pyte |
| `python3 tests/test_attach.py` | `attach` with files and `--clipboard` through stand-in `wl-paste`, `xclip`, `powershell.exe` and `wslpath`, `--print`, `--dry-run`, `--json`; where attachments go (the setting, Obsidian's, never out of the vault); in the UI `Ctrl-V`, `P`, a pasted file name and its question, `:attach` with Tab, `V` through a stand-in `chafa`, the preview's picture line | pyte |
| `python3 tests/test_newnote.py` | a note made by `n`, a folder path, or `Enter` on a link to a missing note, left with `:q!` through a stand-in editor: removed with its new folders and said; kept when written (even unchanged); notes that existed never removed | pyte |
| `python3 tests/test_engage.py` | `engagement new` and its report, the activity log, every importer (naabu, masscan, nuclei, httpx, ffuf, testssl, nessus, burp, nikto: filed by address, re-import replacing only its section), and `loot` with real age (stored, hidden, round trip, replace, rm, never logged) | age |
| `python3 tests/test_ir.py` | `ir` over a stand-in ssh that runs the real script here (evidence, SHA256SUMS, log, note, a note made for an address, `--only`, `--dry-run`, no login, cut short), planted signs found, `case` and its timeline, `:ir` in the UI | none |
| `python3 tests/test_baseline.py` | `baseline` and `drift` over a stand-in ssh (made-up answers, and the real script run here): kept, refused twice, told once, `--last`, `--accept`, `--quiet`, exit statuses, `drift_ignore`, several at once with one down, root and not, a broken tool, `:baseline` and `:drift` | none |
| `python3 tests/test_harden.py` | `harden` over a stand-in ssh (made-up machines, and the real script run here): tasks and fixes, ticked, back again, ticked by hand, `--accept`, several with one down, without root, a broken tool, Lynis, `here`, `:harden` | none |
| `python3 tests/test_patches.py` | `patches` over a stand-in ssh that runs the real script with stand-ins for dnf 4, dnf 5 and apt (their words recorded from real systems): by source with CVEs, locked, a repository down, off or without advisories, ticked, new ones, a restart, `--refresh`, several with one down, the table, `--note`, a CVE, hostile output, `here`, `:patches` | none |
| `python3 tests/test_findings.py` | `finding` and `findings` on hosts and scanner files in their tools' own formats: collected, collected again with the author's words kept, fixed, back, accepted, merged, secrets left out, the list as data, the report again and as a page, `cvss`, `:finding` on a finding's note | pyte |
| `python3 tests/test_nmap.py` | `nmap` through a stand-in `nmap` that writes real nmap XML: profiles and targets from notes, folders and #tags, `--` passed through, `--privileged` with capabilities, the connect-scan fallback, the host notes (made by address, properties, services, scripts, the scans' lines and what changed, review tasks, the note's own text kept), `import nmap` of several files, `--bg` with `jobs` (progress, log, stop), `--resume`, and `:nmap` on a host's note | pyte |
| `python3 tests/test_net.py` | `capture` through stand-in `tcpdump`, `ssh` and `sudo` (here and on a host, the ssh port left out, `--sudo`, a failed or empty capture, bad options), `net` through stand-in `ping`, `mtr`, `dig`, `curl` and a real listening socket for `port`; in the UI `:ping`, `:port` and `:capture` on a host's note and here, `V` on a capture through a stand-in `termshark` | pyte |
| `python3 tests/test_spell.py` | `spell` with hunspell and with aspell alone: line and column, suggestions, what is left out, `.spelling` and `--add`, `--json`, a bad or missing dictionary, neither installed | hunspell or aspell |
| `python3 tests/test_playground.py` | `playground`: opens on its note with the lab, the shop and the pass store ready; `:secret --check` and `:spell` there; `--reset` keeps one's notes, the note and the progress; `p` in the tutorial's menu; the notice when the program is replaced while running | tmux |
| `python3 tests/test_sync.py` | `sync` between two vaults through a bare repository: `setup` (one side empty, both with notes), both ways, a note changed on both (kept here, the other beside it, nothing half-merged), deleted on one and changed on the other, `status`, offline and sent later; `CNOTES_SYNC_HOST` in the copy's name and the commits (and a name with other characters refused); `sync = on` in the UI (at start, after an edit); the prompts' cursor (Left/Right/Home, Ctrl-W/A/K, a click); Ctrl-Z and fg giving the terminal back and taking it again | git, tmux |
| `python3 tests/test_publish.py` | `publish`: the files, a page's HTML well formed and escaped (no script, no `javascript:` link), links to pages, headings and up a folder, unpublished links as text, the image, properties without `secret`, Linked from, the index; a second publish removing what is gone; refusals | |
| `python3 tests/test_change.py` | `change` open and `--close` with a stand-in ssh whose answers change between them: Before, After, the diffs, "No change.", the log lines, `changes`; refusals (an odd id, an unknown host, the same id twice, closing twice), a host gone by the close, a Before path outside the hosts folder | |
| `python3 tests/test_handoff.py` | `handoff`: down (a name that does not resolve), open tickets, tasks due, warranties ending, configurations and snapshots changed in 24 h (not first versions, not older ones), today's log; `--days`, host selection, `--json`, `--xlsx`, `--save` | |
| `python3 tests/test_secret.py` | `secret:` references and their refusals, `--check`, the clipboard and its clearing (Xvfb), and as root with sshd: a login by askpass from pass with the password in no pane's history, a wrong one handed over, a host key left to the person, KeePassXC's master password on the session's terminal | pass, gpg (tmux, sshd, Xvfb, xclip, keepassxc-cli for the rest) |
| `python3 tests/test_sheets.py` | `--xlsx` on the listing commands (read back with openpyxl; formulas worked out by LibreOffice when it is there), `inventory --template`, `table` of a folder and of a note's tables, `timesheet`, `report`, `subnet --xlsx`, `backups`, CSV a spreadsheet cannot run, and the round trip back with `import csv --update`/`--replace` | openpyxl (LibreOffice optional) |
| `python3 tests/test_nettools.py` | `cnotes subnet` (IPv4, IPv6, netmasks, `--split`, `--json`, mistakes), `:subnet`, and `!` with no session: the box, the output into the note with secrets hidden, `Ctrl-C` stopping a command, `local_run = off` | tmux (the UI part) |
| `python3 tests/test_qol.py` | Back and forward, opening attachments and web links, `Y`, `g`/`G`, the Sessions filter, starting where it was left | tmux |
| `python3 tests/test_setup.py` | First-time setup: when it shows, not now / never, every screen, the install offer (with a stand-in dnf and sudo), the policy, a rerun keeping your settings, `setup --check` | tmux |
| `python3 tests/test_tutorial.py` | Every lesson of `cnotes tutorial` done as its box says (the admin sections with the pretend computer, a listener on 127.0.0.1:5905 and a TLS server on 47443; lesson 40's practice GitHub and laptop, a conflict, the lesson again from its start and resumed mid-lesson), the menu, leaving and coming back, `--lesson`, `--restart`, the tmux install offer, the move into tmux, `cnotes guide`, the pretend computer | tmux |
| `python3 tests/test_mouse.py` | the mouse, as tmux reports it, in both encodings | tmux |
| `make fuzz` | random notes through every parser, sanitizers on | |
| `make coverage` | which lines the tests run (summary per file) | gcov |

CI runs all of these on Ubuntu and Fedora for every push
(`.github/workflows/ci.yml`).

Test conventions:

- Each suite works in a temporary folder and never touches your notes or
  settings: `CNOTES_CONFIG` points at a test config, and `HOME` too where it
  matters.
- `CNOTES_NOW=<unix time>` pins cnotes's clock. Every suite sets it, so
  "today" can't change halfway through a run. Use it for anything with dates.
- The UI tests use `TERM=linux`, because pyte can't parse some xterm
  sequences. The tmux suites start their own tmux server (`TMUX_TMPDIR`), so
  they don't touch yours.
- Put a new UI check next to the related ones in `drive_tui.py`; its
  helpers (`send`, `typ`, `row`, `status`, `cell`) read the screen like a
  person would.

`make fuzz ROUNDS=100000` runs longer. If it finds something, it prints the
seed and leaves the notes that caused it in `fuzz-crash.md`. `make fuzz
ROUNDS=<round+1> SEED=<seed>` repeats that run exactly.

## Debugging

**Start with the log.** Run with `CNOTES_LOG=/tmp/cnotes.log` set and the
log records:

- the command or UI start: `TERM`, size, colours, the vault, whether the
  mouse is on and what the terminal said it can report;
- every mouse report (position and button bits);
- every key other than letters (letters aren't logged, since they may be a
  search);
- every program cnotes ran (tmux, the clipboard tool, the editor) and how
  it ended.

This is the first thing to ask a user for when something behaves
differently on their machine. Nothing is logged when the variable is unset.

**`cnotes dump`** prints what cnotes loaded: every note's title, path,
links (marked `(missing)` or `(attachment)` when they don't lead to a
note), backlinks, tags, aliases, each property with its line and type, and
links to headings and blocks. Use it when a
link, tag or property shows wrongly; the answer is usually in what was
parsed.

**`make debug`** builds with AddressSanitizer and UBSan. A memory mistake
then stops cnotes with a report naming the line, instead of a crash later
somewhere else. All the suites run against this build.

**A debugger on the UI:** start `./cnotes` in one terminal, then in another
run `gdb -p $(pgrep -n cnotes)`. Set a breakpoint on the `key_*` function
you're interested in and `continue`.

**When the screen looks wrong**, reproduce it in `drive_tui.py`, or in a
small script modelled on it: print `scr.display` to see exactly what was
drawn. For the mouse or anything inside tmux, copy the setup at the top of
`test_mouse.py`; `tmux capture-pane -p -e` shows colours and reverse video.

**When the mouse does nothing:** the log's "the terminal reports" line
shows whether ncurses found mouse support in the terminal's terminfo
(`infocmp -1 $TERM | grep kmous`). The "mouse:" lines show what arrived.
If presses arrive but no moves between them, the terminal reports only
clicks. cnotes treats a release away from the press as a drag for exactly
that reason.

## Checklists

**A new setting**
1. `config.h`: the field. `config.c`: its default in `settings_defaults`,
   and parsing it in the key table or the `if` chain, with an error for a
   bad value.
2. `main.c` `cmd_config`: show it.
3. Docs: the settings blocks in README.md, cnotes.1 and docs/GUIDE.md
   (section 12). `tests/test_guide.py` checks the guide's block against
   `cnotes config`.
4. A test that the setting changes behaviour.

**A new command**
1. `main.c`: `cmd_name`, its entry in `COMMANDS`, a line in `usage`.
2. cnotes.1 COMMANDS, README's command list, the guide if people will
   use it.
3. Completion: `contrib/completion/cnotes.bash` (`_cnotes_commands` and its
   arguments) and `contrib/completion/_cnotes`.
4. Tests in `tests/test_core.sh`, and `tests/test_completion.py` if it
   takes names.

**A new key in the UI**
1. The `key_*` function for the mode and focus where it applies.
2. The key list (`HELP` in ui_draw.c), and the status-line hint
   (`status_text`) if it's
   central.
3. cnotes.1 KEYS, README's key list, the guide's cheat sheet.
4. A check in `drive_tui.py`.

**Rewriting notes:** see "Changing notes on disk" above. Read the note from
disk again, compare it with the loaded text, and write with
`write_file_atomic`; several notes at once, with a journal.

## Releasing

Versions follow docs/STABILITY.md: a patch release (1.0.x) only fixes, a
minor one (1.x.0) adds, and only a major one removes or changes what is
promised there. `make test` fails if a promised `--json` field changes;
when you add fields on purpose, record them with
`python3 tools/json_shape.py ./cnotes > tests/stable/json-shape.txt`.

1. Move CHANGELOG.md's "Unreleased" notes into a `## [X.Y.Z] - date`
   section, grouped by theme.
2. Set the version everywhere it is named (`make check-version` lists any
   that disagree): `VERSION` in `src/main.c`, cnotes.1's `.TH` line (with
   the date), `packaging/rpm/cnotes.spec` (`Version`, and a `%changelog`
   entry), `packaging/debian/changelog` (a new entry on top),
   `packaging/arch/PKGBUILD` (`pkgver`) and `packaging/homebrew/cnotes.rb`
   (the `url`).
3. `python3 docs/make_screenshots.py` if the screen changed (needs pyte and
   Pillow).
4. Push and wait for CI: besides the tests it builds, installs and runs the
   RPM and the .deb.
5. Tag with your signing key and push the tag:
   `git tag -s vX.Y.Z -m "cnotes X.Y.Z" && git push origin vX.Y.Z`.
   (Once: `git config --global user.signingkey KEYID`, and add the public
   key to GitHub so the tag shows as Verified.) The Release workflow then
   checks the versions, builds the source tarball, SBOM, RPM and .deb,
   signs a build attestation for each, writes `SHA256SUMS`, and publishes
   the release with that version's changelog section as its notes.
6. After it is published: put the tarball's sha256 (in the release's
   `SHA256SUMS`) into the PKGBUILD and the Homebrew formula, and push those
   to the AUR and the tap if you keep them. `make dist` locally gives the
   same tarball, byte for byte.

7. Once COPR and the PPA are set up (below), the same tag also builds
   cnotes in COPR and uploads it to the PPA: watch the Release workflow's
   `copr` and `ppa` jobs, then COPR's build page and the PPA's package
   page (Launchpad takes 10 to 60 minutes to build). Until they are set
   up, those two jobs say so and do nothing.

### Package repositories: set up once

**Fedora, RHEL: COPR** (`sudo dnf copr enable rlarose/cnotes`, then
`sudo dnf install cnotes`; `dnf upgrade` brings new versions).

1. Sign in at https://copr.fedorainfracloud.org with a Fedora account
   (make one at https://accounts.fedoraproject.org).
2. New project: name `cnotes`; chroots: the current Fedora releases and
   rawhide (`fedora-*-x86_64` and `-aarch64`), and `epel-9` and `epel-10`
   for RHEL, Rocky and Alma. Leave the build options as they are.
3. https://copr.fedorainfracloud.org/api/ shows a small config file with
   your API token. In GitHub, Settings, Secrets and variables, Actions:
   a secret `COPR_CONFIG` holding all of it. (The token expires after 180
   days; the same page renews it: update the secret then.)
4. If the project is not `OWNER/cnotes` under the account that made the
   token, a variable `COPR_PROJECT` names it.

The workflow sends COPR the source RPM it built from the tag
(`copr-cli build`); COPR builds it for every chroot and signs the
packages with its own key. **To try COPR before a release:** on GitHub,
Actions, COPR, Run workflow. It builds the branch as it is, as release
`0.N`, which the release itself then replaces. When a target fails, both
workflows print which one and the end of its log (`tools/copr_build.py`);
COPR's own page keeps the whole of it.

**Ubuntu: a Launchpad PPA** (`sudo add-apt-repository ppa:OWNER/cnotes`,
then `sudo apt install cnotes`).

1. A Launchpad account (https://launchpad.net), with the email you will
   put in the packages.
2. A GPG key for signing the uploads, and Launchpad told about it:
   ```
   gpg --quick-generate-key "Your Name <you@example.com>" ed25519 sign 3y
   gpg --keyserver keyserver.ubuntu.com --send-keys FINGERPRINT
   ```
   On Launchpad: your profile, OpenPGP keys, paste the fingerprint; it
   mails you a message encrypted to the key, with a link to confirm
   (`gpg -d` reads it).
3. Create the PPA: your profile, Create a new PPA, name `cnotes`.
4. In GitHub, Settings, Secrets and variables, Actions:
   - secret `PPA_GPG_KEY`: `gpg --armor --export-secret-keys FINGERPRINT`
   - secret `PPA_GPG_PASSPHRASE`: its passphrase (leave it out if none)
   - variable `PPA`: `ppa:YOURLAUNCHPADNAME/cnotes`
   - variable `DEBEMAIL`: the Launchpad account's email (and `DEBFULLNAME`
     if not "Richard Joseph Larose Jr.")
   - variable `PPA_SERIES`, if you want other Ubuntu releases than
     `jammy noble questing resolute` (22.04, 24.04, 25.10, 26.04): drop a
     release when it reaches its end of life, add one when it comes out.

`tools/ppa_source.sh` builds a source package per Ubuntu release, version
`X.Y.Z+ppa1~SERIES1`; the workflow signs them and `dput` uploads them, and
Launchpad builds the .debs. To try it without uploading:
`tools/ppa_source.sh cnotes-X.Y.Z.tar.gz out noble`, then
`dpkg-source -x out/*.dsc` and `dpkg-buildpackage -b -us -uc` in the
folder it makes. To upload the same version again (a packaging fix), run
it with `PPA_REVISION=2`.

Debian users install the release's .deb, which is built on Debian's
library versions only loosely (it needs libc6 and libncursesw6); a Debian
repository of its own can come later.

## Performance

Measured on 15,000 notes (98 MB of text) and 100,000 notes (82 MB):

| What | 15,000 notes | 100,000 notes |
|---|---|---|
| loading the vault (`cnotes list`) | 0.21 s, 95 MB | 1.25 s, 266 MB |
| a search (`cnotes search "kernel audit"`) | | 2.0 s |
| moving to a note in the UI | under 3 ms | about 3 ms |
| finding that note's unlinked mentions | about 110 ms | |
| `vault_fingerprint` (live reload's check) | about 15 ms | about 120 ms |
| the UI while idle | 0.8% of a CPU | 0.5% |

Live reload checks at least 100 times as long apart as a check takes
(never more often than every 2 s), so idle cost stays near 1% at any size.
Notes are read into buffers the size of the file, and vectors start small
(most notes have few properties and links): memory is about 2 KB per
note plus the text. Sorting by title folds each title once
(`str_fold_key`), and `str_ifind` compares ASCII bytes without decoding
them; keep both when touching those paths (unit tests check they agree
with the slow way).

Loading is mostly scanning text. Both scanners (`links_scan_next` and the
tag scanner in meta.c) jump to the next interesting character with
`strcspn`; keep it that way when adding syntax. Unlinked mentions are the
expensive part of selecting a note, which is why `recompute` leaves them to
`ensure_mentions` until the keys pause. To profile:

    make CFLAGS="-std=c11 -O2 -g"
    valgrind --tool=callgrind ./cnotes -V ~/big-vault list > /dev/null
    callgrind_annotate callgrind.out.*

## Terminals to check before a release

The tests run in pyte and tmux; real terminals differ in mouse encodings,
which keys send what, colours and the clipboard. Before a release, open a
vault with wide characters (the test vault in `tests/drive_tui.py` has
them) in each terminal you can reach and check: the screen draws cleanly
(also after resizing), Home/End/PgUp/PgDn/Shift-Tab work, Esc is quick, the
mouse selects (drag, double-click), the wheel scrolls, Ctrl-C and right-click
copy and the text arrives in the clipboard, `theme = colorblind` and
`NO_COLOR=1` look right.

| Terminal | Notes |
|---|---|
| GNOME Terminal, MATE Terminal (VTE) | ignore OSC 52: copying needs xclip or wl-copy |
| Konsole | |
| xterm | `TERM=xterm-256color` |
| kitty, Alacritty, WezTerm | |
| Windows Terminal with WSL | |
| macOS Terminal, iTerm2 | clipboard through pbcopy |
| inside tmux and screen | `TERM=screen-256color`; mouse with `set -g mouse on` |
| the Linux console | `TERM=linux`: 8 colours, no mouse without gpm |
| over SSH | copying falls back to OSC 52 |

## Where bugs have hidden

The lessons of past fixes, so the next ones are quicker to find:

- **Positions in the preview.** Markers that take no space, wide
  characters, wrapping and the line-number gutter all shift columns. Most
  preview bugs were one of the four position functions disagreeing with
  `draw_preview`.
- **Terminals differ.** Mouse encodings, which keys send what, and whether
  OSC 52 copying works vary by terminal. Test with `TERM` set to
  `xterm-256color` and to `screen-256color`, and read the log.
- **Fixed-size buffers.** Paths are built in fixed arrays (`char rel[512]`).
  Check `snprintf`'s result where a cut-off path would mean writing the
  wrong file, as `ops_rename` and `ops_new_note_rel` do.
- **Other shells.** Fedora's `sh` is bash and Ubuntu's is dash. They differ
  in small ways (bash prints `exit` when an interactive shell logs out).
  Don't assume either in tests.
