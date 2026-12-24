# Changelog

All notable changes to cnotes. Versions follow [semantic versioning](https://semver.org).

## [Unreleased]

### Added
- **Findings and a report.** `cnotes finding collect` makes one note for each
  thing that `harden`, `patches`, `ir`, `drift`, `nmap` (its services and vuln
  scripts) and the files of nuclei, Nessus, Burp, nikto and testssl say is
  wrong: how bad, on which hosts, why it matters, how to fix it. Collected
  again, what is fixed is marked, what came back is open, and what you wrote
  stays. `cnotes findings` lists them, the worst first (`--json`, `--csv`,
  `--xlsx`); `finding new`, `at`, `rate`, `fixed`, `accept`, `false` and
  `merge` are for you, and `:finding` on a finding's note means that one.
  `cnotes finding report` puts them in one note with the scope, the hosts and
  the evidence files' hashes, keeping your own text around its parts;
  `--html FILE` is one page to send, `--docx FILE` a Word document (pandoc).
  A password in a scanner's file is not copied, and the loot store never read.
- **`cnotes cvss VECTOR`**: the score of a CVSS 3.0, 3.1 or 4.0 vector, and
  what it says in words.

### Fixed
- `cnotes import nessus` cut a plugin's name at an apostrophe and left `&lt;`
  in it, and `import burp` lost the path of every issue in Burp's own export.
- `cnotes print` and `publish` leave out HTML comments, cnotes's own marks
  around the parts it writes included, and `[[note\|words]]` in a table is a
  link on a published page.
- `cnotes engagement` counted the folders' README as a host and a finding.

## [1.3.0] - 2026-12-24

A security and network toolkit beside your notes. For the machines you look
after: `cnotes harden`, `baseline` and `drift`, `patches`, and `ir` for a
machine that may be compromised, each reading over ssh and writing what it
found into the host's note as tasks. For a network: packet captures, ping,
trace, DNS and port checks, and nmap with every scan kept. For a job:
engagement and case vaults, an encrypted store for credentials, and
importers for the usual scanners. Notes gained pictures and attachments, a
Help window with examples for everything, tasks changed right in the list,
printing, and `cnotes move`.

### Added
- **Security updates that wait.** `cnotes patches HOST` (`:patches` on a
  host's note, `patches here`) asks dnf's advisories or apt's security
  archive, installing nothing: severity, CVEs, from which version to which,
  and whether a restart waits, as tasks and a table in the note. `cnotes
  patches` alone is one table of all hosts, the worst first (`--note` keeps
  it in a note), and `cnotes patches CVE-2026-1234` says which hosts wait
  for a fix. An update that dnf hides because it is locked or excluded is
  shown, and a repository that is down or off, or an update without an
  advisory, is "not known", never "none".
- **Hardening checks.** `cnotes harden HOST` (`:harden` on a host's note,
  `harden here`) checks ssh, the firewall, SELinux or AppArmor, accounts,
  permissions, kernel settings, the clock, logs and open ports, reading
  only. What fails is a task in the note, the worst first, with how to fix
  it on that system; the next run ticks what is fixed and opens again what
  came back. `--accept` (the `harden_accept` property) is for what a host
  may keep. A Lynis report found there comes in too.
- **Baselines and drift.** `cnotes baseline HOST` keeps a machine's state
  while it is good: users, keys, ports, boot services, setuid programs, ssh,
  sudo and firewall settings, packages, and a SHA-256 of each file in `/etc`
  and the system folders, and of the programs elsewhere that commands are
  links to. `cnotes drift` says what changed since, on one
  machine or all of them at once, and puts what is new into each note as
  tasks. System files are checked against the package manager's digests, so
  an update is one line and a file that does not match its package comes
  first. `--accept` makes what was seen the baseline, `--quiet` is for cron,
  `drift_ignore` leaves out what changes by itself. `:baseline` and `:drift`
  do it for the host on screen.
- **Incident response.** `cnotes ir HOST` (`:ir` on a host's note, `ir
  here` for this computer) collects evidence from a machine that may be
  compromised, over one ssh session and reading only: 22 pieces, the most
  short-lived first, each kept in `evidence/ir/` with the script and a
  `SHA256SUMS`. What is worth a look goes into the host's note as tasks.
- **Cases.** `cnotes case new NAME` makes a vault for one incident; `cnotes
  case add [--at WHEN] TEXT` puts a line in its UTC timeline in time order;
  `cnotes case` says where it stands.
- `:CnotesAttach FILE...` in the Vim plugin: files by name (Tab completes
  the path) into the vault's attachment folder, their links after the
  cursor. `:attach` was cnotes's own command only, so from Vim a file could
  be attached only through the clipboard.
- **Engagements.** `cnotes engagement new NAME` makes a vault for one job:
  scope, rules of engagement, a loot index, folders for hosts, findings and
  evidence, and `.cnotes/config` (read from any vault now) naming it and its
  credential store; `cnotes engagement` reports where it stands. Every tool
  cnotes runs appends a UTC line to the activity log (`log.md`): time,
  source address and interface, command, exit, duration and the SHA-256 of
  its file. A capture in an engagement is kept in `evidence/capture/`.
- **Loot store.** `cnotes loot add|show|rm` keeps credentials and hashes
  verbatim in an age file encrypted to your identity (`age_identity`, made
  on first use), never in the vault: `credentials = local:PATH`, or
  `host:NOTE` for a host you control (fetched and pushed over its ssh
  session). Where it lives is printed every time; values never reach the
  log; `--stdin` keeps them off the command line; `show` puts one on the
  clipboard for 30 seconds.
- **Imports.** `cnotes import masscan|rustscan|naabu` (into the services
  table through nmap's importer) and `nuclei|httpx|ffuf|feroxbuster|
  gobuster|testssl|nessus|burp|nikto` (a marked section per host), each
  file kept in `evidence/TOOL/` and logged with its SHA-256.
- `cnotes capture --count 0` and `--seconds 0` capture until `Ctrl-C`.
- **nmap, kept whole.** `:nmap` (and `cnotes nmap [PROFILE] TARGET... [--
  NMAP ARGS]`) runs nmap with `-oA` into `evidence/nmap/` and passes
  everything after `--` through untouched; a target may be a host's note, a
  folder, a #tag or `all`. Profiles `find`, `top`, `full`, `udp`, `svc` and
  `vuln` (versions, scripts or the vuln scripts on the ports a scan found
  open) and `os`, and your own with `nmap_profile`. Every host that
  answered gets its note, found by address (made if missing): address,
  names (as aliases), MAC, vendor, OS and open ports as properties, and a
  part cnotes keeps up to date with the services table (protocol, state,
  service, product and version, reason and TTL, when seen), each port's
  NSE output and CPEs, the host's details (OS guesses, uptime, distance,
  traceroute, host scripts) and a line per scan saying what it changed
  (ports new and gone, versions changed, new scripts). It is worked out
  again from every scan the note lists, so a narrow scan never hides what
  an earlier one found; a newly open port adds a task to review it.
  `--bg` runs a scan in the background and `cnotes jobs` (`:jobs`) shows
  its progress, its log, and stops it; `--resume FILE.gnmap` carries on a
  scan cut short; `--sudo`; without root, `--privileged` when nmap has
  capabilities (the `setcap` line is in `cnotes nmap profiles` and Help),
  else connect scans for the built-in SYN profiles. Setting
  `evidence_folder`. Help has an "nmap" topic.
- **Network tools.** `:capture` (and `cnotes capture`) records packets with
  tcpdump, on this computer or on a host's note's host over ssh (its own
  ssh port left out), until a count, a time or `Ctrl-C`; the `.pcap` goes
  into the attachment folder, linked in the note with what it holds (the
  packets and how long, their kinds, the busiest conversations, the first
  lines). `V` on it opens termshark, else tshark or tcpdump in a pager.
  `--sudo`, or `setcap` once, for root. `:ping`, `:trace` (mtr), `:dns`
  (dig), `:port` (cnotes's own TCP check) and `:http` (curl) run a check and
  keep its output in the note on screen, a host's note's host by default;
  `cnotes net CHECK TARGET [--note NOTE]` from a shell. Help has a "Packet
  capture" topic with a filter for each usual problem and what working
  looks like, and a "Network checks" topic; `cnotes setup --check` lists
  what they need.
- Pictures and files in notes. `Ctrl-V` (or `P`, for terminals that keep
  `Ctrl-V`) pastes the clipboard's picture into the note on screen: saved
  in the vault as `Pasted image YYYYMMDDHHMMSS.png`, as Obsidian names one,
  and linked at the end of the note (`![[...]]`), shown selected. The
  clipboard is read with wl-paste (Wayland), xclip (X11), PowerShell (WSL)
  or pngpaste (macOS); files copied in a file manager paste the same way.
  Text pasted into the terminal that names files (a file copied or dropped
  from a file manager) asks whether to attach them. `:attach FILE...`
  attaches files by name, `Tab` completing the path, and `cnotes attach
  NOTE FILE...` (`--clipboard`, `--print`, `--dry-run`, `--json`) does it
  from a shell. Files go where Obsidian puts new attachments, else in
  `attachments/`; the new `attachment_folder` setting (`/`, `./`, `./sub`
  or a folder) says otherwise. A taken name gets a number, and the same
  file is not copied twice. `V` shows a picture full screen with chafa, viu
  or timg. The preview shows a line under each embedded file: a picture's
  kind, size and dimensions, or that it is missing. The Vim plugin's
  `:CnotesPasteImage` puts the clipboard's picture into the vault and its
  link where the cursor is. Help has a Pictures and files topic.
- Help (`?`): a topic for each thing cnotes does (links, tasks, repeats,
  search, tags and properties, daily notes, templates, folders, printing
  and spelling, sessions, the inventory, snapshots and certificates,
  changes and the handoff, databases, packet capture, network checks,
  subnets, tables and reports, publishing, sync, Vim, settings, the
  lessons and courses, `:` commands and the keys), each with examples you can use as they are. Every command in
  `cnotes --help` has at least one, and the tests fail when a new one
  does not. It looks the same wherever `?` is
  pressed and opens on the topic shown last. `/` filters the topics and
  examples as you type; `Enter` uses the one under the bar: note text asks
  which note it goes into (a new title makes one; `A` uses the note you
  were on instead) and goes at its end, selected there afterwards;
  properties go into the note's own (keeping any it has); a search is
  searched for; a key, command, settings line or Vim's keys are copied; `y` copies it. Dates in
  examples are real (tomorrow's date for "due tomorrow"). The mouse: a
  click selects, a drag copies what it covers, a double-click copies a
  word. A topic's last line opens the guide at its chapter. The cards are
  written in docs/HELP.md; every example is checked by the tests to do
  what its card says. `?` used to show one long list of keys: that is now
  the Keys topic.
- `cnotes help` lists the topics, `cnotes help TOPIC` prints one
  (`--json`: all of them, or one, as data), and `:help TOPIC` opens one in
  cnotes. Bash and zsh complete the topics.
- `cnotes guide 9` (or `cnotes guide tasks`) opens the guide at that
  chapter.
- `cnotes move NOTE FOLDER` (and `:move` in the UI) moves a note into
  another folder, made if need be (`/` is the top of the vault), and
  rewrites links so they still reach it: links written with its folder,
  relative links, and plain `[[Name]]` links when another note has the
  same name. The note's own relative links are rewritten to reach the
  same notes and attachments from its new folder. `--dry-run` and
  `--json` as for `rename`.
- The task list (`a`) changes tasks as well as ticking them off, right in
  the list: the task becomes a line of two fields, its due date and its
  words (`Tab` between them, `Enter` saves, `Esc` does not). `n` opens a
  new line at the top for a task that goes into today's daily note under
  `## Tasks`, in the template's empty `- [ ]` if there is one; `e` (or a
  double-click) edits the task under the bar in its line, keeping its
  reminder and repeat rule; `d` starts at its due date; `Del` (or `X`)
  deletes it after `y`. A due date can be `today`, `tomorrow`, `+3`, `fri`,
  `12-24` or `2026-12-24`; typing into a date the cursor has just moved to
  replaces it. The tutorial's Tasks lesson adds one.
- `M` in a course whose course.md names `diagram:`: the lab's drawing over
  the screen, as the script prints it (links green when up, red when
  down), drawn again every two seconds while it is up. ccna-practice draws
  netsim's lab with it.
- `cnotes print NOTE` and `:print`: the note laid out for paper (title on
  top, headings underlined, lists, tasks and tables in columns, code
  indented, callouts behind a bar, links as their words), sent to `lp`,
  else `lpr`, else Windows' printers under WSL. `--printer`, `--copies`,
  `--lines A-B` (in the UI: the lines selected with `v` or `:5-15`),
  `--dry-run`, `--list`; `--browser` opens the note as a page that prints
  itself. Publish's stylesheet gained paper rules (no menus, filter or
  backlinks on paper).
- Tutorial lesson 40, "Your notes on every computer": `:sync setup` with a
  practice GitHub on this computer, a second computer (a laptop the
  tutorial works), its change coming in, a note changed on both, the
  conflict copy, and the copy's deletion sent. Needs git.
- `CNOTES_SYNC_HOST`: what sync calls this computer in commits and conflict
  copies (the host name by default).
- The man page documents `cnotes sync`, `sync = on` and `CNOTES_SYNC_HOST`.
- `make check` runs every test suite, goes on when one fails, and says which
  failed or were skipped (`tests/all.sh`; CI uses it).

### Changed
- `cnotes import nmap` counts a host with open ports and no `<status>`
  (masscan's XML) as up.
- `cnotes import nmap` reads every fact in nmap's XML (it kept only open
  port numbers, without their protocol, and named hosts by their first DNS
  label, merging different hosts), takes several files, keeps them in the
  evidence folder, and files each host by address as `cnotes nmap` does.
- The tutorial's first lesson shows Help where it showed the key list, and
  its Tasks lesson puts a routine into a note from Help.
- `cnotes list` reads only the names of notes, not what is in them:
  four times faster on a 30,000-note vault (0.53 s to 0.13 s), the same
  output. `list --json` still reads them, for their tags and properties.
- The tutorial teaches instead of only directing: each of its 235 steps
  says what the key or command is for, exactly what to type, and what to
  look for once it is done (where it was a bare "Press `k`."). The
  lessons' opening cards say what the lesson covers and why.
- The tutorial's and a course's box grows to fit what it says, up to two
  fifths of the window (it was three rows of text however long the step,
  so a course step and its "Checked on" line could be cut off); a hint
  can be up to 500 characters (220).

### Fixed
- In a course, `$` pressed outside tmux moved cnotes into tmux and opened
  a plain shell in the vault's folder beside it, not the lesson's host
  (a device's console, or ssh to it) as `$` does inside tmux.
- `Tab` in the new-note box (`n`, and Help's "Which note gets the
  example?") completed only folders, so a note's name said "nothing to
  complete". It now completes notes too, by their title or their path
  (`Leek` finds `recipes/Leek`).
- A note made for the editor (`n`, `N`, `Enter` on a link to a note that
  does not exist) is no longer left behind when you leave the editor
  without saving (`:q!` in Vim, nano without saving): cnotes removes the
  file it made, and any folders made for it, and says so. Saving it, even
  unchanged, keeps it; notes that existed are never touched.
- The empty task list's example task ("Call the plumber", due
  2026-12-01) looked like a real task left behind. It says it is an
  example now, is due tomorrow, and points to `?` for the other ways to
  write one.
- In the tutorial, `Ctrl-T` then `s` on the last lesson (sync, when git
  is not installed) did nothing; it now goes to the end of the tutorial.
- Wikilinks that start with `./` or `../` (Obsidian's "Relative path to
  file" link format) resolve from the note's own folder, and renaming the
  note they point to rewrites them. Before, `[[../Alpha]]` showed as
  missing and a rename left it behind.
  `[[./Alpha]]` is the Alpha in the note's own folder, where it was any
  note named Alpha.
- Note names match whether a character is stored composed or decomposed
  (é as one character or as e plus an accent, as macOS often names
  files): links, backlinks, search and the quick switcher. A generated
  table (tools/gen_unorm.py, Unicode 15.1) does the composing.
- Links inside comments (`%%...%%`, including over several lines, and
  `<!-- -->`) and escaped links (`\[[x]]`) are no longer counted, so
  `check` no longer reports them as broken.
- The quick switcher and fuzzy search ignore accents on Latin, Greek and
  Cyrillic letters, so `cafe` finds Café instead of offering to create a
  second note.
- README: the COPR and PPA install lines said they worked; they are marked
  as planned. A compiled Python file left in tools/ is removed and
  `__pycache__/` is ignored.
- The unit test for a refused port used port 1, which a firewall, an
  endpoint agent or WSL can filter instead of refusing (it failed with
  "probe: refused is closed (3)"); it now uses a port it holds, bound but
  not listening, which the kernel always refuses.
- sync on a computer whose host name could not be read called it "this
  computer", and the space cut the name short in the next merge's
  conflict copies; it is "this-computer" now.
- `make test` passes for people whose umask is 002, as Ubuntu gives them.

### Documentation
- The README puts notes first: what cnotes does with your notes, then a
  short pointer to the IT toolkit, which has its own section and command
  list further down.
- The guide, the man page and the tutorial's lesson on `$` say how to copy
  from the shell beside cnotes with the mouse: the terminal's selection
  crosses both tmux panes; `set -g mouse on` (and the guide's lines that
  send tmux's selection to the clipboard) keep it to one, `Ctrl-b z` until then.

## [1.2.0] - 2026-12-10

Course packs, and the same notes everywhere: `cnotes course` runs
hands-on courses kept outside cnotes (lessons checked on a lab over ssh,
or on simulated devices through a pack's script), with practice exams
and mock labs graded on the machines; `cnotes sync` keeps a vault the
same on every computer through a private git repository. Prompts have a
cursor, and Ctrl-Z gives the terminal back and takes it again whole.

### Added
- The lab installer (contrib/course-labs/install-labs.sh) sets up the
  CCNA course too: `--labs ccna` (or a list, or `all`), on any computer,
  with netsim instead of virtual machines; a computer without
  virtualization is offered the CCNA alone.
- `cnotes sync`: a vault the same on every computer, through a private git
  repository (GitHub). `sync setup URL` once per computer (`sync create
  NAME` makes the GitHub repository with gh); then `cnotes sync` or `:sync`
  sends and receives, and `sync = on` does it by itself (at start, after
  each edit, every ten minutes, at quit). A note changed on two computers
  keeps this one's text and puts the other's beside it as `Title (conflict
  HOST DATE)`; nothing is left half-merged; offline, changes wait. Git
  runs with no prompts and the person's own login.
- Prompts (new note, rename, search, `:`, the quick switcher) have a cursor:
  Left/Right, Home/End, Ctrl-A/E/B/F, Delete, Ctrl-W, Ctrl-U, Ctrl-K, and a
  click in the text puts it there.

### Fixed
- Ctrl-Z then `fg` left Ctrl-C a signal (the next Ctrl-C ended cnotes) and
  mouse drags and bracketed paste off. cnotes now suspends itself: the
  shell gets its terminal as it was, and `fg` brings back everything.

- Courses of devices: `device: lab/device` in course.md, for a lab that is
  not ssh hosts (simulated routers and switches). cnotes runs the pack's
  script here: `console HOST` for `$` and a quiz's `s`, `check HOST` for a
  check, `run HOST` for a solution or setup. Notes and the box name the
  console instead of ssh.
- `cnotes course PATH`: course packs, lessons kept outside cnotes as a
  folder of Markdown files (`course.md`, `lessons/*.md`) and run in the
  tutorial's box. Each step's `check` block is a script run on the
  course's lab over ssh (or here, with `check local`), every few seconds;
  exit 0 and the step goes on. `check rebooted` passes once the host has
  started again; a lesson's `setup` block puts its host in the lesson's
  starting state after the course's `reset` (a snapshot, say). The box
  says when a host does not answer. `$` opens ssh to the lesson's host
  beside the notes. The course's notes, its solutions, and a record of
  what each check saw are kept in a vault of its own. cnotes shows what a
  pack runs here and where its ssh goes, and asks, the first time and
  whenever that changes; `local_run` and `protocols` still apply.
  `--verify` runs each step's solution and its check without the screen,
  for a pack's own tests. docs/COURSES.md describes the format.
- `cnotes course PATH --quiz` (and `--practice`): a course's exams, from
  its `questions/*.md`, on the terminal. Questions are answered with
  letters (one or several right); tasks are done on the course's lab, with
  `s` opening ssh to the host, and checked there. Items are drawn at random
  (`count:`), with a clock (`minutes:`), a pass mark (`pass:`), the lab
  reset and set up first, and a reboot before grading (`reboot:`). The
  score and a review of what was missed are kept in the course's notes.
  `--verify --exam NAME` checks an exam's tasks against their solutions;
  an exam with `reboot:` is verified as it is graded, after the reboot.
- `contrib/course-labs/install-labs.sh`: a guided installer for the
  courses: checks the computer, builds and installs cnotes, gets
  ex200-practice and nginx-practice (from GitHub, or from downloaded git
  bundles), and builds their labs, shutting one down if memory is short.
  `--yes` takes the defaults; `--labs`, `--dir`, `--bundles`, `--no-up`,
  `--verify`.
- In a course, the box says where a step is checked and that `$` opens a
  shell there.
- Fixed: in a quiz's task, a solution with no `host=` ran on its check's
  host (`check host=app`) instead of the exam's, so on a real lab the
  exam's `--verify` ran solutions on the wrong machine. It now runs on the
  exam's host, like a lesson's.
- `--verify` prints each line as it goes, through a pipe too (`| tee`).
- An exam's reboot before grading waits for the boot to finish, not only
  for ssh: a check right after it could find firewalld still starting.
- The box's foot names the machine the check runs on when it does not
  answer, not always the lesson's.
- Pasting is text, not keys: cnotes turns on bracketed paste, so a paste
  into a prompt (`:`, `/`, a new note's name) is typed there, and a paste
  anywhere else is set aside with a word, instead of its letters running
  as commands.
- Courses, for certification practice:
  - `h` in a lesson: the step's hint (a ```hint block, else its `> `
    lines), then its solution, in the lesson's Solutions note. A lesson's
    Solutions note is no longer in the list before it is asked for or the
    lesson is done.
  - The box says why a check does not pass: the check's `# why:` line, in
    plain words, with the command that failed; else its own last line, else
    the command alone (checks run traced).
  - The box's foot: `h hint`, and whether the lesson's host answered.
    `Ctrl-T r` says it resets the lab.
  - `--progress`: readiness by section, weakest first, from a history of
    steps (alone, with a hint, from the solution, skipped) and timed scores.
  - `--review`: the questions missed, until each is right twice in a row.
  - Timed exams show the time left at every prompt and warn at 30 and 10
    minutes left.
- A course's notes say where the work is done and give the ssh command for
  each machine (Start here, each lesson, hosts/). A lesson or solution note
  you have not edited follows the course when it changes; one you have
  edited is left alone.

### Changed
- The guide's cheat sheet has a table of the commands for the desk and the
  network (handoff, change, inventory and report workbooks, sql, secret,
  publish, spell, playground), and `?` lists them too; `C`'s line names
  database notes.

## [1.1.0] - 2026-12-04

cnotes for the help desk and the network, on top of 1.0's notes and
sessions: a host inventory with configuration backups, snapshots and
certificates; network tools; a work log, tickets and snippets; the
shift's handoff; change records; spreadsheets and reports; database
notes; passwords from your password manager; folders published as
websites; spelling; and a tutorial of 39 lessons with a playground to try
everything in. Each part below says what it added, newest first.

### Added (playground, spelling)
- `cnotes playground` (`p` in the tutorial's `Ctrl-T` menu, `:playground`):
  the tutorial's vault with no lessons and everything they use ready (the
  pretend computer, the lab, the shop's database, a practice pass store),
  opened on a Playground note that lists what to try and keeps your ideas.
  `--reset` puts back what lessons make, keeping your notes, that note and
  your place in the lessons.
- `cnotes spell NOTE` and `:spell`: the words hunspell (or aspell) does
  not know, with suggestions, by line and column; frontmatter, code, links'
  targets, addresses, tags and words with digits or slashes left out.
  `--add WORD` keeps a word in the vault's `.spelling`; `spell_lang` picks
  the dictionary. The practice vault has a `.spelling` for cnotes' own
  words.
- The status line says when a new cnotes was installed while the running
  one is open (an old one left in a tmux window).

### Added (tutorial: shift tools)
- A section, *Shift tools*, lessons 36 to 39: passwords from a password
  manager (a practice `pass` store made for it, with its own gpg key, in
  the tutorial's state), the handoff, a change recorded on the lab's
  router (its NTP line changes between open and close), and publishing
  the practice project notes as a site, with `publish: false`.
- In cnotes, `:secret --check` shows what the manager said in a box, and
  `:publish --to DIR` is a folder in the vault (as `--xlsx` is).
- `cnotes tutorial --restart` also removes the change notes, the site,
  and the notes lesson 7 and 36 make.

### Added (publish)
- `cnotes publish FOLDER [--to DIR] [--title TEXT]` and `:publish`: the
  folder's notes as a static website, by default in
  `~/cnotes-site/FOLDER`. A page per note (wikilinks, headings and
  Markdown links between published notes work; others stay as text),
  "Linked from" on each, an index with a filter, the images and files
  copied. Headings, lists and tasks, quotes and callouts, code, tables,
  emphasis, tags and bare addresses; light and dark.
- Everything from a note is escaped, and only http, https and mailto links
  leave the site. `publish: false` keeps a note out; `secret` and
  `publish` properties are never shown.
- Publishing again removes the pages of notes that are gone; cnotes writes
  only into a folder that is new, empty or one it made.

### Added (change records)
- `cnotes change ID HOSTS... [--title TEXT]`: a change's note in
  `changes/` (`change_folder`) with Plan, Steps, Rollback and Checks; each
  host's configuration and snapshots kept first and listed under Before.
- `cnotes change ID --close`: kept again, listed under After, and What
  changed: a diff for each configuration or snapshot that changed. The note
  is marked closed; opening and closing are lines in the day's log.
- `cnotes changes` (`--all`, `--json`); `:change`, `:changes`, and
  `:change --close` in a change's note.

### Added (the shift's handoff)
- `cnotes handoff` and `:handoff`: hosts that are down or whose name does
  not resolve, open tickets with their last entry, tasks due today or
  before, warranties and certificates ending within 30 days (`--days`),
  configurations and snapshots that changed in the last 24 hours, and
  today's work log. Markdown; `--save` into today's note under `## Handoff
  HH:MM`; `--json`; `--xlsx` (a sheet per section). Hosts narrow as for
  `status`.

### Added (passwords from a password manager)
- `secret:` in a host note says where its password is kept: `pass:`,
  `keepassxc:` (with `keepassxc_database` in the settings), `bw:`, `op:`,
  `secret-tool:`. cnotes stores no password.
- ssh and sftp sessions with a secret log in by themselves: ssh asks cnotes
  through `SSH_ASKPASS` (OpenSSH 8.4+), cnotes asks the manager, and the
  password goes to ssh alone, never typed through tmux (so not in a pane's
  history or a recording). A host key's question, a key's passphrase, a
  one-time code and a second try are left to the person, on the terminal.
- `cnotes secret HOST` and `:secret`: the password on the clipboard for 30
  seconds, then emptied if it still holds it; never through the terminal's
  own clipboard. `--check` only asks the manager.

### Added (tutorial: connecting notes)
- Lesson 7, *A web of notes*: six practice notes about two home projects
  (Kitchen and bedroom). A link to a heading and to one line (`^id`), the
  backlinks it makes, unlinked mentions turned into links with `L`, and a
  link followed before its note exists.
- Lesson 8, *Tags and searches together*: nested tags (`#project/kitchen`),
  and one search of tags, properties and tasks (`#project [status:active]`,
  `#project task-todo:`).
- The later lessons move up two (Daily notes is 9, Databases 33 to 35); a
  progress file from before is moved along with them.

### Added (databases)
- Database sessions: `protocol: postgres`, `mysql`, `mssql`, `mongo`, `redis`
  or `sqlite` (`file:`), with `host`, `port`, `user` and `database`. `C`
  opens psql, mysql or mariadb, sqlcmd, mongosh, redis-cli or sqlite3 in
  tmux beside the note. `n` in Sessions takes `postgres://user@host:5432/db`
  (and mysql://, mssql://, mongodb://, redis://) and `sqlite:FILE`. Status
  checks their ports; scan names them and `--add` makes database notes when
  nothing else answers. Passwords stay where the clients keep them.
- Read-only by default: a database's note is read-only unless it says
  `readonly: off`. cnotes refuses SQL that changes data, and the client is
  told too (a read-only transaction for psql and MySQL, `sqlite3 -readonly`,
  `sqlcmd -K ReadOnly`).
- Beside a database, `!` sends ```` ```sql ```` blocks (`:runbook` steps
  through them); SQL that changes data asks for a capital `Y`. A shell block
  is not sent to a database, and a SQL block is not run as shell.
- `cnotes sql HOST -- QUERY`: through the client, with no terminal and a
  timeout; aligned rows, `--json`, `--csv`, `--xlsx`; `--save` keeps the
  query and its rows in the note; `--write` for changes on a note that
  allows them. `:sql` in cnotes takes the SQL as typed.
- `cnotes import schema HOST`: a note per table in `databases/HOST/`, its
  columns and keys, each foreign key a link (so backlinks are the tables
  that refer to it); an import again keeps one's own notes.
- Schema snapshots: `snapshot: schema` (pg_dump --schema-only, sqlite's
  .schema, the columns for MySQL and SQL Server) or `tables`; and
  `snapshot-diff HOST NAME --with OTHER`, production against staging.
- Tutorial: a section, *Databases* (lessons 31 to 33), on a practice SQLite
  shop. The progress file keeps up to 64 lessons.

### Fixed
- An `ssh_command` with a `/` in its options (`ssh -o
  UserKnownHostsFile=/path`) was not taken for ssh, so a note's port,
  identity, jump and x11 were refused.
- Tutorial, Templates: the step said "Pick Meeting", which read as the
  Meeting note in the list (the template itself); it says the Template box
  now, ticks as soon as the note is on disk, and starting the lesson puts
  the template back and removes a copy saved under templates/.
- `!` dropped the `;` at the end of a line it sent to a session (tmux
  takes a final `;` for its own): SQL statements and shell lines ending in
  `;` arrive whole now.

### Added (spreadsheets and reports)
- `--xlsx FILE` on every command with `--json`: the output as an Excel
  workbook, written by cnotes itself (no library): a bold header that stays
  in view with a filter, columns sized to fit, dates as dates, a host's
  state and ending dates in red, amber or green, notes as links (to open in
  Obsidian). Text is always text, so a note cannot put a formula in a sheet.
  `subnet --split --xlsx` lists each subnet on a row of its own.
- `cnotes inventory --template FILE`: a blank sheet with the columns import
  reads, drop-down lists for protocol and backup, and a sheet saying what
  goes in each (or the heading line, for a .csv).
- `cnotes import csv --replace`: an edited sheet back into the notes,
  changing the values that differ (each change named; `--dry-run` first),
  moving a warranty's renewal task with its date. `--update` still only
  adds. The importer reads CSV as spreadsheets save it: European dates
  (20.12.2026), a time after a date, a `'` in front of a formula, and leaves
  out the worked-out columns inventory writes (note, last_connected).
- `cnotes report [--xlsx FILE]`: hosts, which answer, warranties ended or
  ending within 90 days, certificates to see to, open tickets and the
  week's hours; as a workbook, a sheet for each.
- `cnotes timesheet`: the work log by day and ticket, this week or
  `--from`/`--to`; `--xlsx` with the totals as SUM and SUMIF formulas.
- `cnotes table FOLDER|NOTE`: a folder's notes as rows and their properties
  as columns, or a note's Markdown tables (`--csv`, `--json`, `--xlsx`, a
  sheet per table). `:table` alone: the tables of the note on screen.
- `cnotes backups` with no host: each host with a backup profile, its
  versions, the first and the latest; `--json` for both forms.
- `inventory` lists `snapshot` and `cert` too.
- Tutorial: a section, *Spreadsheets and reports* (lessons 28 to 30), and a
  practice VLAN plan and an "edited in Excel" CSV in the practice vault.

### Fixed
- `inventory --csv`: a value starting with =, +, - or @ (and not a number)
  is written with a `'` in front, so Excel or LibreOffice does not run it
  as a formula when the file is opened.

### Added (the tutorial's admin sections)
- Twelve more lessons, in sections after the basics: *Sessions and
  protocols* (a session note for ssh, telnet, serial, RDP and VNC;
  `:connect --dry-run`; `c` and `!` inside a session), *Running commands*
  (`!` on this computer, `Ctrl-C`; `:runbook`), *Your fleet* (`:import
  csv`, `:inventory`, `:fanout`, `:backup`, `:snapshot` and their diffs),
  *Network tools* (`:subnet --split`, `:scan`, `:certs`), *The help desk*
  (`:log`, `:ticket`, `:snip`) and *On a schedule* (cron). Nothing leaves
  this computer: the lab's hosts answer from the pretend computer, whose
  configurations and disks change between runs, and a practice listener
  and a TLS server (a certificate ending in 20 days) run while their lesson
  does. `Ctrl-T` lists the lessons under their sections.
- `:connect`, `:ssh` and `:sftp` take `--dry-run` inside cnotes (what they
  would run, in a box); `:ticket ID --copy` and `:snip` copy from inside
  cnotes. `:import` finds a file kept in the vault.
- A lesson's step can be done in another window (a capture in a
  session's window): the box notices within a second.

### Fixed (found by the new lessons)
- Two backups or snapshots in the same second: the second replaced the
  first and `backup-diff` said there was only one. The second is now
  `..._02.txt`.
- Configuration backups and captures kept a network device's secrets:
  `snmp-server community`, `enable secret`, `username ... secret`,
  `password 7 ...`, `tacacs-server key`, Juniper's `encrypted-password`
  and the like are now hidden as the guide said.
- `!` on the output cnotes kept under a visit's heading ran it as
  commands; it now says that is output (select lines with `v` to run them
  anyway), and a block tagged as another language (```` ```python ````) is
  not run as shell commands.

### Added (the help desk, and more network tools)
- `cnotes log TEXT`: a timestamped line in today's note under `## Log`;
  `--ticket ID` puts it in the ticket's note too (the day's line links
  it), `--spent 20m` records the time it took, `--close` closes the
  ticket. `:log` inside cnotes, to the ticket on screen.
- `cnotes ticket ID [TITLE]`: a note per ticket (`ticket_folder`), and its
  summary (status, log, time spent) to read or, with `--copy`, to paste
  into the ticketing system; `--close`, `--reopen`, `--json`.
  `cnotes tickets` lists the open ones.
- `cnotes snip NAME BLANK=TEXT`: canned replies from the snippets folder
  (`snippet_folder`) with `{{blanks}}` filled in (asked for at a terminal
  if left out), printed or copied (`--copy`); `:snip` copies.
- `cnotes scan NET/PREFIX`: every address at once, on the usual ports or
  `--ports`; `--names`; `--add` makes host notes for what has ssh, telnet,
  RDP or VNC open.
- `cnotes snapshot`, `snapshots`, `snapshot-diff`: any command's output,
  kept when it changes, like configuration backups. A note names them
  (`snapshot: disk, routes`); the commands are built in or
  `snapshot_profile` settings.
- `cnotes certs`: when each TLS certificate a note names (`cert: 443`)
  ends, via openssl; a renewal task a month before; exit 1 when any is
  expired or ending soon (`--days`).
- `:runbook`: steps through a note's ```` ```sh ```` blocks, one at a time
  (y run, s skip, Esc stop), on this computer or in the session beside
  it, and records the run in the note.
- The clipboard code is shared by the UI and the command line (clip.c).

### Fixed
- A log line cut short in a note (a date at the end of a line) could
  make the work log read past it (found by the fuzzer before release).

### Changed (the tutorial walks you through)
- Each lesson opens with a card (what it is about, what it practises) and
  ends with one (what you practised, its chapter, what is next), and
  starts from a known place: no box or search left over, the notes list,
  only the practice notes in it.
- Each step lights up where to do it: the pane (▶, its title lit), the
  note or link to go to (▶), its key in the bar at the bottom.
- A key that is not the step's is answered at once ("That was x: this
  step wants j or ↓", and `Esc` to come back if it opened something);
  after three, the box says how to go on without the step.
- `q` asks before leaving the tutorial. Step numbers leave out the
  lesson's card.

### Added (tables, and a more helpful tutorial)
- Markdown tables are drawn as tables in the preview: a box, the header
  in bold, columns fitted to the pane (cells wrap; rows are ruled apart
  then), left, centre or right as the `:---:` row says, `\|` as a `|`.
  They are fitted again when the window, `z` or `#` changes the width.
  Line numbers, `y` and `:N` work on the rows as written in the file.
- The tutorial box: the keys to press and the text to type stand out,
  a done step is ticked (✓), dots on its edge show the lesson's steps, and
  a step that is not happening says how to go on; `Ctrl-T` then `n` goes
  to the next step. The menu says how many lessons are done and marks the
  current one.

### Added (network tools)
- `!` with no session open runs a note's code block on this computer, in
  the vault's folder, with the terminal (so `ping` prints as it goes and
  `Ctrl-C` stops it); the output is added to the note under a dated
  heading, secrets hidden. `local_run = off` turns it off.
- `cnotes subnet ADDR/PREFIX` (or `ADDR NETMASK`): the network, netmask,
  wildcard mask, broadcast, host range and count, and the kind of
  addresses, for IPv4 and IPv6; `--split N` lists its subnets, `--json`
  for scripts, `:subnet` inside cnotes. Lesson 13 of the tutorial shows it.

### Added (the host inventory)
- `cnotes import ssh-config|csv|ansible|nmap [FILE]`: host notes in bulk,
  from `~/.ssh/config`, a CSV asset list (the usual column names, any
  other column kept as a property), an Ansible INI inventory (groups as
  tags) or an nmap XML scan (the session from the open ports). A warranty
  date adds a task a month before it ends. `--folder`, `--update` (add what
  a note lacks), `--dry-run`.
- `cnotes status [HOSTS]`: which hosts answer on their session's port, all
  checked at once; `--tsv`, `--json`; exit 1 when one does not. The
  Sessions view runs it every minute and shows ▲ up, ▼ DOWN (with when it
  last answered) or "? no such name", and each host's model, OS and site
  (`host_status = off` turns the checks off).
- `cnotes inventory [HOSTS] [--csv]`: the hosts and their details, in the
  columns `import csv` reads.
- `cnotes fanout HOSTS -- COMMAND`: runs a command over ssh on many hosts
  at once (`--jobs`, `--timeout`), each one's output printed and written
  into its note, secrets hidden (`--no-note` only prints).
- `cnotes backup [HOSTS]`, `backups HOST`, `backup-diff HOST`: keeps each
  device's configuration beside its note when it changes, from the backup
  profile its note names (ios, iosxe, nxos, eos, asa, aruba, junos,
  fortios, mikrotik, or your own `backup_profile`), with the lines that
  change every time left out and secrets hidden (`backup_redact`); and
  what changed between two, as a unified diff.
- HOSTS everywhere: `all`, a folder, a `#tag`, a name or a path; all of
  them from inside cnotes too (`:status`, `:fanout`, `:backup`, ...).

## [1.0.0] - 2026-12-02

The first stable release: from here on, what docs/STABILITY.md lists
only grows within 1.x. New since 0.9.0: saved sessions for ssh, telnet,
serial consoles, RDP and VNC, connected to from inside cnotes; first-time
setup, which checks and installs what the features need; a tutorial of
fifteen lessons and the guide as notes; the `:` command line; word wrap in
the preview; and a release workflow that also publishes to dnf (a Fedora
COPR) and apt (a Launchpad PPA).

### Added (saved SSH sessions)
- Every host note is a saved session, connected to from inside cnotes:
  `S` lists them (host notes and `~/.ssh/config` hosts, last used first,
  with their folders and a mark on those open now), `Enter` or `C`
  (Shift+C, from any list) connects, `e` edits the settings, `n` saves a
  new one from `[folder/][user@]host[:port]`. Inside tmux, connecting
  opens a new window; outside, the session takes the terminal and cnotes
  comes back after.
- A host note remembers how to connect: `host`, `user`, `port`,
  `identity` (key file) and `jump` properties, used by `cnotes ssh NAME`
  too. Each value is checked (names of letters, digits and `. _ -`, a port
  number, a key file; none starting with `-`) and passed to ssh as its own
  argument, so a shared vault cannot slip in an ssh option such as
  ProxyCommand; a bad value stops the connection and names the note.
- Host notes may live in folders under the hosts folder
  (`hosts/work/web01`); cnotes ssh finds them by name.
- Right-click a note in the list (mouse on) for a menu: Connect (host
  notes), Read, Edit, Rename, Delete, each showing its key. Right-click in
  the note's text still copies.

### Added (first-time setup)
- `cnotes setup`: where the notes are (Obsidian's vaults found), the
  editor (those installed, described), mouse, colours, link style, daily
  notes folder and the morning summary time, and the features to be used.
  It checks the programs they need and offers to install the missing ones
  with dnf, yum, apt, zypper, pacman, apk or Homebrew, showing the command
  first and running it through sudo in the terminal. Each answer is chosen
  already (Enter takes it, Left goes back, Esc keeps the rest); it writes
  the config file, changing only those settings. On the software step
  Enter carries on: installing is chosen, never the default.
- It runs by itself the first time cnotes starts with no config file and no
  vault named; "Not now" and "Never ask again" put it off.
- `cnotes setup --check`: each feature, what it needs, whether it is here,
  and the install command (status 1 if something is missing).
- The policy setting `install_offers = off`: setup shows install commands
  and leaves running them to the administrators.

### Added (the tutorial)
- `cnotes tutorial`: fifteen lessons that follow the guide's chapters, each
  step done for real in a practice vault and checked as you go (a box under
  the screen says what to press). Ctrl-T lists them: jump, skip, again,
  close. Where you stopped is kept (`--lesson N`, `--restart`), and it goes
  on when cnotes moves into tmux. The sessions lesson connects to a pretend
  computer; lessons that need tmux offer to install it. Setup's last screen
  starts it.
- `cnotes guide`: the guide as linked notes, a chapter each, generated from
  docs/GUIDE.md (`tools/tutorial_vault.py`).
- The guide: a chapter on the tutorial (its keys and which lesson
  practises which chapter), and each chapter ends with its lesson
  ("Practice it: cnotes tutorial --lesson N").

### Added (everyday)
- Backspace or `[` goes back to the note you jumped from (following a link
  or a backlink, the quick switcher, the task list); `]` goes forward.
- Enter on an attachment (a PDF, an image) opens it, and the Links pane now
  lists the note's web links after its notes (`↗`), which Enter opens too:
  with the new `opener` setting, else `xdg-open` (`open` on macOS). With no
  desktop to open it on, it is copied instead.
- `Y` copies a link to the note under the bar (`[[Title]]`, or Markdown
  with `link_style = markdown`); `Y` again copies its file's path.
- `g`/`G` and Home/End go to the top and end of the focused list.
- `/` in Sessions narrows the list to matching hosts (name, folder or
  address); Esc shows them all again.
- cnotes starts where it was left: the same note, and Sessions if it was
  open (`$XDG_STATE_HOME/cnotes/place-…`, one per vault).

### Added (the : command line)
- `:` runs cnotes commands from inside the interface: `:tutorial` (and
  `:tutorial 8`), `:guide` and `:setup` take the screen and bring you back
  to your notes; `:tasks`, `:check`, `:config`, `:links`, `:backlinks` ...
  show what they print in a box that scrolls like `?` (with no note named,
  the note on screen); `:new`, `:rename`, `:daily`, `:done` ... change the
  notes and read them again; `:help` and `:q`. Tab after `:` lists and
  completes the commands. `:20` and `:5-15` go to lines as before, and `:`
  now opens with no note selected too. Commands run as cnotes with the
  words typed, never through a shell.

### Fixed (the mouse with ncurses 6.6)
- With ncurses 6.6 (Ubuntu 26.04, current Fedora), a click could do
  nothing, and the next click do the last one's work: ncurses can read a
  press and its release together and say so once, and cnotes took only the
  press. Every report waiting is now handled, in order, everywhere the mouse
  is read (the notes, the right-click menu, the key list).

### Changed (reading)
- The preview wraps by word: a word that does not fit goes to the next
  row whole, and a row no longer starts with the space it wrapped at (a
  word longer than the row is still broken at the edge). Clicking,
  selecting, scrolling and the cursor bar follow it.
- A window narrower than 50 columns (cnotes beside a session, a split)
  shows the selected note, the width of the window, instead of "Terminal
  too small"; `j` and `k` still pick the note, and `→` goes into it. Only
  below 20 columns or 6 rows is it too small.
- The guide's notes in the practice vault are one line per paragraph, so
  they reflow to the preview's width.

### Fixed (help)
- The `?` key list scrolls: arrows, `j`/`k`, PgUp/PgDn, Space, `g`/`G` and
  the mouse wheel, with "Keys 12–40 of 58" in its frame. Before, only
  Space went forward, a page at a time; ↑ or `k` closed it, and ↓ on the
  last page did too. Long lines wrap in a narrow window instead of being
  cut off. It now lists `?` and `z` as well.

### Changed (sessions outside tmux)
- `C` in a cnotes running outside tmux no longer hands the terminal to the
  session and waits behind it: cnotes moves into a tmux session of its
  own, `cnotes`, with cnotes at home in window 0 and each connection in a
  window beside it, so several connections can be open at once. An
  existing `cnotes` session is reused. `q` at home closes everything,
  asking first while connections are open.
- A connection's window closes by itself once the connection has ended and
  you have looked and moved on, instead of staying as `(closed)`.

- Each step says what is happening: tmux's bar explains the keys when cnotes
  moves into tmux, the notes beside a connection say how and after how long
  it ended, tmux's bar confirms when its window closes and how many
  connections are still open, and the shell is told on the way out whether
  the session closed or is still running detached.
- A visit's heading is finished when its session ends:
  `## 2026-12-01 22:19 – 22:31 (12 min)`, or `(could not connect)`,
  `(…, connection lost)`, `(…, stopped)`, `(…, ended with status N)`.
  A window that ends with an unusual status is named `(ended N)`.

### Added
- `$`: a shell beside cnotes, in the vault's folder.

### Fixed (the terminal)
- Resizing the terminal while the editor or a session (`C`, `F` outside
  tmux) had it made cnotes take it back too early: when the other program
  finished, the terminal was left in line mode under cnotes, so it seemed
  stuck, clicks showed up as `^[[<0;5;3M`, and Ctrl-C killed it. cnotes
  now waits through resizes, and if anything else puts the terminal in
  line mode it takes it back within a second.
- Killed (Ctrl-C, `kill`, a closed window) or crashing, cnotes left mouse
  reporting on, so scrolling typed characters into the shell: it now turns
  every mouse mode off and gives the shell its screen back.
- RDP and VNC from the UI outside tmux no longer hand over the terminal:
  the result is on the status line, as inside tmux.
- Reading a program's output, and waiting for it, carry on through
  signals instead of stopping short.

### Added (more kinds of session)
- A host note's `protocol` property: `ssh` (the default), `telnet`,
  `serial`, `rdp` or `vnc`. Telnet (`host`, `port`, a `user@`) and serial
  consoles (`device` under `/dev`, `baud`, default 9600; through picocom,
  tio, minicom or screen) run in tmux beside the note like ssh, so `c`,
  runbooks and recording work with them. Telnet is marked unencrypted
  wherever it is shown. RDP and VNC open in a window of their own
  (xfreerdp, sdl-freerdp3, wlfreerdp, remmina or vncviewer) and log the
  visit; cnotes keeps no passwords for them.
- `x11: yes` in a host note adds `ssh -X`.
- `F`, and `cnotes sftp HOST`: sftp with the host note's user, port, key
  and jump host; beside a live session it opens in a pane under it.
- `cnotes connect`, the same command as `cnotes ssh`.
- Settings: `telnet_command`, `serial_command`, `rdp_command`,
  `vnc_command` (empty: the first program found), and `protocols`, the
  kinds of session allowed (a policy can turn telnet off).
- The Sessions view shows each host's protocol; `n` there also takes
  `telnet://`, `rdp://`, `vnc://` and `serial:/dev/x[@baud]`; the
  right-click menu has Files (sftp) for ssh hosts.

### Added
- Packages: an RPM spec, Debian packaging, an Arch PKGBUILD and a Homebrew
  formula (`packaging/`). Tagged releases are built by a workflow that
  publishes the source tarball, an SPDX SBOM, the RPM and the .deb,
  `SHA256SUMS`, and a signed build attestation for each file
  (`gh attestation verify`). CI builds, installs and runs both packages on
  every push. `make dist` makes the same tarball locally, byte for byte.
- docs/STABILITY.md: what stays compatible within a major version
  (commands, options, exit codes, settings, `--json` fields, what is
  written into notes). `make test` checks the `--json` output keeps its
  promised shape.
- `cnotes restore` and `cnotes done` take `--json`, like the other
  commands.

### Fixed
- Data safety: after writing a note, cnotes now also flushes its folder,
  so the change survives a power cut (before, the file's data was on disk
  but the rename that put it in place could be lost). The same goes for
  new notes and folders, deleting, the trash and restoring.
- Data safety: a rename (of a note, or of a property) that cnotes was
  stopped in the middle of (a crash, a power cut, `kill -9`) could leave
  some notes linking to the new name and others to the old. Each now keeps
  a journal while it changes the files; the next cnotes to open the vault
  finishes it and says "finished a change that was interrupted". A
  journal can name only notes inside the vault, not even through a
  symbolic link to a folder elsewhere, so one planted in a shared vault
  cannot move your other files.
  `tests/test_crash.sh` stops each one at every step to check.
- Renaming a property is all or nothing, like renaming a note: if one note
  changed on disk since it was read, nothing is changed (before, the notes
  before it were already rewritten).
- `cnotes ssh` updates the host note from what is on disk, not from the
  copy read when it started.
- Temporary files left by a write that never finished (`*.md.cnotes-tmp`)
  are removed when the vault is opened, once they are an hour old.

### Added (for contributors)
- CONTRIBUTING.md, ROADMAP.md (what is planned and what is left out on
  purpose), issue forms for bugs and ideas, a pull request checklist, and
  a privacy statement in the README: cnotes never uses the network on its
  own.

### Added (accessibility and reach)
- `theme = colorblind` (no red against green) and `theme = mono` (no
  colour); `NO_COLOR` in the environment means mono unless a theme is set.
  Both mark missing links in words, "(missing)", so nothing depends on
  colour alone.
- `key = FROM TO` remaps keys in the lists and the preview (`key = ^n
  down`); a name cnotes does not know is reported.
- macOS: builds with Homebrew's ncurses (found automatically), copies with
  pbcopy, flushes notes with `F_FULLFSYNC` (plain fsync there leaves them
  in the drive's cache). CI builds and tests on macOS and on Alpine (musl).
- On musl (Alpine), whose `stdout` cannot be replaced, command output is
  printed without the terminal filter; see SECURITY.md.

### Changed (speed and memory)
- Large vaults: memory at 100,000 notes went from 610 MB to 266 MB (notes
  are read into buffers their own size; vectors start small), loading from
  1.49 s to 1.25 s (titles are folded once for sorting), searching from
  2.8 s to 2.0 s (ASCII text is compared without decoding), and the UI's
  idle cost from 6% to 0.5% of a CPU (the live-reload check spaces itself
  out by how long it takes). Results and order are unchanged.
- The JSON reader (for `.obsidian` files) refuses a raw control character
  inside a string and a number with no digits, as the JSON standard does.

### Security
- SECURITY.md: how to report a vulnerability privately, response times,
  supported versions, and what cnotes does and does not protect against.
- CodeQL scans the code on every push and weekly.
- cnotes ssh hides secrets before saving a recording or a `c` capture:
  values after `password:`, `token=` and similar labels, private key
  blocks, AWS access keys, bearer, GitHub, GitLab and Slack tokens, JWTs,
  and passwords in URLs become `[redacted]`. `ssh_redact` adds your own
  patterns; `ssh_redact_builtin = off` keeps only yours. An invalid
  pattern stops a recording before it starts rather than saving secrets.
- `ssh_runbooks = off` turns `!` off; `ssh_capture = off` turns `c` off.
- For administrators: `/etc/cnotes/config` sets defaults for everyone;
  `/etc/cnotes/policy` fixes settings that neither a user's config, a
  vault's `.obsidian` files nor a command-line option can change
  (`cnotes config` marks them). A policy that cannot be read stops cnotes
  instead of being skipped. The test switches (`CNOTES_TEST_CRASH`, and
  `CNOTES_SYSCONFDIR` to read these files from elsewhere) exist only in
  test builds, so they are no way around a policy. Like sudo and sshd,
  cnotes refuses these files if anyone but root (or you) could change them
  or their folder, since they can name programs everyone runs.

### Changed
- Building with your own `CFLAGS` or `CPPFLAGS` (as packagers do) keeps
  the flags cnotes needs (`-std=c11`, `-D_POSIX_C_SOURCE`, the
  implicit-declaration error) instead of silently dropping them.

### Changed
- For contributors: the terminal UI, one 3,900-line file, is now eight
  files by job (`ui_tui.c`, `ui_state.c`, `ui_draw.c`, `ui_preview.c`,
  `ui_keys.c`, `ui_mouse.c`, `ui_notes.c`, `ui_ssh.c`) sharing `ui_app.h`,
  and its longest functions (drawing the screen and the preview, normal-mode
  keys, the mouse, the main loop, `cnotes ssh`) are split into small named
  parts. Nothing changes on screen; docs/HACKING.md maps the files.
- Drawing and wrapping the preview take about 18% fewer instructions
  (plain ASCII text skips the Unicode width check).

### Fixed
- cnotes ssh: a host that never answers (often a firewall dropping the
  connection, as with loopback on WSL) left the SSH side blank for about two
  minutes, looking connected. It now says "Connecting to HOST..." at once,
  plain `ssh` gives up after 15 seconds unless `~/.ssh/config` or the
  command line sets `ConnectTimeout`, and Ctrl-C shows the error instead of
  closing the side. When the session ends the tmux window is renamed
  `HOST (closed)`, `(failed)` or `(stopped)` instead of still showing the
  host as if connected. The message is left out of session logs and `c`.
- Security: error messages, like normal output, print control characters
  from note names as `?` on a terminal; reminders pass `--` before the task
  text to notify-send, so a task starting with `-` isn't read as an option;
  excluded-files patterns with back-references (which can take
  exponential time, and may come from a vault's own settings) are refused;
  folders more than 128 deep and `.md` files over 64 MB are not read.
- Renaming is all or nothing: every note that links to the renamed one is
  written beside itself first, and only when all of them worked do they
  replace the old ones; if anything fails, including the rename itself,
  nothing is left changed.
- Renaming a note no longer writes over edits made to the notes that link to
  it since cnotes read them (in Obsidian or an editor while the terminal UI
  stayed open). It stops, changes nothing and asks you to reload.
- Renaming a note in a deeply nested folder could cut the new name short
  silently; it now says the path would be too long. The same goes for a new
  note's name.
- A note's title or text can no longer send escape sequences to your
  terminal through `cnotes list`, `search`, `tasks` and the other commands:
  control characters print as `?` on a terminal (pipes and `--json` are
  unchanged).
- Runbooks: the box before `!` sends commands now shows every command in
  full, wrapping long ones, and refuses a command with a control character
  in it, which could otherwise act unseen. A block too long for the window
  asks you to select part of it.
- Writing a note now flushes it to disk before it replaces the old one, and
  never writes through a link left at the temporary file's name.
- Reminders work when `~/.local` doesn't exist yet.

### Added
- **Changes made elsewhere show up by themselves.** When the notes change on
  disk (Obsidian, a sync, another program), the terminal UI quietly reloads within
  about two seconds, once the files have stopped changing, and keeps the
  note, pane and place you were reading. It costs a `stat` per file a
  second and reads nothing; `auto_reload = off` turns it off.
- **Excluded files.** Obsidian's "Excluded files" (`userIgnoreFilters`), or
  `exclude = Archive/` lines (`/.../` for a regular expression): search
  leaves those notes out, the quick switcher lists them last and they are
  not unlinked mentions, as in Obsidian. They stay in the list and their
  links work.
- **`u` undoes more than one delete:** each press brings back the one
  before, for everything deleted this session (up to 50).
- **Markdown links.** `[text](Note.md)`, `[text](../folder/My%20Note.md#Heading)`
  and `[text](<My Note.md>)` are links like `[[wikilinks]]`: in the Links and
  Backlinks panes, followed with Enter, coloured in the preview, embedded
  with `![](Note.md#Heading)` on a line of its own, reported by `cnotes
  check` and updated when a note is renamed (spaces as `%20`). They are
  looked for relative to their note first, as Obsidian does; links to
  websites are left alone. `L` writes Markdown links when Obsidian's
  "Use [[Wikilinks]]" is off, or with the new `link_style = markdown`.
- `CNOTES_LOG=/path` writes a debugging log: the terminal and mouse cnotes
  found, mouse reports, keys other than letters, and every program it ran
  with how it ended.
- `cnotes dump` also shows each property with its line and type, and links
  to headings and blocks.
- `make fuzz` runs random notes through every parser with sanitizers on;
  `make coverage` shows which lines the tests run. CI runs the fuzzer.
- docs/HACKING.md: how the code fits together, how to test and debug it,
  and checklists for adding a setting, command or key.

## [0.9.0] - 2026-11-30

Read, select and copy straight from the preview, with the keyboard or the
mouse; take notes beside an SSH session, capture its screen and run runbook
commands in it; and get deleted notes back.

### Added

**Notes while you SSH**
- `cnotes ssh HOST [ssh args]` opens the session in tmux, to the right of
  cnotes (`ssh_side = left` swaps them), which shows the host's note
  `hosts/HOST`: made on the first visit with `host` and `last_connected`
  properties, with a dated heading added on every visit. If ssh can't
  connect, its side stays open with the error until Enter.
- `cnotes ssh` alone lists the hosts in `~/.ssh/config` and those with notes;
  bash and zsh complete them, `user@` included.
- Beside the session, `c` adds its screen to the host's note as a code block.
- Runbooks: `!` runs the code block under the bar (or the selected lines) in
  the session, after a box shows the commands and the host; only `y` sends
  them. `$ ` prompts and `#` comments are left out.
- `--record` (or `ssh_record = on`) keeps the whole session as plain text in a
  note under `hosts/logs`, linked from the visit.
- New settings: `ssh_folder`, `ssh_command`, `ssh_record`, `ssh_side`.

**Reading and copying in the preview**
- `→` (or `l`) moves into the note's text, where a bar marks the current line:
  the arrows move it and the text follows, as do PgUp/PgDn, Space and
  Home/End; `←` or Esc goes back. `z` makes the note fill the window.
- `y` copies the whole note as in its file; `v` selects lines from the bar,
  which `y` copies as written in the file (a property row as `name: value`).
- `:20` jumps to line 20, `:5-15` selects lines 5 to 15. `+` keeps the
  selection as a chunk, in its own colour, and `y` then copies all kept chunks
  with a blank line between them; `:5-15 20-25 40` keeps several at once.
- `#` turns line numbers on and off (the file's numbering, as in Vim), and
  Vim follows: cnotes passes the choice as `CNOTES_LINE_NUMBERS` and the
  plugin sets `number`. `line_numbers = on`, or Obsidian's *Show line
  number*, starts with them on.
- The mouse: drag over the text to select exactly those characters, copied
  when you let go; double-click copies a word (a path or an address counts as
  one). Click a note to show it, double-click to open it; the wheel scrolls
  the pane under the pointer. `Ctrl-C` or a right-click copies the selection
  again; with nothing selected `Ctrl-C` still quits. Shift+drag is still the
  terminal's own selection, and `mouse = off` leaves the mouse to it.
- Copying uses the new `clipboard` setting, else wl-copy, xclip or xsel, else
  the terminal (OSC 52); when only the terminal could be asked, the message
  names the tool to install for the desktop.

**Getting notes back**
- `u` undoes the last delete. `T` opens the trash: deleted notes, newest
  first, with the selected one in the preview; Enter puts it back where it was
  (a box shows the path, which can be changed, with Tab completing folders),
  and `D` deletes it for good after asking. Restoring a note makes the links
  to it work again.
- `cnotes trash [--json]` lists deleted notes; `cnotes restore NOTE [AS]
  [--dry-run]` puts one back. Both are in the shell completion.

### Changed
- Faster: loading a vault reads each note's links in one pass instead of
  two and skips straight to the characters that matter (5 times fewer
  instructions; 10,000 notes load in about 0.25 s instead of 0.46 s).
  Moving between notes in the UI no longer waits for the unlinked
  mentions, which scan every note: they're found once the keys pause
  (from about 110 ms per move to under 3 ms). An idle UI draws nothing and
  looks at the files every two seconds (under 1% CPU on 10,000 notes).
- The key list (`?`) shows as much as fits, and Space shows the rest, instead
  of cutting off the bottom in a short window.
- `Tab` now also stops at the note's text: notes, text, backlinks, links.
- After a delete, the message says how to undo it rather than where the file
  went.
- CI also runs cnotes ssh and the mouse through a real tmux, on Ubuntu and
  Fedora.

### Fixed
- Line numbers in the preview no longer take on the colour of the text
  beside them.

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

[Unreleased]: https://github.com/rlaroseII/cnotes/compare/v1.3.0...HEAD
[1.3.0]: https://github.com/rlaroseII/cnotes/releases/tag/v1.3.0
[1.2.0]: https://github.com/rlaroseII/cnotes/releases/tag/v1.2.0
[1.1.0]: https://github.com/rlaroseII/cnotes/releases/tag/v1.1.0
[1.0.0]: https://github.com/rlaroseII/cnotes/releases/tag/v1.0.0
[0.9.0]: https://github.com/rlaroseII/cnotes/releases/tag/v0.9.0
[0.8.0]: https://github.com/rlaroseII/cnotes/releases/tag/v0.8.0
[0.7.0]: https://github.com/rlaroseII/cnotes/releases/tag/v0.7.0
[0.6.1]: https://github.com/rlaroseII/cnotes/releases/tag/v0.6.1
[0.6.0]: https://github.com/rlaroseII/cnotes/releases/tag/v0.6.0
