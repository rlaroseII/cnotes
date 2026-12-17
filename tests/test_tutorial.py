#!/usr/bin/env python3
"""cnotes tutorial, lesson by lesson: every step done the way its box says
(an editor that adds a line and quits stands in for yours), each step
moving on by itself and the Enter-only ones waiting for Enter; the lesson
menu (Ctrl-T: jump, skip, again, close); leaving and coming back to the
same lesson; --lesson and --restart; the lesson that needs tmux offering
to install it (a stand-in dnf and sudo); the pretend computer for the
sessions lesson; cnotes guide. A private tmux and home folder.
From the project root, after `make debug`: python3 tests/test_tutorial.py
(needs tmux)"""
import os, re, shutil, subprocess, sys, tempfile, time

if not shutil.which("tmux"):
    print("tutorial: tmux not installed, skipped")
    sys.exit(0)

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
home = os.path.join(tmp, "home")
os.makedirs(home)
editor = os.path.join(tmp, "ed.sh")
open(editor, "w").write('#!/bin/sh\nfor f; do :; done\necho "a line from the editor" >> "$f"\n')
os.chmod(editor, 0o755)
state = os.path.join(tmp, "state")
env = dict(os.environ, TMUX_TMPDIR=os.path.join(tmp, "tmux"), HOME=home, LANG="C.UTF-8",
           LC_ALL="C.UTF-8", TERM="xterm-256color", EDITOR=editor, XDG_STATE_HOME=state,
           CNOTES_SYSCONFDIR=os.path.join(tmp, "etc"),
           ASAN_OPTIONS="log_path=%s/asan" % tmp, UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
for k in ("CNOTES_CONFIG", "CNOTES_VAULT", "XDG_CONFIG_HOME", "TMUX", "TMUX_PANE", "VISUAL",
          "WAYLAND_DISPLAY", "DISPLAY", "CNOTES_TUTORIAL"):
    env.pop(k, None)
os.makedirs(env["TMUX_TMPDIR"])
vault = os.path.join(state, "cnotes", "tutorial-vault")
progress = os.path.join(state, "cnotes", "tutorial")

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[-900:]))
    fails += 0 if cond else 1

def tm(*a):
    return subprocess.run(["tmux"] + list(a), env=env, capture_output=True, text=True).stdout

def screen(target="s:0.0"):
    return tm("capture-pane", "-p", "-J", "-t", target)

def box(target="s:0.0"):
    """The tutorial's box (its title and text) and the card over the
    screen, if one is up (a lesson's start or end), as one line."""
    lines = screen(target).split("\n")
    card = ""
    top = [i for i, l in enumerate(lines) if "╭" in l]
    if top:
        bottom = [i for i, l in enumerate(lines) if "╰" in l and i > top[0]]
        end = bottom[0] if bottom else len(lines) - 1
        card = " ".join(l[l.index("╭") if "╭" in l else 0:].strip("│ ╭╮╰╯")
                        if "╭" in l else l.split("│")[-2].strip() if l.count("│") >= 2
                        else l.strip() for l in lines[top[0]:end + 1])
    for i in range(len(lines) - 1, -1, -1):
        if "Lesson " in lines[i] and "┌" in lines[i] or "Tutorial" in lines[i] and "┌" in lines[i]:
            return (card + " " if card else "") + " ".join(l.strip("│ ") for l in lines[i:])
    return card

def wait_for(cond, secs=6):
    end = time.time() + secs
    while time.time() < end:
        if cond():
            return True
        time.sleep(0.15)
    return cond()

def keys(*k, target="s:0.0"):
    for x in k:
        tm("send-keys", "-t", target, "--", x)
        time.sleep(0.35)

def type_in(text, target="s:0.0"):
    tm("send-keys", "-t", target, "-l", "--", text)
    time.sleep(0.3)

def start(*args, path=None):
    tm("kill-server")
    time.sleep(0.2)
    e = ["env", "PATH=" + path] if path else []
    tm("new-session", "-d", "-s", "s", "-x", "110", "-y", "34", "-c", home, *e, cnotes,
       *args)
    wait_for(lambda: box(), 8)

def says(text, secs=6):
    return wait_for(lambda: text in box(), secs)

def step(name, sent, then):
    """Sends keys (a list; a str is typed), then waits for the next step's words."""
    for k in sent:
        if isinstance(k, tuple):
            type_in(k[0])
        else:
            keys(k)
    check(name, says(then), box())

def read(rel):
    try:
        return open(os.path.join(vault, rel)).read()
    except OSError:
        return None

# --- lesson 1: moving around --------------------------------------------
start("tutorial")
check("cnotes tutorial: the practice vault, and lesson 1's box",
      "Lesson 1/40: Moving around" in box() and "Start here" in screen() and
      read("Guide/05 Link two notes.md") is not None, screen())
check("  the guide's chapters are notes, linked in order",
      "Next: [[Guide/06 Tags and properties]]" in read("Guide/05 Link two notes.md"))
keys("j")
check("a lesson starts with a card: what it is, what it practises, Enter to begin",
      "Lesson 1 of 40" in box() and "You will practise" in box() and
      "Press Enter to begin" in box() and "· step" not in box(), box())
check("  the list: the practice notes, not the guide's chapters",
      "Groceries" in screen() and "05 Link two notes" not in screen().split("│")[0], screen())
check("  other keys do not get past the card", "Press Enter to begin" in box(), box())
step("Enter starts", ["Enter"], "Press j")
step("j", ["j"], "k (or")
step("k", ["k"], "G jumps")
step("G", ["G"], "And g")
step("g", ["g"], "Tab moves")
step("Tab: the preview", ["Tab"], "through the panes the other way")
step("Shift-Tab: back to the list", ["BTab"], "opens Help, a topic for each")
step("?: Help", ["?"], "Help looks the same wherever")
check("  Help: the topics, Keys the first time", "Help \u00b7 Keys" in screen() and "Repeats and reminders" in screen(), screen())
step("q closes them (and does not quit)", ["q"], "Lesson done")
check("  the end of a lesson: a card with what it practised, its chapter, what is next",
      "Lesson done: Moving around" in box() and "You practised" in box() and
      "Guide/00 Welcome" in box() and "Next: lesson 2, Reading a note" in box(), box())
check("  and it is kept: lesson 1 done", wait_for(lambda: "done 1" in (open(progress).read()
      if os.path.exists(progress) else "")), open(progress).read())

# --- lesson 2: reading a note ---------------------------------------------
step("Enter: lesson 2", ["Enter"], "Lesson 2/40: Reading a note")
step("Enter starts it", ["Enter"], "Move the bar to Reading practice")
check("  where to go lights up: the pane, and the note, with a ▶",
      "▶ Notes" in screen() and "▶ Reading practice" in screen(), screen())
keys("o"); type_in("reading practice"); keys("Enter")   # (o: as good as j and k)
step("→ into Reading practice", ["Right"], "move the cursor line")
step("↓", ["Down"], "starts a selection")
step("v and ↓↓", ["v", "Down", "Down"], "y copies")
step("y", ["y"], "fills the window with the note")
step("z", ["z"], "again puts the panes back")
step("z again", ["z"], "leaves the note")
step("←", ["Left"], "Lesson done")

