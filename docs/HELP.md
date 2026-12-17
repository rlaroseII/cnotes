# Help cards

What `?` shows inside cnotes, and what `cnotes help TOPIC` prints: a card
per topic, made of examples. `tools/help_cards.py` builds them into
`src/help_data.c`; `python3 tools/help_cards.py --check` (run by the tests)
fails when that file is out of date.

How a card is written:

- `## Title` starts a card. The topics are listed in this order.
- `guide: NN Name` names the guide chapter its "More" line opens.
- `also: word, word` are other names `cnotes help WORD` finds it by.
- Plain lines before the first example are the card's introduction.
- `#### Name` is a heading inside the card.
- `### KIND: what it does` starts an example; the lines under it indented
  by four spaces are the example. KIND says what `Enter` does with it:
  - `note`: text for a note: `Enter` puts it into the note you are on
    (properties, between `---` lines, go into the note's own);
  - `search`: a search: `Enter` searches for it;
  - `key`, `cmd` (a shell or `:` command), `conf` (a line of the settings
    file): `Enter` copies it.
- `{%date%}` in an example is today's date when it is shown; `{%date+3%}`
  three days from today, `{%date-1%}` yesterday.

## Links
guide: 05 Link two notes
also: link, backlinks, embeds, wikilinks

A link names another note. It does not have to exist yet: Enter on a red link
in the Links pane makes it. The note you link to lists yours in its Backlinks.

### note: a link to the note Groceries (capitals do not matter)
    [[Groceries]]

### note: the same link, read as "shopping list"
    [[Groceries|shopping list]]

### note: to the heading "## Monday" in Groceries
    [[Groceries#Monday]]

### note: a line others can link to: end it with a space, ^ and a name
    - oat milk, the blue carton ^milk

### note: to that one line
    [[Groceries#^milk]]

### note: to a heading in this note
    [[#Monday]]

### note: Soup, in the recipes folder
    [[recipes/Soup]]

### note: Soup in the recipes folder beside this note's folder
    [[../recipes/Soup]]

### note: the Soup in this note's own folder, not another one
    [[./Soup]]

### note: shows all of Groceries right here (on a line of its own)
    ![[Groceries]]

### note: shows just its Monday section here
    ![[Groceries#Monday]]

### note: a Markdown link, as Obsidian writes them with wikilinks off
    [shopping list](Groceries.md)

### note: Markdown, a folder up, the spaces left in
    [Ann](<../people/Ann Lee.md>)

### note: a web page: Enter on it in the Links pane opens your browser
    [the vendor's site](https://example.com)

### note: not a link: a comment (%% ... %%) is skipped, so check ignores it
    %%[[Draft]]%%

### key: in Backlinks: turn the selected unlinked mention into a link
    L

### key: copy a link to the note you are on; again: its file's path
    Y

### key: back to the note you came from; ] goes forward again
    Backspace

### cmd: broken links, and notes nothing links to
    cnotes check

### cmd: what links to Groceries
    cnotes backlinks Groceries

## Pictures and files
guide: 05 Link two notes
also: picture, pictures, image, images, screenshot, attach, attachment, attachments, paste, file

A picture or file in a note is a file in the vault plus a link to it.
Ctrl-V (or P) pastes the clipboard's picture into the note on screen; V
shows a picture full screen.

### key: paste the clipboard's picture (or copied files) into the note on screen
    Ctrl-V

### key: the same, where the terminal keeps Ctrl-V for itself (Windows Terminal)
    P

### key: the picture under the bar, full screen (needs chafa, viu or timg)
    V

### key: on a file in the Links pane: open it in its own program
    Enter

### note: a picture, shown in place (Obsidian), with a line in cnotes's preview
    ![[photo.png]]

### note: a picture as a Markdown link
    ![](photo.png)

### note: a file, linked: Enter in Links opens it
    [[report.pdf]]

### cmd: attach a file by its name (Tab completes the path)
    :attach ~/Downloads/report.pdf

### cmd: from a shell: copy files in, link them at the end of the note
    cnotes attach Chores ~/Pictures/leak.jpg

### cmd: the clipboard's picture, from a shell
    cnotes attach Chores --clipboard

### cmd: save it and print its link, the note left alone (scripts, editors)
    cnotes attach Chores --clipboard --print

### cmd: in Vim: the clipboard's picture, its link after the cursor
    :CnotesPasteImage

### conf: new attachments beside the note
    attachment_folder = ./

### conf: in a folder of their own
    attachment_folder = attachments

### cmd: see pictures in the terminal: install chafa
    sudo dnf install chafa

## Tasks
guide: 09 Tasks and reminders
also: task, todo, to-do, due, checkbox, agenda

A task is a checkbox line in any note. `a` lists them all: overdue ones
first, then today's, then the rest.

### note: a task with no date
    - [ ] Buy milk

### note: due tomorrow
    - [ ] Call the plumber [due:: {%date+1%}]

### note: the same, as Obsidian's Tasks plugin writes it
    - [ ] Call the plumber 📅 {%date+1%}

### note: due tomorrow, with a reminder at 14:30 that day
    - [ ] Call the plumber [due:: {%date+1%}] [remind:: 14:30]

### note: a task that is done
    - [x] Paint the shed

#### The task list (a)

### key: the task list
    a

### key: tick the task under the bar off
    x

### key: a new task: a line at the top, for today's daily note under "## Tasks"
    n

### key: edit the task in its line: e starts at its words, d at its due date
    e d

### key: between its words and its due date; Enter saves, Esc does not
    Tab

### key: a double-click on a task edits it the same way
    double-click

### key: delete its line, after y (X does too)
    Del

### key: in the due date: three days from today
    +3

### key: in the due date: the next Friday (never today)
    fri

### key: in the due date: this year's (or next year's) 24 December
    12-24

#### From a shell

### cmd: the same list
    cnotes tasks

### cmd: tick off the task on line 3 of Chores
    cnotes done Chores 3

## Repeats and reminders
guide: 09 Tasks and reminders
also: repeat, recurring, routine, reminder, remind, notification

A task with `[repeat:: ...]` comes back. With a due date, ticking it off
makes the next one; with only a time, it is a routine that reminds you on
each day it hits.

### note: every month: ticked off, the next one is due a month later
    - [ ] Pay rent [due:: {%date+3%}] [repeat:: every month]

### note: Monday to Friday
    - [ ] Check the backups [due:: {%date+1%}] [repeat:: every weekday]

### note: four weeks from the day you finish it, not from the due date
    - [ ] Haircut [due:: {%date+20%}] [repeat:: every 4 weeks when done]

### note: every year, as the Tasks plugin writes it
    - [ ] Renew the domain 📅 {%date+30%} 🔁 every year

### note: a routine: no date, a reminder at 22:30 every day
    - [ ] Bedtime [remind:: 22:30] [repeat:: every day]

### note: a routine on three days of the week
    - [ ] Gym [remind:: 17:30] [repeat:: mon, wed, fri]

### note: a routine on the first of every month
    - [ ] Take the bins out [remind:: 19:00] [repeat:: every month on the 1st]

#### Reminders on the desktop

### cmd: install them once (a Linux desktop; no sudo)
    make install-reminder VAULT=~/notes

### cmd: what would be shown right now
    cnotes remind

### conf: the morning list at 07:30 instead of 08:00
    remind_at = 07:30

## Search
guide: 07 Finding things
also: find, query, filter, switcher

`/` searches as you type; `Esc` clears it. These are what you can type there
(the same as Obsidian's search). Enter on one here searches for it.

### search: notes with both words, anywhere in them
    budget review

### search: that exact phrase
    "budget review"

### search: "budget" but not "draft"
    budget -draft

### search: either word (OR in capitals)
    meeting OR call

### search: either word, and "budget"
    (meeting OR call) budget

### search: tagged #work, or #work/anything
    #work

### search: in the projects folder
    path:projects

### search: whose name contains 2026
    file:2026

### search: both words on the same line
    line:(budget friday)

### search: with an open task
    task-todo:

### search: with a finished task mentioning "call"
    task-done:call

### search: whose type property is (or contains) place
    [type:place]

### search: with a due property left empty
    [due:null]

### search: open tasks about calls in projects, not tagged #someday
    task-todo:call path:projects -#someday

### key: jump to a note by name: type a few of its letters, in order
    o

### cmd: the same searches from a shell, in quotes
    cnotes search 'task-todo:call path:projects'

## Tags and properties
guide: 06 Tags and properties
also: tag, property, frontmatter, yaml, metadata, aliases

A tag is a word starting with `#`, anywhere in a note. Properties are facts
at the very top, between two `---` lines; Enter on one here adds it to the
note's own.

### note: a tag
    #home

### note: a nested tag: searching #work finds it too
    #work/meetings

### note: properties: text, a number, a checkbox, a date
    ---
    type: place
    rating: 4
    open: true
    visited: {%date%}
    ---

### note: a list, and other names links to the note can use
    ---
    tags: [errands, place/store]
    aliases: [The corner shop]
    ---

### note: links in a property go in quotes, and count as links
    ---
    people:
      - "[[Sarah]]"
      - "[[Sam]]"
    ---

### note: in quotes it is text: without them, 1977 is a number
    ---
    year: "1977"
    ---

### key: the tags, with counts: Enter shows a tag's notes
    t

### key: every property: Enter shows its notes, R renames it everywhere
    p

### search: notes whose type is place
    [type:place]

### cmd: one note's properties
    cnotes properties Groceries

### cmd: rename a property in every note
    cnotes rename-property status state

## Daily notes and tickets
guide: 08 Daily notes
also: daily, journal, log, ticket, tickets, timesheet

`d` opens today's note, named after the date, and makes it the first time.
`cnotes log` adds timed lines to it; tickets keep their own notes.

### key: today's daily note
    d

### cmd: a timed line under "## Log" in today's note
    cnotes log "called Ann: the printer in B12 is offline"

### cmd: the same from inside cnotes (in a ticket's note: that ticket's)
    :log called Ann back

### cmd: a ticket's note, in tickets/ (made if new)
    cnotes ticket 4521 Printer in B12

### cmd: a line in the ticket and today's note, with the time it took
    cnotes log --ticket 4521 --spent 20m "replaced the toner; it prints"

### cmd: close the ticket
    cnotes log --ticket 4521 --close "Ann confirmed"

### cmd: its summary, to paste into the ticket system
    cnotes ticket 4521 --copy

### cmd: the open tickets
    cnotes tickets

### cmd: this week's log, by day and ticket
    cnotes timesheet

### conf: keep daily notes in their own folder
    daily_folder = daily

### conf: start each daily note from a template
    daily_template = templates/Daily

## Templates and snippets
guide: 10 Templates
also: template, snippet, snippets, placeholder

A template is a note in `templates/` that new notes start from (`N`). A
snippet is a note in `snippets/`: a reply you send often, with blanks.

### note: in a template: the new note's name
    # {{title}}

### note: in a template: today's date, and the time
    Date: {{date}} {{time}}

### note: today in your own format: Friday, November 27th
    {{date:dddd, MMMM Do}}

### note: a snippet: {{user}} and {{ticket}} are blanks to fill in
    Hi {{user}},

    Your password was reset for ticket {{ticket}} on {{date}}. Please sign
    in and change it.

### key: a new note from a template
    N

### key: a new template: n, then type templates/Meeting
    n

### cmd: every snippet, with its blanks
    cnotes snip

### cmd: a snippet filled in, onto the clipboard
    cnotes snip password reset user=jdoe ticket=4521 --copy

### cmd: the same from inside cnotes
    :snip password reset user=jdoe ticket=4521

### conf: every new note starts from templates/Note
    new_note_template = Note

## Folders and renaming
guide: 11 Folders, renaming and deleting
also: folder, rename, move, delete, trash, undo, restore

Renaming or moving a note updates every link to it. Deleting moves it to
the vault's `.trash`, where it can be brought back.

### key: a new note: type recipes/Soup to make the folder too
    n

### key: rename the note, updating links to it
    R

### key: delete it (to the trash), after y
    D

### key: undo a delete; again: the one before
    u

### key: the trash: Enter puts a note back
    T

### cmd: move a note into the Home folder; links follow
    cnotes move Groceries Home

### cmd: the same from inside cnotes
    :move Groceries Home

### cmd: rename from a shell
    cnotes rename Groceries "Shopping list"

### cmd: bring Groceries back from the trash
    cnotes restore Groceries

### conf: delete for good: no .trash, no undo
    delete_mode = permanent

## Sessions and SSH
guide: 15 Notes while you SSH
also: ssh, session, sessions, connect, sftp, telnet, serial, rdp, vnc, host, secret, password

A host note is a saved session: its properties say how to reach the host.
Passwords never go in notes; a `secret:` says where your password manager
keeps one.

### cmd: SSH to web01 beside its note (in tmux)
    cnotes ssh web01

### cmd: anything you would type after ssh works
    cnotes ssh ann@web01 -p 2222

### note: how to reach it: who and where, the port, the key, a jump host
    ---
    host: admin@10.0.0.5
    port: 2222
    identity: ~/.ssh/work_ed25519
    jump: bastion.corp
    ---

### note: the password, from pass: C logs in with it, :secret copies it
    ---
    secret: pass:network/sw01
    ---

### note: a console cable
    ---
    protocol: serial
    device: /dev/ttyUSB0
    baud: 115200
    ---

### note: a console server's port, over telnet (management network only)
    ---
    protocol: telnet
    host: con1
    port: 7003
    ---

### note: a Windows desktop
    ---
    protocol: rdp
    host: CORP-ann@win01
    ---

### note: a command block: ! runs it in the session, :runbook steps through
    ```sh
    systemctl status nginx
    ```

### key: every saved session; Enter connects, n saves a new one
    S

### key: connect to the host note under the bar
    C

### key: sftp to the host
    F

### key: capture the session's screen into the host's note
    c

### key: run the command block under the bar, after asking
    !

### cmd: the password onto the clipboard for 30 seconds
    cnotes secret sw01

## Inventory and many hosts
guide: 15 Notes while you SSH
also: inventory, import, status, fanout, backup, backups, hosts

Host notes in bulk: import them, see which answer, run a command on many,
keep their configurations.

### cmd: a host note for each host in ~/.ssh/config
    cnotes import ssh-config

### cmd: from an asset list or RMM export, into hosts/hq
    cnotes import csv assets.csv --folder hq

### cmd: from nmap -oX scan.xml 10.0.0.0/24
    cnotes import nmap scan.xml --folder scan

### cmd: which hosts answer (status 1 when one does not)
    cnotes status

### cmd: every host in hosts/lab: uptime, into each note
    cnotes fanout lab -- uptime

### cmd: hosts tagged #web, and web07 by name
    cnotes fanout '#web' web07 -- 'df -h /'

### note: a device whose configuration cnotes backup keeps
    ---
    backup: ios
    ---

### cmd: keep the configuration of every router
    cnotes backup '#routers'

### cmd: what changed since the last one
    cnotes backup-diff core-sw1

### cmd: the hosts as a spreadsheet
    cnotes inventory --xlsx hosts.xlsx

## Subnet and scan
guide: 15 Notes while you SSH
also: subnet, scan, cidr, network, ip, ipv6, mask

A calculator for networks (it needs no vault), and a sweep to see who
answers. Only sweep networks you look after.

### cmd: network, mask, wildcard, broadcast, first and last host, how many
    cnotes subnet 10.20.1.5/22

### cmd: the same with a dotted mask
    cnotes subnet 10.20.1.5 255.255.252.0

### cmd: its four /24s, with their hosts
    cnotes subnet 10.0.0.0/22 --split 24

### cmd: IPv6 too
    cnotes subnet 2001:db8::/48 --split 64

### cmd: inside cnotes
    :subnet 10.0.0.0/24

### cmd: who answers, on which ports
    cnotes scan 10.20.0.0/24

### cmd: only ssh and RDP, with each address's name
    cnotes scan 10.20.0.0/24 --ports 22,3389 --names

### cmd: a host note for each that answers
    cnotes scan 10.20.0.0/24 --add --folder site2

## Settings
guide: 12 Settings
also: config, configuration, settings, options

Settings live in `~/.config/cnotes/config`, a line each; write only the
ones you want. `cnotes config` shows what cnotes understood.

### cmd: open the settings file
    nano ~/.config/cnotes/config

### cmd: the settings in effect, and where each came from
    cnotes config

### conf: open this vault when no folder is given
    vault = ~/notes

### conf: your editor
    editor = nano

### conf: new notes go into inbox/
    new_note_folder = inbox

### conf: number the preview's lines (and Vim's)
    line_numbers = on

### conf: select and copy with the mouse (off: your terminal's)
    mouse = on

### conf: how L writes a link: [Note](Note.md)
    link_style = markdown

### conf: properties as written, not as a table
    properties = source

### conf: reload by itself when files change on disk
    auto_reload = on

### conf: leave a folder out of search
    exclude = Archive/

### conf: no red against green
    theme = colorblind

### conf: Ctrl-N moves down, as in many editors
    key = ^n down

## Commands (:)
guide: 13 Using cnotes from scripts
also: colon, command, commands, cli, scripts

`:` runs a cnotes command without leaving cnotes; `Tab` lists them. A
number goes to a line instead.

### key: go to line 20
    :20

### key: select lines 5 to 15 (then y copies them)
    :5-15

### key: keep two chunks for y, a blank line between
    :5-15 20-25

### cmd: the open tasks, in a box
    :tasks

### cmd: broken links and notes nothing links to
    :check

### cmd: the shift on one page
    :handoff

### cmd: this note on paper
    :print

### cmd: the lessons, from lesson 8
    :tutorial 8

### cmd: a help card by name
    :help tasks

### cmd: the same card from a shell
    cnotes help tasks

### cmd: every command
    cnotes --help

## Keys
guide: 17 Cheat sheet
also: key, keys, keyboard, shortcuts, cheat

Every key on the notes screen. Keys act on the pane whose title is lit.

#### Move

### key: these topics and examples; again (or q, Esc) closes
    ?

### key: move in the focused pane; g and G (Home, End): its top and end
    j k

### key: switch pane: notes, the note's text, backlinks, links
    Tab Shift-Tab

### key: into the note's text, and back to the list
    → ←

### key: back to the note you jumped from; ] forward again
    Backspace [

### key: the note full screen (again: back)
    z

### key: line numbers on or off
    #

### key: quick switcher: type to find a note by name
    o Ctrl-P

#### In the note's text

### key: select lines, then copy them
    v y

### key: keep a chunk, to copy several together with y
    +

### key: scroll the note
    PgUp PgDn

#### Find

### key: search; matches are highlighted
    /

### key: the tag list; Enter shows a tag's notes
    t

### key: every property, with counts and types
    p

### key: clear the search, close the tag list
    Esc

#### Change

### key: notes: edit · backlinks: jump · links: follow, or make the note
    Enter

### key: edit the note in your editor
    e

### key: new note; new note from a template
    n N

### key: today's daily note
    d

### key: tasks: x ticks one off, n adds, e edits, d due date, Del deletes
    a

### key: rename, updating links; delete, to the trash
    R D

### key: undo a delete; the trash
    u T

### key: copy a [[link]] to the note; again: its path
    Y

### key: paste the clipboard's picture into the note; V shows one full screen
    Ctrl-V P V

### key: reload from disk
    r

### key: quit
    q

#### SSH and sessions

### key: sessions; connect; sftp
    S C F

### key: a shell beside cnotes, in the vault's folder
    $

### key: capture the session's screen; run the block under the bar
    c !

#### The mouse

### key: click selects; double-click opens; the wheel scrolls
    click

### key: in text: drag copies what it covers; double-click a word copies it
    drag

### key: right-click a note in the list: Connect, Read, Files, Edit, Rename, Delete
    right-click
