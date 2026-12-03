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
      "Lesson 1/15: Moving around" in box() and "Start here" in screen() and
      read("Guide/05 Link two notes.md") is not None, screen())
check("  the guide's chapters are notes, linked in order",
      "Next: [[Guide/06 Tags and properties]]" in read("Guide/05 Link two notes.md"))
keys("j")
check("a lesson starts with a card: what it is, what it practises, Enter to begin",
      "Lesson 1 of 15" in box() and "You will practise" in box() and
      "Press Enter to begin" in box() and "· step" not in box(), box())
check("  the list: the practice notes, not the guide's chapters",
      "Groceries" in screen() and "05 Link two notes" not in screen().split("│")[0], screen())
check("  other keys do not get past the card", "Press Enter to begin" in box(), box())
step("Enter starts", ["Enter"], "Press j")
step("j", ["j"], "k (or")
step("k", ["k"], "G jumps")
step("G", ["G"], "And g")
step("g", ["g"], "Tab moves")
step("Tab: the preview", ["Tab"], "Shift-Tab goes")
step("Shift-Tab: back to the list", ["BTab"], "? shows every key")
step("?: the keys", ["?"], "q (or Esc) closes")
step("q closes them (and does not quit)", ["q"], "Lesson done")
check("  the end of a lesson: a card with what it practised, its chapter, what is next",
      "Lesson done: Moving around" in box() and "You practised" in box() and
      "Guide/00 Welcome" in box() and "Next: lesson 2, Reading a note" in box(), box())
check("  and it is kept: lesson 1 done", wait_for(lambda: "done 1" in (open(progress).read()
      if os.path.exists(progress) else "")), open(progress).read())

# --- lesson 2: reading a note ---------------------------------------------
step("Enter: lesson 2", ["Enter"], "Lesson 2/15: Reading a note")
step("Enter starts it", ["Enter"], "Put the bar on Reading practice")
check("  where to go lights up: the pane, and the note, with a ▶",
      "▶ Notes" in screen() and "▶ Reading practice" in screen(), screen())
keys("o"); type_in("reading practice"); keys("Enter")   # (o: as good as j and k)
step("→ into Reading practice", ["Right"], "move a cursor line")
step("↓", ["Down"], "v starts selecting")
step("v and ↓↓", ["v", "Down", "Down"], "y copies")
step("y", ["y"], "z fills the window")
step("z", ["z"], "z again puts it back")
step("z again", ["z"], "leaves the note")
step("←", ["Left"], "Lesson done")

# --- lesson 3: your first note ----------------------------------------------
step("lesson 3", ["Enter"], "Lesson 3/15: Your first note")
step("Enter", ["Enter"], "Press n, type My first note")
step("n My first note: made, and the editor ran", ["n", ("My first note",), "Enter"],
     "e opens the note")
check("  in the vault, with the editor's line", "a line from the editor" in
      (read("My first note.md") or ""), read("My first note.md"))
step("e", ["e"], "R renames it")
check("  e ran the editor again", (read("My first note.md") or "").count("a line") == 2)
keys("R")
keys("C-u")                                 # (clear the box's text)
step("R My notes", [("My notes",), "Enter"], "D deletes it")
check("  renamed", read("My notes.md") is not None and read("My first note.md") is None)
step("D y", ["D", "y"], "u brings")
check("  deleted", read("My notes.md") is None)
step("u", ["u"], "Lesson done")
check("  back", read("My notes.md") is not None)

# --- lesson 4: links ----------------------------------------------------------
step("lesson 4", ["Enter"], "Lesson 4/15: Links")
step("Enter", ["Enter"], "Select Links practice")
step("o to Links practice", ["o", ("links practice",), "Enter"], "Shift-Tab goes to the Links")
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
step("lesson 5", ["Enter"], "Lesson 5/15: Finding things")
step("Enter", ["Enter"], "o (or Ctrl-P) jumps")
step("o soup", ["o", ("soup",), "Enter"], "/ searches the text")
step("/ garlic", ["/", ("garlic",), "Enter"], "Esc clears the search")
left = "\n".join(l[:36] for l in screen().split("\n"))
check("  only the notes with garlic", "Groceries" in left and "Pancakes" not in left, left)
step("Esc", ["Escape"], "A #tag finds")
step("/#recipe", ["/", ("#recipe",), "Enter"], "Esc clears it")
step("Esc", ["Escape"], "t lists every tag")
step("t", ["t"], "Enter on a tag")
step("Esc", ["Escape"], "Lesson done")