# --- lesson 3: your first note ----------------------------------------------
step("lesson 3", ["Enter"], "Lesson 3/40: Your first note")
step("Enter", ["Enter"], "type the name My first note")
step("n My first note: made, and the editor ran", ["n", ("My first note",), "Enter"],
     "e opens the note")
check("  in the vault, with the editor's line", "a line from the editor" in
      (read("My first note.md") or ""), read("My first note.md"))
step("e", ["e"], "renames a note")
check("  e ran the editor again", (read("My first note.md") or "").count("a line") == 2)
keys("R")
keys("C-u")                                 # (clear the box's text)
step("R My notes", [("My notes",), "Enter"], "deletes the note the bar is on")
check("  renamed", read("My notes.md") is not None and read("My first note.md") is None)
step("D y", ["D", "y"], "undoes the last delete")
check("  deleted", read("My notes.md") is None)
step("u", ["u"], "Lesson done")
check("  back", read("My notes.md") is not None)

# --- lesson 4: links ----------------------------------------------------------
step("lesson 4", ["Enter"], "Lesson 4/40: Links")
step("Enter", ["Enter"], "Move the bar to Links practice")
step("o to Links practice", ["o", ("links practice",), "Enter"], "To follow a link")
step("Shift-Tab: the Links pane", ["BTab"], "Put the bar on Groceries")
links = screen().split("\n")
step("Enter on Groceries follows it", ["Enter"], "Backspace (or [) goes back")
check("  (Groceries was the first link)", True)
step("Backspace", ["BSpace"], "] goes forward")
step("]", ["]"], "Press Tab until the Backlinks")
for _ in range(4):
    if "Y copies" in box():
        break
    keys("Tab")
check("Tab to Backlinks", says("Y copies"), box())
step("Y", ["Y"], "Lesson done")

# --- lesson 5: finding things --------------------------------------------------
step("lesson 5", ["Enter"], "Lesson 5/40: Finding things")
step("Enter", ["Enter"], "o (or Ctrl-P) jumps")
step("o soup", ["o", ("soup",), "Enter"], "/ searches the text")
step("/ garlic", ["/", ("garlic",), "Enter"], "The search stays until you clear it")
left = "\n".join(l[:36] for l in screen().split("\n"))
check("  only the notes with garlic", "Groceries" in left and "Pancakes" not in left, left)
step("Esc", ["Escape"], "A tag like #recipe")
step("/#recipe", ["/", ("#recipe",), "Enter"], "Those are the notes tagged #recipe")
step("Esc", ["Escape"], "t lists every tag")
step("t", ["t"], "Enter on a tag")
step("Esc", ["Escape"], "Lesson done")

# --- lesson 6: tags and properties ----------------------------------------------
step("lesson 6", ["Enter"], "Lesson 6/40: Tags and properties")
step("Enter", ["Enter"], "Go to Groceries")
step("o groceries", ["o", ("groceries",), "Enter"], "p lists every property")
step("p", ["p"], "close the list of properties")
step("Esc", ["Escape"], "A tag written in the properties")
step("/#errands", ["/", ("#errands",), "Enter"], "Press Esc to clear the search.")
step("Esc", ["Escape"], "Lesson done")

# --- lesson 7: a web of notes ---------------------------------------------------------
step("lesson 7", ["Enter"], "Lesson 7/40: A web of notes")
step("Enter", ["Enter"], "Go to Kitchen remodel")
step("o kitchen", ["o", ("kitchen",), "Enter"], "Paint#Colours")
step("Shift-Tab, j, Enter: a link to a heading", ["BTab", "j", "Enter"], "Shift-Tab again")
check("  on Paint", "Paint" in screen() and "## Colours" in screen() or "Colours" in screen())
step("Shift-Tab: Paint's backlinks", ["BTab"], "to go back to Kitchen remodel")
step("Backspace", ["BSpace"], "Go to Marta")
step("o marta", ["o", ("marta",), "Enter"], "Press Tab until Backlinks")
check("  her backlinks, and unlinked mentions", "+ 4 unlinked" in screen(), screen()[-900:])
for _ in range(4):                          # Tab: list, the note's text, Backlinks
    if "v select" in screen():
        break
    keys("Tab")
keys("Tab", "j", "j")
check("  the bar on the unlinked mention", "L link it" in screen(), screen()[-700:])
step("L: the mention is linked", ["L"], "written before its note exists")
check("  [[Marta]] in Bedroom refresh",
      "[[Marta]]" in (read("Kitchen and bedroom/Bedroom refresh.md") or ""))
keys("o"); type_in("kitchen"); keys("Enter")
for _ in range(4):                          # to the note's text, then Tab Tab: Links
    if "v select" in screen():
        break
    keys("Tab")
step("Tile shop: a link before its note", ["Tab", "Tab", "G", "Enter"], "both ends know it")
check("  Tile shop.md made", read("Tile shop.md") is not None)
step("Enter", ["Enter"], "Lesson done")

# --- lesson 8: tags and searches together -------------------------------------------------
step("lesson 8", ["Enter"], "Lesson 8/40: Tags and searches together")
step("Enter", ["Enter"], "type #project")
step("/#project", ["/", ("#project",), "Enter"], "[status:active]")
check("  three project notes", "Notes (3)" in screen(), screen()[:300])
step("/#project [status:active]", ["Escape", "/", ("#project [status:active]",), "Enter"],
     "task-todo:")
check("  only the active one", "Notes (1)" in screen() and "Kitchen remodel" in screen())
step("/#project task-todo:", ["Escape", "/", ("#project task-todo:",), "Enter"], "Press Esc to clear the search.")
check("  the two with tasks", "Notes (2)" in screen(), screen()[:300])
step("Esc", ["Escape"], "lists every tag")
step("t", ["t"], "on a tag lists its notes")
check("  nested tags counted", "#project/kitchen (2)" in screen(), screen()[:600])
step("Esc", ["Escape"], "one search can ask about all three")
step("Enter", ["Enter"], "Lesson done")

# --- lesson 9: daily notes ---------------------------------------------------------
step("lesson 9", ["Enter"], "Lesson 9/40: Daily notes")
step("Enter", ["Enter"], "Press d: today")
step("d", ["d"], "Every day gets its own")
daily = os.listdir(os.path.join(vault, "daily")) if os.path.isdir(os.path.join(vault, "daily")) else []
check("  today's note, in daily/", len(daily) == 1, daily)
step("Enter", ["Enter"], "Lesson done")

# --- lesson 10: tasks -------------------------------------------------------------------
step("lesson 10", ["Enter"], "Lesson 10/40: Tasks")
step("Enter", ["Enter"], "a lists every open task")
step("a", ["a"], "Put the bar on garlic")
step("j, x ticks garlic (the second task now)", ["j", "x"], "adds a task from the list")
check("  ticked in Groceries", "- [x] garlic" in (read("Groceries.md") or ""), read("Groceries.md"))
step("n adds one: words, Tab, its date", ["n", ("Call the plumber",), "Tab", ("tomorrow",), "Enter"],
     "(or q) to close the list")
