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
  - `note`: text for a note: `Enter` asks which note (a new one is made),
    `A` puts it into the note you were on (properties, between `---` lines,
    go into the note's own);
  - `search`: a search: `Enter` searches for it;
  - `key`, `cmd` (a shell or `:` command), `conf` (a line of the settings
    file), `vim` (keys or a command in Vim): `Enter` copies it.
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

### cmd: what Groceries links to, and whether each exists
    cnotes links Groceries

### cmd: its headings and ^ids, to link to them
    cnotes headings Groceries

### cmd: notes that name Groceries without linking to it
    cnotes mentions Groceries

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

### cmd: in Vim: a file by its name (Tab completes the path), its link after the cursor
    :CnotesAttach ~/Downloads/report.pdf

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

### cmd: every note's path, for a script
    cnotes list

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

### cmd: every tag, with how many notes have it
    cnotes tags

## Daily notes and tickets
guide: 08 Daily notes
also: daily, journal, log, ticket, tickets, timesheet

`d` opens today's note, named after the date, and makes it the first time.
`cnotes log` adds timed lines to it; tickets keep their own notes.

### key: today's daily note
    d

### cmd: make today's note if needed and print its path
    vim "$(cnotes daily)"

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

### cmd: the same from a shell: it prints the new note's path
    cnotes new recipes/Soup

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

### cmd: delete from a shell (to the trash); --dry-run says what would go
    cnotes delete Groceries

### cmd: what is in the trash, newest first
    cnotes trash

### conf: delete for good: no .trash, no undo
    delete_mode = permanent

## Printing and spelling
guide: 04 Your first note
also: print, printing, printer, paper, spell, spelling, dictionary

`:print` lays the note out for paper: the title on top, headings
underlined, tables in columns, no frontmatter. cnotes hands it to CUPS
(`lp`, else `lpr`), or under WSL to Windows' printers. `:spell` checks a
note before you share it, with hunspell or aspell.

### cmd: the note on screen, to the default printer
    :print

### key: only some lines: select them first, then :print
    v

### key: or select lines 5 to 15 by number, then :print
    :5-15

### cmd: what it would print, without printing
    :print --dry-run

### cmd: the printers you can use
    cnotes print --list

### cmd: two copies of Runbook, on the printer by the desk
    cnotes print Runbook --printer HP_B12 --copies 2

### cmd: just lines 12 to 40
    cnotes print Runbook --lines 12-40

### cmd: as a page in your browser (fonts, pictures), which prints itself
    cnotes print Runbook --browser

### cmd: the words your dictionary does not know, with suggestions
    :spell

### cmd: the same from a shell
    cnotes spell "Handoff notes"

### cmd: a name that is right: never flag it again (kept in .spelling)
    cnotes spell --add Zorbetta

### conf: British spelling (by default it follows LANG)
    spell_lang = en_GB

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

### cmd: the same for any protocol: telnet, serial, RDP, a database
    cnotes connect con1

### cmd: sftp to web01 with its note's settings
    cnotes sftp web01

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

### cmd: every configuration kept for it, and when
    cnotes backups core-sw1

### cmd: the hosts as a spreadsheet
    cnotes inventory --xlsx hosts.xlsx

## Snapshots and certificates
guide: 15 Notes while you SSH
also: snapshot, snapshots, snapshot-diff, certs, certificate, certificates, tls, ssl, expiry

A snapshot keeps a command's output on a host, like a configuration
backup, only when it changed. `certs` says when each TLS certificate
ends, and adds a renewal task a month before. The note names what to
keep; what runs comes from your settings, never from a note.

### note: keep web01's disks, routes and listening ports
    ---
    host: web01
    snapshot: disk, routes, listening
    ---

### cmd: take them on every host (nightly, from cron)
    cnotes snapshot all

### cmd: what changed in web01's disks since the last one
    cnotes snapshot-diff web01 disk

### cmd: every one kept for web01
    cnotes snapshots web01

### cmd: production's routes against staging's
    cnotes snapshot-diff web01 routes --with web01-staging

### conf: a snapshot of your own: ntp runs chronyc sources
    snapshot_profile = ntp: chronyc sources

### note: the ports whose certificates to check
    ---
    host: web01
    cert: 443, 8443
    ---

### cmd: every host's certificates: ok, soon or EXPIRED (exit 1 if not ok)
    cnotes certs all

### cmd: warn two weeks ahead instead of 30 days
    cnotes certs all --days 14

### cmd: hosts whose notes do not say: try port 443
    cnotes certs '#web' --ports 443

### cmd: from cron, every night at 2
    0 2 * * * cnotes snapshot all && cnotes certs all

## Changes and handoff
guide: 15 Notes while you SSH
also: change, changes, chg, handoff, shift, maintenance, runbook

A change record is a note with a plan, steps, rollback and checks, and
each host's configuration and snapshots kept before and after. The
handoff is the shift on one page, from what the vault already knows.

### cmd: open a change on sw01 and sw02: its note, and "before" kept
    cnotes change CHG0042 sw01 sw02 --title "Add VLAN 20"

### cmd: after the work: keep "after", and write what changed as diffs
    cnotes change CHG0042 --close

### cmd: in a change's note: close that one
    :change --close

### cmd: the open changes (--all: closed ones too)
    cnotes changes

### cmd: step through the note's sh blocks: y runs, s skips, Esc stops
    :runbook

### conf: change notes go in this folder
    change_folder = changes

### cmd: the shift's handoff: down, tickets, tasks due, ending soon, today's log
    cnotes handoff

### cmd: the same inside cnotes
    :handoff

### cmd: into today's note, under ## Handoff, where its links work
    cnotes handoff --save

### cmd: only the core hosts; ending soon means within 14 days
    cnotes handoff '#core' --days 14

### cmd: as a workbook, a sheet per section
    cnotes handoff --xlsx handoff.xlsx

### cmd: from cron, at 4:45 on weekdays
    45 16 * * 1-5 cnotes handoff --save

## Databases
guide: 15 Notes while you SSH
also: database, databases, sql, postgres, mysql, mssql, sqlite, schema

A database is a host note whose protocol names its client. The password
is never in the note: the client keeps it where it always does
(`~/.pgpass`, `~/.my.cnf`). A database's note is read-only until it says
`readonly: off`.

### note: a PostgreSQL database
    ---
    protocol: postgres
    host: ann@db01
    port: 5432
    database: shop
    ---

### note: a SQLite file in the vault
    ---
    protocol: sqlite
    file: files/shop.db
    ---

### note: a second note for changes: even here a change needs --write
    ---
    protocol: postgres
    host: ann@db01
    database: shop
    readonly: off
    ---

### key: open its client (psql, mysql, sqlite3...) beside the note
    C

### cmd: one query, its rows printed
    cnotes sql shop-db -- "select name, city from customers"

### cmd: the query and its rows into the note, under the time
    cnotes sql shop-db --save -- "select status, count(*) from orders group by status"

### cmd: the rows as a spreadsheet
    cnotes sql shop-db --xlsx orders.xlsx -- "select * from orders"

### cmd: inside cnotes, the SQL as typed
    :sql shop-db -- select count(*) from orders

### cmd: a note per table, its foreign keys as links
    cnotes import schema shop-db

### note: keep the schema each time it changes (cnotes snapshot)
    ---
    snapshot: schema
    ---

### cmd: what a migration did; --with staging-db: against staging
    cnotes snapshot-diff shop-db schema

## Packet capture
guide: 15 Notes while you SSH
also: capture, captures, tcpdump, tshark, termshark, wireshark, pcap, packets, sniff, sniffing

`:capture` records packets with tcpdump and keeps them with the note on
screen: the `.pcap` in the attachment folder, linked, with what it holds
(packets, kinds, the busiest conversations, the first lines). On a host's
note it captures on that host over ssh, leaving out its own ssh packets.
It stops at 1000 packets, after 60 seconds, or at `Ctrl-C`. tcpdump needs
root: `--sudo`, or `setcap` once.

### cmd: here, on every interface
    :capture here

### cmd: on a host's note: on that host, over ssh
    :capture

### cmd: one interface, only DNS
    :capture -i eth0 --filter "port 53"

### cmd: longer and more (Ctrl-C still stops it)
    :capture --seconds 300 --count 20000

### cmd: from a shell, on web01, into web01's note
    cnotes capture web01 --filter "host 10.0.0.5"

### cmd: here, through sudo, into today's note
    cnotes capture --sudo --filter icmp

### cmd: once, so tcpdump runs without sudo (here or on a host)
    sudo setcap cap_net_raw,cap_net_admin=eip $(command -v tcpdump)

### key: read the capture on the bar's line: termshark, else tshark or tcpdump
    V

#### Recipes: the filter, and what working looks like

### cmd: no address from DHCP: Discover, Offer, Request, ACK (no Offer: the server or the relay)
    :capture --filter "port 67 or port 68"

### cmd: slow or failing names: each A? gets an answer (none: the server or the path)
    :capture --filter "port 53"

### cmd: everything to and from one host
    :capture --filter "host 10.0.0.5"

### cmd: ping with no replies: requests only means the reply's path or a firewall
    :capture --filter icmp

### cmd: who has 10.0.0.1? two different answers is a duplicate address
    :capture --filter arp

### cmd: connections refused or cut: resets, and who sends them
    :capture --filter "tcp[tcpflags] & tcp-rst != 0"

### cmd: connection attempts: a SYN with no SYN-ACK is filtered on the way
    :capture --filter "tcp[tcpflags] & (tcp-syn|tcp-ack) == tcp-syn"

### cmd: VLAN tags on a trunk (an interface that keeps them, not any)
    :capture -i eth0 --filter vlan

### cmd: a TLS handshake that fails: the hello, then an alert or a reset
    :capture --filter "tcp port 443"

### cmd: everything but your own ssh session, here
    :capture here --filter "not port 22"

#### Reading one with tshark's display filters

### cmd: the TLS hellos: which name and versions the client asked for
    tshark -r capture.pcap -Y "tls.handshake.type == 1"

### cmd: only DNS, with the names
    tshark -r capture.pcap -Y dns

### cmd: retransmissions: loss on the path
    tshark -r capture.pcap -Y tcp.analysis.retransmission

### cmd: who talked to whom, and how much
    tshark -r capture.pcap -q -z conv,ip

### cmd: the web requests
    tshark -r capture.pcap -Y http.request

## Network checks
guide: 15 Notes while you SSH
also: ping, traceroute, mtr, dig, nslookup, curl, check, checks, reachability, latency

Each check runs here with the tool that does it best, shows its output as
it comes, and keeps it at the end of the note on screen under a dated
heading, so the ticket has the evidence. On a host's note, with no host
given, it checks that host. `Ctrl-C` stops one; `Enter` comes back.

### cmd: four pings (on a host's note: to that host)
    :ping 8.8.8.8

### cmd: every hop to it, with loss at each (mtr, else traceroute)
    :trace 8.8.8.8

### cmd: what a name points to (dig)
    :dns example.com

### cmd: its mail servers, asked of one server
    :dns example.com MX @1.1.1.1

### cmd: do TCP ports answer? open, refused or nothing (on a host's note: that host)
    :port 22 443

### cmd: a web page: its status, redirects, headers and timing
    :http intranet.example.com

### cmd: the same from a shell (a host's note works as the host)
    cnotes net ping web01

### cmd: the ports, kept in web01's note
    cnotes net port web01 22 443 --note web01

### cmd: the route, kept in a ticket's note
    cnotes net trace 8.8.8.8 --note "tickets/INC0042"

### cmd: what it would run, without running it
    cnotes net dns example.com MX @1.1.1.1 --dry-run

### cmd: the subnet 10.20.1.5/22 is in, and its hosts
    :subnet 10.20.1.5/22

### cmd: who answers on a network, on which ports
    cnotes scan 10.20.0.0/24 --names

## Engagements and loot
guide: 15 Notes while you SSH
also: engagement, engagements, pentest, penetration test, red team, loot, credentials, creds, passwords, hashes, scope, evidence, activity log, age, encrypt

An **engagement** is a vault for one job: `cnotes engagement new NAME` makes
it with scope, rules of engagement, an activity log, and folders for hosts,
findings and evidence. Every tool cnotes runs writes one UTC line to the
log (`log.md`): when, from which address, the command, its exit, how long,
and the SHA-256 of the file it produced. Credentials and hashes are kept in
an **encrypted loot store** (age), never in the vault; where it lives is
always said.

### cmd: a new engagement in this folder
    cnotes engagement new acme-2027-01

### cmd: where this engagement stands (name, credentials, counts, scope)
    cnotes engagement

### cmd: store a credential (encrypted; the value is not logged)
    cnotes loot add admin --where "10.0.0.5 SMB" --type "NTLM hash" --value aad3b435:8846...

### cmd: store one without it showing on the command line
    cnotes loot add svc_sql --where "10.0.0.9 MSSQL" --stdin

### cmd: the stored credentials, values hidden
    cnotes loot

### cmd: put one on the clipboard for 30 seconds
    cnotes loot show admin

### conf: keep the loot store on a host you control, not in the vault
    credentials = host:vault-server

### conf: your age identity (made on first use if missing)
    age_identity = ~/.config/cnotes/age-identity.txt

## Incidents
guide: 15 Notes while you SSH
also: incident, incidents, incident response, ir, forensics, compromised, hacked, breach, case, timeline, evidence collection

`cnotes ir HOST` collects evidence from a machine that may be compromised,
over one ssh session: the most short-lived things first, reading only,
nothing written there. Each piece is kept in `evidence/ir/` with its
SHA-256; what is worth a look goes into the host's note as tasks. A **case**
is a vault for one incident, with a timeline in UTC.

### cmd: evidence from a host (its sudo must not ask a password)
    cnotes ir web01 --sudo

### cmd: from an address with no note yet (one is made)
    cnotes ir admin@10.0.0.9 --sudo

### cmd: from this computer
    cnotes ir here --sudo

### key: on a host's note, in cnotes: that host
    :ir --sudo

### cmd: see exactly what it would run there
    cnotes ir web01 --dry-run

### cmd: what it collects, piece by piece
    cnotes ir pieces

### cmd: only these pieces, looking 30 days back
    cnotes ir web01 --only auth,logins,ssh-keys --days 30

### cmd: check later that nothing in a collection changed (in its folder)
    sha256sum -c SHA256SUMS

### cmd: open a case for an incident
    cnotes case new 2026-12-web01

### cmd: a line in the case's timeline, now
    cnotes case add "Took web01 off the network"

### cmd: one for something that happened earlier (UTC)
    cnotes case add --at "2026-12-22 03:10" "First login from 203.0.113.5"

### cmd: where the case stands
    cnotes case

## Baselines and drift
guide: 15 Notes while you SSH
also: baseline, baselines, drift, integrity, file integrity, tamper, tampering, aide, tripwire, changed files, monitoring

`cnotes baseline HOST` keeps a machine's state while it is good: users,
keys, open ports, boot services, setuid programs, ssh, sudo and firewall
settings, packages, and a SHA-256 of each file in `/etc` and the system
folders. `cnotes drift` says what changed since. New changes go into the
host's note as tasks; what an update did is only counted.

### cmd: a machine's baseline (its sudo must not ask a password)
    cnotes baseline web01 --sudo

### cmd: every host in a folder, at once
    cnotes baseline lab/ --sudo

### cmd: what changed on it since
    cnotes drift web01

### cmd: on every machine with a baseline
    cnotes drift

### key: on a host's note, in cnotes: that host
    :drift

### cmd: all of what the last look saw, without looking again
    cnotes drift web01 --last

### cmd: all of it is as it should be: make it the baseline
    cnotes drift web01 --accept

### cmd: the baselines, and what there is to review
    cnotes baseline

### cmd: in crontab: every morning, mail only if something is new
    0 6 * * * cnotes --vault ~/notes drift --quiet

### conf: a file that changes by itself
    drift_ignore = /etc/resolv.conf

### conf: a port that is never the same
    drift_ignore = listening tcp 127.0.0.1:*

## Hardening
guide: 15 Notes while you SSH
also: harden, hardening, secure, security check, security audit, compliance, lynis, cis, selinux, firewall, sshd, password policy, permissions

`cnotes harden HOST` checks whether a machine is set up as it should be: ssh,
firewall, SELinux or AppArmor, accounts, permissions, kernel, clock, logs and
open ports. What to fix is a task in the host's note, with how to fix it on
that system; the next run ticks what has been fixed. It changes nothing
there.

### cmd: check a host (its sudo must not ask a password)
    cnotes harden web01 --sudo

### cmd: this computer
    cnotes harden here --sudo

### cmd: every host, at once
    cnotes harden all --sudo

### key: on a host's note, in cnotes: that host
    :harden --sudo

### cmd: what it checks
    cnotes harden checks

### cmd: how each host stood when last checked
    cnotes harden

### cmd: a check this host need not pass
    cnotes harden web01 --sudo --accept ssh-x11

### note: the same, by hand, in the host's properties
    harden_accept: [ssh-x11, password-age]

### cmd: let Lynis look too; the next harden brings in what it found
    sudo lynis audit system

## Patches
guide: 15 Notes while you SSH
also: patches, patch, security updates, updates, cve, vulnerable, vulnerability, advisory, errata, dnf updateinfo, needs restarting, reboot, unattended

`cnotes patches HOST` says which security updates a machine waits for: how bad,
which CVEs, from which version to which, and whether a restart waits. It
installs nothing. They go in the host's note, with a task that the next run
ticks; `cnotes patches` alone shows all hosts in one table.

### cmd: what waits on a host (its sudo must not ask a password)
    cnotes patches web01 --sudo

### cmd: every host, at once
    cnotes patches all --sudo

### key: on a host's note, in cnotes: that host
    :patches --sudo

### cmd: all of them in one table, the worst first
    cnotes patches

### cmd: that table in a note
    cnotes patches --note Updates

### cmd: which hosts wait for a fix for one CVE
    cnotes patches CVE-2026-1234

### cmd: new package lists first (Debian, Ubuntu: if they are old)
    cnotes patches deb01 --sudo --refresh

### cmd: only what is new, for cron
    cnotes patches all --sudo --quiet

## Importing scans
guide: 15 Notes while you SSH
also: importing, masscan, rustscan, naabu, nuclei, httpx, ffuf, feroxbuster, gobuster, testssl, nessus, burp, nikto, scanners

cnotes files other tools' output into the host notes, by address, with the
raw file kept in `evidence/` and a line in the activity log. Port scanners
go into the services table (the same as nmap); vulnerability and web tools
get their own section in the host note, replaced on a re-import and never
touching your own notes.

### cmd: open ports from a fast scanner, into the services table
    cnotes import masscan scan.xml

### cmd: naabu's JSON (ip/port lines), into the services
    cnotes import naabu naabu.json

### cmd: nuclei findings (one JSON per line)
    cnotes import nuclei nuclei.jsonl

### cmd: httpx (titles, tech, status) into a Web section
    cnotes import httpx httpx.jsonl

### cmd: content discovery into a Content table
    cnotes import ffuf ffuf.json

### cmd: a Nessus export, its findings by host
    cnotes import nessus scan.nessus

### cmd: testssl.sh, the TLS problems
    cnotes import testssl testssl.json

### cmd: a Burp issues export
    cnotes import burp issues.xml

## Findings
guide: 15 Notes while you SSH
also: findings, finding, pentest report, security report, severity, cvss, risk, false positive, accept, remediation, sysreptor, ghostwriter, retest

`cnotes finding collect` makes one note for each thing that harden, patches, ir,
drift, nmap and the scanners' files say is wrong: how bad, where, why it matters
and how to fix it. Your own words in it stay when you collect again. `cnotes
finding report` puts them all in one report, as a note, a page or a Word file.

### cmd: a note for each thing found; again after the next run
    cnotes finding collect

### cmd: what is open, the worst first (a host's name: only what is on it)
    cnotes findings

### cmd: one of your own, with where it is
    cnotes finding new "Backups anyone can read" --severity high --at nas01:2049

### cmd: how bad it is: a word, or a CVSS vector (3.1 or 4.0)
    cnotes finding rate F-007 CVSS:3.1/AV:N/AC:L/PR:L/UI:N/S:U/C:H/I:H/A:N

### key: on a finding's note, in cnotes: fixed on that host
    :finding fixed web01

### cmd: known, and left as it is (false: it is not so)
    cnotes finding accept F-012 --why "the scanner logs in with it"

### cmd: two tools reported one thing: F-007 becomes part of F-003
    cnotes finding merge F-007 F-003

### cmd: the report, as a note and as a page to send
    cnotes finding report --html acme.html

### cmd: a row for each place, for a spreadsheet
    cnotes findings --all --xlsx findings.xlsx

### cmd: what a vector means, and its score
    cnotes cvss CVSS:4.0/AV:N/AC:L/AT:N/PR:N/UI:N/VC:H/VI:H/VA:H/SC:N/SI:N/SA:N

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

## nmap
guide: 15 Notes while you SSH
also: nmap, port scan, portscan, scanning, recon, reconnaissance, services, version scan, nse, nse scripts, jobs, setcap

`:nmap` runs nmap as you would, and keeps all of it: `-oA` into
`evidence/nmap/` (the `.xml`, `.nmap` and `.gnmap`), and every host that
answered into its note, found by address: the services table with
versions and reasons, each port's NSE output and CPEs, the OS guess,
names, MAC and traceroute, and a line per scan saying what it changed.
A port newly open adds a task to review it. Everything after `--` goes to
nmap as it is. On a host's note with no target, it scans that host.

### cmd: the 1000 most common TCP ports on a network
    :nmap top 10.0.0.0/24

### cmd: this host (on its note): versions and default scripts on the ports already found
    :nmap svc

### cmd: every TCP port, in the background; Ctrl-C need not wait for it
    cnotes nmap full 10.0.0.0/16 --bg

### cmd: background scans: progress, log, stop (what it found is kept)
    :jobs

### cmd: a background scan's output so far, and stopping it
    cnotes jobs log full-20270114-150211

### cmd: your own arguments, untouched: the hosts tagged #dmz
    cnotes nmap #dmz -- -sS -p- -T4 --min-rate 2000 --open

### cmd: UDP, with sudo
    cnotes nmap udp 10.0.0.5 --sudo

### cmd: the vuln scripts on a folder of host notes
    cnotes nmap vuln dmz

### cmd: a scan cut short: carry on where it stopped
    cnotes nmap --resume evidence/nmap/full-20270114-150211.gnmap

### cmd: scans made elsewhere (any nmap -oX or -oA), many at once
    cnotes import nmap scans/*.xml

### cmd: the profiles, and whether nmap has raw sockets here
    cnotes nmap profiles

### cmd: once: nmap's raw scans (SYN, UDP, OS) without sudo; cnotes adds --privileged
    sudo setcap cap_net_raw,cap_net_admin,cap_net_bind_service+eip $(command -v nmap)

### conf: a profile of your own
    nmap_profile = quick: -sS -T4 --top-ports 200 --open

### conf: keep tools' output somewhere else
    evidence_folder = engagement/evidence

### search: hosts with RDP open
    [open_ports:3389/tcp]

## Tables and reports
guide: 15 Notes while you SSH
also: table, tables, report, reports, spreadsheet, excel, xlsx, csv

Every list cnotes makes can be an Excel workbook: add `--xlsx FILE` to any
command that has `--json`. Headers stay in view, columns have filters,
and what needs you is red or amber.

### note: a Markdown table: :table shows it in columns
    | VLAN | Name   | Subnet        |
    |------|--------|---------------|
    | 10   | Users  | 10.0.10.0/24  |
    | 20   | Voice  | 10.0.20.0/24  |

### cmd: the tables of the note on screen
    :table

### cmd: a folder's notes as rows, their properties as columns
    cnotes table vendors

### cmd: the same, for a spreadsheet or a script
    cnotes table vendors --csv

### cmd: a note's tables, a sheet each
    cnotes table "VLAN plan" --xlsx vlans.xlsx

### cmd: the open tasks as a workbook
    cnotes tasks --xlsx tasks.xlsx

### cmd: the fleet and the help desk in one workbook, a sheet each
    cnotes report --xlsx week.xlsx

### cmd: the week's hours by day and ticket; totals are formulas
    cnotes timesheet --xlsx hours.xlsx

### cmd: last month instead of this week
    cnotes timesheet --from 2026-11-01 --to 2026-11-30

### cmd: a blank sheet to give whoever installs the kit
    cnotes inventory --template new.xlsx

### cmd: bring it back (saved as CSV): see what would change first
    cnotes import csv hosts.csv --replace --dry-run

### cmd: from cron, every Monday at 7
    0 7 * * 1 cnotes report --xlsx ~/reports/week.xlsx

## Publishing a website
guide: 15 Notes while you SSH
also: publish, website, site, html, share, web

`cnotes publish FOLDER` makes a folder of notes a small website anyone can
read in a browser: a page per note, "Linked from" at the bottom of each,
an index that filters as you type, and the pictures they show. Nothing in
a note runs on the page.

### cmd: runbooks/ as a website, in ~/cnotes-site/runbooks
    cnotes publish runbooks

### cmd: somewhere a web server serves, with a title
    cnotes publish runbooks --to /srv/www/runbooks --title "Help desk runbooks"

### cmd: the same from inside cnotes
    :publish runbooks

### note: keep this note off the site
    ---
    publish: false
    ---

### cmd: check its spelling first
    :spell

### cmd: open it: index.html is a file you can copy anywhere
    xdg-open ~/cnotes-site/runbooks/index.html

## Sync and Obsidian
guide: 14 Using it with Obsidian
also: sync, git, github, obsidian, computers, conflict

cnotes reads and writes an Obsidian vault as it is. `cnotes sync` keeps a
vault the same on all your computers through a private git repository,
with the login git already uses (an ssh key, or `gh auth login`).

### cmd: once, where your notes are: a private GitHub repository (needs gh)
    cnotes sync create notes

### cmd: or one you made on github.com; the same on each other computer
    cnotes sync setup git@github.com:YOU/notes.git

### cmd: send what changed here, bring in what changed elsewhere
    cnotes sync

### cmd: the same from inside cnotes
    :sync

### cmd: the remote, the last sync, and what waits to go
    cnotes sync status

### conf: sync by itself: at start, after edits, every 10 minutes, at quit
    sync = on

### search: copies made when a note changed on two computers
    conflict

### conf: open your Obsidian vault when no folder is given
    vault = ~/Documents/Obsidian/Work

## Vim
guide: 03 Pick an editor
also: vim, vi, neovim, nvim, editor, vimrc

`e` opens a note in your editor and cnotes comes back when you leave it.
In Vim, `i` starts typing and `Esc` stops; everything else here is typed
after `Esc`. `make install-vim` (from where you built cnotes, without
sudo) adds completion of links, tags and properties.

#### Save and leave

### vim: save and go back to cnotes
    :wq

### vim: save, and keep writing
    :w

### vim: leave without saving
    :q!

#### Write

### vim: a new line below this one, typing; O: above
    o

### vim: type at the end of the line
    A

### vim: replace the word under the cursor
    ciw

### vim: undo; Ctrl-R: redo
    u

### vim: do the last change again (here, or on the next line)
    .

### vim: make lines 2 to 6 tasks: Ctrl-V, j down to 6, I, type, Esc
    Ctrl-V jjjj I- [ ] Esc

### vim: rewrap the paragraph to the line width
    gqip

#### Move and find

### vim: the top of the note; G: the end
    gg

### vim: to line 20
    :20

### vim: find a word; n: the next one
    /plumber

### vim: change every old to new in the note
    :%s/old/new/g

### vim: open the web address under the cursor in your browser
    gx

#### Copy and move lines

### vim: delete a line (it can be pasted); 3dd: three
    dd

### vim: copy a line; then p pastes it below the cursor
    yy p

### vim: select lines (j and k grow it), then copy, delete or indent
    V y d >

#### Links and pictures (with the plugin)

### vim: your notes, to pick one; Enter closes the link
    [[

### vim: that note's headings; [[#: this note's
    [[Groceries#

### vim: your tags (after a space)
    #

### vim: complete by hand, where it did not open by itself
    Ctrl-X Ctrl-O

### vim: the clipboard's picture into the vault, its link at the cursor
    :CnotesPasteImage

### vim: a file into the vault by its name, its link at the cursor
    :CnotesAttach ~/Downloads/report.pdf

#### Spelling

### vim: check as you type (en_us)
    :setlocal spell spelllang=en_us

### vim: the next misspelled word; [s: the one before
    ]s

### vim: suggestions for the word under the cursor; zg: it is right
    z=

#### Your vimrc

### cmd: install the plugin (from the folder you built cnotes in)
    make install-vim

### cmd: in your vimrc: \p pastes a picture
    nnoremap <leader>p :CnotesPasteImage<CR>

### cmd: in your vimrc: complete only on Ctrl-X Ctrl-O
    let g:cnotes_auto = 0

### cmd: in your vimrc: do not add ]] after [[
    let g:cnotes_close_brackets = 0

### cmd: in your vimrc: spell check every note
    autocmd FileType markdown setlocal spell spelllang=en_us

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

## Lessons and courses
guide: 00 Learning with the tutorial
also: tutorial, lesson, lessons, guide, playground, course, courses, quiz, exam

The tutorial is short lessons in a vault of practice notes (yours are not
touched). The guide is the full explanation, a note per chapter; each
topic here ends with its chapter. Course packs add lessons checked on a
lab.

### cmd: the lessons, from where you stopped
    cnotes tutorial

### cmd: start at lesson 8 (--restart: from the start)
    cnotes tutorial --lesson 8

### cmd: inside cnotes
    :tutorial 8

### cmd: the guide, at chapter 9; or by name
    cnotes guide 9

### cmd: the tutorial's vault with every lab ready, no lessons: try anything
    cnotes playground

### cmd: put the playground back as new
    cnotes playground --reset

### cmd: what each feature needs installed, and what is missing
    cnotes setup --check

### cmd: a course pack's lessons, checked on its lab
    cnotes course ~/courses/ccna-practice

### cmd: a 20-question quiz from it
    cnotes course ~/courses/ccna-practice --quiz --count 20

### cmd: how ready you are, weakest sections first
    cnotes course ~/courses/ccna-practice --progress

### cmd: the questions you missed, until each is right twice
    cnotes course ~/courses/ccna-practice --review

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

### cmd: everything cnotes knows about the vault, for a bug report
    cnotes dump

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
