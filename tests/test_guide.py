#!/usr/bin/env python3
"""Walks through docs/GUIDE.md as a new user would and checks that every
outcome it promises really happens. A fake editor plays the user's typing.
From the project root, after `make` or `make debug`:  python3 tests/test_guide.py
Needs: pip install pyte"""
import datetime, re, fcntl, json, os, pty, select, shutil, stat, struct, subprocess, sys
import tempfile, termios, time
import pyte
os.environ["XDG_STATE_HOME"] = __import__("tempfile").mkdtemp(prefix="cnotes-state-")
# (cnotes remembers your place there: not in the real ~/.local/state)

# One clock for the whole run (cnotes reads CNOTES_NOW), so a run that
# crosses midnight still agrees with itself about what "today" is.
os.environ.setdefault("CNOTES_NOW", str(int(time.time())))
TODAY = time.strftime("%Y-%m-%d", time.localtime(int(os.environ["CNOTES_NOW"])))

ROWS, COLS = 34, 112
tmp = tempfile.mkdtemp()
vault = os.path.join(tmp, "notes")
os.mkdir(vault)                                     # guide step 2: mkdir -p ~/notes
conf = os.path.join(tmp, "empty.conf")
open(conf, "w").close()
queue = os.path.join(tmp, "typing.json")
editor = os.path.join(tmp, "fake-editor")
with open(editor, "w") as f:                        # step 3: "your editor"
    f.write(f"""#!{sys.executable}
import json, sys
q = json.load(open({queue!r}))
mode, text = q.pop(0) if q else ("none", "")
json.dump(q, open({queue!r}, "w"))
if mode == "append":
    open(sys.argv[1], "a").write(text)
elif mode == "write":
    open(sys.argv[1], "w").write(text)
""")
os.chmod(editor, os.stat(editor).st_mode | stat.S_IEXEC)

def typing(*steps):
    json.dump(list(steps), open(queue, "w"))

env = dict(os.environ, TERM="linux", LANG="C.UTF-8", CNOTES_CONFIG=conf,
           EDITOR=editor)
for k in ("VISUAL", "CNOTES_EDITOR", "CNOTES_VAULT"):
    env.pop(k, None)
env.setdefault("ASAN_OPTIONS", "detect_leaks=1")

def cli(*args):
    r = subprocess.run(["./cnotes", "--vault", vault, *args], env=env,
                       capture_output=True, text=True)
    return r.stdout + r.stderr

pid, fd = pty.fork()
if pid == 0:
    os.execve("./cnotes", ["./cnotes", vault], env)
fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))
scr = pyte.Screen(COLS, ROWS)
stream = pyte.ByteStream(scr)
raw = b""

def drain(t=0.3):
    global raw
    while select.select([fd], [], [], t)[0]:
        try:
            d = os.read(fd, 65536)
        except OSError:
            return
        if not d:
            return
        raw += d
        stream.feed(d)

def keys(s, t=0.25):
    for ch in s:
        os.write(fd, ch.encode())
        drain(0.05)
    drain(t)

def text():
    return "\n".join("".join(c.data for c in (scr.buffer[y][x] for x in range(COLS))).rstrip()
                     for y in range(ROWS))

def red_somewhere(word):
    """True if some occurrence of `word` on screen is drawn in red (the Links
    pane marks missing notes that way; the preview shows links in cyan)."""
    for y, line in enumerate(text().split("\n")):
        x = line.find(word)
        while x >= 0:
            if scr.buffer[y][x].fg == "red":
                return True
            x = line.find(word, x + 1)
    return False

def read(rel):
    p = os.path.join(vault, rel)
    return open(p).read() if os.path.exists(p) else None

fails = 0
def check(section, what, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + f"[{section}] {what}" + ("" if cond else "  " + str(detail)))
    fails += 0 if cond else 1

ENTER, TAB, ESC = "\r", "\t", "\x1b"
today = TODAY
drain(0.8)

check("2", "empty vault message", "No notes here. Press n to create one." in text())

# 4. Your first note
typing(("append", "This is my first note.\n\nShopping: [[Groceries]] #home\n"))
keys("n")
check("4", "New note box", "New note" in text() and "Esc  cancel" in text())
keys("Welcome" + ENTER, 0.6)
check("4", "file starts with the heading", (read("Welcome.md") or "").startswith("# Welcome"),
      read("Welcome.md"))
check("4", "note listed", "Welcome" in text())
check("5", "missing link shown in red in Links", red_somewhere("Groceries"))