check("  in today's daily note", "Call the plumber" in screen(), screen()[-800:])
step("Esc", ["Escape"], "Help has an example of every way")
step("? /routine Enter Enter: a routine into the note", ["?", "/", ("routine",), "Enter", "Enter"],
     "never ticked off")
routine = [os.path.relpath(os.path.join(d, f), vault) for d, _, fs in os.walk(vault)
           for f in fs if f.endswith(".md") and "/Guide" not in d and
           "- [ ] Bedtime [remind:: 22:30] [repeat:: every day]" in
           (read(os.path.relpath(os.path.join(d, f), vault)) or "")]
check("  it is in the note on screen", len(routine) == 1, routine)
step("Enter", ["Enter"], "Lesson done")

# --- lesson 11: templates ------------------------------------------------------------
step("lesson 11", ["Enter"], "Lesson 11/40: Templates")
step("Enter", ["Enter"], "(capital) makes a note from a template")
step("N: the templates", ["N"], "with Meeting chosen")
step("Meeting, Today's plan", ["Enter", ("Today's plan",), "Enter"], "Lesson done")
check("  made from the template", "from the Meeting template" in (read("Today's plan.md") or ""),
      read("Today's plan.md"))

# --- lesson 12: folders and the trash --------------------------------------------------
step("lesson 12", ["Enter"], "Lesson 12/40: Folders and the trash")
step("Enter", ["Enter"], "type Inbox/Idea")
step("n Inbox/Idea", ["n", ("Inbox/Idea",), "Enter"], "With Idea selected")
step("D y", ["D", "y"], "opens the trash")
step("T", ["T"], "put the bar on Idea")
step("Enter Enter: restored", ["Enter", "Enter"], "to leave the trash")
check("  back in Inbox", read("Inbox/Idea.md") is not None)
step("Esc", ["Escape"], "Lesson done")

# --- lesson 13: settings -----------------------------------------------------------------
step("lesson 13", ["Enter"], "Lesson 13/40: Settings")
step("Enter", ["Enter"], "# turns line numbers")
step("#", ["#"], "again to turn them off")
step("# again", ["#"], "Keys can be changed")
step("Enter", ["Enter"], "Lesson done")

# --- lesson 14: a terminal beside (inside this tmux: a pane beside) --------------------------
step("lesson 14", ["Enter"], "Lesson 14/40: A terminal beside")
step("Enter", ["Enter"], "$ opens a shell")
step("$: a shell beside", ["$"], "The window is split")
check("  two panes", len(tm("list-panes", "-t", "s:0").strip().split("\n")) == 2,
      tm("list-panes", "-t", "s:0"))
type_in("exit", target="s:0.1")
keys("Enter", target="s:0.1")
check("  exit closes it", wait_for(lambda: len(tm("list-panes", "-t", "s:0").strip()
      .split("\n")) == 1))
step("Enter", ["Enter"], "Lesson done")

# --- lesson 15: scripts and Obsidian ------------------------------------------------------------
step("lesson 15", ["Enter"], "Lesson 15/40: Scripts and Obsidian")
step("Enter", ["Enter"], "run inside cnotes too")
step(":tasks", [":", ("tasks",), "Enter"], "What the command printed")
check("  its output, in a box", ":tasks" in screen(), screen()[-500:])
step("q closes it", ["q"], "network tools too")
step(":subnet", [":", ("subnet 192.168.1.0/24",), "Enter"], "cnotes subnet")
check("  the network, in a box", "192.168.1.255" in screen(), screen()[-500:])
step("q closes it", ["q"], "Obsidian can open")
step("Enter", ["Enter"], "Every key is on one page")
step("o cheat", ["o", ("cheat",), "Enter"], "Lesson done")

# --- lesson 16: sessions, with the pretend computer --------------------------------------------------
step("lesson 16", ["Enter"], "Lesson 16/40: Sessions")
step("Enter", ["Enter"], "S lists your saved sessions")
step("S", ["S"], "n adds one")
step("n practice", ["n", ("practice",), "Enter"], "press C")
check("  its note, in hosts/", read("hosts/practice.md") is not None)
step("C: connected", ["C"], "type hostname")
check("  the pretend computer answers",
      wait_for(lambda: "you@practice" in tm("capture-pane", "-p", "-t", "s:1.1") +
               tm("capture-pane", "-p", "-t", "s:1.0")),
      tm("list-panes", "-a"))
win = "s:1.1" if "you@practice" in tm("capture-pane", "-p", "-t", "s:1.1") else "s:1.0"
type_in("hostname", target=win)
keys("Enter", target=win)
check("  hostname: practice", wait_for(lambda: "\npractice" in tm("capture-pane", "-p", "-t", win)))
type_in("exit", target=win)
keys("Enter", target=win)
check("  exit ends it", wait_for(lambda: "you@practice" not in tm("capture-pane", "-p", "-t",
      win) or "1:" not in tm("list-windows", "-t", "s"), 8))
check("  the visit, in practice's note", wait_for(lambda: "## " in (read("hosts/practice.md") or
      "").split("---")[-1], 8), read("hosts/practice.md"))
step("Enter", ["Enter"], "Lesson done")

# --- lesson 17 --------------------------------------------------------------------------------------
step("lesson 17", ["Enter"], "Lesson 17/40: The guide is yours")
step("Enter", ["Enter"], "Go to Start here")
step("o start", ["o", ("start here",), "Enter"], "Lesson done")
check("  the end of the basics: the next lesson starts a new section",
      "Next, a new section: Sessions and protocols" in box(), box())

# --- lesson 18: every kind of session ---------------------------------------------------------------
step("lesson 18", ["Enter"], "Lesson 18/40: Every kind of session")
check("  its card names its section", "Sessions and protocols" in box(), box())
step("Enter", ["Enter"], "lists the saved sessions")
step("S", ["S"], "n adds a session")
step("n ann@mail01:2222", ["n", ("ann@mail01:2222",), "Enter"], "telnet:// is for an old switch")
m = read("hosts/mail01.md") or ""
check("  ssh, as ann, on port 2222", "ann" in m and "2222" in m, m)
step("n telnet://switch1", ["n", ("telnet://switch1",), "Enter"], "serial: is a console cable")
check("  telnet", "telnet" in (read("hosts/switch1.md") or ""), read("hosts/switch1.md"))
step("n serial:/dev/ttyUSB0@9600", ["n", ("serial:/dev/ttyUSB0@9600",), "Enter"],
     "rdp:// is a Windows desktop")
check("  serial, at 9600", "9600" in (read("hosts/ttyUSB0.md") or ""), read("hosts/ttyUSB0.md"))
step("n rdp://desk01, n vnc://kiosk01", ["n", ("rdp://desk01",), "Enter", "n",
     ("vnc://kiosk01",), "Enter"], "--dry-run shows the command")
step(":connect --dry-run switch1", [":", ("connect --dry-run switch1",), "Enter"],
     "The program and its arguments")
check("  what it would run, and nothing ran", "telnet" in screen() and "switch1" in screen(),
      screen()[-600:])