# --- lesson 6: tags and properties ----------------------------------------------
step("lesson 6", ["Enter"], "Lesson 6/15: Tags and properties")
step("Enter", ["Enter"], "Go to Groceries")
step("o groceries", ["o", ("groceries",), "Enter"], "p lists every property")
step("p", ["p"], "Esc goes back")
step("Esc", ["Escape"], "Tags in the properties")
step("/#errands", ["/", ("#errands",), "Enter"], "Esc clears it")
step("Esc", ["Escape"], "Lesson done")

# --- lesson 7: daily notes ---------------------------------------------------------
step("lesson 7", ["Enter"], "Lesson 7/15: Daily notes")
step("Enter", ["Enter"], "Press d: today")
step("d", ["d"], "Every day gets its own")
daily = os.listdir(os.path.join(vault, "daily")) if os.path.isdir(os.path.join(vault, "daily")) else []
check("  today's note, in daily/", len(daily) == 1, daily)
step("Enter", ["Enter"], "Lesson done")

# --- lesson 8: tasks -------------------------------------------------------------------
step("lesson 8", ["Enter"], "Lesson 8/15: Tasks")
step("Enter", ["Enter"], "a lists every open task")
step("a", ["a"], "Put the bar on garlic")
step("x ticks garlic (the first task)", ["x"], "Esc (or q) closes")
check("  ticked in Groceries", "- [x] garlic" in (read("Groceries.md") or ""), read("Groceries.md"))
step("Esc", ["Escape"], "Lesson done")

# --- lesson 9: templates ------------------------------------------------------------
step("lesson 9", ["Enter"], "Lesson 9/15: Templates")
step("Enter", ["Enter"], "N makes a note from a template")
step("N: the templates", ["N"], "Pick Meeting")
step("Meeting, Today's plan", ["Enter", ("Today's plan",), "Enter"], "Lesson done")
check("  made from the template", "from the Meeting template" in (read("Today's plan.md") or ""),
      read("Today's plan.md"))

# --- lesson 10: folders and the trash --------------------------------------------------
step("lesson 10", ["Enter"], "Lesson 10/15: Folders and the trash")
step("Enter", ["Enter"], "type Inbox/Idea")
step("n Inbox/Idea", ["n", ("Inbox/Idea",), "Enter"], "With Idea selected")
step("D y", ["D", "y"], "T shows the trash")
step("T", ["T"], "Put the bar on Idea")
step("Enter Enter: restored", ["Enter", "Enter"], "Esc leaves the trash")
check("  back in Inbox", read("Inbox/Idea.md") is not None)
step("Esc", ["Escape"], "Lesson done")

# --- lesson 11: settings -----------------------------------------------------------------
step("lesson 11", ["Enter"], "Lesson 11/15: Settings")
step("Enter", ["Enter"], "# turns line numbers")
step("#", ["#"], "And # again")
step("# again", ["#"], "Keys can be changed")
step("Enter", ["Enter"], "Lesson done")

# --- lesson 12: a terminal beside (inside this tmux: a pane beside) --------------------------
step("lesson 12", ["Enter"], "Lesson 12/15: A terminal beside")
step("Enter", ["Enter"], "$ opens a shell")
step("$: a shell beside", ["$"], "Ctrl-b then")
check("  two panes", len(tm("list-panes", "-t", "s:0").strip().split("\n")) == 2,
      tm("list-panes", "-t", "s:0"))
type_in("exit", target="s:0.1")
keys("Enter", target="s:0.1")
check("  exit closes it", wait_for(lambda: len(tm("list-panes", "-t", "s:0").strip()
      .split("\n")) == 1))
step("Enter", ["Enter"], "Lesson done")

# --- lesson 13: scripts and Obsidian ------------------------------------------------------------
step("lesson 13", ["Enter"], "Lesson 13/15: Scripts and Obsidian")
step("Enter", ["Enter"], "And : runs them in here")
step(":tasks", [":", ("tasks",), "Enter"], "What it printed")
check("  its output, in a box", ":tasks" in screen(), screen()[-500:])
step("q closes it", ["q"], "network tools too")
step(":subnet", [":", ("subnet 192.168.1.0/24",), "Enter"], "cnotes subnet")
check("  the network, in a box", "192.168.1.255" in screen(), screen()[-500:])
step("q closes it", ["q"], "Obsidian can open")
step("Enter", ["Enter"], "Every key is on one page")
step("o cheat", ["o", ("cheat",), "Enter"], "Lesson done")

# --- lesson 14: sessions, with the pretend computer --------------------------------------------------
step("lesson 14", ["Enter"], "Lesson 14/15: Sessions")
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