# 5. Link two notes: Shift-Tab to Links, Enter follows and creates
typing(("append", "- milk\n"))
os.write(fd, b"\x1b\t"); drain(0.3)               # Shift-Tab: Esc Tab in one go (linux terminal)
keys(ENTER, 0.6)
check("5", "Groceries.md created and edited", read("Groceries.md") == "# Groceries\n\n- milk\n",
      read("Groceries.md"))
check("5", "Groceries now selected", text().split("\n")[0][37:].lstrip().startswith("Groceries"))
check("5", "its Backlinks list Welcome", "Backlinks (1)" in text() and "Welcome" in text())
check("5", "link is no longer red",
      all(scr.buffer[y][x].fg != "red" for y in range(ROWS) for x in range(COLS)))
keys(TAB)                                           # back to the notes pane

# 6. Tags
keys("t")
check("6", "tag pane shows #home (1)", "#home (1)" in text())
keys(ENTER)
check("6", "Enter filters to the tagged notes", "Notes (1)" in text() and "Welcome" in text())
keys(ESC)
check("6", "Esc shows all notes again", "Notes (2)" in text())

# 7. Finding things
keys("o")
keys("grcs")
check("7", "switcher finds Groceries from 'grcs'", "Groceries" in text())
keys(ENTER)
check("7", "Enter opens it", text().split("\n")[0][37:].lstrip().startswith("Groceries"))
keys("/milk" + ENTER)
check("7", "search shows hit count", "Groceries (1)" in text())
keys(ESC)
keys("/#home" + ENTER)
check("7", "#tag search", "Notes (1)" in text() and "Welcome" in text())
keys(ESC)

# 12. Using cnotes from scripts (needs Groceries before the rename below)
check("12", "cnotes search milk", "Groceries:3:- milk" in cli("search", "milk"), cli("search", "milk"))
check("12", "cnotes backlinks Groceries", cli("backlinks", "Groceries").strip() == "Welcome")
check("12", "cnotes tags", "home\t1" in cli("tags"))
check("12", "cnotes mentions Groceries", subprocess.run(["./cnotes", "--vault", vault, "mentions", "Groceries"],
      capture_output=True).returncode == 0)
check("12", "cnotes headings Groceries", cli("headings", "Groceries").strip() == "# Groceries",
      cli("headings", "Groceries"))
check("12", "cnotes properties", subprocess.run(["./cnotes", "--vault", vault, "properties"],
      capture_output=True).returncode == 0)
check("12", "cnotes properties Groceries", subprocess.run(["./cnotes", "--vault", vault, "properties", "Groceries"],
      capture_output=True).returncode == 0)
out = cli("new", "Call the plumber").strip()
check("12", "cnotes new prints the path", out == os.path.join(vault, "Call the plumber.md"), out)
out = cli("delete", "Call the plumber")
check("12", "cnotes delete moves it to .trash", "-> .trash/Call the plumber.md" in out
      and read(".trash/Call the plumber.md") is not None, out)

# 8. Daily notes
typing(("none", ""))
keys("d", 0.6)
check("8", "today's note created, named by date", read(today + ".md") is not None)

# 9. Templates
typing(("write", "# {{title}}\nDate: {{date}}\n\n## Attendees\n\n## Notes\n"))
keys("n")
keys("templates/Meeting" + ENTER, 0.6)
check("9", "templates/Meeting.md created in a new folder", read("templates/Meeting.md") is not None)
typing(("append", "- Ann, Ben\n"))                 # (saved: an unsaved new note is not kept)
keys("N")
check("9", "template list shows Meeting", "Template" in text() and "Meeting" in text())
keys(ENTER)
keys("Budget review" + ENTER, 0.6)
body = read("Budget review.md") or ""
check("9", "note starts from the template", body.startswith(f"# Budget review\nDate: {today}"), body)

# 10. Renaming: select Groceries, R, new name
keys("o")
keys("groceries" + ENTER)
keys("R")
check("10", "rename box prefilled", "Rename 'Groceries'" in text()
      and any(row.strip("│ ").startswith("Groceries") for row in text().split("\n")), text())
check("10", "rename box counts links", "1 note links here; its link will be updated." in text())
keys("\x15" + "Shopping list" + ENTER, 0.6)           # Ctrl-U clears, then type
check("10", "message says links were updated", "renamed; updated 1 link in 1 note" in text(),
      text().split("\n")[-1])
check("10", "file renamed", read("Shopping list.md") is not None and read("Groceries.md") is None)
check("10", "link in Welcome updated", "[[Shopping list]]" in (read("Welcome.md") or ""))