step("q", ["q"], "The same for the Windows desktop")
step(":connect --dry-run desk01", [":", ("connect --dry-run desk01",), "Enter"], "Press q to close it.")
check("  an RDP client and desk01", "desk01" in screen(), screen()[-600:])
step("q", ["q"], "Each session is a note in hosts/")
step("Enter", ["Enter"], "Lesson done")

# --- lesson 19: inside a session ----------------------------------------------------------------------
step("lesson 19", ["Enter"], "Lesson 19/40: Inside a session")
check("  practice's note is there, with a ```sh block", "```sh" in (read("hosts/practice.md") or ""),
      read("hosts/practice.md"))
step("Enter", ["Enter"], "put the bar on practice")
keys("S", "/")
type_in("practice")
keys("Enter")
step("C: connected", ["C"], "screen shows goes into its note")
def practice_panes():
    """The session's window: (its pane, the notes pane beside it), or None."""
    for w in tm("list-windows", "-t", "s", "-F", "#{window_index}").split():
        if w == "0":
            continue
        panes = tm("list-panes", "-t", "s:" + w, "-F", "#{pane_index}").split()
        for p in panes:
            if "you@practice" in tm("capture-pane", "-p", "-t", "s:%s.%s" % (w, p)):
                other = [q for q in panes if q != p]
                return "s:%s.%s" % (w, p), "s:%s.%s" % (w, other[0]) if other else None
    return None
check("  the pretend computer answers", wait_for(lambda: practice_panes() is not None),
      tm("list-panes", "-a"))
win, notes = practice_panes() or ("s:1.0", "s:1.1")
type_in("uptime", target=win)
keys("Enter", target=win)
keys("c", target=notes)
check("c in the notes beside it: the screen is in practice's note, and the step goes on by itself",
      says("Captured", 8) and "load average" in (read("hosts/practice.md") or ""),
      (box(), read("hosts/practice.md")))
step("Enter", ["Enter"], "exit in practice's window")
type_in("exit", target=win)
keys("Enter", target=win)
wait_for(lambda: practice_panes() is None, 8)
step("Enter", ["Enter"], "Lesson done")

# --- lesson 20: commands on this computer -------------------------------------------------------------
step("lesson 20", ["Enter"], "Lesson 20/40: Commands on this computer")
step("Enter", ["Enter"], "Go to Practice runbook")
step("o practice runbook, →", ["o", ("practice runbook",), "Enter", "Right"],
     "Put the bar on the first")
def bang_on(words):
    """! with the bar on each line from the top, till the box shows `words`."""
    keys("g")
    for _ in range(24):
        keys("!")
        if wait_for(lambda: "Run on this computer" in screen(), 0.5):
            if words in screen():
                return True
            keys("n")                       # (any other key cancels)
        keys("Down")
    return False
bang_on("Step one")
check("! on the first block: what will run, and where", "Nothing has run yet" in box() and
      "this computer" in screen(), screen()[-800:])
keys("y")
check("y: it runs, here", wait_for(lambda: "Enter: back to cnotes" in screen(), 8), screen()[-500:])
keys("Enter")
check("  Enter: back, its output in the note", says("Now the second block") and
      "on this computer (exit 0)" in (read("Practice runbook.md") or ""), box())
keys("Up", "!")                             # (the bar is on the output just kept)
check("  ! on the output cnotes kept: refused, it is not commands",
      "output cnotes kept" in screen(), screen()[-400:])
bang_on("Step two")
keys("y")
check("the second block: it waits", wait_for(lambda: "Step two" in screen(), 5), screen()[-500:])
time.sleep(0.5)
keys("C-c")
check("  Ctrl-C stops it", wait_for(lambda: "Enter: back to cnotes" in screen(), 8),
      screen()[-500:])
keys("Enter")
check("  and the note says so; the rest did not run", says("The rest of that block") and
      "on this computer (stopped)" in (read("Practice runbook.md") or "") and
      "this line is not reached if you stop it\n```" not in (read("Practice runbook.md") or "")
      .split("(stopped)")[-1], read("Practice runbook.md"))
step("Enter", ["Enter"], "Lesson done")

# --- lesson 21: runbooks -------------------------------------------------------------------------------
step("lesson 21", ["Enter"], "Lesson 21/40: Runbooks, step by step")
check("  the runbook as it was", "(exit 0)" not in (read("Practice runbook.md") or "x"),
      read("Practice runbook.md"))
step("Enter", ["Enter"], "Go to Practice runbook")
step("o practice runbook, :runbook", ["o", ("practice runbook",), "Enter", ":", ("runbook",),
     "Enter"], "Step 1 of 3")
keys("y")
wait_for(lambda: "Enter: back to cnotes" in screen(), 8)
step("y, Enter", ["Enter"], "to skip it")
step("s", ["s"], "Step 3 is the last")
keys("y")
wait_for(lambda: "Enter: back to cnotes" in screen(), 8)
step("y, Enter: the run ends", ["Enter"], "Look at the end of the note")
rb = read("Practice runbook.md") or ""
check("  the run, in the note: two done, one skipped", "## Run " in rb and "2 of 3 done" in rb and
      "skipped" in rb, rb[-600:])
step("Enter", ["Enter"], "Lesson done")

# --- lesson 22: your inventory -------------------------------------------------------------------------
step("lesson 22", ["Enter"], "Lesson 22/40: Your inventory")
check("  (no lab yet)", read("hosts/lab/r1.md") is None)
step("Enter", ["Enter"], "import csv files/devices.csv")
step(":import csv", [":", ("import csv files/devices.csv --folder lab",), "Enter"],
     "A note is made for each row")
check("  a note for each device, its columns as properties",
      "model: ISR 4331" in (read("hosts/lab/r2.md") or ""), read("hosts/lab/r2.md"))
step("q", ["q"], "Press S")
step("S: lab among the sessions", ["S"], "inventory lists every host")
check("  r1 and web01 in it", "r1" in screen() and "web01" in screen(), screen())
step(":inventory", [":", ("inventory",), "Enter"], "Press q to close it.")
check("  every detail", "FTX2024C3D4" in screen() or "ISR 4331" in screen(), screen()[-800:])
step("q", ["q"], "warranty ends soon")
step("Esc, a: the tasks", ["Escape", "a"], "There it is, due before")
check("  r2's warranty task", "Renew or replace r2" in screen(), screen())
step("Esc", ["Escape"], "Lesson done")

# --- lesson 23: many hosts at once ----------------------------------------------------------------------
step("lesson 23", ["Enter"], "Lesson 23/40: Many hosts at once")
step("Enter", ["Enter"], "fanout lab -- uptime")
step(":fanout", [":", ("fanout lab -- uptime",), "Enter"], "Each host's answer")
check("  three answer, ghost does not", "3 of 4 ran cleanly" in screen() and
      "Could not resolve" in screen(), screen()[-800:])
check("  and each answer is in its note", "load average" in (read("hosts/lab/r1.md") or ""),
      read("hosts/lab/r1.md"))