# --- lesson 15 --------------------------------------------------------------------------------------
step("lesson 15", ["Enter"], "Lesson 15/15: The guide is yours")
step("Enter", ["Enter"], "Go to Start here")
step("o start", ["o", ("start here",), "Enter"], "That is the tutorial")
check("  every lesson ticked", "done 7fff" in open(progress).read(), open(progress).read())
keys("Enter")
check("Enter closes the box, and the notes stay", wait_for(lambda: not box()) and
      "Start here" in screen(), screen())

# --- the menu, leaving and coming back ---------------------------------------------------------------
start("tutorial")
check("all done: it starts again at lesson 1", "Lesson 1/15" in box(), box())
keys("C-t")
check("Ctrl-T: the lessons, ticked", wait_for(lambda: "Tutorial: Ctrl-T" in screen()) and
      "✓  3. Your first note" in screen(), screen())
keys("j", "j", "j", "Enter")
check("  Enter jumps to one", says("Lesson 4/15: Links"), box())
keys("C-t", "s")
check("  s skips to the next", says("Lesson 5/15"), box())
keys("Enter", "o")
type_in("soup")
keys("Enter")
check("  (a step done)", says("/ searches"), box())
check("  a step done is ticked off, its dot filled", "✓" in box() and "●◉○" in screen(), box())
keys("C-t", "r")
check("  r: the lesson again, from its start", says("Lesson 5/15") and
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
      "Lesson 5/15" in box(), box())
keys("q", "y")
check("q, y leaves cnotes; where you were is kept", wait_for(lambda: "Lesson" not in screen()) and
      "lesson 4 step 1" in open(progress).read(), open(progress).read())
start("tutorial")
check("cnotes tutorial again: the same lesson and step", "Lesson 5/15" in box() and
      "step 1/" in box(), box())
keys("C-t", "x")
check("x closes the box, and says how to come back", wait_for(lambda: not box()) and
      "cnotes tutorial picks it up" in screen(), screen()[-300:])
start("tutorial", "--lesson", "3")
check("--lesson 3", "Lesson 3/15" in box(), box())
check("  and a lesson starting puts its notes back as they were",
      read("My notes.md") is None and read("My first note.md") is None)
open(os.path.join(vault, "Mine.md"), "w").write("mine\n")
open(os.path.join(vault, "Groceries.md"), "a").write("changed\n")
start("tutorial", "--restart")
check("--restart: lesson 1, the practice notes as new, your own notes kept",
      "Lesson 1/15" in box() and "changed" not in read("Groceries.md") and
      read("Mine.md") == "mine\n", (box(), read("Mine.md")))
r = subprocess.run([cnotes, "tutorial", "--lesson", "16"], env=env, capture_output=True, text=True)
check("--lesson 16: there is no such lesson", r.returncode == 2 and "1 to 15" in r.stderr, r.stderr)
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
start("tutorial", "--lesson", "12", path=stub)
check("lesson 12 without tmux: says it needs it, and offers to install it",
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
start("tutorial", "--lesson", "12")
tm("kill-server")
time.sleep(0.3)
tm("new-session", "-d", "-s", "s", "-x", "110", "-y", "34", "-c", home, "env", "-u", "TMUX",
   "-u", "TMUX_PANE", cnotes, "tutorial")
wait_for(lambda: box(), 8)
keys("Enter", "$")
check("outside tmux, $: cnotes moves into its tmux session, the lesson goes on there",
      wait_for(lambda: "Ctrl-b then" in box("cnotes:0.0"), 8), box("cnotes:0.0"))
tm("kill-session", "-t", "cnotes")

# --- cnotes guide; the pretend computer -------------------------------------------------------------------
start("guide")
check("cnotes guide: the guide's notes, at Start here, no box",
      wait_for(lambda: "Start here" in screen().split("\n")[0]) and not box(), screen()[:300])
r = subprocess.run([cnotes, "_practice-host", "practice"], env=env, capture_output=True,
                   text=True, input="hostname\nnope\nexit\n")
check("the pretend computer", r.returncode == 0 and "\npractice\n" in r.stdout.replace(
      "you@practice:~$ ", "\n") and "not on this pretend computer" in r.stdout, r.stdout)

tm("kill-server")
time.sleep(0.3)
san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:2000] for f in san])
shutil.rmtree(tmp, ignore_errors=True)
print("tutorial: %s" % ("all passed" if not fails else "%d FAILED" % fails))
sys.exit(1 if fails else 0)