# 10. Deleting: D asks first and counts links; y moves the note to .trash
keys("o")
keys("shopping" + ENTER)
keys("D")
check("10", "delete asks, with the link count",
      "Delete 'Shopping list'? 1 note links to it." in text())
keys("x")
check("10", "any other key cancels", read("Shopping list.md") is not None)
keys("D")
keys("y", 0.6)
check("10", "note moved into .trash", read(".trash/Shopping list.md") is not None
      and read("Shopping list.md") is None)
keys("o")
keys("welcome" + ENTER)
check("10", "link to the deleted note is red", red_somewhere("Shopping list"))
keys("T")                                                   # the guide: T, Enter, Enter
check("10", "T shows the trash", "Trash (" in text() and "Shopping list" in text(), text()[:500])
keys(ENTER)
check("10", "Enter shows where it goes back to", "Put back 'Shopping list'" in text(), text())
keys(ENTER, 0.5)
check("10", "it is back, and the link works again", read("Shopping list.md") is not None
      and not red_somewhere("Shopping list"))
keys("D")
keys("y", 0.6)
keys("u", 0.5)                                              # the guide: u undoes it
check("10", "u undoes a delete", read("Shopping list.md") is not None
      and read(".trash/Shopping list.md") is None)

keys("q", 0.6)
_, st = os.waitpid(pid, 0)
check("-", "clean exit", os.WIFEXITED(st) and os.WEXITSTATUS(st) == 0)
check("-", "no sanitizer output", b"ERROR: " not in raw and b"runtime error" not in raw)

# Troubleshooting: the missing-folder message
r = subprocess.run(["./cnotes", "notes-folder-that-does-not-exist"], env=env,
                   capture_output=True, text=True, cwd=".")
check("T", "missing folder message",
      "is not a command, and there is no folder by that name" in r.stderr and "mkdir -p" in r.stderr,
      r.stderr)

# 5. Heading links, block ids and embeds: the guide's examples check clean
guide = open("docs/GUIDE.md").read()
sec5 = guide.split("### Links to a heading or a line", 1)[1].split("## 6. Tags and properties", 1)[0]
blocks = sec5.split("```markdown\n")
milk = blocks[1].split("```", 1)[0]
embeds = blocks[2].split("```", 1)[0]
hv = os.path.join(tmp, "headings")
os.makedirs(hv)
open(os.path.join(hv, "Groceries.md"), "w").write("# Groceries\n## Monday\n" + milk + "## Monday: list\n## Friday\n")
open(os.path.join(hv, "Week.md"), "w").write(
    embeds + "[[Groceries#Monday]] [[Groceries#monday list]] [[Groceries#^milk]] [[#Plans]]\n## Plans\n")
r = subprocess.run(["./cnotes", "--vault", hv, "check"], capture_output=True, text=True)
check("5", "heading, block and embed examples all resolve", "0 broken links" in r.stderr, r.stdout + r.stderr)

open(os.path.join(hv, "Errands.md"), "w").write("pick up groceries on the way\n")
r = subprocess.run(["./cnotes", "--vault", hv, "mentions", "Groceries"], capture_output=True, text=True)
check("5", "plain 'groceries' is an unlinked mention", r.stdout == "Errands:1: pick up groceries on the way\n",
      r.stdout + r.stderr)

# 7. Every query in the guide's search table finds what its row says
sec7 = guide.split("## 7. Finding things", 1)[1].split("## 8. Daily notes", 1)[0]
qv = os.path.join(tmp, "queries")
os.makedirs(os.path.join(qv, "projects"))
open(os.path.join(qv, "projects", "Plan 2026.md"), "w").write(
    "budget review on friday\n- [ ] call the bank\n- [x] email Ann\n#work\n")