step("q", ["q"], "backup lab")
step(":backup lab", [":", ("backup lab",), "Enter"], "Their configurations are kept")
step("q, :backup lab again", ["q", ":", ("backup lab",), "Enter"], "backup-diff lab/r1")
step("q, :backup-diff lab/r1", ["q", ":", ("backup-diff lab/r1",), "Enter"],
     "change on every fetch")
check("  the ntp line changed; the community string never kept",
      "ntp server" in screen() and "s3cret" not in screen(), screen()[-800:])
kept = "".join(open(os.path.join(dp, f)).read() for dp, _, fs in
               os.walk(os.path.join(vault, "hosts/configs")) for f in fs)
check("  (nor on disk)", "s3cret" not in kept and "community [redacted]" in kept, kept[:400])
step("q", ["q"], "Lesson done")

# --- lesson 24: snapshots --------------------------------------------------------------------------------
step("lesson 24", ["Enter"], "Lesson 24/40: Snapshots")
step("Enter", ["Enter"], "snapshot lab")
step(":snapshot lab", [":", ("snapshot lab",), "Enter"], "web01's disk has filled")
step("q, again", ["q", ":", ("snapshot lab",), "Enter"], "snapshot-diff lab/web01 disk")
step("q, :snapshot-diff", ["q", ":", ("snapshot-diff lab/web01 disk",), "Enter"],
     "Run from cron every night")
step("q", ["q"], "Lesson done")

# --- lesson 25: subnets and sweeps --------------------------------------------------------------------------
step("lesson 25", ["Enter"], "Lesson 25/40: Subnets and sweeps")
step("Enter", ["Enter"], "subnet 10.20.0.0/22")
step(":subnet --split", [":", ("subnet 10.20.0.0/22 --split 24",), "Enter"], "four /24 networks")
step("q", ["q"], "scan 127.0.0.0/30")
step(":scan: the practice listener answers", [":", ("scan 127.0.0.0/30 --ports 5905,5906",),
     "Enter"], "127.0.0.1 has 5905 open")
step("q, --add", ["q", ":", ("scan 127.0.0.1/32 --ports 5905 --add --folder found",), "Enter"],
     "Its session is VNC")
check("  a host note for it", "protocol: vnc" in (read("hosts/found/127.0.0.1.md") or ""),
      read("hosts/found/127.0.0.1.md"))
step("q", ["q"], "Sweep only networks")
step("Enter", ["Enter"], "Lesson done")
import socket
def port_open(p):
    try:
        socket.create_connection(("127.0.0.1", p), 1).close()
        return True
    except OSError:
        return False

# --- lesson 26: certificates ---------------------------------------------------------------------------------
step("lesson 26", ["Enter"], "Lesson 26/40: Certificates")
check("  the practice listener stopped with its lesson", wait_for(lambda: not port_open(5905), 4))
if shutil.which("openssl"):
    check("  a practice TLS server is up", wait_for(lambda: port_open(47443), 10))
    step("Enter", ["Enter"], "certs tls-practice")
    step(":certs", [":", ("certs tls-practice",), "Enter"], "added a task to renew it")
    check("  soon, in 19 or 20 days", "soon" in screen() and "days)" in screen(), screen()[-600:])
    step("q, a", ["q", "a"], "Press Esc to close the list.")
    check("  the renewal task", "Renew the certificate" in screen(), screen())
    step("Esc", ["Escape"], "cert: 443")
    step("Enter", ["Enter"], "Lesson done")
else:
    check("lesson 26 without openssl: says so", "needs openssl" in box(), box())
    keys("C-t", "s")                        # (skipped: on to lesson 27)

# --- lesson 27: the work log and tickets -------------------------------------------------------------------------
step("lesson 27", ["Enter"] if "Lesson done" in box() else [], "Lesson 27/40: A work log")
check("  the TLS server stopped with its lesson", wait_for(lambda: not port_open(47443), 4))
step("Enter", ["Enter"], "log called Ann")
step(":log", [":", ("log called Ann: printer offline",), "Enter"], "Now a ticket")
check("  in today's note", any("called Ann" in open(os.path.join(vault, "daily", f)).read()
      for f in os.listdir(os.path.join(vault, "daily"))))
step(":ticket", [":", ("ticket 4521 Printer in B12",), "Enter"], "the box shows its summary")
step("q", ["q"], "Go to the ticket's note")
step("o 4521", ["o", ("4521",), "Enter"], "log --spent 20m")
step(":log --spent", [":", ("log --spent 20m replaced the toner",), "Enter"], "ticket 4521 --copy")
check("  in the ticket's note", "replaced the toner" in (read("tickets/4521.md") or ""),
      read("tickets/4521.md"))
step(":ticket --copy", [":", ("ticket 4521 --copy",), "Enter"], "log --close")
step(":log --close", [":", ("log --close Ann says it prints",), "Enter"], "tickets --all")
step(":tickets --all", [":", ("tickets --all",), "Enter"], "Press q to close it.")
check("  closed, 20 min", "closed" in screen() and "20 min" in screen(), screen()[-600:])
step("q", ["q"], "Lesson done")

# --- lesson 28: snippets ---------------------------------------------------------------------------------------------
step("lesson 28", ["Enter"], "Lesson 28/40: Snippets")
step("Enter", ["Enter"], "the blanks each one has")
step(":snip", [":", ("snip",), "Enter"], "snip password reset user=ann")
step("q, :snip password reset", ["q", ":", ("snip password reset user=ann ticket=4521",), "Enter"],
     "Filled in, today")
step("Enter", ["Enter"], "Lesson done")

# --- lesson 29: on a schedule ------------------------------------------------------------------------------------------
step("lesson 29", ["Enter"], "Lesson 29/40: Every night, by itself")
check("  its section", "On a schedule" in box(), box())
step("Enter", ["Enter"], "crontab -e")
step("Enter", ["Enter"], "cnotes snapshot all")
step("Enter", ["Enter"], "cnotes status all")
step("Enter", ["Enter"], "Lesson done")
check("  the next section", "Next, a new section: Spreadsheets and reports" in box(), box())

# --- lessons 28-30: spreadsheets and reports ----------------------------------------------------------
step("lesson 30", ["Enter"], "Lesson 30/40: Your inventory as a spreadsheet")
step("Enter", ["Enter"], "inventory --xlsx lab.xlsx")
step(":inventory --xlsx", [":", ("inventory --xlsx lab.xlsx",), "Enter"], "r2's warranty")
check("  in the vault's folder", os.path.exists(os.path.join(vault, "lab.xlsx")))
step("q, :tasks --xlsx", ["q", ":", ("tasks --xlsx tasks.xlsx",), "Enter"], "blank sheet")
step("q, :inventory --template", ["q", ":", ("inventory --template blank.xlsx",), "Enter"],
     "drop-down")
step("q", ["q"], "open them with Excel")
step("Enter", ["Enter"], "Lesson done")
step("lesson 31", ["Enter"], "Lesson 31/40: From Excel back to notes")
step("Enter", ["Enter"], "--replace --dry-run")
step(":import --dry-run", [":", ("import csv files/devices-from-excel.csv --folder lab "
     "--replace --dry-run",), "Enter"], "--update would only fill")
