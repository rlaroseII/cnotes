<p align="center"><img src="docs/icon/cnotes.svg" alt="cnotes icon: [[ ]] around a terminal cursor" width="128"></p>

# cnotes — a terminal note browser for Markdown vaults

[![CI](https://github.com/rlaroseII/cnotes/actions/workflows/ci.yml/badge.svg)](https://github.com/rlaroseII/cnotes/actions/workflows/ci.yml)

Works on an existing Obsidian vault as is: plain `.md` files, `[[wikilinks]]`
and Markdown links `[text](Note.md)`,
backlinks, tags, frontmatter, daily notes and templates, reading the vault's
own `.obsidian` settings. Editing is handed to your editor. Pure C, ncurses,
no other dependencies.

![cnotes showing a note with its tags, Markdown preview, backlinks and links](docs/screenshots/main.png)

<table><tr>
<td><img src="docs/screenshots/search.png" alt="Search: matching notes with hit counts, the match highlighted in the preview"></td>
<td><img src="docs/screenshots/switcher.png" alt="Quick switcher: fuzzy-finding notes by title or folder"></td>
</tr><tr>
<td align="center">Search highlights matches and counts them per note</td>
<td align="center">Quick switcher (<code>o</code> or <code>Ctrl-P</code>) fuzzy-finds any note</td>
</tr></table>

**What it does with your notes:**
- Links both ways: `[[wikilinks]]` (relative ones too), Markdown links,
  aliases, headings and block ids; backlinks and unlinked mentions beside
  every note; `R` renames a note and `cnotes move` moves it, rewriting every
  link to it.
- The quick switcher (`o`) fuzzy-finds any note, ignoring case and accents.
- Search with Obsidian's query language: phrases, `-word`, `OR`, `#tag`,
  `path:`, `task:`, `[property:value]` and more.
- Tags, properties, daily notes and templates, read from the vault's own
  `.obsidian` settings.
- Tasks in the Obsidian Tasks format, with due dates, repeats and desktop
  reminders.
- Deleting goes to the vault's `.trash`, and `u` undoes it.
- `cnotes check` finds broken links and orphans, and commands take `--json`
  for scripts and editor plugins.

**Also an IT toolkit:** host notes that double as saved SSH, serial, RDP and
VNC sessions, an inventory, configuration backups, network tools, database
clients, help desk logging, change records and course packs. See
[The IT toolkit](#the-it-toolkit).

**New to cnotes?** The [beginner's guide](docs/GUIDE.md) goes from install to a
set of linked notes in about fifteen minutes.

## Getting started

Run `cnotes`. The first time, it sets itself up in a minute: where your notes
live, your editor, and the features you want, checking the programs they need
and offering to install the missing ones (`cnotes setup` runs it again, and
`cnotes setup --check` just checks). Its last screen offers the tutorial:
short lessons, done for real in a vault of practice notes, that
pick up where you left off (`cnotes tutorial`; Ctrl-T lists the lessons).
The practice vault holds the guide too, a note per chapter: `cnotes guide`.
Screenshots go straight into a note: `Ctrl-V` pastes the clipboard's picture,
and `V` shows it in the terminal.
Inside cnotes, `?` opens Help: a topic for each feature, with examples
you can put straight into a note (`Enter`) or copy (`y`); `cnotes help
tasks` prints one from a shell.

## Install

**From a package repository:** a Fedora COPR and an Ubuntu PPA are
planned but not live yet (see [ROADMAP.md](ROADMAP.md)). Until then, use
a release file or build from source.

**From a release file.** Each [release](https://github.com/rlaroseII/cnotes/releases)
has an RPM (Fedora, RHEL and similar) and a .deb (Debian, Ubuntu), with
`SHA256SUMS`, an SBOM (`.spdx.json`) and a signed build attestation:

    sudo dnf install ./cnotes-1.3.0-1.*.rpm        # Fedora / RHEL
    sudo apt install ./cnotes_1.3.0_amd64.deb      # Debian / Ubuntu
    sha256sum -c SHA256SUMS --ignore-missing       # it is what was published
    gh attestation verify cnotes_1.3.0_amd64.deb --repo rlaroseII/cnotes
                                                   # and GitHub built it from the tag

Recipes for Arch (`packaging/arch/PKGBUILD`) and Homebrew
(`packaging/homebrew/cnotes.rb`) are in the source.

**From source:**

    # dependencies
    sudo dnf install gcc make ncurses-devel        # Fedora / RHEL
    sudo apt install gcc make libncurses-dev       # Debian / Ubuntu
    # optional, for some features: xclip or wl-clipboard (copying),
    # tmux (cnotes ssh), notify-send (reminders), picocom (serial consoles),
    # xfreerdp or remmina (RDP), a VNC viewer

    git clone https://github.com/rlaroseII/cnotes.git
    cd cnotes
    make
    sudo make install            # /usr/local/bin/cnotes and its man page
    cnotes ~/notes               # open a vault (any folder of .md files)

`make install PREFIX=~/.local` installs without root; `make uninstall` removes
it. `man cnotes` has the full reference.

**What you can rely on:** commands, options, exit codes, settings and the
`--json` output stay compatible within a major version;
[docs/STABILITY.md](docs/STABILITY.md) lists exactly what is promised.

## Develop
    make debug                   # AddressSanitizer + UBSan build
    make test                    # unit tests + command-line tests
    make check                   # every suite, below too; one that fails does not stop the rest
    python3 tests/drive_tui.py   # terminal UI tests through a pty (pip install pyte)
    python3 tests/test_guide.py  # walks through docs/GUIDE.md and checks every step
    python3 tests/test_vim.py    # types into a real Vim with the plugin (needs vim)
    python3 tests/test_completion.py  # presses Tab in real bash and zsh
    python3 tests/test_ssh.py         # cnotes ssh in a private tmux, with a stand-in ssh
    python3 tests/test_mouse.py       # clicks, drags and the wheel, as tmux reports them
    make fuzz                         # random notes through every parser, sanitizers on
    make coverage                     # which lines the tests run (needs gcov)
CI runs `make check` on Ubuntu and Fedora for every push. How the code fits
together, how to debug it (`CNOTES_LOG=/tmp/cnotes.log` logs what cnotes
does) and checklists for adding things: [docs/HACKING.md](docs/HACKING.md).
`python3 docs/make_screenshots.py` regenerates the screenshots from the real
program (needs pyte and Pillow).

## Terminal UI keys (press ? inside the app for this list)
    j/k, arrows   move in the focused pane     Tab / Shift-Tab  switch pane
    o, Ctrl-P     quick switcher (fuzzy)       PgUp / PgDn      scroll preview
    Enter         notes: edit  backlinks: jump  links: follow (creates it if missing);
                  attachments and web links open in their own program
    Backspace / [ back to the note you jumped from; ] forward again
    g / G         top / end of the focused list    Y   copy [[link]] to the note (Y again: path)
    /             search (words, "phrase", -word, #tag, path:, task-todo: ...); matches highlighted
    t             tag pane (Enter filters)     Esc              clear search / close tags
    e             edit                         n / N            new note / from template
    d             today's daily note           R                rename + update links
    D             delete (to .trash; asks)     a                tasks; x ticks one off
    u             undo deletes, newest first   T                trash: Enter put back, D for good
    L             backlinks pane: link the selected unlinked mention
    c / !         beside cnotes ssh: capture the session's screen / run the code block
    S / C / F     sessions / connect to the host under the bar / sftp
    $             a shell beside cnotes, in the vault's folder
    mouse         drag in the text copies exactly that; double-click: a word or open
                  a note; wheel scrolls; Shift+drag is the terminal's own selection
    Ctrl-C        copy what is selected (right-click too); nothing selected: quit
    :20, :5-15    jump to a line; select lines (then y)     #   line numbers (and Vim's)
    +             keep a chunk; y copies all kept chunks    :5-15 20-25 40  keep several
    p             all properties (counts, types); Enter: notes with it, R: rename it
    → / ←         into the note's text and back: ↑↓ PgUp PgDn Home End move,
                  y copy the note (or the lines picked with v), z full screen
    r             reload                       q                quit
In the quick switcher, Enter opens the top match, or creates the note if
nothing matches. In prompts, Ctrl-U clears the line; in the search and
new-note boxes, Tab completes tags, operators, folders and file names, and
in the new-note box the notes that exist.

## Command line
    cnotes [--vault DIR] COMMAND [args] [--json]
      list                       every note (path inside the vault)
      search QUERY               matches as note:line:text (query language below)
      links NOTE                 outgoing links: note, (missing) or (attachment)
      backlinks NOTE             notes linking to NOTE
      mentions NOTE              unlinked mentions: NOTE named in plain text, as note:line:text
      headings NOTE              its headings and ^block ids (for editor plugins)
      tags                       tag<TAB>count
      properties [NOTE]          property<TAB>type<TAB>count; with NOTE, its values
      rename-property OLD NEW    rename a property in every note [--dry-run]
      daily                      create today's daily note if needed, print path
      new NAME [--template T]    create (or find) a note, print path
      rename OLD NEW [--dry-run] rename and rewrite links
      move NOTE FOLDER [--dry-run]   move into another folder and rewrite links
      delete NOTE [--dry-run]    move to the vault's .trash (delete_mode = permanent: remove)
      trash                      deleted notes, newest first: when, path, place in .trash
      restore NOTE [AS]          put a deleted note back where it was, or at AS [--dry-run]
      check                      broken links and orphans; exit 1 if any broken
      tasks [--all]              open tasks by due date (--all adds done ones)
      remind                     desktop notification of tasks due today or overdue
      remind --scheduled         the reminder timer's per-minute check
      spell NOTE                 words hunspell or aspell does not know (--add WORD)
      print NOTE                 the note on paper: lp, lpr, or Windows under WSL (--browser)
      playground [--reset]       the practice vault, every lab ready, no lessons
      publish FOLDER [--to DIR]  a folder of notes as a website, for people without cnotes
      table FOLDER|NOTE          notes as rows and properties as columns; a note's tables
      config                     settings in effect and where they came from
Tab completion for bash and zsh (commands, options, note names, tags) is
installed by `make install`; the scripts are in `contrib/completion/`.
NOTE can be a title, a path inside the vault, or an alias. `--json` output is
always valid UTF-8 JSON. Handy combinations:

    $EDITOR "$(cnotes daily)"
    cnotes search TODO | fzf
    cnotes check || echo "fix your links"        # e.g. in a git pre-commit hook

The vault is `--vault`, else `$CNOTES_VAULT`, else `vault =` in the config file,
else the current directory. `cnotes DIR` opens the UI on DIR, so a vault folder
named like a command (say `list`) needs `--vault list`.

## Tasks and reminders
Any `- [ ]` line in any note is a task; `- [x]` is done. Give it a due date
with `[due:: 2026-12-01]` or `📅 2026-12-01` (the Obsidian Tasks plugin's
format, so tasks work in both programs), and a reminder time on that day with
`[remind:: 14:30]` (Obsidian ignores it). Press `a` for the task list, `x` to
tick one off; `cnotes tasks` prints the list.

Things that repeat: `[repeat:: every day]` (or Obsidian's `🔁 every day`).
With a due date it is a repeating task: ticking it off marks it done and adds
the next one above it. Without one it is a routine, like
`- [ ] Gym [remind:: 17:30] [repeat:: mon, wed, fri]`, which reminds you on
those days and is never ticked off. Schedules: `every 3 days`, `weekdays`,
`mon, wed, fri`, `every 2 weeks`, `every month on the 1st`, `yearly`, and
`when done` to count from the day you finish. `cnotes done NOTE LINE` ticks
one off from the command line.

Desktop notifications (Linux desktop, needs `notify-send`): run once,
**without** sudo,

    make install-reminder VAULT=~/notes

for a notification at each task's reminder time, and a morning summary of
tasks due today or overdue at `remind_at` (settings file; default 08:00). A
systemd user timer runs `cnotes remind --scheduled` every minute; each
reminder fires once, and today's missed ones arrive when the computer wakes.
`make uninstall-reminder` removes it.

## Obsidian compatibility
Read from the vault's `.obsidian` folder when present:
- `daily-notes.json`: folder, date format (moment.js syntax, e.g.
  `YYYY/MM-MMMM/YYYY-MM-DD dddd`), template
- `templates.json`: template folder, `{{date}}` and `{{time}}` formats
- `app.json`: where new notes go (vault root, a fixed folder, or the folder of
  the current note), and what deleting does (Obsidian's "Deleted files": the
  vault's `.trash`, or permanently)

Names, links, tags and search ignore case in every script, not just English:
`[[café]]` finds `Café.md`, `#Été` and `#été` are one tag, and a search for
`ПРИВЕТ` finds `привет`. Emoji and East Asian text display at their real width.

**Vim users:** `make install-vim` (no sudo) adds completion while you write:
`[[` lists your notes, `[[Note#` its headings, `[[Note#^` its block ids,
`#` your tags, and in the frontmatter property names and their values. See
`:help cnotes`.

Search works like Obsidian's: `budget review` finds notes with both words,
`"budget review"` the phrase, `-draft` excludes, `OR` and parentheses combine,
and `#tag`, `tag:`, `file:`, `path:`, `content:`, `line:(…)`, `task:`,
`task-todo:`, `task-done:`, `[property]`, `[property:value]` and
`[property:null]` narrow it down, in the TUI (`/`) and with `cnotes search`.

Properties (frontmatter) are read as Obsidian reads them: text, number,
checkbox, date, date & time and list values, empty ones, quoted `"[[links]]"`
(which count as links), JSON frontmatter, and the types you set in Obsidian
(`.obsidian/types.json`). Date properties link to that day's daily note.
The preview shows them as a table (or as written, or not at all: the
`properties` setting, or Obsidian's own). `p` lists every property with its
count and type, and `R` there renames one in every note. `cnotes properties`
lists them; `cnotes check` flags the old `tag:`, `alias:` and `cssclass:`
names, which Obsidian no longer reads.

Heading and block links work as in Obsidian: `[[Note#Heading]]` and
`[[Note#^id]]` open the note at that spot, `[[#Heading]]` jumps within the
note, and an embed on its own line, `![[Note]]` or `![[Note#Heading]]`, shows
the embedded text in the preview (nested up to three deep). `cnotes check`
reports links to headings and blocks that don't exist. Below the backlinks the pane lists unlinked mentions (the
note's title or an alias in plain text elsewhere); `L` turns one into a link.

Templates support `{{title}}`, `{{date}}`, `{{time}}`, `{{date:FORMAT}}` and
`{{time:FORMAT}}`. Links to attachments (`![[image.png]]`, PDFs, canvases) are
recognised and never turned into notes. `[[links]]` inside code blocks and
`inline code` are ignored, as in Obsidian. Hidden folders (`.obsidian`, `.git`,
`.trash`) are skipped.

Defaults match Obsidian: daily notes in the vault root, named `YYYY-MM-DD`.

## Config file
`~/.config/cnotes/config` (or `$XDG_CONFIG_HOME/cnotes/config`, or the file
named by `$CNOTES_CONFIG`). `key = value`, `#` comments:

    vault             = ~/notes
    editor            = nvim            # else $VISUAL, $EDITOR, nano, vi
    daily_folder      = journal
    daily_format      = YYYY-MM-DD
    daily_template    = templates/daily
    template_folder   = templates
    date_format       = YYYY-MM-DD
    time_format       = HH:mm
    new_note_template = default         # applied to every new note
    new_note_location = folder          # root, folder or current
    new_note_folder   = inbox
    delete_mode       = trash           # or permanent
    clipboard         = wl-copy         # what y copies with (default: wl-copy, xclip, xsel, OSC 52)
    opener            = xdg-open        # opens attachments and web links (default: xdg-open; open on macOS)
    line_numbers      = on              # preview and Vim (default: off; # toggles)
    ssh_folder        = hosts           # cnotes ssh: a note per host here
    ssh_command       = ssh             # what cnotes ssh runs
    ssh_record        = off             # record sessions (or --record each time)
    ssh_side          = right           # the session right of the notes, or left
    theme             = default         # or colorblind, mono (no colour; also NO_COLOR=1)
    key               = ^n down         # remap a key (may repeat)
    ssh_runbooks      = on              # off: ! never sends a note's commands
    ssh_capture       = on              # off: c never saves the screen
    ssh_redact_builtin = on             # hide passwords, keys, tokens in what is saved
    ssh_redact        = (id=)[0-9]+     # more to hide (may repeat)
    protocols         = ssh, serial     # the kinds of session allowed here
    mouse             = on              # off: the terminal keeps the mouse
    link_style        = wiki            # L writes [[Note]]; markdown: [Note](Note.md)
    auto_reload       = on              # reload when files change on disk
    exclude           = Archive/        # excluded files (Obsidian's too); one per line
    remind_at         = 08:00           # morning task summary

Order: built-in defaults, then this file, then the vault's `.obsidian`
settings, key by key. A vault you configured in Obsidian keeps its settings;
the file covers vaults without them. `cnotes config` shows the result. Unknown
keys are an error, so typos are caught.

## The IT toolkit

Most of it works on host notes: a note per server, switch, console or
database, kept in `ssh_folder` (default `hosts`). None of it is needed for
notes alone.

**Notes while you SSH:** `cnotes ssh web01` opens the session in tmux with the
host's note beside it, a dated entry per visit; `c` keeps the server's screen
in the note, `!` runs a command block from a runbook note in the session
(after showing it), and `--record` keeps the whole session as plain text.
Every host note is also a saved session, MobaXterm style: `S` lists them
(last used first), and `Enter`, `C` or a right-click connects, with the
user, port, key and jump host the note remembers. A note's `protocol` makes
it a serial console, a telnet console server, or an RDP or VNC desktop in a
window of its own, and `F` opens sftp in a pane under the session.
See [the guide](docs/GUIDE.md#15-notes-while-you-ssh).

**Your inventory:** `cnotes import` makes host notes from `~/.ssh/config`,
a CSV asset list, an Ansible inventory or an nmap scan; `S` shows which
hosts are up or down, with their model and site; `cnotes fanout lab --
uptime` runs a command on many hosts at once, each one's output into its
note; and `cnotes backup` keeps each switch's, router's and firewall's
configuration beside its note whenever it changes, for `cnotes backup-diff`.
See [the guide](docs/GUIDE.md#your-inventory-hosts-in-bulk).

**For the help desk:** `cnotes log "called Ann"` adds a timestamped line
to today's note, and with `--ticket 4521 --spent 20m` to the ticket's note
too; `cnotes ticket 4521 --copy` puts its summary (timeline, time spent)
on the clipboard for the ticketing system. Snippets are canned replies
with blanks: `cnotes snip password reset user=jdoe --copy`.

**Network tools:** with no session open, `!` on a code block in a note runs
it on your own computer (`ping`, `dig`, `traceroute`, `nmap`...), and the
output lands in the note. `cnotes subnet 10.20.0.0/22` gives the netmask,
wildcard, broadcast and host range, for IPv4 and IPv6, and `--split 24`
cuts a network into smaller ones. `cnotes scan 10.20.0.0/24 --add` finds
what answers and makes host notes; `cnotes snapshot` keeps any command's
output (disk, routes, ...) when it changes; `cnotes certs` warns before
TLS certificates end; `:runbook` steps through a note's commands and
records the run. `:ping`, `:trace`, `:dns`, `:port` and `:http` run a quick
check (with ping, mtr, dig and curl) and keep the answer in the note on
screen, and `:capture` records packets with tcpdump, here or on a host over
ssh: the `.pcap` goes into the vault, linked with what it holds, and `V`
opens it in termshark. Help's "Packet capture" topic has a filter for each
usual problem. `:nmap top 10.0.0.0/24` runs nmap with its output kept
whole and files every host that answered into its note: the services with
their versions, the NSE results, the OS guess, and what changed since the
last scan (`--bg` for long ones, `cnotes jobs` to watch them). See [the
guide](docs/GUIDE.md#packet-captures) and
[Scanning with nmap](docs/GUIDE.md#scanning-with-nmap).
`cnotes engagement new NAME` makes a vault for one job with a UTC activity
log (each evidence file named by its SHA-256), `cnotes loot` keeps
credentials and hashes encrypted with age (never in the vault), and `cnotes
import` files masscan, naabu, nuclei, httpx, ffuf, testssl, Nessus, Burp and
nikto output into the host notes. See [Engagements](docs/GUIDE.md#engagements-the-activity-log-and-loot).
`cnotes ir HOST` collects evidence from a machine that may be compromised,
over ssh and reading only, and puts what is worth a look in its note;
`cnotes case new NAME` keeps an incident and its timeline. See
[Incidents](docs/GUIDE.md#incidents-evidence-cases-and-timelines).
`cnotes baseline HOST` keeps a machine's state while it is good, and `cnotes
drift` says what changed since, telling updates from tampering. See
[Baselines and drift](docs/GUIDE.md#baselines-and-drift-what-changed-on-a-machine).
`cnotes harden HOST` checks how a machine is set up, and keeps what to fix, and
how, as tasks in its note. See
[Hardening](docs/GUIDE.md#hardening-is-a-machine-set-up-as-it-should-be).
`cnotes patches` says which security updates each host waits for, with severity
and CVEs, and shows all hosts in one table. See
[Security updates](docs/GUIDE.md#security-updates-what-waits-and-where).
`cnotes finding collect` makes a note of each thing these tools and your
scanners' files say is wrong, with severity, hosts and fix, and `cnotes finding
report` one report of them, as a note, a page or a Word file. See
[Findings](docs/GUIDE.md#findings-and-the-report).

**Spreadsheets and reports:** `--xlsx FILE` writes any list as an Excel
workbook, built in with no library (a frozen header with filters, dates as
dates, what needs you in red or amber): `cnotes inventory --xlsx
hosts.xlsx`. `cnotes inventory --template` is a blank sheet to fill in,
and `cnotes import csv --replace` brings an edited one back. `cnotes
report --xlsx` puts hosts, warranties, status, certificates, backups,
tickets and the week's hours in one workbook; `cnotes timesheet` adds up
the work log; `cnotes table` turns a folder of notes, or a note's tables,
into a sheet. See [the guide](docs/GUIDE.md#spreadsheets-and-reports).

**Databases:** a database is a host note too (`protocol: postgres`, mysql,
mssql, mongo, redis or sqlite), and `C` opens its client beside the note,
where `!` sends its ```` ```sql ```` blocks. Notes are read-only unless they
say otherwise, down to the client's own session. `cnotes sql db01 --
"select ..."` runs a query (`--save` keeps the rows in the note), `cnotes
import schema db01` makes a note per table with its foreign keys as links,
and `snapshot: schema` keeps the schema when it changes, for
`snapshot-diff --with staging`. Passwords stay with the clients
(`~/.pgpass`, `~/.my.cnf`), never in a note.
See [the guide](docs/GUIDE.md#databases).

**The shift's handoff:** `cnotes handoff` puts what is down, the open
tickets, tasks due, warranties and certificates ending soon, configurations
that changed since yesterday and today's work log on one page; `--save`
keeps it in today's note, `--xlsx` makes a workbook of it.

**Publish runbooks:** `cnotes publish runbooks` makes a folder of notes a
static website: a page per note with working links and "Linked from", an
index with a filter, the images copied, light and dark. Open it as files or
copy it to any web server; no cnotes needed to read it.

**Change records:** `cnotes change CHG0042 sw01 sw02` opens a change's note
(plan, steps, rollback, checks) and keeps each host's configuration and
snapshots; `--close` keeps them again and writes what changed, as diffs,
into the note. The evidence a change board asks for.

**Passwords stay in your password manager:** `secret: pass:network/sw01`
(or keepassxc, bw, op, secret-tool) in a host note, and `C` logs in by
itself: ssh asks cnotes, cnotes asks the manager, and the password goes to
ssh alone, never through tmux. `:secret` puts it on the clipboard for 30
seconds. cnotes keeps nothing.
See [the guide](docs/GUIDE.md#passwords-from-your-password-manager).

**Courses.** `cnotes course PATH` runs a course pack: lessons kept in their
own folder, in the same box, whose steps are checked on real machines over
ssh, with timed practice exams (`--quiz`) whose tasks are graded on the
machines too. Three exist: [ex200-practice](https://github.com/rlaroseII/ex200-practice)
(RHCSA, RHEL 10) and [nginx-practice](https://github.com/rlaroseII/nginx-practice)
(F5 Certified Administrator, NGINX), each with its lab of two virtual
machines on your own computer, and [ccna-practice](https://github.com/rlaroseII/ccna-practice)
(Cisco CCNA), whose routers and switches are simulated by
[netsim](https://github.com/rlaroseII/netsim), so it needs no machines.
`contrib/course-labs/install-labs.sh` sets up cnotes, the courses and
their labs in one go, asking at each step.
Writing one: [docs/COURSES.md](docs/COURSES.md).

Its commands:

    cnotes [--vault DIR] COMMAND [args] [--json]
      ssh [HOST [ssh args]]      SSH to HOST in tmux, its note beside it (needs tmux);
                                 no HOST: hosts from ~/.ssh/config and host notes
                                 [--record | --no-record] [--dry-run]
      connect HOST               the same, for telnet, serial, RDP and VNC hosts too
      sftp [--pane %N] HOST      sftp with the host note's user, port, key, jump
      import KIND [FILE]         host notes from ssh-config, csv, ansible, nmap
      status [HOSTS]             which hosts answer; exit 1 if one does not
      inventory [HOSTS] [--csv | --xlsx F] [--template F]   the hosts; a blank sheet
      fanout HOSTS -- COMMAND    run COMMAND over ssh on each host at once
      backup [HOSTS]             keep each device's configuration when it changes
      backups HOST / backup-diff HOST    the kept versions / what changed
      subnet ADDR/PREFIX [--split N]     netmask, broadcast, hosts (IPv4, IPv6)
      scan NET/PREFIX [--add]    which addresses answer, on which ports
      capture [HOST]             packets with tcpdump, here or on a host over ssh: the
                                 .pcap and what it holds into the note
      net CHECK TARGET           ping, trace, dns, port or http, the answer kept with
                                 --note
      snapshot [HOSTS]           keep each host's snapshots (disk, routes...)
      snapshots HOST / snapshot-diff HOST NAME   the kept ones / what changed
      certs [HOSTS]              when TLS certificates end; renewal tasks
      log TEXT [--ticket ID]     a timestamped line in today's (and a ticket's) note
      ticket ID [TITLE] / tickets   a ticket's note and summary / the open ones
      snip NAME [BLANK=TEXT]     a canned reply, filled in (--copy)
      sql HOST -- QUERY          a query on a database's note (--save, --write, --json)
      change ID HOSTS / --close  a change's note, configurations kept before and after
      handoff [--save]           down, open tickets, due, ending, changed, today's log
      secret HOST                its password, from your password manager, to the clipboard
      import schema HOST         a note per table, foreign keys as links
      report [--xlsx F]          hosts, warranties, status, certs, tickets, hours
      timesheet [--from D --to D]   the work log by day and ticket (--xlsx F)

## Layout
    src/util.*     vectors, string builder, file helpers       } no UI code in
    src/vault.*    scan folder, notes, attachments, name index } these files, so
    src/links.*    code-aware link scanner (wiki + Markdown)   } a GUI can reuse
    src/meta.*     frontmatter, tags, aliases                  } them as is
    src/search.*   text and #tag search, hit offsets, fuzzy    }
    src/ops.*      create, templates, daily notes, rename      }
    src/config.*   config file and .obsidian settings          }
    src/json.*     small JSON reader and string writer         }
    src/datefmt.*  moment.js date formatting                   }
    src/hosts.*    cnotes ssh: host notes, visits, runbooks    }
    src/casefold.h Unicode case folding table (generated)      }
    src/unorm.h    Unicode composition, accent table (generated) }
    src/ui_*       ncurses interface (the only files that know about ncurses)
    src/main.c     command line
    cnotes.1       man page
    packaging/     RPM spec, Debian, Arch and Homebrew recipes
    tools/         gen_casefold.py and gen_unorm.py (the generated tables), release helpers
    tests/         unit.c, test_core.sh (CLI), drive_tui.py (TUI via a pty)

## Privacy
cnotes never connects to the network on its own: no telemetry, no update
checks, no accounts. Your notes stay plain files in your folder. The
programs it runs are the ones you use it for: your editor, the clipboard
tool, `notify-send` for reminders, and `tmux` and `ssh` for `cnotes ssh`
(or telnet, sftp, a serial program or an RDP or VNC viewer, when you
connect with one).

## Contributing
Bug reports and changes are welcome: see [CONTRIBUTING.md](CONTRIBUTING.md),
[ROADMAP.md](ROADMAP.md) for what is planned and left out, and
[docs/HACKING.md](docs/HACKING.md) for a map of the code.

## For organisations
`/etc/cnotes/config` sets defaults for everyone on a machine;
`/etc/cnotes/policy` fixes settings no user or vault can change (for
example `ssh_runbooks = off`). [SECURITY.md](SECURITY.md) has the details,
what cnotes protects against, and how to report a vulnerability.

## Known limits
- Obsidian's "Move to system trash" is treated as the vault's `.trash` folder.

## License
MIT, © 2026 Richard Joseph Larose Jr. You may use, change and share it freely,
as long as the copyright notice and license stay with it. See `LICENSE`. The CVSS 4.0 score table is FIRST's, under
BSD-2-Clause: `LICENSE.cvss`.