open(os.path.join(qv, "Draft.md"), "w").write("budget draft\nmeeting notes\n- [x] call Sam\n")
open(os.path.join(qv, "Other.md"), "w").write("---\ntype: place\nstatus: Draft\ndue:\n---\nnothing here plan\n")
open(os.path.join(qv, "Person.md"), "w").write("---\ntype: person\nstatus: Published\ndue: 2026-12-01\n---\n")
expect = {   # query -> the notes it should find
    "budget review": {"projects/Plan 2026"}, '"budget review"': {"projects/Plan 2026"},
    "budget -draft": {"projects/Plan 2026"}, "meeting OR call": {"projects/Plan 2026", "Draft"},
    "(meeting OR call) budget": {"projects/Plan 2026", "Draft"},
    "#work": {"projects/Plan 2026"}, "tag:work": {"projects/Plan 2026"},
    "file:2026": {"projects/Plan 2026"}, "path:projects": {"projects/Plan 2026"},
    "content:plan": {"Other"}, "line:(budget friday)": {"projects/Plan 2026"},
    "task-todo:": {"projects/Plan 2026"}, "task-todo:call": {"projects/Plan 2026"},
    "task-done:call": {"Draft"}, "task:(call OR email)": {"projects/Plan 2026", "Draft"},
    "[type]": {"Other", "Person"}, "[type:place]": {"Other"},
    "[status:Draft OR Published]": {"Other", "Person"}, "[due:null]": {"Other"},
}
rows = re.findall(r"^\| `([^|]+?)`(?: or `([^`]+)`)? \|", sec7, re.M)
seen = set()
for a, b in rows:
    for qq in (a, b):
        if not qq:
            continue
        seen.add(qq)
        r = subprocess.run(["./cnotes", "--vault", qv, "search", "--", qq], capture_output=True, text=True)
        found = {line.split(":")[0] for line in r.stdout.splitlines()}
        check("7", "search '%s'" % qq, found == expect.get(qq, {"?"}), "%s (want %s)" % (found, expect.get(qq)))
check("7", "every row of the table was tried", seen == set(expect), seen ^ set(expect))

# 3. The Vim install command in the guide
sec3 = guide.split("### Vim: completion as you type", 1)[1].split("## 4.", 1)[0]
cmd = sec3.split("```sh\n", 1)[1].split("```", 1)[0].strip()
vd = os.path.join(tmp, "vimdir")
r = subprocess.run(cmd.split() + ["VIMDIR=" + vd, "FORCE_ROOT=1"], capture_output=True, text=True)
check("3", "make install-vim installs the plugin",
      r.returncode == 0 and os.path.exists(os.path.join(vd, "pack/cnotes/start/cnotes/autoload/cnotes.vim")),
      r.stdout + r.stderr)

# 13. The completion scripts the guide promises are installed
st = os.path.join(tmp, "stage")
r = subprocess.run(["make", "-s", "install", "DESTDIR=" + st, "PREFIX=/usr/local"], capture_output=True, text=True)
check("13", "make install puts Tab completion in place",
      os.path.exists(st + "/usr/local/share/bash-completion/completions/cnotes") and
      os.path.exists(st + "/usr/local/share/zsh/site-functions/_cnotes"), r.stdout + r.stderr)

# 6. The properties example: every row of the type table is what cnotes reads
sec6 = guide.split("### Properties", 1)[1].split("## 7.", 1)[0]
example = sec6.split("```markdown\n", 1)[1].split("```", 1)[0]
pv = os.path.join(tmp, "props")
os.makedirs(pv)
open(os.path.join(pv, "Shop.md"), "w").write(example)
open(os.path.join(pv, "Sarah.md"), "w").write("# Sarah\n")
out = subprocess.run(["./cnotes", "--vault", pv, "properties", "Shop"], capture_output=True, text=True).stdout
got = dict((l.split("\t")[0], l.split("\t")[1]) for l in out.splitlines())
for name, kind in (("type", "text"), ("rating", "number"), ("open", "checkbox"), ("visited", "date"),
                   ("people", "list"), ("tags", "list"), ("aliases", "list")):
    check("6", "%s is %s" % (name, kind), got.get(name) == kind, out)
rows = re.findall(r"^\| `([^`]+)`[^|]*\| ([a-z &]+) \|$", sec6, re.M)
for written, kind in rows:
    if not re.match(r"^\w+: \S", written):
        continue
    open(os.path.join(pv, "Row.md"), "w").write("---\n%s\n---\n" % written)
    o = subprocess.run(["./cnotes", "--vault", pv, "properties", "Row"], capture_output=True, text=True).stdout
    want = {"date & time": "datetime"}.get(kind, kind)
    check("6", "'%s' reads as %s" % (written, kind), o.split("\t")[1:2] == [want], o)
os.remove(os.path.join(pv, "Row.md"))
r = subprocess.run(["./cnotes", "--vault", pv, "backlinks", "Sarah"], capture_output=True, text=True)
check("6", "a link in a property is a backlink", r.stdout.strip() == "Shop", r.stdout)

# 13. done and rename-property, as the scripts examples write them
sv = os.path.join(tmp, "scripts")
os.makedirs(sv)
open(os.path.join(sv, "Chores.md"), "w").write("# Chores\n- [ ] Bins\n- [ ] Gate\n")
open(os.path.join(sv, "Draft.md"), "w").write("---\nstatus: draft\n---\n")
sec13 = guide.split("## 13. Using cnotes from scripts", 1)[1].split("```", 2)[1]
for line in sec13.splitlines():
    cmd = line.split("#")[0].strip()
    if cmd.startswith("cnotes done") or cmd.startswith("cnotes rename-property"):
        r = subprocess.run(["./cnotes", "--vault", sv] + cmd.split()[1:], capture_output=True, text=True)
        check("13", cmd, r.returncode == 0, r.stdout + r.stderr)