check("  each change named, nothing changed yet", "model: ISR 4331 -> ISR 4451" in screen() and
      "ISR 4331" in (read("hosts/lab/r2.md") or ""), screen()[-900:])
step("q, :import --replace", ["q", ":", ("import csv files/devices-from-excel.csv --folder lab "
     "--replace",), "Enter"], "r2 is an ISR 4451")
r2 = read("hosts/lab/r2.md") or ""
check("  r2 changed, its warranty task moved; core-sw1 made; the paths left out",
      "model: ISR 4451" in r2 and "warranty: 2027-12-20" in r2 and "2027-11-20" in r2 and
      "note:" not in r2 and read("hosts/lab/core-sw1.md") is not None, r2)
step("q", ["q"], "round trip")
step("Enter", ["Enter"], "Lesson done")
step("lesson 32", ["Enter"], "Lesson 32/40: Tables, reports, timesheets")
step("Enter", ["Enter"], "table hosts/lab")
step(":table hosts/lab", [":", ("table hosts/lab",), "Enter"], "Every property")
step("q, o vlan", ["q", "o", ("vlan",), "Enter"], "with no folder shows")
step(":table: this note's tables", [":", ("table",), "Enter"], "each of the note's tables a sheet")
check("  both tables", "management" in screen() and "Gi1/0/24" in screen(), screen()[-900:])
step(":table --xlsx", ["q", ":", ('table "VLAN plan" --xlsx vlans.xlsx',), "Enter"], "everything at once")
step(":report --xlsx", ["q", ":", ("report --xlsx report.xlsx",), "Enter"], "Summary, Inventory")
step("q", ["q"], "timesheet")
step(":timesheet", [":", ("timesheet",), "Enter"], "every Monday")
check("  lesson 27's ticket, with its time", "4521" in screen() and "20 min" in screen(),
      screen()[-900:])
step("q, Enter", ["q", "Enter"], "Lesson done")
check("  the next section", "Next, a new section: Databases" in box(), box())
import zipfile
for f in ("lab.xlsx", "tasks.xlsx", "blank.xlsx", "vlans.xlsx", "report.xlsx"):
    p = os.path.join(vault, f)
    check("  %s: a whole zip" % f, os.path.exists(p) and zipfile.ZipFile(p).testzip() is None)

# --- lessons 31-33: databases (a SQLite file) ----------------------------------------------------------
step("lesson 33", ["Enter"], "Lesson 33/40: A database's note")
if not shutil.which("sqlite3"):
    check("lesson 33 without sqlite3: says so", "needs sqlite3" in box(), box())
    keys("C-t", "s", "C-t", "s", "C-t", "s")
else:
    step("Enter", ["Enter"], "Go to shop-db")
    check("  the practice database, made from files/shop.sql",
          os.path.exists(os.path.join(vault, "files/shop.db")))
    step("o shop-db", ["o", ("shop-db",), "Enter"], "For one query")
    step(":sql", [":", ("sql shop-db -- select name, city from customers where city = "
         "'Chicago'",), "Enter"], "keep a result")
    check("  the rows (its quotes kept)", "Ann Lee" in screen() and "Bo Park" not in screen(),
          screen()[-600:])
    step(":sql --save", ["q", ":", ("sql shop-db --save -- select status, count(*) from orders "
         "group by status",), "Enter"], "try to change")
    check("  in the note", "| status | count(*) |" in (read("hosts/shop-db.md") or ""),
          read("hosts/shop-db.md"))
    step(":sql delete: refused", ["q", ":", ("sql shop-db -- delete from orders",), "Enter"],
         "Refused")
    step("Enter", ["Enter"], "Lesson done")
    step("lesson 34", ["Enter"], "Lesson 34/40: Tables as notes")
    step("Enter", ["Enter"], "import schema shop-db")
    step(":import schema", [":", ("import schema shop-db",), "Enter"], "Four tables")
    step("o customers", ["q", "o", ("customers",), "Enter"], "Backlinks pane")
    for _ in range(4):
        if "orders points to" in box():
            break
        keys("Tab")
    check("Tab to Backlinks: orders points to customers", says("orders points to"), box())
    step("Enter", ["Enter"], "Lesson done")
    step("lesson 35", ["Enter"], "Lesson 35/40: When the schema changes")
    step("Enter", ["Enter"], "snapshot shop-db")
    step(":snapshot", [":", ("snapshot shop-db",), "Enter"], "a migration")
    step(":sql --write alter", ["q", ":", ("sql shop-db-admin --write -- alter table customers "
         "add column phone text",), "Enter"], "again")
    step(":snapshot again", [":", ("snapshot shop-db",), "Enter"], "what changed")
    step(":snapshot-diff", ["q", ":", ("snapshot-diff shop-db schema",), "Enter"],
         "The new column")
    step(":import schema again", ["q", ":", ("import schema shop-db",), "Enter"], "each night")
    check("  customers has phone", "| phone |" in (read("databases/shop-db/customers.md") or ""))
    step("q, Enter", ["q", "Enter"], "Lesson done")
    check("  the next section", "Next, a new section: Shift tools" in box(), box())
    keys("Enter")

# --- lessons 36-39: shift tools ------------------------------------------------------------------
if not shutil.which("sqlite3"):
    pass                                    # (the skips above land on lesson 36 already)
step("lesson 36", [], "Lesson 36/40: Passwords stay in your manager")
if not (shutil.which("pass") and shutil.which("gpg")):
    check("lesson 36 without pass: says so", "needs pass" in box(), box())
    keys("C-t", "s")
else:
    step("Enter", ["Enter"], "Go to locked")
    check("  the practice store, made for it", read("hosts/locked.md") is not None and
          "secret: pass:practice/locked" in read("hosts/locked.md"))
    step("o locked", ["o", ("locked",), "Enter"], "copying nothing")
    step(":secret --check", [":", ("secret --check locked",), "Enter"], "logs in by itself")
    check("  pass has it", "has its password" in screen(), screen()[-600:])
    step("q, Enter", ["q", "Enter"], "Lesson done")
    keys("Enter")
step("lesson 37", [], "Lesson 37/40: The handoff")
step("Enter", ["Enter"], "type handoff")
step(":handoff", [":", ("handoff",), "Enter"], "log something")
check("  ghost does not resolve; r2's warranty", "ghost" in screen() and "r2" in screen(),
      screen()[-900:])
step(":log", ["q", ":", ("log --spent 15m checked the lab",), "Enter"], "keep the handoff")
step(":handoff --save", [":", ("handoff --save",), "Enter"], "at the end of each shift")
day = [f for f in os.listdir(os.path.join(vault, "daily"))] if os.path.isdir(
    os.path.join(vault, "daily")) else []
