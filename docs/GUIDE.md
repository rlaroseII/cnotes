# cnotes: a beginner's guide

This guide takes you from a fresh install to a working set of linked notes in
about fifteen minutes. You only need to know how to open a terminal and type a
command. For the complete reference, see `man cnotes`.

**Rather learn by doing?** `cnotes tutorial` teaches the same things in
short lessons, inside cnotes, on a vault of practice notes: a box
at the bottom of the screen says what to press and moves on once you have.
Each chapter below ends with the lesson that practises it. When you are done,
this guide is in the practice vault too, a note per chapter: `cnotes guide`.
See [Learning with the tutorial](#learning-with-the-tutorial).

- [The idea in one minute](#the-idea-in-one-minute)
- [Learning with the tutorial](#learning-with-the-tutorial)
- [1. Install](#1-install)
- [2. Create your vault](#2-create-your-vault)
- [3. Pick an editor](#3-pick-an-editor)
- [4. Your first note](#4-your-first-note)
- [5. Link two notes](#5-link-two-notes)
- [6. Tags and properties](#6-tags-and-properties)
- [7. Finding things](#7-finding-things)
- [8. Daily notes](#8-daily-notes)
- [9. Tasks and reminders](#9-tasks-and-reminders)
- [10. Templates](#10-templates)
- [11. Folders, renaming and deleting](#11-folders-renaming-and-deleting)
- [12. Settings](#12-settings)
- [13. Using cnotes from scripts](#13-using-cnotes-from-scripts)
- [14. Using it with Obsidian](#14-using-it-with-obsidian)
- [15. Notes while you SSH](#15-notes-while-you-ssh)
- [Troubleshooting](#troubleshooting)
- [Cheat sheet](#cheat-sheet)

## The idea in one minute

- A **vault** is just a folder. Every note is a plain text file in it ending in
  `.md` (Markdown). There is no database and nothing to import or export.
- Notes connect with **links**: writing `[[Groceries]]` inside a note links to
  the note called `Groceries`.
- Every note also shows its **backlinks**: the notes that link *to* it. That is
  what makes a pile of notes into a web you can wander through.

cnotes shows you that web in the terminal. When you want to write, it opens the
note in your usual text editor, and when you save and close the editor you are
back in cnotes.

## Learning with the tutorial

```sh
cnotes tutorial
```

The tutorial runs in its own vault of practice notes (your notes are not
touched), so try anything. It walks you through, one step at a time:

- Each lesson opens with a card: what it is about and what you will
  practise. `Enter` begins; it ends with a card of what you practised,
  where the guide says more, and what is next.
- Each lesson starts from the same place (the notes list, its first note),
  and the list shows only the practice notes, not the guide's chapters.
- The box under the screen says what to press; the keys stand out. Where
  to do it lights up: the pane gets a ▶ and its title is lit, the note or
  link to go to gets a ▶, and the key is lit in the bar at the bottom.
- When it sees you do it, the step is ticked (✓) and the next one comes.
  The dots on the box's bottom edge are the lesson's steps.
- A key that is not the step's still does what it does, and the box says
  what the step wants instead (and that `Esc` comes back, if it opened
  something). After a few, it says how to go on without the step.

| Key | In the tutorial |
|---|---|
| `Ctrl-T` | the lessons, ticked when done: `Enter` jumps to one, `n` goes on to the next step, `s` skips this lesson, `r` starts it again, `x` closes the box, `Esc` goes back |
| `q` | asks first; `y` leaves cnotes, and `cnotes tutorial` picks up at the same step |

| Lesson | Practises | Chapter |
|---|---|---|
| 1. Moving around | `j` `k` `g` `G`, `Tab`, `?` | [The idea in one minute](#the-idea-in-one-minute) |
| 2. Reading a note | `→`, `v`, `y`, `z`, `←` | [4. Your first note](#4-your-first-note) |
| 3. Your first note | `n`, `e`, `R`, `D`, `u` | [4. Your first note](#4-your-first-note) |
| 4. Links | the Links and Backlinks panes, `Backspace`, `]`, `Y` | [5. Link two notes](#5-link-two-notes) |
| 5. Finding things | `o`, `/`, `#tag`, `t` | [7. Finding things](#7-finding-things) |
| 6. Tags and properties | `p`, tags in properties | [6. Tags and properties](#6-tags-and-properties) |
| 7. A web of notes | links to headings and lines, Backlinks, `L` to link a mention, a link before its note | [5. Link two notes](#5-link-two-notes) |
| 8. Tags and searches together | nested tags, one search of tags, properties and tasks | [7. Finding things](#7-finding-things) |
| 9. Daily notes | `d` | [8. Daily notes](#8-daily-notes) |
| 10. Tasks | `a`, `x` | [9. Tasks and reminders](#9-tasks-and-reminders) |
| 11. Templates | `N` | [10. Templates](#10-templates) |
| 12. Folders and the trash | folders, `D`, `T` | [11. Folders, renaming and deleting](#11-folders-renaming-and-deleting) |
| 13. Settings | the config file, `#` | [12. Settings](#12-settings) |
| 14. A terminal beside your notes | `$` (needs tmux) | [15. Notes while you SSH](#15-notes-while-you-ssh) |
| 15. Scripts and Obsidian | the commands, `:` inside cnotes, `:subnet`, the cheat sheet | [13. Using cnotes from scripts](#13-using-cnotes-from-scripts) |
| 16. Sessions | `S`, `n`, `C`, on a pretend computer (needs tmux) | [15. Notes while you SSH](#15-notes-while-you-ssh) |
| 17. The guide is yours | Start here | this guide |

Then the admin sections: sessions of every kind, commands, your fleet, the
network tools and the help desk. Nothing in them touches a real network:
the lab's hosts answer from the pretend computer, and a practice listener
and TLS server run on this computer while their lesson does.

| Lesson | Practises | Chapter |
|---|---|---|
| **Sessions and protocols** | | |
| 18. Every kind of session | session notes for ssh, telnet, serial, RDP and VNC; `:connect --dry-run` | [Consoles, telnet, RDP and VNC](#consoles-telnet-rdp-and-vnc) |
| 19. Inside a session | `C`, `c` to capture the screen, `!` to send a note's commands (needs tmux) | [Saved sessions](#saved-sessions-connect-from-inside-cnotes) |
| **Running commands** | | |
| 20. Commands on this computer | `!` with no session, `Ctrl-C`, the output kept | [Runbooks, step by step](#runbooks-step-by-step) |
| 21. Runbooks, step by step | `:runbook`: run, skip, the run recorded | [Runbooks, step by step](#runbooks-step-by-step) |
| **Your fleet** | | |
| 22. Your inventory | `:import csv`, `S`, `:inventory`, warranty tasks | [Your inventory](#your-inventory-hosts-in-bulk) |
| 23. Many hosts at once | `:fanout`, `:backup`, `:backup-diff` | [Configuration backups](#configuration-backups) |
| 24. Snapshots | `:snapshot`, `:snapshot-diff` | [Snapshots of any command](#snapshots-of-any-command) |
| **Network tools** | | |
| 25. Subnets and sweeps | `:subnet --split`, `:scan`, `--add` | [Finding hosts](#finding-hosts-a-subnet-sweep) |
| 26. Certificates | `:certs`, renewal tasks (needs openssl) | [Certificates](#certificates-that-are-about-to-end) |
| **The help desk** | | |
| 27. A work log and tickets | `:log`, `:ticket`, `--spent`, `--copy`, `--close`, `:tickets` | [A work log, and tickets](#a-work-log-and-tickets) |
| 28. Snippets | `:snip` | [Snippets](#snippets-canned-replies) |
| **On a schedule** | | |
| 29. Every night, by itself | the cron lines for backups, snapshots, certs and status | [Configuration backups](#configuration-backups) |
| **Spreadsheets and reports** | | |
| 30. Your inventory as a spreadsheet | `--xlsx` on any list, `:inventory --template` | [Spreadsheets and reports](#spreadsheets-and-reports) |
| 31. From Excel back to notes | `:import csv --replace`, `--dry-run` | [Spreadsheets and reports](#spreadsheets-and-reports) |
| 32. Tables, reports, timesheets | `:table`, `:report --xlsx`, `:timesheet` | [Spreadsheets and reports](#spreadsheets-and-reports) |
| **Databases** | | |
| 33. A database's note | `protocol: sqlite`, `:sql`, `--save`, read-only notes (needs sqlite3) | [Databases](#databases) |
| 34. Tables as notes | `:import schema`, foreign keys as links | [Databases](#databases) |
| 35. When the schema changes | `:snapshot` of a schema, `--write`, `:snapshot-diff` | [Databases](#databases) |
| **Shift tools** | | |
| 36. Passwords stay in your manager | `secret:`, `:secret --check` (needs pass) | [Passwords from your password manager](#passwords-from-your-password-manager) |
| 37. The handoff | `:handoff`, `--save` | [The shift's handoff](#the-shifts-handoff) |
| 38. A change, recorded | `:change ID HOSTS`, `--close` | [Change records](#change-records) |
| 39. Publish a folder | `:publish FOLDER --to DIR`, `publish: false` | [Publishing a folder as a website](#publishing-a-folder-as-a-website) |
| **Everywhere** | | |
| 40. Your notes on every computer | `:sync setup`, `:sync`, a second computer, a conflict and its copy (needs git) | [The same notes on every computer](#the-same-notes-on-every-computer) |

`cnotes tutorial --lesson 8` starts at lesson 8; `--restart` starts again
from lesson 1 with the practice notes as new (notes you added there stay).
Lessons 14, 16 and 19 need tmux, 26 openssl, 33 to 35 sqlite3, and 36 pass: if one is missing, the
lesson says so and offers to install it, as setup does (`i`; it shows the command, and sudo
asks for your password).

**The playground.** `cnotes playground` (or `p` in the `Ctrl-T` menu, or
`:playground`) opens the same practice vault with no lessons and everything
they use ready at once: the pretend computer, the lab of four hosts, the
shop's database (with sqlite3), a practice password store (with pass), and
the practice notes to link and publish. Its `Playground` note lists what to
try. Break anything: `cnotes playground --reset` puts back what the lessons
make, and keeps your own notes, the Playground note and your place in the
lessons. Write ideas for cnotes in the Playground note as you go.

When you finish, the practice vault stays: its `Guide` folder is this guide,
a note per chapter, linked in order from `Start here`. `cnotes guide` opens
it there whenever you want to look something up; `cnotes guide 9` (or
`cnotes guide tasks`) opens it at that chapter.

**Help while you work.** Press `?` anywhere in cnotes for Help: a topic for
each thing cnotes does (links, tasks, search, printing, sessions, snapshots,
changes, databases, reports, sync, Vim, settings, the keys...) and, for each,
examples you can use as they are. It
looks the same wherever you press it, and opens on the topic you looked at
last.

- `j` and `k` move through the topics; `Tab` (or `Enter`) goes into the
  examples, `Shift-Tab` back.
- `/` finds an example: `/due` leaves the topics and examples that mention
  "due". `Esc` clears it; `Esc` again, `q` or `?` closes Help.
- `Enter` uses the example under the bar. Text for a note asks which note it
  goes into: type a new title and the note is made, or an existing note's
  (`Tab` completes); `Esc` goes back to Help. `A` puts it into the note you
  were on instead. Either way it goes at the note's end and is shown there
  selected; properties (between `---` lines) go into the note's own, leaving
  the ones it has. A search is searched for. Anything else (a key, a
  command, a line for the settings file, keys for Vim) is copied. Dates in the examples are real ones: "due tomorrow" shows
  tomorrow's date.
- `y` copies the example instead. With the mouse, a click selects an
  example, a drag copies the text it covers and a double-click copies a
  word, as in a note's text.
- The last line of each topic opens this guide at its chapter.

From a shell, `cnotes help` lists the topics and `cnotes help tasks` prints
one; inside cnotes, `:help tasks` opens it.

## 1. Install

You need a C compiler, `make`, `git`, and the ncurses library:

```sh
sudo dnf install gcc make git ncurses-devel        # Fedora, RHEL
sudo apt install gcc make git libncurses-dev       # Debian, Ubuntu
```

Then download, build and install:

```sh
git clone https://github.com/rlaroseII/cnotes.git
cd cnotes
make
sudo make install
```

No `sudo` rights? Use `make install PREFIX=~/.local` instead, and make sure
`~/.local/bin` is on your `PATH`.

Check it worked:

```sh
cnotes --version
```

## 2. Create your vault

The first time you run plain `cnotes`, it offers a short **setup**: where
your notes should live (it finds your Obsidian vaults), which editor to use,
a few choices about how it looks, and which features you want. It then
checks that the programs those features need are installed and offers to
install what's missing, showing the command first. Each question has its
answer chosen already, so Enter all the way through is fine; `cnotes setup`
runs it again any time, and `cnotes setup --check` just checks the programs.

To do it by hand instead, make a folder for your notes and open it:

```sh
mkdir -p ~/notes
cnotes ~/notes
```

The screen is empty for now: *"No notes here. Press n to create one."* Press
`q` to quit whenever you like; nothing is lost, because every change is saved in
the files themselves.

So that plain `cnotes` always opens this vault, add this line to the end of
`~/.bashrc`, then open a new terminal:

```sh
export CNOTES_VAULT=~/notes
```

## 3. Pick an editor

cnotes uses your terminal's text editor for writing. If you have never set one,
it uses **nano**, which shows its keys along the bottom of the screen. The two
you need: `Ctrl-O` then `Enter` saves, `Ctrl-X` closes.

Prefer something else? Set it in `~/.bashrc` (for example `export EDITOR=vim`)
or in the settings file described in [section 12](#12-settings).

### Vim: completion as you type

If you use Vim, install the cnotes plugin once, from the folder where you
built cnotes (**without** `sudo`; it goes into your own `~/.vim`):

```sh
make install-vim
```

Then, while writing a note in Vim:

- type `[[` and a list of your notes appears; keep typing to narrow it,
  `Enter` picks one and closes the link: `[[Groceries]]`;
- `[[Groceries#` lists that note's headings, `[[Groceries#^` its
  [block ids](#links-to-a-heading-or-a-line), and `[[#` the headings of the
  note you are writing;
- after a space, `#` lists your tags.
- between the `---` lines at the top ([properties](#properties)), starting
  a line lists the property names your vault already uses; picking one adds
  `: ` and lists the values that property has elsewhere (`true`/`false` for a
  checkbox, today's date for a date). After `- ` in a list, the same.

Aliases are listed too, pointing to their note; picking one writes
`[[Groceries|shopping list]]`, as Obsidian does. `Ctrl-N` and `Ctrl-P` (or the
arrow keys) move through a list, `Esc` closes it. It works in notes cnotes
opens for you, and in any note inside a vault Vim opens on its own. `:help
cnotes` lists the settings, and `make uninstall-vim` removes it. Neovim users:
`make install-vim VIMDIR=~/.local/share/nvim/site`.

## 4. Your first note

1. In cnotes, press `n`. A **New note** box opens in the middle of the screen.
2. Type `Welcome` and press `Enter`.
3. Your editor opens a new file, `Welcome.md`, which already starts with the
   heading `# Welcome`. Below it, write:

   ```markdown
   This is my first note.

   Shopping: [[Groceries]] #home
   ```

4. Save and close the editor.

   Changed your mind? Leave without saving (`:q!` in Vim, `Ctrl-X` then `N` in
   nano) and the note is not kept: cnotes made the file for the editor, and
   removes it again when nothing was saved in it.

You are back in cnotes, with `Welcome` in the list on the left and its text on
the right. Here is the screen with a few more notes in it:

![The cnotes screen](screenshots/main.png)

| Area | What it shows |
|---|---|
| Left: **Notes** | every note in the vault; `j`/`k` or the arrow keys move |
| Top right | the selected note: its name, its tags, then its text |
| Bottom right: **Backlinks** | notes that link to this one |
| Bottom right: **Links** | notes this one links to; red means "doesn't exist yet" |
| Bottom line | the most useful keys, or messages |

The preview colours Markdown so it is easy to scan: headings (`#`), `**bold**`,
`*italic*`, `` `code` ``, lists and `[[links]]`. The symbols stay visible,
because that is exactly what is in the file. Tables are the exception: a
`| a | b |` table is drawn as a box, header in bold, its columns fitted to
the pane (long cells wrap). `y` on a row still copies the row as written.

### Reading and copying without opening the editor

Press `→` (right arrow) to move into the note's text; its name lights up,
a bar marks the line you are on, and the bottom line lists the keys. There:

- `↑` `↓` move the bar a line (the text scrolls to follow it), `PgUp` `PgDn`
  (or `Space`) a page, `Home` `End` jump to the top and bottom;
- `y` copies the whole note to the clipboard, exactly as it is in the file;
- `v` starts selecting at the bar: move with `↑` `↓`, then `y` copies those
  lines (`Esc` cancels);
- `:` picks lines by number: `:20` jumps to line 20, `:5-15` selects lines 5
  to 15, ready for `y`. The numbers are the file's, as Vim counts them;
- `+` keeps the selection (or the line under the bar) as a chunk, shown in
  its own colour, so you can pick another piece of the note, the way Ctrl-click
  works elsewhere. `y` then copies all the kept chunks, top to bottom, with a
  blank line between them. `+` on a kept chunk drops it; `Esc` drops them all;
- `:5-15 20-25 40` keeps those three chunks at once (spaces between them,
  because `:5,15` means lines 5 to 15, as in Vim);
- `#` turns line numbers on and off, here and in Vim (below);
- `z` makes the note fill the window, with no lists or borders, so you can
  also select text with the mouse as you would in any terminal; `z` or `Esc`
  comes back;
- `Enter` opens the note in your editor, and `←` goes back to the list.

`PgUp` and `PgDn` scroll the note from the list too, without moving in, and
`:` works from the list as well.

![Line numbers on, lines 9 to 11 picked with :9-11](screenshots/preview.png)

**With the mouse.** Drag over any part of the note's text, even half a line or
a single IP address, and it is highlighted and copied as soon as you let go;
the bottom line shows what was copied. `Ctrl-C` or a right-click copies the
highlighted text again, and `Ctrl-C` copies a `v` selection too; with nothing
selected, `Ctrl-C` still quits. Double-click a word to copy just that
word (a path like `/etc/nginx/nginx.conf` counts as one word). Property rows
copy as `name: value`. Elsewhere, click a note to show it, double-click to
open it, and use the wheel to scroll whatever is under the pointer.

Your terminal's own selection is still there: hold **Shift** while you drag,
and Shift+right-click opens the terminal's menu.

**Beside a shell.** When a shell shares the window (`$`, or a session's
terminal), the two sides are tmux panes. On the cnotes side the mouse works
as above. On the shell side the terminal does the selecting, and it knows
nothing of panes: a drag takes whole rows, across both sides. Give tmux the
mouse and a drag stays inside its own side, copied when you let go. Make
`~/.tmux.conf` read:

```
set -g mouse on
set -g set-clipboard on
bind -T copy-mode    MouseDragEnd1Pane send -X copy-pipe-and-cancel 'if command -v wl-copy >/dev/null; then wl-copy; elif command -v xclip >/dev/null; then xclip -selection clipboard; else clip.exe; fi'
bind -T copy-mode-vi MouseDragEnd1Pane send -X copy-pipe-and-cancel 'if command -v wl-copy >/dev/null; then wl-copy; elif command -v xclip >/dev/null; then xclip -selection clipboard; else clip.exe; fi'
```

then run `tmux source-file ~/.tmux.conf` (or start tmux again).
`tmux show -g mouse` says whether it is on. The copy goes to `wl-copy`,
`xclip` or, under WSL, Windows' `clip.exe`, whichever is there. With it, the
wheel scrolls the shell's history, and Shift-drag still gives you the
terminal's selection. Without it, `Ctrl-b z` makes the shell's side fill the
window for a moment, so a drag takes only its text; `Ctrl-b z` again to come
back.
If you prefer the terminal to have the mouse all the time, set `mouse = off`
([section 12](#12-settings)).

Line numbers count the file's lines, properties included, so line 20 here is
line 20 in Vim. Lines that only the preview shows, like the text of an embed,
have no number. Copying lines copies them as written in the file: a property
row comes out as `status: active`, not as the table shows it.

When cnotes opens a note in Vim it passes your choice along, so Vim shows
numbers exactly when the preview does (with the Vim plugin installed,
`make install-vim`). `:set number!` in Vim still turns them on and off there.
To start with numbers on, set `line_numbers = on` ([section 12](#12-settings));
Obsidian's *Show line number* setting does the same.

Copying uses your desktop's clipboard tool: `wl-copy` on a Wayland desktop
(Fedora's usual GNOME or KDE), `xclip` or `xsel` on an X11 one (MATE, Xfce,
Cinnamon). If none is installed, cnotes asks the terminal to do it, which
many terminals support but GNOME Terminal and MATE Terminal don't. Not sure
which you have? `echo $XDG_SESSION_TYPE` prints `wayland` or `x11`; then
`sudo dnf install wl-clipboard` or `sudo dnf install xclip`. Another tool can
be set with `clipboard = …` in the settings ([section 12](#12-settings)).

### Spelling

`:spell` lists the words of the note on screen that your spelling checker
does not know, with suggestions and where they are (`cnotes spell NOTE`
from a shell). cnotes has no dictionary of its own: it uses hunspell or
aspell, whichever is installed (`sudo dnf install hunspell hunspell-en-US`).
What is not prose is left out: the frontmatter, code, links' targets, web
addresses, tags, and words with digits or slashes (IP addresses, ticket
numbers, paths). A word that is right (a name, a product) goes in the
vault's `.spelling` file with `:spell --add Zorbetta`, one per line, and is
left alone after. `spell_lang` in the settings picks the dictionary
(`en_GB`, `de_DE`); by default it follows `LANG`. Your editor checks as you
type (`:set spell` in vim); `:spell` is for a note you are about to share or
publish.

### Printing

`:print` prints the note on screen, laid out for paper: the title on top,
headings underlined, lists and tasks indented, tables in columns, code
indented, callouts and quotes behind a bar, a link as its words (a web
link with its address after them), and no frontmatter. Select lines first
(`v`, or `:5-15`) and only those are printed. From a shell: `cnotes print
NOTE`, with `--printer NAME`, `--copies N` and `--lines 12-40`; `cnotes
print --list` lists the printers, and `--dry-run` shows the text without
printing it.

cnotes has no printing of its own: it hands the text to CUPS (`lp`, else
`lpr`; `sudo dnf install cups`), and under WSL, with neither, to Windows'
printers. For the note as a page (fonts, images, real tables), `--browser`
opens it in your browser, which asks to print it as it opens; with no
desktop, it says where the page is.

> **Practice it:** lessons 2 and 3 (`cnotes tutorial --lesson 2`), then
> `:print --dry-run` on any note.

## 5. Link two notes

Your note links to `[[Groceries]]`, which doesn't exist yet, so it shows **red**
in the Links pane. Following the link creates it:

1. Press `Shift-Tab` (hold `Shift`, press `Tab`). The highlight jumps from the
   note list back to **Links**, the last pane. (`Tab` goes forward through the
   panes: the note list, the note's text, **Backlinks**, **Links**;
   `Shift-Tab` goes backward.)
2. `Groceries` is selected. Press `Enter`.
3. cnotes creates `Groceries.md` and opens it in your editor. Add a line such
   as `- milk`, then save and close.

Now `Groceries` is selected, and its **Backlinks** pane lists `Welcome`. You
never wrote anything in Groceries about Welcome; cnotes found the link the other
way round. Press `Enter` on a backlink to jump to that note.

Below the backlinks, dimmed, come **unlinked mentions**: places where another
note says "groceries" in plain words without linking to it. They are worth a
look: often a link belongs there. Select one and press `Enter` to see it in its
note, or `L` to turn the words into a link, `[[groceries]]`, right there. The
pane's title counts them: `Backlinks (1) + 2 unlinked`.

Other ways to write a link:

| You write | It links to | It reads as |
|---|---|---|
| `[[Groceries]]` | the note `Groceries` | Groceries |
| `[[groceries]]` | the same note: case doesn't matter | groceries |
| `[[Groceries\|shopping list]]` | `Groceries` | shopping list |
| `[[Groceries#Monday]]` | the `## Monday` heading in `Groceries` | Groceries#Monday |
| `[[Groceries#^milk]]` | the line in `Groceries` that ends with `^milk` | Groceries#^milk |
| `[[#Monday]]` | the `## Monday` heading in this note | #Monday |
| `[[recipes/Soup]]` | `Soup` in the `recipes` folder | recipes/Soup |
| `[[../recipes/Soup]]` | `Soup` in the `recipes` folder beside this note's folder | ../recipes/Soup |
| `[[./Soup]]` | the `Soup` in this note's own folder, not another one | ./Soup |

Inside a Markdown table, write the `|` as `\|` so it doesn't end the table
cell: `[[Groceries\|shopping list]]`. cnotes understands both forms.

A link inside a comment (`%%[[Draft]]%%`, or `<!-- -->`), inside `code`, or
written `\[[Draft]]` is not a link, so `check` doesn't call it broken.
Names match without their accents in the quick switcher: `cafe` finds
`Café`.

**Markdown links work too.** Obsidian can write links the standard Markdown
way instead (Settings → Files and links → "Use [[Wikilinks]]" off), and
cnotes follows those just the same:

| You write | It links to |
|---|---|
| `[shopping list](Groceries.md)` | `Groceries` |
| `[soup](recipes/Soup.md)` | `Soup` in the `recipes` folder |
| `[Ann](../people/Ann%20Lee.md)` | `Ann Lee`, a folder up from this note (`%20` is a space) |
| `[Ann](<../people/Ann Lee.md>)` | the same, with the spaces left in |
| `[Monday](Groceries.md#Monday)` | the `## Monday` heading in `Groceries` |
| `![](Groceries.md#Monday)` | the same heading, shown in place (an embed) |

A Markdown link is looked for next to the note first, then by name, as
Obsidian does. Links to websites (`[site](https://...)`) are not notes:
the Links pane lists them after the note's other links, marked `↗`, and
Enter opens one in your browser (an attachment, such as a PDF or an image,
opens the same way, in its own program). Note links show in the Links and
Backlinks panes, `cnotes check` reports broken
ones, and renaming a note updates them, spaces encoded as `%20`. When
Obsidian is set to Markdown links, `L` writes the new link that way too, or
set `link_style = markdown` ([section 12](#12-settings)).

Following links takes you from note to note; **Backspace** (or `[`) takes
you back the way you came, and `]` forward again. `Y` copies a link to the
note you're on (`[[Groceries]]`), ready to paste into another note, a
ticket or a chat; press `Y` again for the file's path.

### Links to a heading or a line

Following `[[Groceries#Monday]]` opens Groceries scrolled to its `## Monday`
heading. The Links pane lists each heading separately, so `Groceries#Monday`
and `Groceries#Friday` are two entries. Case and punctuation in the heading
don't matter: `[[Groceries#monday list]]` finds `## Monday: list`.

To link to one line rather than a heading, end that line with a space, `^`
and a short name of your choosing (letters, digits and `-`):

```markdown
- oat milk, the blue carton ^milk
```

`[[Groceries#^milk]]` then links to exactly that line.

### Showing one note inside another

Put `!` in front of a link, on a line of its own, and the preview shows that
note's text right below it, marked with a bar:

```markdown
![[Groceries]]
![[Groceries#Monday]]
![[Groceries#^milk]]
```

The first shows the whole note, the second just the Monday section (up to the
next heading of the same size), the third just that line. This is how
Obsidian embeds work; the text stays in Groceries, so editing it there
changes what every note embedding it shows.

If you rename a heading, links to it break: `cnotes check` lists them
([section 13](#13-using-cnotes-from-scripts)).

### Pictures and files

A picture or a file in a note is a file in the vault plus a link to it:
`![[photo.png]]` shows it in place in Obsidian, `[[report.zip]]` just links
it. cnotes puts them in for you:

- **A screenshot:** take it (it goes on the clipboard), then press `Ctrl-V`
  in cnotes. The picture is saved in the vault as
  `Pasted image 20261217143012.png`, as Obsidian names one, and
  `![[Pasted image 20261217143012.png]]` goes at the end of the note on
  screen, selected. `P` does the same, for terminals that keep `Ctrl-V` for
  their own paste (Windows Terminal does). A file copied in a file manager
  pastes the same way.
- **A file:** copy it in your file manager and paste it with your
  terminal's paste key (`Ctrl-Shift-V`), or drag it onto the terminal.
  cnotes sees a file's name and asks whether to attach it; `y` does. Or type
  `:attach ~/Downloads/report.pdf` (`Tab` completes the path).
- **From a shell:** `cnotes attach Chores ~/Pictures/leak.jpg`, or
  `cnotes attach Chores --clipboard`. `--print` only saves them and prints
  the links.
- **In Vim:** `:CnotesPasteImage` saves the clipboard's picture the same
  way and puts its link where the cursor is; `:CnotesAttach
  ~/Downloads/report.pdf` does it for a file by its name (`Tab` completes
  the path). `:attach` is cnotes's own command, on its screen, not Vim's.

The files go in the folder Obsidian is set to use for new attachments
(Settings, Files and links); in a vault that is not Obsidian's, in
`attachments/`. `attachment_folder` in the settings says otherwise: `/` the
top of the vault, `./` the note's own folder, `./images` a folder in it, or
any folder. A name that is taken gets a number (`photo 1.png`); the same
file again is not copied twice.

The preview shows each picture's line with what it is and how big
(`🖼 leak.jpg · JPEG 1280×960 · 210 KB`). `V` shows the picture full screen
in the terminal, through `chafa` (or `viu`, or `timg`), if one is installed
(`sudo dnf install chafa`); `Enter` there comes back. `Enter` on a file in
the Links pane opens it in its own program.

> **Practice it:** lesson 4, then lesson 7 for links, backlinks and mentions together (`cnotes tutorial --lesson 4`).

## 6. Tags and properties

A **tag** is a word starting with `#`, like the `#home` in your first note. Tags
group notes that don't necessarily link to each other.

- Press `t` to swap the note list for the tag list. Each tag shows how many
  notes carry it. Press `Enter` on one to show only those notes.
- Press `Esc` to go back to all notes.
- Tags can be nested: `#work/meetings`. Searching for `#work` (see below) also
  finds notes tagged `#work/meetings`.

`#2026` (only digits) and `C#` (no space before the `#`) are not tags.

### Properties

**Properties** are facts about a note, written at the very top between two
`---` lines (each exactly `---`, at the start of the line):

```markdown
---
type: place
category: store
rating: 4
open: true
visited: 2026-11-29
people:
  - "[[Sarah]]"
  - "[[Sam]]"
tags: [errands, place/store]
aliases: [The corner shop]
---
```

The name before the colon is yours to choose. What you write after it decides
its **type**, the same types Obsidian uses:

| You write | Type |
|---|---|
| `type: place` | text |
| `rating: 4` or `4.5` | number |
| `open: true` or `false` | checkbox |
| `visited: 2026-11-29` | date |
| `starts: 2026-11-29T18:30` | date & time |
| `people:` and `- ` lines, or `[a, b]` | list |
| `notes:` and nothing after it | empty |

Put text in quotes if it would otherwise look like something else:
`year: "1977"` is text, `year: 1977` is a number. Links go in quotes too:
`"[[Sarah]]"`. Such a link counts like any other, so Sarah's backlinks list
this note. A date property links to that day's daily note
([section 8](#8-daily-notes)).

In cnotes, a note's properties appear at the top of the preview as a small
table: checkboxes as ☑ or ☐, lists with commas, an empty one as —. Prefer
to see them as written, or not at all? Set `properties = source` or
`properties = hidden` ([section 12](#12-settings)); if the vault comes from
Obsidian, its own "Properties in document" setting is used.

Press `p` for the list of **all properties** in the vault, with how many
notes use each and its type. `Enter` on one shows the notes that have it.
`R` renames it in every note at once (Obsidian's "Rename property"), and
moves its type along; notes that already have the new name are left alone.
From the command line: `cnotes rename-property status state`.

Three names mean something special: `tags` (the note's tags), `aliases`
(other names its links can use) and `cssclasses` (styling, used by Obsidian
only). If you set a type for a property in Obsidian, cnotes uses it too.

To find notes by property, search for `[type:place]`
([section 7](#7-finding-things)). To see properties from the command line:
`cnotes properties` lists every
property name in the vault with its type and how many notes use it;
`cnotes properties Shop` shows one note's.

> **Practice it:** lesson 6 (`cnotes tutorial --lesson 6`).

## 7. Finding things

**Jump to a note by name**: press `o` (or `Ctrl-P`). Type a few letters of its
name, in order but not necessarily together: `gro` and `grcs` both find
Groceries. Use the arrow keys to move, `Enter` to open. If nothing matches,
`Enter` creates a note with the name you typed.

![The quick switcher](screenshots/switcher.png)

**Search inside notes**: press `/` and type. The note list narrows as you type,
each note shows how many times the text occurs, and the matches are highlighted
in the preview, which jumps to the first one. `Enter` keeps the search active
while you look around; `Esc` clears it.

![Search](screenshots/search.png)

Search for `#home` to list every note with that tag. Searching ignores case.

Several words find notes containing **all** of them, anywhere and in any
order. To narrow it down further:

| You type | Finds notes |
|---|---|
| `budget review` | with both words, anywhere in the note |
| `"budget review"` | with that exact phrase |
| `budget -draft` | with "budget" but not "draft" |
| `meeting OR call` | with either word |
| `(meeting OR call) budget` | with either word, and "budget" |
| `#work` or `tag:work` | tagged `#work` (or `#work/anything`) |
| `file:2026` | whose name contains "2026" |
| `path:projects` | in the `projects` folder (or a path containing it) |
| `content:plan` | with "plan" in the text, not just the name |
| `line:(budget friday)` | with both words on the same line |
| `task-todo:` | with an open task |
| `task-todo:call` | with an open task mentioning "call" |
| `task-done:call` | with a finished task mentioning "call" |
| `task:(call OR email)` | with any task mentioning either |
| `[type]` | with a `type` property ([section 6](#properties)) |
| `[type:place]` | whose `type` is (or contains) "place" |
| `[status:Draft OR Published]` | whose `status` is either |
| `[due:null]` | with a `due` property left empty |

While typing a search, `Tab` completes the word you are on: `#wo` becomes
`#work`, `path:pro` becomes `path:projects/`, `task-t` becomes `task-todo:`,
`[ty` becomes `[type:` and then `[type:place]`.
With several choices it fills in what they share and lists them above the
prompt; press `Tab` again to go through them.

These combine: `task-todo:call path:projects -#someday` is the open tasks
about calls in your projects folder, leaving out ones tagged `#someday`. They
are the same as in Obsidian's search. `OR` must be in capitals; a lowercase
"or" is just a word.

The same queries work from the command line, in quotes:
`cnotes search 'task-todo:call path:projects'`. If the query starts with `-`,
put `--` before it: `cnotes search -- '-draft budget'`.

> **Practice it:** lesson 5, then lesson 8 for tags, properties and tasks in one search (`cnotes tutorial --lesson 5`).

## 8. Daily notes

Press `d` to open today's note, named after the date, for example
`2026-11-27`. The first press each day creates it, and later presses open it
again. It is a good place for a to-do list, or a log of what you worked on, with
links to the notes involved.

To keep daily notes in their own folder, see [section 12](#12-settings).

### A work log, and tickets

```sh
cnotes log "called Ann: the printer in B12 is offline"
cnotes ticket 4521 Printer in B12           # its note, in tickets/ (made if new)
cnotes log --ticket 4521 --spent 20m "replaced the toner; it prints"
cnotes ticket 4521 --copy                   # its summary, to paste into the ticket
cnotes log --ticket 4521 --close "Ann confirmed"
cnotes tickets                              # the open ones (--all: closed too)
```

`cnotes log` adds a line with the time to today's note, under a `## Log`
heading (made the first time). With `--ticket`, the line also goes in the
ticket's note, with the date, and the day's line links the ticket, so the
day's note ends up as a timeline of everything you did. `--spent 20m` (or
`1h`, `1h30m`, `90`) records the time it took; a ticket's summary adds it
up. Inside cnotes, `:log TEXT` does the same, and in a ticket's note it
goes to that ticket. `:ticket 4521 VPN down` makes one; `ticket_folder`
in the settings says where they go.

> **Practice it:** lesson 9 (`cnotes tutorial --lesson 9`); the work log and tickets, lesson 27.

## 9. Tasks and reminders

A **task** is a checkbox line in any note. You don't need a tag or a special
note for it:

```markdown
- [ ] Call the plumber [due:: 2026-12-01]
- [ ] Buy milk
- [x] Paint the shed
```

`- [ ]` is a task to do, `- [x]` a task done. `[due:: 2026-12-01]` gives it a
due date (year-month-day). `📅 2026-12-01` means the same; that is how
Obsidian's Tasks plugin writes it, but the bracket form is easier to type.

To be reminded at a particular time on that day, add `[remind:: 14:30]`
(24-hour time):

```markdown
- [ ] Call the plumber [due:: 2026-12-01] [remind:: 14:30]
```

**See your tasks**: press `a`. The list shows every open task in the vault,
overdue ones first (red), then today's (yellow), then upcoming ones and those
without a date. `j`/`k` move, `x` ticks a task off (it becomes `- [x]` in the
note), `Enter` opens the note it is in, `?` opens Help (its Tasks topic has
an example of every way to write one), `Esc` closes the list. When you open
cnotes and something is due, the bottom line says so.

**Add and change tasks right in the list**, without opening a note. The
task you add or change becomes a line of fields: its due date on the left,
its words beside it. `Tab` moves between them, `Enter` saves, `Esc` leaves
it as it was.

- `n` opens a new line at the top of the list, the cursor in its words. Type
  what to do; `Tab`, then when it is due (or leave it empty for no date);
  `Enter`. It goes into today's daily note, under `## Tasks`: in place of
  an empty `- [ ]` if the daily template left one there, else after the
  tasks already in that section; the daily note and the heading are made if
  they aren't there yet.
- `e` (or a double-click on the task) edits the task under the bar in its
  own line: its words, and after `Tab` its due date. Its reminder and
  repeat rule stay as they are.
- `d` does the same with the cursor in the due date; an empty one removes
  it.
- `Del` (or `X`) deletes the task's line from its note, after you press `y`.

A due date can be typed as `today`, `tomorrow`, `+3` (three days from
today), a weekday (`fri`: the next Friday, never today), `12-24` (this year,
or next if that date has passed) or `2026-12-24`; once saved, the list
shows the date itself. When the cursor moves into a date (`d`, or `Tab`),
what you type replaces it; `←` or `Backspace` edits it instead. cnotes
writes it as `[due:: 2026-12-24]`; a task
written with `📅` keeps the `📅`. A date it cannot read is said on the
bottom line, and the cursor stays in the date. A note changed on disk since
cnotes read it is not touched: cnotes says so, and the next try works on the
new version.

From the command line, `cnotes tasks` prints the same list.

### Things that repeat

Add `[repeat:: ...]` to a task to make it come back. There are two kinds.

**A routine** has no due date: just a time and a schedule. It reminds you on
every day the schedule hits and is never ticked off:

```markdown
- [ ] Bedtime [remind:: 22:30] [repeat:: every day]
- [ ] Gym [remind:: 17:30] [repeat:: mon, wed, fri]
- [ ] Take the bins out [remind:: 19:00] [repeat:: every month on the 1st]
```

Routines appear at the bottom of the task list with their time and schedule.
To stop one, delete the line, or just its `[repeat:: ...]`.

**A repeating task** has a due date. When you tick it off with `x`, it is
marked done with today's date, and a fresh copy with the next due date
appears right above it:

```markdown
- [ ] Pay rent [due:: 2026-12-01] [repeat:: every month on the 1st]
```

becomes, when ticked off:

```markdown
- [ ] Pay rent [due:: 2027-01-01] [repeat:: every month on the 1st]
- [x] Pay rent [due:: 2026-12-01] [repeat:: every month on the 1st] ✅ 2026-11-29
```

If you fall behind, missed dates are skipped: the copy is due on the next
date after today. Add `when done` to count from the day you finish instead,
as in `every 4 weeks when done` for a haircut.

Schedules you can write:

| Schedule | Means |
|---|---|
| `every day`, `daily`, `every 3 days` | days |
| `every weekday`, `every weekend` | Monday to Friday; Saturday and Sunday |
| `mon, wed, fri`, `every tuesday and thursday` | those days of the week |
| `every week`, `every 2 weeks on monday` | weekly; on the due date's weekday unless you name one |
| `every month on the 1st`, `every month on the last day` | monthly (the 31st means the last day in shorter months) |
| `every year`, `yearly` | on the due date's day each year |

A routine needs a schedule that makes sense without a date (every day,
weekdays, named days, or a day of the month); `every 2 weeks` needs a due date
to count from. A schedule cnotes doesn't understand is left as written, and
the line works as an ordinary task. Obsidian's Tasks plugin writes `🔁` in
place of `[repeat:: ...]`; cnotes reads both.

### Desktop reminders

cnotes can only tell you about tasks while it is open. To be reminded even
when it isn't, install the reminder, once. It needs `notify-send`, which most
Fedora desktops already have:

```sh
sudo dnf install libnotify               # only if notify-send is missing
cd ~/Git/cnotes                          # where you built cnotes
make install-reminder VAULT=~/notes
```

Run it **without** `sudo`: the reminder belongs to your account. From then on
you get a desktop notification:

- **at a task's reminder time**, on its due date, within a minute, and at
  a routine's time on each day it repeats;
- **every morning at 8:00**, listing the tasks due that day and any that are
  overdue. On days with nothing due it stays quiet.

Each reminder comes once. If the computer was off or asleep when one was due,
it arrives when the computer wakes, as long as that is the same day (older
ones show up as overdue in the morning list instead). Ticking a task off
before its time cancels its reminder.

- A different morning time: add `remind_at = 07:30` to your settings file
  ([section 12](#12-settings)).
- Check what would be shown right now: `cnotes remind`
- Remove it: `make uninstall-reminder`

If you installed the reminder before times were supported, run
`make install-reminder VAULT=~/notes` once more to switch it over.

Reminders need a Linux desktop: they don't work under WSL on Windows or on a
machine without a desktop.

> **Practice it:** lesson 10 (`cnotes tutorial --lesson 10`).

## 10. Templates

A **template** is a note that new notes start from. Templates live in the
`templates` folder.

1. Press `n`, type `templates/Meeting` and press `Enter`. (A `/` in the name
   creates the folder too.)
2. In the editor, replace everything with:

   ```markdown
   # {{title}}
   Date: {{date}}

   ## Attendees

   ## Notes
   ```

3. Save and close.

Now press `N` (capital): a list of your templates appears. Choose `Meeting` with
`j`/`k` and `Enter`, type a name such as `Budget review`, and press `Enter`. The
new note starts with `# Budget review` and today's date filled in.

| Placeholder | Becomes |
|---|---|
| `{{title}}` | the new note's name |
| `{{date}}` | today, like `2026-11-27` |
| `{{time}}` | the current time, like `14:05` |
| `{{date:dddd, MMMM Do}}` | your own format, like `Friday, November 27th` |

Date formats use the same letters as Obsidian: `YYYY` year, `MM` month number,
`MMMM` month name, `DD` day, `Do` day with "th", `dddd` weekday, `HH:mm` time.

To make daily notes start from a template, see [section 12](#12-settings).

### Snippets: canned replies

A note in the `snippets` folder is a reply you send again and again, with
`{{blanks}}` for what changes:

```markdown
Hi {{user}},

Your password was reset for ticket {{ticket}} on {{date}}. Please sign in
and change it.
```

```sh
cnotes snip                                 # every snippet, with its blanks
cnotes snip password reset user=jdoe ticket=4521 --copy
```

It fills in the blanks (and `{{date}}`, `{{time}}`, as templates do) and
prints it, or with `--copy` puts it on the clipboard. A blank left out is
asked for at the terminal. Inside cnotes, `:snip password reset user=jdoe
ticket=4521` copies it. `snippet_folder` in the settings says where they
are.

> **Practice it:** lesson 11 (`cnotes tutorial --lesson 11`); snippets, lesson 28.

## 11. Folders, renaming and deleting

**Folders.** Type a path when creating a note, such as `recipes/Soup`, and the
folder is made for you. Links to it can be `[[Soup]]` or `[[recipes/Soup]]`.
If two notes share a name in different folders, the note list shows their
folders so you can tell them apart.

**Renaming.** Select the note and press `R` (capital). A box opens with the
current name, and says how many notes link to it. Edit the name and press
`Enter`, or `Esc` to cancel. In this box and every other place you type (a new
note's title, `/`, `:`), `←` `→` move through the text and a click puts the
cursor where you click; `Home`/`End` (or `Ctrl-A`/`Ctrl-E`) jump to either
end, `Delete` removes the character under the cursor, `Ctrl-W` the word before
it, `Ctrl-U` everything before it, `Ctrl-K` everything after it. cnotes renames the file **and
updates every link to it** in every note, then tells you how many links it
changed.

Renaming changes many files at once, all together or not at all: if any of
them can't be written, or one was changed elsewhere since cnotes read it,
nothing changes and cnotes says why. Keeping your notes in git is still a good
idea, so any change can be undone:

```sh
cd ~/notes && git init && git add -A && git commit -m "notes"
```

**Deleting.** Select the note and press `D` (capital). cnotes asks first, and
tells you how many notes link to it. Press `y` to delete; any other key
cancels.

Deleting doesn't destroy the note: it moves it into a hidden `.trash` folder
inside your vault, the same place Obsidian uses, and you can get it back:

- **Changed your mind straight away?** Press `u` to undo the delete. Press it
  again to bring back the one before, and so on, for everything you deleted
  since starting cnotes.
- **Later:** press `T` to see the trash, newest first, with each note's text
  in the preview. Select one and press `Enter`: a box shows where it will go
  back to (the folder it came from); press `Enter` again, or change the name
  first to put it somewhere else. `D` in the trash deletes a note for good,
  after asking. `Esc` takes you back to your notes.
- **From the command line:** `cnotes trash` lists what's there, and
  `cnotes restore Groceries` puts it back.

Links to a deleted note turn red, and work again once the note is back. If
two deleted notes have the same name, the second is kept as `Groceries 2` in
the trash; both are listed, and putting one back gives it its old name. If
you'd rather delete for good straight away, see [section 12](#12-settings).

**Edits made elsewhere.** If you change notes outside cnotes, for example in
another editor or with a sync tool, press `r` to reload.

> **Practice it:** lesson 12 (`cnotes tutorial --lesson 12`).

## 12. Settings

cnotes works without any settings. To change its behaviour, create the file
`~/.config/cnotes/config`:

```sh
mkdir -p ~/.config/cnotes
nano ~/.config/cnotes/config
```

Write only the lines you want; `#` starts a comment:

```ini
vault             = ~/notes          # open this when no folder is given
editor            = nano             # your editor
daily_folder      = daily            # put daily notes in ~/notes/daily
daily_template    = templates/Daily  # start daily notes from this template
template_folder   = templates
new_note_template = Note             # every new note starts from templates/Note
new_note_folder   = inbox            # new notes go here...
new_note_location = folder           # ...with this line (default: root)
delete_mode       = trash            # or: permanent (no .trash, no undo)
remind_at         = 08:00            # time of the morning task reminder
properties        = visible          # or: hidden, source (the YAML as written)
clipboard         = wl-copy          # what y copies with (normally found for you)
line_numbers      = on               # number the preview's lines, and Vim's
ssh_folder        = hosts            # cnotes ssh: a note per host in ~/notes/hosts
ssh_record        = on               # record every cnotes ssh session (default: off)
mouse             = on               # select and copy with the mouse (off: the terminal's)
link_style        = wiki             # how L writes a link: wiki, [[Note]]; markdown, [Note](Note.md)
attachment_folder = ./               # pasted pictures and files: beside the note (/ the top)
auto_reload       = on               # reload when files change on disk
sync              = on               # cnotes sync by itself (start, edits, quit)
exclude           = Archive/         # excluded files: search skips them (one per line)
ssh_side          = right            # where cnotes ssh puts the session (or left)
ssh_redact        = (ticket-)[0-9]+  # also hide these in recordings and captures
theme             = colorblind       # no red against green (or mono: no colour)
key               = ^n down          # Ctrl-N moves down, as in many editors
```

Then check what cnotes understood:

```sh
cnotes config
```

A misspelt setting is reported with its line number rather than silently
ignored.

> **Practice it:** lesson 13 (`cnotes tutorial --lesson 13`).

## 13. Using cnotes from scripts

Everything the screen does, the command line can do too, which makes cnotes
easy to combine with other tools:

```sh
cnotes daily                     # create today's note, print its path
nano "$(cnotes daily)"           # ...and open it straight away
cnotes new "Call the plumber"    # make a note, print its path
cnotes search milk               # Groceries:3:- milk  (note:line:text)
cnotes backlinks Groceries       # which notes link here
cnotes mentions Groceries        # which notes say "groceries" without a link
cnotes headings Groceries        # its headings and ^block ids
cnotes tags                      # every tag and how many notes have it
cnotes properties                # every property, its type and how often used
cnotes properties Groceries      # one note's properties and values
cnotes check                     # broken links, and notes nothing links to
cnotes rename Groceries "Shopping list"
cnotes move Groceries Home       # into the Home folder; links follow
cnotes delete "Call the plumber" # moves it to .trash
cnotes tasks                     # open tasks, overdue and today's first
cnotes done Chores 3             # tick off the task on line 3 of Chores
cnotes rename-property status state   # rename a property in every note
```

Add `--json` to any of them for output other programs can read, and
`--vault ~/other-notes` to use a different vault. `cnotes --help` lists them
all.

**Inside cnotes**, `:` runs the same commands: `:tasks`, `:check`,
`:backlinks` (the note on screen, unless you name one), `:config`, and
`:new 'Call the plumber'`. What they print opens in a box: `j` and `k`
scroll it, `q` closes it. `:tutorial`, `:guide` and `:setup` take the
screen and bring you back to your notes after; `:q` quits. A number still
goes to lines (`:20`). After `:`, `Tab` lists the commands.

**Tab completes** commands, options, note names and tags in bash and zsh:
`cnotes back` then `Tab` gives `cnotes backlinks`, and `cnotes backlinks gro`
then `Tab` gives `cnotes backlinks Groceries`. Note names match without their
folder and ignoring case. `sudo make install` sets it up; open a new terminal
afterwards. (bash needs the `bash-completion` package, which Fedora has.)

> **Practice it:** lesson 15 (`cnotes tutorial --lesson 15`).

## 14. Using it with Obsidian

cnotes understands Obsidian vaults: point it at the same folder and both
programs work on the same files. It reads Obsidian's own settings for daily
notes, templates, where new notes go, what deleting does, how properties are
shown and the types you gave them, so notes made or removed by either program
end up in the same place and look the same. Those vault settings take priority
over your cnotes settings file; `cnotes config` shows which applied.

Most of what you write means the same in both: links to notes, headings and
blocks, embeds, tags, aliases, properties, tasks with `📅` dates and `🔁`
repeats (the Tasks plugin's format), and searches, including `path:`,
`task-todo:` and `[property:value]`.

**Excluded files** (Obsidian's Settings → Files and links → Excluded files)
apply in cnotes too: those notes stay in the list and their links work, but
search leaves them out, the quick switcher lists them last, and they don't
count as unlinked mentions, as in Obsidian. Without Obsidian, set them with
`exclude = Archive/` (one line per pattern; `/.../` for a regular
expression).

**Changes made elsewhere show up by themselves.** When Obsidian, your phone's
sync or another program changes the notes, cnotes reloads within a couple of
seconds and stays on the note and place you were reading
(`auto_reload = off` turns this off; `r` still reloads by hand).

### The same notes on every computer

`cnotes sync` keeps a vault the same on your computers through a private git
repository, on GitHub say. Each computer reaches it with the login git already
uses there (an ssh key added to GitHub, or `gh auth login`); cnotes never asks
for a password.

Once, on the computer that has your notes:

```sh
cnotes sync create notes                              # a private GitHub repository (needs gh)
cnotes sync setup git@github.com:YOU/notes.git        # or one you made on github.com
```

Then on each other computer, with its own vault (empty, or with notes of its
own: both are kept):

```sh
cnotes sync setup git@github.com:YOU/notes.git
```

From then on, `cnotes sync` (or `:sync` in cnotes) sends what changed here and
brings in what changed elsewhere. With `sync = on` in the settings, cnotes does
it by itself: when it starts, after each edit, every ten minutes, and as you
quit; it says something only when notes came in or something went wrong.
`cnotes sync status` shows the remote, the last sync and what waits to go.

If a note was changed on two computers between syncs, this computer's text
stays in the note and the other one becomes a note beside it, `Title (conflict
HOST DATE)`: compare them, keep what you want, delete the copy. A note deleted
on one computer and changed on the other is kept. Without a network, changes
wait here and go with the next sync. The computer's name in those copies is
its host name; `CNOTES_SYNC_HOST=laptop` in its environment names it.

> **Practice it:** lesson 40 (`cnotes tutorial --lesson 40`), with a practice
> GitHub on your computer and a second computer the tutorial works for you,
> a conflict included. It needs git.

Pictures are the one thing cnotes shows differently: the preview has a line
for each (its kind and size), and `V` shows one full screen, rather than in
the note's text ([Pictures and files](#pictures-and-files)). Pasted ones go
where Obsidian's own would. Embeds of notes (`![[Note]]`) are shown when
they are on a line of their own, which is how Obsidian writes them.

## 15. Notes while you SSH

When you work on a server, `cnotes ssh` puts your notes about it right next to
the session:

```sh
sudo dnf install tmux          # once: cnotes ssh runs the session in tmux
cnotes ssh web01
```

The window splits in two: cnotes on the left, open on the note `hosts/web01`,
and the SSH session to `web01` on the right (`ssh_side = left` swaps them). The first time, cnotes makes that note, with
`host` and `last_connected` properties. Every visit adds a heading with the
date and time, like `## 2026-11-30 14:05`, so the note becomes a history of
what you did on that server, visit by visit. Write in it as usual (`Enter`
opens it in your editor).

Anything you would type after `ssh` works: `cnotes ssh ann@web01`, or
`cnotes ssh web01 -p 2222`. Your `~/.ssh/config` and keys are used as always.
`cnotes ssh` on its own lists the hosts it knows, from `~/.ssh/config` and
from your host notes, and `Tab` completes them on the command line.

### Saved sessions: connect from inside cnotes

You don't have to go back to the shell to connect. Every host note is a
saved session, and cnotes can connect to it for you:

- Press `S` for **Sessions**: every host you have a note for, and every host
  in `~/.ssh/config`, the one you used last at the top. A `●` marks hosts
  open in a tmux window right now; the bottom line shows where the one
  under the bar connects. `Enter` (or a double-click) connects.
- `C` (capital: "big C to Connect") does the same from any list: put the
  bar on a host note and press it.
- With the mouse on, **right-click** a note in the list for a menu: Connect
  (on a host note), Read, Files (sftp, on an ssh host), Edit, Rename, Delete.
- `/` in Sessions narrows the list as you type: part of a name, a folder,
  an address, or a protocol (`telnet`). Esc shows them all again.
- `n` in Sessions saves a new one: type `admin@web01:2222`, or
  `work/admin@web01:2222` to put it in a `work` folder. `telnet://con1:7003`,
  `rdp://ann@win01`, `vnc://kiosk3` and `serial:/dev/ttyUSB0@115200` save
  the other kinds (below).

To remember how to reach a host, give its note properties (`e` in Sessions
opens it):

```markdown
---
host: admin@10.0.0.5
port: 2222
identity: ~/.ssh/work_ed25519
jump: bastion.corp
---
```

`host` is who and where (the note can be called something friendlier, like
`web01`), `identity` is the key file, and `jump` a host to go through
first. `x11: yes` forwards X11 (`ssh -X`), so a graphical program on the
server opens a window on your desktop. Passwords never go in notes: use a key (`ssh-keygen`, then
`ssh-copy-id`) or ssh-agent, or keep the password in a password manager
(below). Because a vault might come from someone
else, cnotes checks these values before ssh sees them: a note that tries to
sneak an ssh option in (say `host: -oProxyCommand=...`) is refused with a
message naming the note.

### Passwords from your password manager

Where a key will not do (a switch, an appliance, a box someone else runs),
the note can say **where** the password is kept, and cnotes asks your
password manager for it when it is needed. cnotes stores nothing: no
password, no master password, no copy.

```markdown
---
host: admin@sw01
secret: pass:network/sw01
---
```

| `secret:` | Asks | For |
|---|---|---|
| `pass:network/sw01` | `pass show` (its first line) | [pass](https://www.passwordstore.org/), gpg |
| `keepassxc:Network/sw01` | `keepassxc-cli show` | KeePassXC; the database is `keepassxc_database` in the settings |
| `bw:sw01` | `bw get password` | Bitwarden (`bw unlock` first, as ever) |
| `op:Private/sw01` | `op read op://Private/sw01/password` | 1Password (`op:Vault/Item/field`, or a whole `op://`) |
| `secret-tool:service sw01 user admin` | `secret-tool lookup` | the GNOME keyring or KWallet (Secret Service) |

**`C` logs in by itself.** For ssh and sftp, cnotes runs ssh with
`SSH_ASKPASS` pointed at itself (OpenSSH 8.4 or later; older ssh asks on the
terminal as before). When ssh asks for the password, cnotes asks the
manager and hands the answer to ssh alone: it is never typed into tmux, so
it is not in the pane's history, a recording or a runbook's log. A
question the manager has (KeePassXC's master password, a pinentry) is asked
on the session's own terminal. Anything that is not the login's password
(a new host key's yes/no, a key's passphrase, a one-time code) is left to
you, and if the password is refused, cnotes says so once and lets you type
it.

**`:secret` (or `cnotes secret sw01`) puts it on the clipboard** for 30
seconds, for telnet, a console's login, RDP, a web page; after that the
clipboard is emptied if it still holds the password. It needs wl-copy,
xclip or xsel: a password does not go through the terminal's own
clipboard (OSC 52), which tmux and some terminals keep. A clipboard
manager with a history may keep it anyway: tell it to ignore secrets.
`cnotes secret sw01 --check` asks the manager without copying anything.

> **Practice it:** lesson 36 (`cnotes tutorial --lesson 36`).

### Consoles, telnet, RDP and VNC

Not everything speaks ssh. A `protocol` property makes a host note another
kind of session; everything else (Sessions, `C`, the visit in the note,
`c`, runbooks with `!`, recording) works the same way:

```markdown
---
protocol: serial
device: /dev/ttyUSB0
baud: 115200
---
```

- **serial** is a console cable: a switch, a firewall, a server's serial
  port. `device` is under `/dev` (`/dev/serial/by-id/...` names stay the
  same when you plug the cable into another port), `baud` defaults to
  9600. cnotes runs picocom, tio, minicom or screen, whichever is
  installed (`serial_command` picks one). You may need to be in the
  `dialout` group (Debian, Ubuntu) or `dialout`/`uucp` (Fedora, Arch) to
  open the device. picocom leaves with `Ctrl-a Ctrl-x`.
- **telnet** (`host`, `port`, a `user@` in front if the device wants one)
  is for console servers and old network gear. Everything you type goes
  over the network unencrypted, passwords included, and cnotes says so on
  the status line: use it only on a management network.
- **rdp** and **vnc** (`host`, `port`; a user for RDP, such as
  `CORP-ann@win01`) open the remote desktop in a window of its own, with
  xfreerdp or remmina (RDP) and vncviewer or remmina (VNC). cnotes logs
  the visit in the note and goes on; the desktop can't be recorded, and
  cnotes keeps no passwords for it: the program asks. These need a
  graphical desktop, not a plain terminal.

`protocols` in the settings lists the kinds allowed; a company can set it
in `/etc/cnotes/policy` to turn telnet off for everyone.

> **Practice it:** lesson 18 (`cnotes tutorial --lesson 18`).

### Moving files: sftp

`F` opens sftp to a host, with its note's user, port, key and jump host.
Pressed in the cnotes beside a session, sftp opens in a pane under that
session, so you can `put` a file in one pane and use it in the other;
`bye` closes it. Pressed on a host note in a list, it opens in a new
tmux window (or takes the terminal outside tmux). From the shell:
`cnotes sftp web01`.

### Your inventory: hosts in bulk

Typing in two hundred hosts is nobody's job. `cnotes import` makes the
host notes from what you already have:

```sh
cnotes import ssh-config                      # ~/.ssh/config
cnotes import csv assets.csv --folder hq      # an asset list or RMM export
cnotes import ansible inventory.ini           # an Ansible INI inventory
cnotes import nmap scan.xml --folder scan     # nmap -oX scan.xml 10.0.0.0/24
```

A CSV file needs a heading row; cnotes knows the usual names (name or
hostname, ip or address, model, serial, os, site or location, rack,
warranty, tags, folder, protocol, user, port, backup) and keeps any other
column as a property of the same name. A warranty date also adds a task a
month before it ends, so `a` and the reminders show it in time. Hosts that
already have a note are left alone; `--update` adds what they lack,
`--replace` changes what differs too, and `--dry-run` shows what would
happen. `cnotes inventory --csv` writes the list back out, in the same
columns, and `--xlsx` as a spreadsheet (see
[Spreadsheets and reports](#spreadsheets-and-reports)).

`S` checks every minute whether each host answers on its session's port:
**▲ up**, **▼ DOWN** (with when it last answered), or **? no such name**,
beside its model, OS and site. From the shell, `cnotes status` does the
same (`--tsv` and `--json` for scripts; it ends with status 1 when a host
does not answer, so cron can mail you). `host_status = off` turns the
checks off.

> **Practice it:** lesson 22 (`cnotes tutorial --lesson 22`).

### Running a command on many hosts

```sh
cnotes fanout lab -- uptime                   # every host in hosts/lab/
cnotes fanout '#web' web07 -- 'df -h /'       # a tag, and a host by name
```

Hosts are chosen by folder, `#tag`, name, or `all`. The command runs over
ssh on all of them at once (eight at a time; `--jobs` changes that), and
each host's output is printed and written into its note under a dated
heading, with secrets hidden as in recordings (`--no-note` only prints).
It never waits for a password: give ssh a key or an agent. A host that
does not answer within a minute (`--timeout`) is stopped and reported.

Typing into several open sessions at once is not offered: tmux mirrors
keys only between the panes of one window, and each session is a window
of its own. For a change on many devices, send it with `fanout`.

### Configuration backups

Give a device's note `backup: ios` (or `iosxe`, `nxos`, `eos`, `asa`,
`aruba`, `junos`, `fortios`, `mikrotik`), then:

```sh
cnotes backup '#routers'                      # or all, a folder, names
cnotes backup-diff core-sw1                   # what changed since the last
cnotes backups core-sw1                       # every kept version
```

Each configuration is kept beside the notes, in
`hosts/configs/<folder>/<name>/<date>.txt`, only when it changed, with a
line in the host's note linking to it. The lines a device changes every
time (the byte count, "last change at", the clock period) are left out, so
an unchanged device stays unchanged; passwords, keys and community
strings are hidden unless `backup_redact = off`. Run it every night from
cron (`0 2 * * * cnotes backup all`) and `backup-diff` tells you what moved
overnight.

A profile is only a name for a command; your settings may add or change
one (`backup_profile = linux: cat /etc/network/interfaces`). The command
comes from your settings, never from a note, so a shared vault cannot make
`cnotes backup` run something else on your devices.

> **Practice it:** lessons 23 and 29 (`cnotes tutorial --lesson 23`).

### The subnet calculator

```sh
cnotes subnet 10.20.1.5/22                    # or: 10.20.1.5 255.255.252.0
cnotes subnet 10.0.0.0/22 --split 24          # its four /24s, with their hosts
cnotes subnet 2001:db8::/48 --split 64        # IPv6 too
```

It shows the network, netmask, wildcard mask (for ACLs), broadcast, the
first and last host and how many there are, and what kind of addresses
they are (private, carrier-grade NAT, link-local, documentation...). A
/31 is a point-to-point link (two hosts, no broadcast) and a /32 one host.
`--json` is for scripts; `:subnet 10.0.0.0/24` shows it inside cnotes. It
needs no vault.

### Finding hosts: a subnet sweep

```sh
cnotes scan 10.20.0.0/24                    # who answers, on which ports
cnotes scan 10.20.0.0/24 --ports 22,3389 --names
cnotes scan 10.20.0.0/24 --add --folder site2   # a host note for each
```

It tries every address at once, on ssh, telnet, http, https, RDP and VNC
unless `--ports` says others, and lists what answers. An address that
refuses a port still answers: it is there. `--names` looks up each one's
name; `--add` makes a host note for each with ssh, telnet, RDP or VNC open,
its session set from the port. A /16 at most. Only sweep networks you look
after.

> **Practice it:** lesson 25 (`cnotes tutorial --lesson 25`).

### Quick checks: ping, trace, DNS, ports, the web

```text
:ping 8.8.8.8                    four pings
:trace 8.8.8.8                   every hop, with loss (mtr, else traceroute)
:dns example.com MX @1.1.1.1     a lookup (dig), of one server if you name it
:port 22 443                     does each TCP port answer: open, refused, or nothing
:http intranet.example.com       status, redirects, headers and timing (curl)
```

Each runs here with the tool that does it, shows its output as it comes
(`Ctrl-C` stops it, `Enter` comes back), and keeps it at the end of the note
on screen under a dated heading, so a ticket's note holds the evidence. On
a host's note the host can be left out: `:ping` pings that host, `:port`
tries its session's port. From a shell it is `cnotes net ping web01`, and
`--note NOTE` keeps the answer in a note. `:port` is cnotes's own; the
others need mtr, dig and curl (`cnotes setup --check` says what is missing).

### Packet captures

```text
:capture                              on a host's note: on that host, over ssh
:capture here --filter "port 53"      on this computer, DNS only
:capture -i eth0 --seconds 300        one interface, for five minutes
cnotes capture web01 --filter "host 10.0.0.5" --sudo
```

`:capture` records packets with tcpdump until 1000 have come, 60 seconds
have passed (`--count`, `--seconds`), or you press `Ctrl-C`. The `.pcap` goes
into the attachment folder, linked at the end of the note with what it
holds: how many packets and over how long, their kinds (DNS, HTTPS, ARP...),
the conversations with the most packets, and the first lines. `V` on its
line opens it in termshark, or in tshark or tcpdump through a pager; Enter
on it in Links opens Wireshark if you have it.

On a host's note it runs tcpdump on that host over ssh and writes the
packets back through ssh, leaving out the session's own port so it does
not capture itself. Elsewhere it captures on this computer, into the note on
screen (`cnotes capture` from a shell: today's note, or `--note`).

tcpdump needs root. `--sudo` runs it through sudo (on a host, sudo must not
ask for a password there), or once, here or on the host:

```sh
sudo setcap cap_net_raw,cap_net_admin=eip $(command -v tcpdump)
```

Under WSL, tcpdump sees WSL's own virtual network, not Windows' Wi-Fi or
Ethernet, unless `networkingMode=mirrored` is set in `.wslconfig`.

Help's "Packet capture" topic (`:help capture`) has a filter for each usual
problem (DHCP, DNS, one host, pings with no reply, ARP, resets, SYNs with no
answer, VLAN tags, TLS) with what working looks like, and the tshark display
filters for reading one. Only capture on networks you look after.

### Scanning with nmap

```text
:nmap top 10.0.0.0/24                 the 1000 most common TCP ports
:nmap svc                             on a host's note: versions and scripts on its open ports
cnotes nmap full 10.0.0.0/16 --bg     every TCP port, in the background (cnotes jobs)
cnotes nmap #dmz -- -sS -p- -T4 --min-rate 2000 --open
cnotes import nmap scans/*.xml        scans made elsewhere
```

`:nmap` runs nmap as you would and keeps all of it: nmap's own `-oA` files
(`.xml`, `.nmap`, `.gnmap`) in `evidence/nmap/`, named by profile (or
`--label`) and time. Everything after `--` goes to nmap untouched. A target
is anything nmap takes, or a host's note, a folder of them, a `#tag` or
`all`.

Then every host that answered gets its note, found by its address: the
note whose `host:` it is, else one named after it, made if there is none.
Its properties get the address, DNS name, MAC and vendor, OS guess and
open ports (`22/tcp, 53/udp`), and its names become aliases, so
`[[web01.example.com]]` finds it. Below what you wrote, between cnotes's
markers, it gets:

- **Services**: port and protocol, state, service (and tunnel, `ssl`),
  product and version, nmap's reason with the TTL, and when it was seen;
- each open port's **script output** and **CPEs**, whole;
- the **host**: addresses, names, state, OS guesses, uptime, distance,
  traceroute, host scripts;
- **Scans**: a line per scan, with its command, its file, and what it
  changed: `new 3389/tcp ms-wbt-server`, `gone 23/tcp`,
  `22/tcp OpenSSH 8.7 -> OpenSSH 9.6`, `new script ssl-cert on 443/tcp`.

That part is worked out again from every scan the note lists, oldest
first, each port as the latest scan that looked at it saw it: a quick
`-p 80` never hides what last week's full scan found, and a probed version
is never replaced by a guess from the port number. A newly open port adds
a task under "To review". What you write in the note is never touched.

The profiles (`cnotes nmap profiles`):

| Profile | nmap arguments | |
|---|---|---|
| `find` | `-sn -PE -PP -PS21,22,23,25,80,113,443,445,3389 -PA80,443` | who is up |
| `top` | `-sS --top-ports 1000` | the default |
| `full` | `-sS -p-` | every TCP port |
| `udp` | `-sU --top-ports 100` | |
| `svc` | `-sV -sC -p` *the ports found open* | the second stage |
| `vuln` | `-sV --script vuln -p` *likewise* | |
| `os` | `-O --osscan-guess` | |

`nmap_profile = quick: -sS -T4 --top-ports 200 --open` in the settings adds
one (or replaces a built-in one).

`--bg` runs a scan in the background: `cnotes jobs` (`:jobs`) shows each
one's latest progress line (`About 42.10% done; ETC: 15:30`), `cnotes jobs
log ID` its output, `cnotes jobs stop ID` stops it as `Ctrl-C` would, and
what it found is imported either way. `cnotes nmap --resume FILE.gnmap`
carries on a scan cut short (nmap resumes host by host).

SYN, UDP and other raw scans, OS detection and traceroute need raw sockets.
Run as root, use `--sudo`, or give nmap the capabilities once:

```sh
sudo setcap cap_net_raw,cap_net_admin,cap_net_bind_service+eip $(command -v nmap)
```

cnotes then adds `--privileged` by itself. On a shared machine, limit who
may run that nmap (`chgrp` a group, `chmod 750`): anyone who can run it can
open raw sockets. Without any of these, the built-in `top` and `full`
become connect scans (`-sT`), and cnotes says so. Under WSL, raw scans and
ARP see WSL's own network unless `networkingMode=mirrored` is set.

### Engagements, the activity log and loot

```sh
cnotes engagement new acme-2027-01        # a vault for one job
cd acme-2027-01 && cnotes engagement      # name, credentials, counts, scope
cnotes loot add admin --where "10.0.0.5 SMB" --type "NTLM hash" --stdin
cnotes loot                               # values hidden
cnotes loot show admin                    # on the clipboard for 30 seconds
```

An engagement is a vault with `scope.md`, `roe.md`, `loot.md`, folders for
`hosts/`, `findings/` and `evidence/`, and a `.cnotes/config` that names it
and its credential store. Every tool cnotes runs in it (nmap, the imports,
captures, checks, sweeps) appends one line to `log.md`, in UTC: the time,
the source address and interface, the command, its exit, how long it took,
and the SHA-256 of the file it produced. A capture in an engagement is kept
in `evidence/capture/`.

Credentials and hashes never go in the vault. `cnotes loot` keeps them in an
age file encrypted to your identity (`age_identity`, made on first use):
`credentials = local:loot.age` in the engagement, or `credentials =
host:vault-server` to keep the file on a host you control, fetched and
pushed back over that host's ssh session. Where they are kept is printed
every time. A value never reaches the activity log, and `--stdin` keeps it
off the command line.

### Incidents: evidence, cases and timelines

```sh
cnotes case new 2026-12-web01             # a vault for one incident
cd 2026-12-web01
cnotes ir admin@10.0.0.9 --sudo           # evidence first, before a reboot or a cleanup
cnotes case add "Took web01 off the network"
cnotes case add --at "2026-12-22 03:10" "First login from 203.0.113.5"
cnotes case                               # counts, and the timeline's last lines
```

`cnotes ir` works in any vault, on a host's note, on an address with no note
yet, or on `here`; `:ir` does it for the host on screen. It sends one script
over one ssh session and changes no file there. The most short-lived things
come first: the clock, who is logged in, processes and the file each one
runs, connections, then logins, the ssh and sudo logs, accounts, ssh keys,
cron and timers, services, files changed in the last `--days` (7), setuid
programs, packages and the state of SELinux and the firewall. `cnotes ir
pieces` lists them, and `--dry-run` shows the script.

Each piece is a read-only file in `evidence/ir/HOST-TIME/`, beside the script
that made it and a `SHA256SUMS`. That file's own SHA-256 is in the note,
and its start in `log.md`, so `sha256sum -c SHA256SUMS` shows later whether
anything was altered.

The note gets what is worth a look, as tasks: a program running from `/tmp`,
from memory or from a deleted file, a second account with user ID 0, an ssh
login accepted after many failures from the same address, key files changed
lately, cron lines that download, a setuid program in a scratch folder,
`/etc/ld.so.preload`, and a clock that is off.

What to know before you rely on it:

- **Without root it is partial.** `--sudo` needs a sudo that asks no password
  on that host; without it, other users' processes, sockets, keys and most
  logs are missing, and the note says so.
- **It uses the machine's own programs.** A rootkit can lie to them. An empty
  list means these few checks found nothing, not that the machine is clean.
- **Collecting leaves traces:** an ssh login, a sudo line in the logs, and
  the read times of files. For a legal case, take a disk and memory image
  with forensic tools instead.
- **The evidence is sensitive.** It is kept as it came: account names, log
  lines, and any password someone typed on a command line. Shell histories
  are left out unless you add `--history`. If the vault syncs to GitHub, the
  evidence goes there too, so keep a case in a vault of its own.

### Baselines and drift: what changed on a machine

```sh
cnotes baseline web01 --sudo              # its state, while it is good
cnotes drift web01                        # what changed since
cnotes drift web01 --accept               # all as it should be: the new baseline
cnotes drift                              # every machine with a baseline, at once
```

`cnotes baseline` reads a machine over ssh and changes nothing there: users
and groups, password states (no hashes), sudo rules, the keys that may log
in, listening ports, services that start at boot, setuid programs and
capabilities, the ssh server's settings, SELinux and the firewall, packages,
and a SHA-256 of each file in `/etc` and the system folders, and of what a
command there is a link to elsewhere (Ubuntu 26.04 has `sudo`, `ls` and the
like in `/usr/lib/cargo`). It is a text file in `hosts/baselines/HOST/`,
about half a megabyte. Name a host, a folder, a `#tag`, `all`, or `here`;
`:baseline` and `:drift` do it for the host on screen.

`cnotes drift` takes the same facts again and says what differs. Only what
is new since the last look goes into the note, as tasks, so running it every
day does not fill the note with the same lines.

**Updates.** After `dnf update`, hundreds of system files differ. Each is
checked against the package manager's own digest: those that match a package
that was updated are only counted. A system file that does not match its
package comes first in the list, even when that package was just updated.

**Accepting.** When everything listed is as it should be, `--accept` makes it
the baseline. It takes what the last look saw, not what the machine is by
then, so nothing slips in unseen between the two. Older baselines are kept.

**Every morning.** `--quiet` prints only what is new or failed, so cron mails
you only then. ssh must log in with a key there:

```
0 6 * * * cnotes --vault ~/notes drift --quiet
```

The exit status is 0 with no change, 1 with changes, and 2 if something
could not be compared. `drift_ignore` in the settings leaves out what changes
by itself: a file (`/etc/resolv.conf`), or a kind and a pattern (`listening
tcp 127.0.0.1:*`). How many it left out is always said.

What to know before you rely on it:

- **A baseline trusts the machine as it is.** Take it when the machine is
  new, or known to be good. It lists what looks odd already, such as system
  files that do not match their package.
- **It asks the machine itself.** Its basic tools are first tested with a
  question whose answer is known, and one that answers wrong is reported. A
  good rootkit can still lie, and someone with root can change the package
  database too.
- **It does not cover everything:** not the kernel and `/boot`, `/opt`,
  `/usr/share`, home folders (but for ssh keys), or what is only in memory.
- **`here` keeps the baseline on the machine it is about.** Whoever has root
  there can change both. For a machine that matters, run it from another one.

### Hardening: is a machine set up as it should be

```sh
cnotes harden web01 --sudo                # what to fix on it, and how
cnotes harden all --sudo                  # every host, at once
cnotes harden checks                      # what it checks
cnotes harden                             # how each stood when last checked
```

`cnotes harden` reads a machine over ssh, changes nothing there, and judges
what it finds: who may log in over ssh and how, the firewall, SELinux or
AppArmor, accounts and how their passwords are kept, the permissions of key
files, kernel settings, the clock, whether logs survive a reboot, and
databases or old services open to the network. `:harden` does it for the
host on screen.

The host's note gets a part called Hardening. What fails is a task, the worst
first, with what was found and how to fix it on that system:

```
- [ ] Stop root logging in over ssh with a password (`ssh-root-login`, high)
  - Found: `PermitRootLogin yes`, and passwords are taken
  - Fix: put `PermitRootLogin prohibit-password` in ...
```

Fix it and run it again: the run ticks it, with the day. If it comes back
later, it is open again and says so. cnotes writes this part anew each time,
so keep your own words outside it.

**What a host may keep.** Not every check suits every machine. `cnotes harden
web01 --sudo --accept ssh-x11` puts it in the note's `harden_accept`
property: it is no longer a task there, but each run still names it.

**Not known is not passed.** Without root many checks cannot see enough. They
are listed as not known, never as good.

**Lynis.** If Lynis has run on that machine, its warnings come in as tasks
and its first suggestions as a list. cnotes does not run it: `sudo lynis audit
system` does.

What to know before you rely on it:

- **Keep a session open while you change ssh or the firewall**, and try a new
  login before you close it. Where a fix could lock you out, its text says
  what to do first.
- **It is not a benchmark.** It checks what attackers use and what an
  investigation misses, about two dozen things. For CIS or STIG use OpenSCAP.
- **`Match` blocks in the ssh settings are not looked into:** it judges what
  holds for everyone.
- **In a container or WSL** the firewall, SELinux and the kernel are the
  host's, so those checks do not apply.

### Security updates: what waits, and where

```sh
cnotes patches web01 --sudo               # what it waits for: how bad, which CVEs
cnotes patches all --sudo                 # every host, at once
cnotes patches                            # all of them in one table, the worst first
cnotes patches --note Updates             # that table, in a note
cnotes patches CVE-2026-1234              # which hosts wait for a fix for this one
```

`cnotes patches` asks a machine's own package manager over ssh, and installs
nothing. On Fedora, RHEL, Rocky and Alma it reads dnf's advisories: their
severity, and the CVEs that they or their bugs name. On Debian and Ubuntu it lists what the security archive
has, with the CVEs that the changelogs name since the version that is
installed; apt has no severities, so none are shown. `:patches` does it for
the host on screen.

The host's note gets a part called Security updates: a task with the command
that installs them, one to restart the machine if a new kernel or library
waits for that, and a table by source package. Install them and run it again:
the task is ticked, with the day. What is new since the last run is marked on
the screen, and `--quiet` prints only that, for cron.

The table of all hosts comes from the last look at each, kept in
`hosts/patches/`, so it asks nobody. It says which hosts were looked at more
than a week ago, and which never.

**Not known is not none.** dnf and apt print nothing, and call it success, both
when there is nothing to install and when they cannot tell. cnotes says "not
known", with the reason, when a repository is down, cannot be read or none is
turned on; when updates wait that have no advisory (many third-party
repositories have none, CentOS Stream has none, and an advisory can come later
than its update); and when apt's lists are more than a week old. What waited
before stays in the note, with its day.

**Held back.** A package that is locked (`dnf versionlock`), excluded in dnf's
settings or on hold (`apt-mark hold`) is left out of the package manager's own
list. cnotes lists it, marked as held back.

What to know before you rely on it:

- **It is only as good as the machine's own repositories.** An update nobody
  has released yet is not there, nor is software installed by hand, as a
  Flatpak or Snap, with pip or npm, or in a container.
- **Use `--sudo` on RHEL**, where the subscription's keys are only for root.
- **`apt upgrade` installs every update**, not only those for security.
- **A CVE that no host waits for** is fixed there, was never there, or has no
  update yet. `cnotes patches CVE-...` cannot tell which.
- **SUSE, Arch and Alpine are not covered**, and are said to have neither dnf
  nor apt.

### Importing other tools' output

```sh
cnotes import masscan scan.xml            # port scanners: into the services table
cnotes import naabu naabu.json
cnotes import nuclei nuclei.jsonl         # findings and web: a section per host
cnotes import httpx httpx.jsonl
cnotes import ffuf ffuf.json
cnotes import testssl testssl.json
cnotes import nessus scan.nessus
cnotes import burp issues.xml
cnotes import nikto nikto.json
```

Each file is kept in `evidence/TOOL/` and logged with its SHA-256, and each
host is filed by address into its note (made if missing). masscan, rustscan
and naabu go through nmap's importer, so their ports join the same services
table and the same "what changed" lines. nuclei, httpx, ffuf (and
feroxbuster, gobuster), testssl, Nessus, Burp and nikto each get their own
section in the host note, between cnotes's markers: a re-import replaces it
and nothing you wrote is touched.

### Findings and the report

```sh
cnotes finding collect                    # a note for each thing the tools found
cnotes findings                           # the worst first: how bad, how many hosts
cnotes finding rate F-007 high            # yours to say, or a CVSS vector
cnotes finding new "Backups anyone can read" --severity high --at nas01:2049
cnotes finding accept F-012 --why "the scanner logs in with it"
cnotes finding report --html acme.html    # one report, as a note and as a page
```

`cnotes finding collect` runs nothing and asks no machine. It reads what is
there already and makes one note in `findings/` for each thing that is wrong:

- from cnotes's own tools, what `harden` and `patches` keep for each host, the
  newest `ir` and `drift` in its note, and the services `nmap` found (passwords
  in the clear, databases the network can reach);
- from the evidence folder, every file of nuclei, Nessus, Burp, nikto and
  testssl, and what nmap's vuln scripts call vulnerable.

Five hosts without a firewall are one finding with five rows. The note says how
bad it is, what it is and why it matters, where it is, and what to do about it,
on which host if that differs. The numbers start with the worst.

**What is yours stays yours.** cnotes writes "What it is", "How to fix it" and
"References" once, when it makes the note. After that only the table under
"Where" changes, so rewrite the rest as you like, paste a screenshot under
"Evidence" (`:attach`, or Ctrl-V), and add headings of your own. A severity that
you changed is not changed back.

**Collect again after each run.** A host that `harden`, `patches` or `nmap` now
finds in order is marked fixed there, with the day; one that has the problem
again is open again. `ir` and `drift` say what they saw and not how bad it is, so
those findings are not rated until you rate them, and a line you tick in the
host's note is gone from the finding. A scanner that no longer reports something
proves nothing (it may not have looked), so what a scanner found stays open until
you say `cnotes finding fixed F-003 web01`; a newer scan that sees it again opens
it.

`rate` takes `critical`, `high`, `medium`, `low`, `info` or a CVSS vector, 3.0,
3.1 or 4.0, and works out the score. `cnotes cvss VECTOR` says what a vector
means, and `cnotes cvss` alone what there is to choose from. `at` adds a place,
`accept` and `false` close a finding, on one host or on all, with the reason you
must give. What you accepted is open again on a host found later, since nobody
accepted it there; a false positive stays one. `merge F-007 F-003` makes one of
two that two tools reported. On a finding's note in cnotes you can leave its number out:
`:finding fixed web01`, `:finding rate high`.

`cnotes findings HOST` lists one host's, `--all` the closed ones too, and
`--json`, `--csv` and `--xlsx FILE` give a row or an entry for each place, for a
spreadsheet or another reporting tool.

`cnotes finding report` writes the note `report`: how many of each severity, the
scope from `scope.md`, every open and accepted finding in full, what has been
fixed since, the hosts with their open ports, and each evidence file with its
SHA-256. Run it again and those parts are made anew, while "In short", "How it
was done" and anything else you write around them stays. `--html FILE` makes one
page of it with its pictures inside, to send or to print as a PDF; `--docx FILE`
makes a Word document, with pandoc.

What to know before you send it:

- **Read it first.** cnotes names the lines that look as if they held a password,
  a key or a token, but it only knows the usual forms.
- **The loot store is never read for it.** Where a scanner's own words may hold a
  password (a default login, an SNMP community), the finding says that the
  scanner's file has it, and does not copy it.
- **The severities of `harden` are cnotes's own judgement,** for a machine nobody
  knows anything else about. Rate them for yours.
- **A finding from nmap's service list** says what answers on the port. Whether it
  asks for a password is for you to try.

### Snapshots of any command

```markdown
---
host: web01
snapshot: disk, routes, listening
---
```

```sh
cnotes snapshot all                         # nightly, from cron
cnotes snapshot-diff web01 disk             # what changed since the last
cnotes snapshots web01                      # every kept one
```

Like configuration backups, for any output: each is kept in
`hosts/snapshots/`, only when it changed, with a line in the host's note.
Built in: `disk` (df -hP), `routes` (ip route), `listening` (ss -tlnH),
`mounts`, `packages-rpm`, `packages-deb`, `ios-routes`, `ios-interfaces`,
`ios-neighbors`. Your own: `snapshot_profile = ntp: chronyc sources` in
the settings. As with backups, a note only names a snapshot; what runs
comes from the settings.

> **Practice it:** lesson 24 (`cnotes tutorial --lesson 24`).

### Certificates that are about to end

```markdown
---
host: web01
cert: 443, 8443
---
```

```sh
cnotes certs all
```

It asks each port (or `mail.corp:993`) for its TLS certificate (with
`openssl`) and says when it ends: `ok`, `soon` (within 30 days; `--days`
changes it) or `EXPIRED`, and exits 1 if any is not ok, for cron. A
certificate that ends adds a task to the host's note, a month before:
"Renew the certificate for web01:443: it ends 2027-03-05". `--ports 443`
checks hosts whose notes do not say.

> **Practice it:** lesson 26 (`cnotes tutorial --lesson 26`).

### Spreadsheets and reports

Every list cnotes makes can be an Excel workbook: add `--xlsx FILE` to
any command that has `--json`.

```sh
cnotes inventory --xlsx hosts.xlsx            # a row per host
cnotes tasks --xlsx tasks.xlsx                # tickets, status, certs, scan, search too
cnotes subnet 10.20.0.0/22 --split 24 --xlsx plan.xlsx
```

The header is bold and stays in view, every column has a filter, dates
are dates, and what needs you stands out: a warranty that ended, a host
that does not answer or a certificate that has run out in red; one ending
soon in amber. Each host's name links to its note (in Obsidian). A value
that starts with `=` stays text, so a note cannot slip a formula into the
sheet. Inside cnotes, `:inventory --xlsx hosts.xlsx` puts the file in the
vault's folder. The files open in Excel, LibreOffice and Google Sheets.

**The blank sheet and the round trip.** `cnotes inventory --template
new.xlsx` writes an empty sheet with the columns import reads, drop-down
lists for protocol and backup, and a second sheet saying what goes in
each: give it to whoever installs the kit. To bring a sheet back, save it
as CSV (Excel's File, Save As, CSV; semicolons, its dates and its byte
order mark are fine) and import it:

```sh
cnotes import csv hosts.csv --replace --dry-run   # what would change, named
cnotes import csv hosts.csv --replace             # then do it
```

`--update` only adds what a note lacks; `--replace` also changes the
values that differ ("model: ISR 4331 -> ISR 4451"). An empty cell changes
nothing, and a warranty's renewal task moves with its new date.

**Tables of anything.** `cnotes table FOLDER` lists a folder's notes as
rows and their properties as columns, for projects or vendors as well as
hosts; `cnotes table NOTE` lists the Markdown tables in a note (a VLAN
plan, a port map). Both take `--csv`, `--json` and `--xlsx` (a sheet per
table). In cnotes, `:table` on its own shows the tables of the note on
screen.

**Reports and timesheets.** `cnotes report --xlsx week.xlsx` puts the
fleet and the help desk in one workbook: a Summary, the Inventory,
warranties ending within 90 days, Status, Certificates, Backups, Tickets
and the week's Timesheet. `cnotes timesheet` adds up the work log by day
and by ticket for this week (`--from 2026-11-01 --to 2026-11-30` for
another span); with `--xlsx` the totals are formulas, so a corrected cell
corrects them. From cron every Monday morning:

```sh
0 7 * * 1  cnotes report --xlsx ~/reports/week.xlsx
```

> **Practice it:** lessons 30 to 32 (`cnotes tutorial --lesson 30`).

### The shift's handoff

`cnotes handoff` (`:handoff` in cnotes) gathers what the next person needs
from what the vault already knows, in one page:

| Section | From |
|---|---|
| Down | `status`: hosts that do not answer, or whose name does not resolve |
| Open tickets | `tickets`, each with its last entry |
| Tasks due | open tasks due today or before |
| Ending soon | warranties and certificates (where a note has `cert:`) ending within 30 days (`--days 14`) |
| Changed since yesterday | configurations (`backup`) and snapshots kept in the last 24 hours that differ from the one before, each with the command that shows the change |
| Today's log | the work log, with each line's ticket and time spent |

It prints Markdown. `--save` puts it in today's note under `## Handoff
HH:MM` (below the day's `## Log`), where the links work; `--json` and
`--xlsx handoff.xlsx` (a sheet per section) are for passing it on. Hosts
narrow as `status` does: `cnotes handoff #core`, `cnotes handoff site-b`.
Tickets, tasks and the log are always all of them. At the end of a shift,
from cron:

```sh
45 16 * * 1-5  cnotes handoff --save
```

> **Practice it:** lesson 37 (`cnotes tutorial --lesson 37`).

### Publishing a folder as a website

Runbooks are no use to the people who need them if they live only in your
vault. `cnotes publish runbooks` turns a folder into a small website anyone
can read in a browser, with no cnotes, no Obsidian and nothing to install:

```sh
cnotes publish runbooks                          # ~/cnotes-site/runbooks
cnotes publish runbooks --to /srv/www/runbooks --title "Help desk runbooks"
```

- **A page per note**, its folders kept. Wikilinks, links to headings and
  Markdown links between published notes are links; a link to a note that
  is not published (another folder, `publish: false`) stays as plain text,
  so nothing leads to a missing page.
- **"Linked from"** at the bottom of each page: the backlinks, as on the
  web.
- **An index** of every page, with a box that filters them as you type.
- **The images and files** the pages embed or link to are copied in.
- Code blocks, tables, task lists, callouts and tags come out as they look
  in cnotes, in light or dark as the reader's system is.

Everything from a note is escaped: HTML written in a note shows as text,
and only `http`, `https` and `mailto` links leave the site. A note's
properties show as a small table at the top (`secret` and `publish` never
do). `publish: false` in a note keeps it out; `.` publishes the whole
vault, host notes and all, so look before you share that.

Publishing again updates the site and removes the pages of notes that are
gone. cnotes only writes into a folder that is new, empty or one it made
(it keeps a list of its files there). Open `index.html` as a file, or copy
the folder to any web server, a SharePoint document library, or a share.

> **Practice it:** lesson 39 (`cnotes tutorial --lesson 39`).

### Change records

A change to the network (a VLAN, a firmware upgrade, a firewall rule) gets
a note of its own, and cnotes keeps the evidence on both sides of it:

```sh
cnotes change CHG0042 sw01 sw02 --title "Add VLAN 20"     # before
# ... the work ...
cnotes change CHG0042 --close                             # after
```

**Opening** makes `changes/CHG0042.md` with `## Plan`, `## Steps` (with a
shell block, so `:runbook` can step through it on the session),
`## Rollback` and `## Checks`, then runs `backup` and `snapshot` on each
host (those whose notes say `backup:` or `snapshot:`; a database's
`snapshot: schema` counts) and lists the versions kept under `## Before`.
Hosts are named as for `status`: names, a folder, `#core`.

**Closing** keeps them again, lists them under `## After`, and writes
`## What changed`: a diff for each configuration and snapshot that
changed, "No change." for the rest. The note's `status` turns to `closed`
with the time, and both ends are lines in the day's `## Log`, linked to the
change. `cnotes changes` lists the open ones (`--all`, `--json`); in
cnotes, `:change --close` in a change's note closes that one.
`change_folder` in the settings says where they go.

> **Practice it:** lesson 38 (`cnotes tutorial --lesson 38`).

### Databases

A database gets a host note like any other host; its protocol says which
client opens it:

```yaml
---
protocol: postgres        # or mysql, mssql, mongo, redis, sqlite
host: ann@db01            # user@host
port: 5432
database: shop
---
```

A SQLite database is a file: `protocol: sqlite` and `file: files/shop.db`
(a path in the vault, or a whole one). In `S`, `n` takes
`postgres://ann@db01:5432/shop` (mysql, mssql, mongodb and redis too) or
`sqlite:files/shop.db`. **The password is never in the note**: each client
keeps it where it always does (`~/.pgpass`, `~/.my.cnf`, `SQLCMDPASSWORD`,
a service account), and cnotes never asks for one.

**Read-only unless you say.** A database's note is read-only until it says
`readonly: off`: cnotes refuses SQL that changes data, and tells the client
too (psql's read-only transactions, MySQL's `SET SESSION TRANSACTION READ
ONLY`, `sqlite3 -readonly`), so even a function that writes is stopped. A
second note for the same database with `readonly: off` is the one for
changes, and even there a change needs `--write`.

**`C` opens the client beside the note**, as ssh does: psql, mysql,
sqlcmd, mongosh, redis-cli or sqlite3. In the note, ```` ```sql ```` blocks
go to it with `!` (and `:runbook` steps through them); SQL that changes
data asks for a capital `Y`, and a shell block is not sent to a database.

**One query from anywhere:**

```sh
cnotes sql shop-db -- "select name, city from customers where city = 'Chicago'"
cnotes sql shop-db --save -- "select status, count(*) from orders group by status"
cnotes sql shop-db --xlsx orders.xlsx -- "select * from orders"
```

`--save` adds the query and its rows (a Markdown table, 200 rows at most)
to the database's note under the time; take care what you keep there, as a
note is plain text. `--json`, `--csv` and `--xlsx` are for scripts and
spreadsheets. Inside cnotes, `:sql shop-db -- ...` takes the SQL as typed.

**The schema as notes.** `cnotes import schema shop-db` makes a note per
table in `databases/shop-db/`: its columns, types and keys, and each
foreign key a link to the table it points to, so a table's Backlinks are
the tables that refer to it. Write your own notes about a table below its
block: an import again rewrites only what is between its marks, and says
which tables are gone.

**When the schema changes.** `snapshot: schema` in a database's note (or
`tables`, the columns alone) makes `cnotes snapshot` keep its schema
whenever it changes: `pg_dump --schema-only` for PostgreSQL, `.schema` for
SQLite, the columns for MySQL and SQL Server. `cnotes snapshot-diff
shop-db schema` shows what a migration did, and `--with staging-db`
compares production's with staging's.

> **Practice it:** lessons 33 to 35 (`cnotes tutorial --lesson 33`).

### Runbooks, step by step

`:runbook` steps through the note's ```` ```sh ```` blocks one at a time: a
box shows the step, `y` runs it (in the session beside it, or on this
computer), `s` skips it, `Esc` stops. When it ends, the run is added to the
note: when, where, and each step ticked with the time it ran:

```markdown
## Run 2026-12-03 14:02–14:31, on web01: 5 of 6 done

- [x] 14:02 step 1: `sudo systemctl stop nginx` (sent to web01)
- [ ] step 4: `sudo reboot` (skipped)
```

Blocks marked as something else (```` ```yaml ````) are not steps, nor is
output cnotes kept in the note before.

> **Practice it:** lessons 20 and 21 (`cnotes tutorial --lesson 20`).

### Where sessions open

Connections run in tmux. If cnotes is already running inside tmux,
connecting opens a new tmux window and takes you there; your first window
stays as it was. If it isn't, the first `C` moves cnotes into a tmux
session of its own, called `cnotes`: cnotes in window 0 (your home, on the
same note) and the connection in window 1. From then on:

- `C` at home (or on any host note) opens the next connection in the next
  window. `Ctrl-b 0` takes you home, `Ctrl-b` and a number to the others;
  tmux's bar at the bottom lists them.
- When a connection ends, the notes beside it stay for you to write up
  the visit, and the window closes by itself once you've moved on.
- `q` at home closes everything and you're back at your shell. With
  connections still open, it asks first: `q` again closes them.
- `Ctrl-b d` leaves it all running in the background; `tmux attach -t
  cnotes` (or the next `C`) brings it back.

`$` opens a shell beside cnotes, in the vault's folder: for `git commit`,
a script you're writing up, anything. `exit` closes it.

tmux keys you will want: `Ctrl-b` then an arrow moves between the two sides,
and `Ctrl-b z` makes one side fill the window (again to go back). For the
mouse, give tmux the mouse ([Reading and copying](#reading-and-copying-without-opening-the-editor)
has the lines for `~/.tmux.conf`): then a click moves between the sides, the
wheel scrolls back through the SSH output, dragging on the SSH side selects
only its text and copies it, and dragging in cnotes selects and copies as
usual. Without it, the terminal selects across both sides; move to the
cnotes side first (`Ctrl-b` and an arrow) before using the mouse there. When you
log out, the SSH side closes and your notes stay; `q` closes them. While
ssh connects, its side says "Connecting to web01..."; a server that doesn't
answer at all (often a firewall) makes ssh give up after 15 seconds, unless
you set `ConnectTimeout` in `~/.ssh/config`, and `Ctrl-C` gives up sooner.
If ssh can't connect (a wrong name, a server that isn't running, no
answer), its side stays open with the error until you press Enter. Either
way the tmux window's name changes to `web01 (closed)`, `(failed)` or
`(stopped)`, so the bar at the bottom doesn't look connected any more, and
the window closes once you've looked and moved on.

cnotes says what's going on at each step: tmux's bar explains the keys when
you first move in, the notes beside a connection say how and after how long
it ended, tmux's bar confirms when its window closes (and how many
connections are still open), and when you leave tmux your shell says whether
everything closed or is still running in the background. Each visit's
heading in the host's note is finished when the session ends:

```markdown
## 2026-12-01 22:19 – 22:31 (12 min)
## 2026-12-01 22:40 (could not connect)
## 2026-12-01 23:05 – 23:50 (45 min, connection lost)
```

That's a record of when you were on each machine, and for how long.

**Keep what the server showed you.** Press `c` in cnotes and the session's
screen is added to the host's note, at the end, as a code block. Use it after
a command whose output you want to remember.

**Runbooks: run commands from a note.** Put the steps for a job in a note,
as code blocks:

````markdown
# Restart nginx

```sh
sudo systemctl restart nginx
systemctl status nginx --no-pager
```
````

Open the note beside a session, press `→` to move into its text, put the bar
on the code block and press `!`. A box shows the exact commands and the host
they will run on; `y` sends them to the session, any other key cancels. A
`$ ` in front of a command is left out, and so are `#` comment lines. To run
only some of the lines, select them with `v` first. Commands that ask for
something (a password, a yes) take the next line you send as the answer, so
put those in a block of their own.

**With no session open, `!` runs the block on this computer.** The box
says "Run on this computer?"; `y` hands the terminal to the commands, in
the vault's folder, so `ping`, `dig`, `traceroute`, `curl` or `nmap` print
as they go and a `sudo` password can be typed. `Ctrl-C` stops a command
that runs on (a `ping` without `-c`), and what was left of the block is not
run. Then `Enter` brings cnotes back, with the output at the end of the
note under a dated heading ("on this computer (exit 0)", or "(stopped)"),
secrets hidden as in captures. Full-screen programs need their plain mode
here (`mtr -r`, `top -b -n 1`). `local_run = off` turns this off.

**Recording a session.** `cnotes ssh --record web01` saves everything the
session shows, as plain text, in a note under `hosts/logs`, linked from that
visit's heading; `ssh_record = on` in the settings records every session
(`--no-record` skips one). Search finds text in recordings like in any note.
Passwords you type are not recorded, because the server doesn't show them.
What the server prints is, so before saving, cnotes hides what looks like a
secret: the value after `password:`, `token=` and the like, private keys,
access keys and tokens become `[redacted]`, in recordings and in `c`
captures alike. Add your own patterns with `ssh_redact` (see
`man cnotes`). This catches the usual shapes, not every secret, so still
look before you share a recording.

Never keep passwords in notes: use SSH keys (`ssh-keygen`, then
`ssh-copy-id web01`) and `ssh-agent` instead.

> **Practice it:** lessons 14 and 16 (`cnotes tutorial --lesson 14`).

## Troubleshooting

**Something behaves strangely and you want to report it**
Run cnotes with a log: `CNOTES_LOG=/tmp/cnotes.log cnotes`, do what goes
wrong, quit, and attach `/tmp/cnotes.log` to the report. It lists the keys
you pressed (letters are left out), mouse clicks, and the programs cnotes
ran, such as the clipboard tool, and how they ended. It doesn't contain your
notes.

**"a new cnotes was installed while this one ran"**
cnotes was rebuilt or updated (`make install`, a package) while it was
open. What runs is still the old one, often in a tmux window left from
before (the `cnotes` session's window 0): press `q` there and start cnotes
again. `cnotes --version` says which one a fresh start runs.

**`ncurses.h: No such file or directory` when running `make`**
Install the ncurses development package: see [step 1](#1-install).

**`'notes' is not a command, and there is no folder by that name`**
The folder doesn't exist yet. The message shows the `mkdir` command that
creates it.

**"Terminal too small"**
cnotes needs at least 20 columns and 6 rows. Make the window bigger. Below 50
columns (a session beside cnotes, say) it shows just the selected note, the
width of the window: `j` and `k` still pick the note, `→` goes into it.

**Clicking prints things like `^[[<0;5;3M`, or scrolling types into the shell**
The terminal is still sending mouse clicks to a program that isn't
listening. cnotes takes the terminal back on its own within a second; if
your shell is left like this (after an older cnotes was killed), type
`reset` and press Enter.

**`make test` fails with `cannot find .../libasan.so`**
The tests use the compiler's AddressSanitizer, which comes in its own
package: `sudo dnf install libasan libubsan` (Fedora), or the matching
gcc version's `libasan` on Debian/Ubuntu.

**I'm stuck in an editor and can't get out**
In vi or vim: press `Esc`, type `:q!` and press `Enter` to quit without saving
(`:wq` saves and quits). Then set an editor you like: [section 3](#3-pick-an-editor).

**A link is red but the note exists**
Check the spelling between the brackets. `cnotes links "Note name"` shows what
each link of a note resolves to. Remember that the name is the file name, not
the heading inside the file.

**Pane borders show as letters like `x` and `q`, or accents look wrong**
Your terminal isn't using UTF-8. Run `locale`; if it doesn't mention `UTF-8`,
add `export LANG=C.UTF-8` to `~/.bashrc`. If the borders are still letters, add
`export NCURSES_NO_UTF8_ACS=1` as well.

**Daily notes or new notes appear in an unexpected folder**
Run `cnotes config`. If the vault has Obsidian settings, those apply.

**In Vim, nothing pops up after `[[`**
Run `make install-vim` once (without `sudo`), and check `:echo &omnifunc` in
a note shows `cnotes#complete`. The plugin works only in notes inside a vault:
ones cnotes opened, or inside a folder that has `.obsidian`, or inside your
default vault (`vault =` in the settings). Pasted text never opens the list;
`Ctrl-X` then `Ctrl-O` opens it by hand.

**`Tab` doesn't complete cnotes commands in the shell**
Open a new terminal after `sudo make install`. bash needs the
`bash-completion` package (`sudo dnf install bash-completion`).

**`cnotes search -draft` says "unknown option"**
A search starting with `-` needs `--` before it: `cnotes search -- '-draft'`.

**A property shows the wrong type, or is ignored**
Check the frontmatter starts on the very first line with `---` and ends with
`---` on its own line, with nothing else on those lines. Put text in quotes
when it looks like a number or date (`year: "1977"`). `cnotes properties
NOTE` shows how each property was read, and `cnotes check` points out the old
`tag:` and `alias:` names.

**`y` says "copied", but pasting gives nothing**
Your terminal doesn't accept cnotes's request to copy (GNOME Terminal and
MATE Terminal don't). Install your desktop's clipboard tool, which the
message names: `sudo dnf install wl-clipboard` on Wayland, `sudo dnf install
xclip` on X11 (`echo $XDG_SESSION_TYPE` says which), and try again. Or
select with Shift+drag and copy with the terminal's own menu.

**`cnotes ssh` shows only the notes, or says "Connection refused"**
ssh could not reach the server; its side shows why. To try `cnotes ssh` on
your own machine (`cnotes ssh 127.0.0.1` or `localhost`), its SSH server must
be running, which Fedora Workstation doesn't start by default:
`sudo systemctl enable --now sshd`. Check with plain `ssh 127.0.0.1` first.

**I deleted a note by mistake**
Press `u` in cnotes right away, or `T` later to find it in the trash and
`Enter` to put it back. Notes deleted with `delete_mode = permanent` can't be
recovered by cnotes.

**Something else**
Open an issue at https://github.com/rlaroseII/cnotes/issues with what you did,
what you expected, and what happened.

## Cheat sheet

| Key | Does |
|---|---|
| `j` `k` or arrows | move |
| `Tab`, `Shift-Tab` | next or previous pane: notes, the note's text, backlinks, links |
| `→` / `←` | into the note's text, and back to the list |
| in the note's text | `↑` `↓` move, `PgUp` `PgDn` page, `Home` `End`, `y` copy, `v` select lines, `Enter` edit |
| `:20`, `:5-15` | jump to line 20; select lines 5 to 15 (then `y`) |
| `:tasks`, `:check`, `:tutorial` ... | run a cnotes command; `Tab` lists them |
| drag, double-click | in the text: copy exactly what you dragged over, or a word (Shift+drag: the terminal's) |
| `Ctrl-C`, right-click | copy the highlighted text again; `Ctrl-C` with nothing selected quits |
| `+`, `:5-15 20-25` | keep chunks; `y` copies them all, a blank line between |
| `#` | line numbers on or off, in the preview and in Vim |
| `cnotes ssh HOST` | SSH beside the host's note; `c` captures the screen, `!` runs a code block |
| `S`, `C`, `F` | Sessions (▲ up, ▼ DOWN); connect (ssh, telnet, serial, RDP, VNC); sftp |
| `:status`, `:fanout`, `:backup` | the inventory's commands, from inside cnotes |
| `!` with no session | run a note's code block on this computer, output into the note |
| `cnotes subnet 10.0.0.0/22` | network, mask, broadcast, hosts (`--split 24`; IPv6 too) |
| `cnotes log TEXT`, `:log TEXT` | a timestamped line in today's note (`--ticket 4521`, `--spent 20m`) |
| `cnotes ticket 4521 --copy` | a ticket's summary, to paste; `cnotes tickets` the open ones |
| `cnotes snip NAME user=jdoe`, `:snip` | a canned reply, filled in (`--copy`) |
| `cnotes scan 10.0.0.0/24` | who answers, on which ports (`--add` host notes) |
| `:ping`, `:trace`, `:dns`, `:port`, `:http` | a quick check, its answer kept in the note (`cnotes net ...` from a shell) |
| `:capture` | packets with tcpdump, here or on a host's note's host; the `.pcap` and what it holds into the note; `V` reads it |
| `cnotes ir HOST` | evidence from a machine that may be compromised, and what is worth a look; `cnotes case new NAME` opens an incident case |
| `cnotes baseline HOST` | a machine's state while it is good; `cnotes drift` says what changed since |
| `cnotes harden HOST` | is it set up as it should be, and how to fix what is not |
| `cnotes patches` | which security updates wait, per host and for all in one table; `cnotes patches CVE-2026-1234`: who waits for that one |
| `cnotes finding collect` | a note for each thing the tools found; `cnotes findings` lists them, `cnotes finding report --html FILE` is the report |
| `cnotes cvss VECTOR` | a CVSS vector's score, and what it says in words |
| `cnotes engagement new NAME` | a vault for one job, with an activity log; `cnotes loot` keeps credentials encrypted |
| `cnotes import nuclei FILE` | other tools' output (masscan, naabu, nuclei, httpx, ffuf, testssl, Nessus, Burp, nikto) into host notes |
| `:nmap [PROFILE] TARGET` | nmap, its files kept in `evidence/nmap/`, each host into its note with what changed; `--bg`, `:jobs` |
| `cnotes snapshot`, `cnotes certs` | keep any command's output when it changes; certificates about to end |
| `:runbook` | step through a note's ```` ```sh ```` blocks, the run recorded |
| `z` | the note fills the window (for copying with the mouse); `z` or `Esc` to go back |
| `Enter` | notes: edit · backlinks: go there · links: follow or create |
| `L` | backlinks: turn the selected unlinked mention into a link |
| `e` | edit the selected note |
| `n` | new note (`folder/Name` makes the folder; `Tab` completes folders and notes: an existing one opens) |
| `N` | new note from a template |
| `d` | today's daily note |
| `a` | tasks; `x` ticks one off, `n` adds one, `e` edits, `d` due date, `Del` deletes |
| `o` or `Ctrl-P` | jump to a note by name |
| Backspace, `]` | back to the note you came from, forward again |
| `Y` | copy a `[[link]]` to the note (again: its path) |
| `Ctrl-V`, `P` | paste the clipboard's picture (or copied files) into the note |
| `V` | the picture under the bar, full screen (with chafa) |
| `g`, `G` | top, end of the list |
| `/` | search: words, `"phrase"`, `-word`, `#tag`, `path:`, `task-todo:` … ([section 7](#7-finding-things)) |
| `t` | tag list |
| `p` | all properties; `Enter` shows notes with one, `R` renames it everywhere |
| `Esc` | clear the search, close the tag list |
| `R` | rename, updating every link |
| `D` | delete (moves the note to the trash) |
| `u` | undo a delete; again for the one before |
| `T` | the trash: `Enter` puts a note back, `D` deletes it for good |
| `PgUp` `PgDn` | scroll the note text |
| `r` | reload from disk |
| `?` | Help: examples for every topic; `Enter` puts one in a note you name, `A` in the one you were on, `y` copies it |
| `q` | quit |

**Commands for the desk and the network.** Each works from a shell
(`cnotes handoff`) or inside cnotes (`:handoff`); `cnotes --help` lists
every one.

| Command | Does |
|---|---|
| `handoff` | the shift on one page: down, open tickets, due, ending soon, changed, today's log (`--save` into today's note) |
| `change CHG42 sw01 sw02` | a change's note, each host's configuration kept first; `--close` keeps it again and writes the diff |
| `changes` | the open changes (`--all`) |
| `inventory --xlsx hosts.xlsx` | the hosts as a workbook; `import csv` brings it back (`--replace`) |
| `report --xlsx week.xlsx` | fleet and help desk in one workbook; `timesheet` the week's hours |
| `table FOLDER` | a folder's notes as rows (`--xlsx`) |
| `sql db01 -- SELECT ...` | a query on a database's note (`--save` into it; read-only unless `--write`) |
| `import schema db01` | a note per table, foreign keys as links |
| `secret sw01` | its password from your password manager, to the clipboard for 30 s (`--check`) |
| `publish runbooks` | a folder as a website (`--to DIR`; `publish: false` keeps a note out) |
| `spell NOTE` | words the spelling checker does not know (`--add WORD`) |
| `print NOTE` | the note on paper (`--printer`, `--copies`, `--lines 12-40`, `--browser`; `--list`) |
| `playground` | the practice vault, every lab ready, no lessons (`--reset`) |
| `tutorial`, `guide` | the lessons (`Ctrl-T` lists them); this guide as notes |