check("13", "done ticked line 3", "- [x] Gate" in open(os.path.join(sv, "Chores.md")).read())
check("13", "rename-property renamed it", "state: draft" in open(os.path.join(sv, "Draft.md")).read())

# Troubleshooting: the Vim omnifunc the guide tells people to look for
check("T", "omnifunc name matches the plugin", "setlocal omnifunc=cnotes#complete" in
      open("contrib/vim/autoload/cnotes.vim").read())

# 9. The task example in the guide: two open tasks, one dated, one done
guide = open("docs/GUIDE.md").read()
sec9 = guide.split("## 9. Tasks and reminders", 1)[1]
example = sec9.split("```markdown\n", 1)[1].split("```", 1)[0]
open(os.path.join(vault, "Jobs.md"), "w").write("# Jobs\n" + example)
out = cli("tasks", "--all")
check("9", "dated task listed with its date", "2026-12-01        Jobs:2  Call the plumber" in out, out)
check("9", "undated task listed", "Jobs:3  Buy milk" in out, out)
check("9", "done task marked done", "done" in out and "Paint the shed" in out, out)
timed = sec9.split("```markdown\n")[2].split("```", 1)[0]
open(os.path.join(vault, "Timed.md"), "w").write(timed)
out = cli("tasks")
check("9", "reminder time example parsed", "2026-12-01 14:30  Timed:1  Call the plumber" in out, out)

blocks = sec9.split("### Desktop reminders")[0].split("### Things that repeat")[1].split("```markdown\n")
routines = blocks[1].split("```", 1)[0]
open(os.path.join(vault, "Routines.md"), "w").write(routines)
out = cli("tasks")
check("9", "routines understood", "22:30             Routines:1  Bedtime  (every day)" in out
      and "Routines:2  Gym  (mon, wed, fri)" in out
      and "19:00             Routines:3  Take the bins out  (every month on the 1st)" in out, out)
rent = blocks[2].split("```", 1)[0]
after = blocks[3].split("```", 1)[0]
open(os.path.join(vault, "Rent.md"), "w").write(rent)
when = int(datetime.datetime(2026, 11, 29, 12).timestamp())
r = subprocess.run(["./cnotes", "--vault", vault, "done", "Rent", "1"], capture_output=True,
                   text=True, env=dict(os.environ, CNOTES_NOW=str(when)))
check("9", "ticking off the rent gives what the guide shows",
      open(os.path.join(vault, "Rent.md")).read() == after, r.stdout + r.stderr)
table = sec9.split("| Schedule | Means |")[1].split("\n\n")[0]
for rule in re.findall(r"`([^`]+)`", table):
    open(os.path.join(vault, "Rule.md"), "w").write("- [ ] x [due:: 2026-12-01] [repeat:: %s]\n" % rule)
    out = cli("tasks")
    check("9", "schedule '%s' understood" % rule, "(%s)" % rule in out, out)
os.remove(os.path.join(vault, "Rule.md"))

# 12. The settings example in the guide parses, and means what it says
guide = open("docs/GUIDE.md").read()
example = guide.split("```ini\n", 1)[1].split("```", 1)[0]
cfile = os.path.join(tmp, "guide.conf")
open(cfile, "w").write(example)
out = subprocess.run(["./cnotes", "--vault", vault, "config"],
                     env=dict(env, CNOTES_CONFIG=cfile, HOME=tmp),
                     capture_output=True, text=True)
check("11", "guide settings example is valid", out.returncode == 0, out.stderr)
for want in ("daily_folder       daily", "new_note_location  folder", "new_note_folder    inbox",
             "delete_mode        trash", "remind_at          08:00",
             "editor             nano", f"vault              {tmp}/notes",
             "properties         visible", "clipboard          wl-copy",
             "ssh_folder         hosts", "ssh_record         on", "mouse              on", "link_style         wiki",
             "auto_reload        on", "exclude            Archive/",
             "ssh_side           right"):
    check("11", "setting " + want.split()[0], want in out.stdout, out.stdout)

shutil.rmtree(tmp)
print("guide: all steps verified" if not fails else f"guide: {fails} step(s) failed")
sys.exit(1 if fails else 0)