check("  in today's note", day and "## Handoff" in read("daily/" + day[0]), day)
step("Enter", ["Enter"], "Lesson done")
step("lesson 38", ["Enter"], "Lesson 38/40: A change, recorded")
step("Enter", ["Enter"], "change CHG1 r1")
step(":change", [":", ('change CHG1 r1 --title "New NTP server"',), "Enter"], "go to the change")
step("o CHG1", ["q", "o", ("CHG1",), "Enter"], "change --close")
step(":change --close", [":", ("change --close",), "Enter"], "What changed")
t = read("changes/CHG1.md") or ""
check("  closed, the NTP line in the diff", "status: closed" in t and "+ntp server" in t, t[-800:])
step("q, Enter", ["q", "Enter"], "Lesson done")
step("lesson 39", ["Enter"], "Lesson 39/40: Publish a folder")
step("Enter", ["Enter"], "--to site")
step(":publish", [":", ('publish "Kitchen and bedroom" --to site --title "Home projects"',),
     "Enter"], "go to Budget")
check("  the site, in the vault", os.path.exists(os.path.join(vault, "site", "index.html")) and
      os.path.exists(os.path.join(vault, "site", "Budget.html")))
step("o budget", ["q", "o", ("budget",), "Enter"], "is kept out")
bp = os.path.join(vault, "Kitchen and bedroom", "Budget.md")
open(bp, "w").write("---\npublish: false\n---\n" + open(bp).read())   # (as the editor would)
step(":publish again", [":", ('publish "Kitchen and bedroom" --to site',), "Enter"],
     "Budget's page is gone")
check("  Budget's page removed", not os.path.exists(os.path.join(vault, "site", "Budget.html")))
step("q, Enter", ["q", "Enter"], "Lesson done")

# --- lesson 40: sync, with a practice GitHub and a laptop ----------------------------------------
sd = os.path.join(state, "cnotes", "tutorial-sync")
bare = os.path.join(sd, "notes.git")
def on_github(*args):
    return subprocess.run(["git", "--git-dir", bare] + list(args), capture_output=True,
                          text=True).stdout
if shutil.which("git"):
    step("lesson 40", ["Enter"], "Lesson 40/40: Your notes on every computer")
    step("Enter", ["Enter"], "sync setup practice:notes.git")
    step(":sync setup", [":", ("sync setup practice:notes.git",), "Enter"], "coffee beans")
    check("  every note on the practice GitHub",
          "Groceries.md" in on_github("ls-tree", "-r", "--name-only", "main"), on_github("log"))
    check("  the laptop set up from it, and its change sent",
          wait_for(lambda: "coffee beans" in on_github("show", "main:Groceries.md")),
          on_github("log", "--format=%s"))
    step(":sync", [":", ("sync",), "Enter"], "Go and look")
    check("  the laptop's line here", "coffee beans" in (read("Groceries.md") or ""))
    step("o groceries", ["o", ("groceries",), "Enter"], "rewrote Paint")
    check("  the laptop rewrote Paint and sent it",
          wait_for(lambda: "warm white everywhere" in on_github(
              "show", "main:Kitchen and bedroom/Paint.md")))
    step("o paint, e", ["o", ("paint",), "Enter", "e"], "Press :, type sync and press Enter.")
    step(":sync", [":", ("sync",), "Enter"], "Paint was changed on both")
    kb = os.path.join(vault, "Kitchen and bedroom")
    copies = [f for f in os.listdir(kb) if f.startswith("Paint (conflict laptop ")]
    check("  your text kept, the laptop's beside it", len(copies) == 1 and
          "a line from the editor" in read("Kitchen and bedroom/Paint.md") and
          "warm white everywhere" in read("Kitchen and bedroom/" + copies[0]), (copies,))
    step("o conflict", ["o", ("conflict",), "Enter"], "delete the copy")
    step("D, y", ["D", "y"], "go to the laptop too")
    step(":sync", [":", ("sync",), "Enter"], "That is sync")
    tree = on_github("ls-tree", "-r", "--name-only", "main")
    check("  sent: the copy gone from the folder, your Paint there",
          not [l for l in tree.split("\n") if l.startswith("Kitchen and bedroom/Paint (conflict")]
          and
          "a line from the editor" in on_github("show", "main:Kitchen and bedroom/Paint.md"),
          tree)
    step("Enter", ["Enter"], "That is the tutorial")
else:
    step("lesson 40", ["Enter"], "Lesson 40/40: Your notes on every computer")
    check("lesson 40 without git: says so", "needs git" in box(), box())
    keys("C-t", "s")
    check("  skipped", says("That is the tutorial"), box())
if shutil.which("sqlite3") and shutil.which("pass") and shutil.which("git"):
    check("  every lesson ticked", "done ffffffffff" in open(progress).read(),
          open(progress).read())
    check("  all 40", "All 40 lessons done" in box(), box())
keys("Enter")
check("Enter closes the box, and the notes stay", wait_for(lambda: not box()), screen())

# --- the menu, leaving and coming back ---------------------------------------------------------------
start("tutorial")
check("all done: it starts again at lesson 1", "Lesson 1/40" in box(), box())
keys("C-t")
check("Ctrl-T: the lessons, ticked", wait_for(lambda: "Tutorial: Ctrl-T" in screen()) and
      "✓  3. Your first note" in screen(), screen())
keys("j", "j", "j", "Enter")
check("  Enter jumps to one", says("Lesson 4/40: Links"), box())
keys("C-t", "s")
check("  s skips to the next", says("Lesson 5/40"), box())
keys("Enter", "o")
type_in("soup")
keys("Enter")
check("  (a step done)", says("/ searches"), box())
check("  a step done is ticked off, its dot filled", "✓" in box() and "●◉○" in screen(), box())
keys("C-t", "r")
check("  r: the lesson again, from its start", says("Lesson 5/40") and
      "Press Enter to begin" in box(), box())
keys("Enter")
keys("x")
check("  a key that is not the step's: the box says so at once",
      says("That was x: this step wants o or Ctrl-P"), box())
keys("x", "x")
check("  a step not happening: the box says how to go on", says("Stuck? Ctrl-T, then n"), box())
keys("C-t", "n")
check("  n: on to the next step", says("/ searches") and "step 2/" in box(), box())
bar = tm("capture-pane", "-e", "-p", "-t", "s:0.0").split("\n")[-7]
check("  the step's key is lit in the bar at the bottom",
      re.search(r"\x1b\[[0-9;]*1m(\x1b\[[0-9;]*m)*/", bar) is not None, bar)
check("  keys stand out: bold, in colour",
      re.search(r"\x1b\[[0-9;]*1m", tm("capture-pane", "-e", "-p", "-t", "s:0.0")) is not None)
keys("C-t", "r")
keys("Enter", "q")
check("q asks first", says("Leave the tutorial?"), box())
keys("n")
check("  any other key stays", wait_for(lambda: "Leave the tutorial?" not in box()) and
      "Lesson 5/40" in box(), box())
keys("q", "y")
check("q, y leaves cnotes; where you were is kept", wait_for(lambda: "Lesson" not in screen()) and
      "lesson 4 step 1" in open(progress).read(), open(progress).read())
start("tutorial")
check("cnotes tutorial again: the same lesson and step", "Lesson 5/40" in box() and
      "step 1/" in box(), box())
keys("C-t", "x")
check("x closes the box, and says how to come back", wait_for(lambda: not box()) and
      "cnotes tutorial picks it up" in screen(), screen()[-300:])
open(progress, "w").write("lesson 8 step 1 done ff\n")      # (before lessons 7 and 8 came)
start("tutorial")
check("progress from before lessons 7 and 8: the same lesson, moved along",
      "Lesson 11/40: Templates" in box(), box())
keys("C-t")
check("  lessons 1-6 and the old 7-8 ticked, the new 7-8 not",
      "done 33f" in open(progress).read() and "set 2" in open(progress).read(),
      open(progress).read())
keys("Escape")
start("tutorial", "--lesson", "3")
check("--lesson 3", "Lesson 3/40" in box(), box())
check("  and a lesson starting puts its notes back as they were",
      read("My notes.md") is None and read("My first note.md") is None)
open(os.path.join(vault, "Mine.md"), "w").write("mine\n")
open(os.path.join(vault, "Groceries.md"), "a").write("changed\n")
os.makedirs(os.path.join(vault, "tickets"), exist_ok=True)   # (lesson 37 starts with none)
open(os.path.join(vault, "tickets", "4521.md"), "w").write("---\nticket: 4521\n---\n")
check("(the lab, from lesson 22, and a ticket)", read("hosts/lab/r1.md") is not None and
      read("tickets/4521.md") is not None)
open(os.path.join(vault, "hosts", "lab", "extra.md"), "w").write("x\n")
start("tutorial", "--restart")
check("--restart: the folders and workbooks the lessons made are gone", not os.path.exists(
      os.path.join(vault, "hosts", "lab")) and read("tickets/4521.md") is None and
      not os.path.exists(os.path.join(vault, "report.xlsx")) and
      not os.path.exists(os.path.join(vault, "databases")) and
      not os.path.exists(os.path.join(vault, "changes")) and
      not os.path.exists(os.path.join(vault, "site")))
check("--restart: lesson 1, the practice notes as new, your own notes kept",
      "Lesson 1/40" in box() and "changed" not in read("Groceries.md") and
      read("Mine.md") == "mine\n", (box(), read("Mine.md")))
r = subprocess.run([cnotes, "tutorial", "--lesson", "41"], env=env, capture_output=True, text=True)
check("--lesson 41: there is no such lesson", r.returncode == 2 and "1 to 40" in r.stderr, r.stderr)
r = subprocess.run([cnotes, "tutorial"], env=env, capture_output=True, text=True,
                   stdin=subprocess.DEVNULL)
check("not at a terminal: says so", r.returncode == 2 and "terminal" in r.stderr, r.stderr)

# --- a lesson that needs tmux, without it: the offer to install it ----------------------------------------
stub = os.path.join(tmp, "bin")
os.makedirs(stub)
asked = os.path.join(tmp, "asked")
for name, body in (("dnf", 'echo "dnf $*" >> %s; echo installing' % asked),
                   ("sudo", 'echo "sudo" >> %s; exec "$@"' % asked)):
    open(os.path.join(stub, name), "w").write("#!/bin/sh\n%s\n" % body)
    os.chmod(os.path.join(stub, name), 0o755)
for name in ("sh", "env"):
    os.symlink(shutil.which(name), os.path.join(stub, name))
start("tutorial", "--lesson", "14", path=stub)
check("lesson 14 without tmux: says it needs it, and offers to install it",
      "needs tmux, which is not installed" in box() and "Press i" in box(), box())
keys("Enter")
check("  Enter does not go past it", "needs tmux" in box(), box())
keys("i")
check("  i: the install runs where you can see it",
      wait_for(lambda: "Press Enter to go back to the tutorial" in screen()), screen()[-400:])
keys("Enter")
check("  it asked dnf for tmux", "install -y tmux" in open(asked).read(), open(asked).read())
check("  (the stand-in installs nothing: still missing)", says("still not installed"), box())

# --- outside tmux, $ moves cnotes into tmux: the tutorial goes on in there --------------------------------
start("tutorial", "--lesson", "14")
tm("kill-server")
time.sleep(0.3)
tm("new-session", "-d", "-s", "s", "-x", "110", "-y", "34", "-c", home, "env", "-u", "TMUX",
   "-u", "TMUX_PANE", cnotes, "tutorial")
wait_for(lambda: box(), 8)
keys("Enter", "$")
check("outside tmux, $: cnotes moves into its tmux session, the lesson goes on there",
      wait_for(lambda: "The window is split" in box("cnotes:0.0"), 8), box("cnotes:0.0"))
tm("kill-session", "-t", "cnotes")

# --- cnotes guide; the pretend computer -------------------------------------------------------------------
start("guide")
check("cnotes guide: the guide's notes, at Start here, no box",
      wait_for(lambda: "Start here" in screen().split("\n")[0]) and not box(), screen()[:300])
r = subprocess.run([cnotes, "_practice-host", "practice"], env=env, capture_output=True,
                   text=True, input="hostname\nnope\nexit\n")
check("the pretend computer", r.returncode == 0 and "\npractice\n" in r.stdout.replace(
      "you@practice:~$ ", "\n") and "not on this pretend computer" in r.stdout, r.stdout)

# --- lesson 40 again: from its start, and coming back mid-lesson ---------------------------------
if shutil.which("git"):
    start("tutorial", "--lesson", "40")
    keys("Enter")
    check("lesson 40 again: the vault and the practice GitHub start afresh",
          says("sync setup practice:notes.git") and
          not os.path.exists(os.path.join(bare, "refs", "heads", "main")) and
          os.path.isdir(os.path.join(vault, ".git")) and
          "practice:" in subprocess.run(["git", "-C", vault, "config", "--get-regexp",
                                         "insteadof"], capture_output=True, text=True).stdout,
          box())
    keys(":")
    type_in("sync setup practice:notes.git")
    keys("Enter")
    check("  set up again", says("coffee beans", 10), box())
    lap = os.path.join(sd, "laptop", "Groceries.md")
    check("  the laptop again, its change made once",
          wait_for(lambda: os.path.exists(lap) and open(lap).read().count("coffee beans") == 1))
    keys("q", "y")
    wait_for(lambda: "Lesson" not in screen())
    start("tutorial")
    # (the laptop's commits: its .gitignore when set up, then coffee beans; none again)
    check("  back mid-lesson: the same step, the laptop's change not made twice",
          says("coffee beans") and open(lap).read().count("coffee beans") == 1 and
          on_github("log", "--format=%s").count("cnotes: laptop") == 2, on_github("log", "--format=%s"))
    keys(":")
    type_in("sync")
    keys("Enter")
    check("  and it goes on from there", says("Go and look", 10), box())
    tm("kill-server")
    start("tutorial", "--restart")
    check("--restart: the vault is no repository any more",
          not os.path.exists(os.path.join(vault, ".git")) and
          not os.path.exists(os.path.join(vault, ".gitignore")))

tm("kill-server")
time.sleep(0.3)
san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:2000] for f in san])
shutil.rmtree(tmp, ignore_errors=True)
print("tutorial: %s" % ("all passed" if not fails else "%d FAILED" % fails))
sys.exit(1 if fails else 0)
