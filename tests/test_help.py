#!/usr/bin/env python3
"""Help (? in cnotes, cnotes help TOPIC): the cards are up to date with
docs/HELP.md; cnotes help lists, finds and prints them (and --json); every
example does what its card says (tasks parse with the dates and repeats
shown, links are links, properties are properties, settings are settings,
commands exist); and in the UI, Enter puts note text into the note on
screen (properties into its own, refused when the note changed on disk or
has them already), searches for a search, copies the rest, and opens the
guide; the mouse selects, copies a drag and a double-clicked word.
From the project root, after `make debug`: python3 tests/test_help.py
Needs: pip install pyte"""
import fcntl, json, os, pty, re, select, shutil, struct, subprocess, sys, tempfile, termios, time
import pyte

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
NOW = int(time.time())
def day(n):
    return time.strftime("%Y-%m-%d", time.localtime(NOW + n * 86400))
env = dict(os.environ, HOME=tmp, CNOTES_CONFIG=os.path.join(tmp, "none"), CNOTES_NOW=str(NOW),
           LANG="C.UTF-8", LC_ALL="C.UTF-8", XDG_STATE_HOME=os.path.join(tmp, "state"),
           XDG_CONFIG_HOME=os.path.join(tmp, "config"), XDG_DATA_HOME=os.path.join(tmp, "data"),
           ASAN_OPTIONS="log_path=%s/asan:detect_leaks=1" % tmp,
           UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
for k in ("CNOTES_VAULT", "VISUAL", "EDITOR", "CNOTES_EDITOR"):
    env.pop(k, None)
open(env["CNOTES_CONFIG"], "w").close()
fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[-900:]))
    fails += 0 if cond else 1
def run(*args, e=None, vault=None):
    v = ["--vault", vault] if vault else []
    p = subprocess.run([cnotes] + v + list(args), env=e or env, capture_output=True, text=True,
                       stdin=subprocess.DEVNULL)
    return p.returncode, p.stdout, p.stderr

# --- the cards are built from docs/HELP.md ---------------------------------------------
p = subprocess.run([sys.executable, "tools/help_cards.py", "--check"], capture_output=True, text=True)
check("src/help_data.c matches docs/HELP.md", p.returncode == 0, p.stdout + p.stderr)

# --- cnotes help -----------------------------------------------------------------------
rc, out, err = run("help")
cards = json.loads(run("help", "--json")[1])
titles = [c["title"] for c in cards]
check("cnotes help lists every topic (no vault, no settings needed)", rc == 0 and
      all(t in out for t in titles) and len(titles) >= 14, out + err)
for c in cards:
    got = [json.loads(run("help", "--json", w)[1])["title"]
           for w in [c["title"], c["title"].lower()] + [x.strip() for x in c["also"].split(",")]]
    check("  %s: found by its title and each other name" % c["title"],
          all(g == c["title"] for g in got), got)
for f, pat in (("contrib/completion/cnotes.bash", r'_cnotes_help_topics="([^"]*)"'),
               ("contrib/completion/_cnotes", r"'1:topic:\(([^)]*)\)'")):
    words = re.search(pat, open(f).read()).group(1).split()
    check("  %s: each topic it completes is one" % os.path.basename(f), words and
          all(run("help", w)[0] == 0 for w in words), words)
rc, out, err = run("help", "repeat")
check("cnotes help repeat: the card, its dates as dates, its chapter",
      rc == 0 and out.startswith("Repeats and reminders\n") and
      "[due:: %s] [repeat:: every month]" % day(3) in out and
      "More: the guide, chapter 09 Tasks and reminders (cnotes guide 09)" in out and
      "{%" not in out, out)
rc, out, err = run("help", "repeats", "and", "reminders")
check("  a title of several words", rc == 0 and out.startswith("Repeats and reminders"), out + err)
rc, out, err = run("help", "nonsense")
check("an unknown topic: says so, lists them, status 2", rc == 2 and "no help topic" in err and
      "Links" in err and not out, (rc, out, err))
check("--json: every example has a kind, what it does, and its text",
      all(e["kind"] in ("note", "key", "command", "search", "setting", "vim") and e["what"] and e["text"]
          for c in cards for e in c["examples"]), cards[0])
check("  no placeholder is left in any of them",
      not any("{%" in e["text"] for c in cards for e in c["examples"]))
check("  the guide's chapters exist", all(c["guide"].startswith("Guide/") for c in cards))

# --- every example does what its card says -------------------------------------------------
ex = [(c["title"], e) for c in cards for e in c["examples"]]
vault = os.path.join(tmp, "v")
os.makedirs(vault)
def note(name, text):
    open(os.path.join(vault, name + ".md"), "w").write(text)

tasks = [(t, e) for t, e in ex if e["kind"] == "note" and re.match(r"- \[[ x]\] ", e["text"])]
for i, (t, e) in enumerate(tasks):
    note("t%d" % i, e["text"] + "\n")
listed = {x["note"]: x for x in json.loads(run("tasks", "--all", "--json", vault=vault)[1])}
for i, (t, e) in enumerate(tasks):
    x = listed.get("t%d" % i)
    want_due = re.search(r"(?:due:: |\U0001F4C5 )(\d{4}-\d\d-\d\d)", e["text"])
    rep = "repeat::" in e["text"] or "\U0001F501" in e["text"]
    good = x is not None and (x["due"] == (want_due.group(1) if want_due else None))
    good = good and (not rep or x["kind"] in ("repeating", "routine"))
    good = good and ("[remind:: " not in e["text"] or x["remind"])
    good = good and (x["status"] == "done") == e["text"].startswith("- [x]")
    check("  %s: '%s' is a task, as it says" % (t, e["text"][:50]), good, x)
check("  (tasks checked: %d)" % len(tasks), len(tasks) >= 10)

links = [(t, e) for t, e in ex if e["kind"] == "note" and ("[[" in e["text"] or "](" in e["text"])
         and not e["text"].startswith("---") and "[[#" not in e["text"] and "](http" not in e["text"]]
# (a heading in the same note, and a web page, are not links to notes: the
# Links pane lists the web page apart)
for i, (t, e) in enumerate(links):
    note("l%d" % i, e["text"] + "\n")
    got = json.loads(run("links", "l%d" % i, "--json", vault=vault)[1] or "[]")
    want = 0 if "%%" in e["text"] else 1
    check("  %s: '%s' %s" % (t, e["text"][:40], "is no link" if not want else "is a link"),
          (len(got) >= 1) == bool(want), got)

props = [(t, e) for t, e in ex if e["kind"] == "note" and e["text"].startswith("---\n")]
for i, (t, e) in enumerate(props):
    note("p%d" % i, e["text"] + "\nbody\n")
    rc, out, err = run("properties", "p%d" % i, vault=vault)
    keys = re.findall(r"^(\w+):", e["text"], re.M)
    check("  %s: properties %s" % (t, ", ".join(keys)), rc == 0 and all(k in out for k in keys),
          out + err)

tags = [(t, e) for t, e in ex if e["kind"] == "note" and re.fullmatch(r"#[\w/]+", e["text"])]
for i, (t, e) in enumerate(tags):
    note("g%d" % i, e["text"] + "\n")
out = run("tags", vault=vault)[1]
check("  the tag examples are tags", tags and all(e["text"][1:] in out for t, e in tags), out)

for t, e in ex:
    if e["kind"] == "search":
        rc, out, err = run("search", "--", e["text"], vault=vault)
        check("  %s: the search %s runs" % (t, e["text"]), rc == 0 and not err, err)

conf = os.path.join(tmp, "conf")
settings = [e["text"] for t, e in ex if e["kind"] == "setting"]
open(conf, "w").write("\n".join(settings) + "\n")
rc, out, err = run("config", vault=vault, e=dict(env, CNOTES_CONFIG=conf))
check("the settings examples are settings cnotes takes (%d)" % len(settings),
      rc == 0 and "line" not in err and len(settings) >= 15, out[-300:] + err)

usage = run("--help")[1]
words = set(re.findall(r"^  ([a-z][a-z-]+)", usage, re.M))
colon = set(re.findall(r'\{ "([a-z-]+)", +C_', open("src/ui_cmd.c").read()))
for t, e in ex:
    if e["kind"] != "command":
        continue
    if e["text"].startswith("cnotes "):
        w = e["text"].split()[1]
        check("  %s: cnotes %s is a command" % (t, w), w in words or w == "--help", sorted(words))
    elif e["text"].startswith(":") and not e["what"].startswith("in Vim"):
        w = e["text"][1:].split()[0]
        check("  %s: :%s is a : command" % (t, w), w in colon, sorted(colon))

# Every command cnotes --help lists has an example in some topic, so a new command
# cannot ship without Help knowing it (help itself is the card the topics come from).
shown = " ".join(e["text"] for t, e in ex if e["kind"] == "command")
missing = sorted(w for w in words - {"help"}
                 if not re.search(r"(?<![\w-])cnotes %s(?![\w-])" % re.escape(w), shown))
check("every command in cnotes --help has a Help example (%d commands)" % len(words),
      len(words) >= 50 and not missing, missing)

# --- the UI ---------------------------------------------------------------------------------
ROWS, COLS = 34, 112
uv = os.path.join(tmp, "uv")
os.makedirs(os.path.join(uv, "daily"))
open(os.path.join(uv, "Chores.md"), "w").write("# Chores\n- [ ] sweep\n")
open(os.path.join(uv, "Shop.md"), "w").write("---\ntype: shop\n---\n# Shop\nA shop.\n")
open(os.path.join(uv, "Plain.md"), "w").write("# Plain\nSome words")
clip = os.path.join(tmp, "clip")
uconf = os.path.join(tmp, "uconf")
open(uconf, "w").write("clipboard = cat > '%s'\ndaily_folder = daily\n" % clip)
pid, fd = pty.fork()
if pid == 0:
    os.environ.clear()
    os.environ.update(env, TERM="xterm-256color", CNOTES_CONFIG=uconf, EDITOR="true")
    os.execv(cnotes, [cnotes, uv])
fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))
scr = pyte.Screen(COLS, ROWS)
stream = pyte.ByteStream(scr)
def drain(t=0.25):
    while select.select([fd], [], [], t)[0]:
        try:
            d = os.read(fd, 65536)
        except OSError:
            return
        if not d:
            return
        stream.feed(d)
def send(s, t=0.25):
    os.write(fd, s.encode() if isinstance(s, str) else s)
    drain(t)
def typ(s):
    for ch in s:
        send(ch, 0.04)
    drain(0.2)
def text():
    return "\n".join("".join(scr.buffer[y][x].data for x in range(COLS)).rstrip()
                     for y in range(ROWS))
def row(y):
    return "".join(scr.buffer[y][x].data for x in range(COLS))
def bottom():
    return row(ROWS - 1).strip()
def read(n):
    return open(os.path.join(uv, n + ".md")).read()
def cb():
    v = open(clip).read() if os.path.exists(clip) else None
    if v is not None:
        os.remove(clip)
    return v
def find(s):
    for y in range(ROWS):
        if s in row(y):
            return y, row(y).index(s)
    return None
def mouse(b, x, y, release=False):
    send(b"\x1b[<%d;%d;%d%s" % (b, x + 1, y + 1, b"m" if release else b"M"), 0.12)
def click(x, y):
    mouse(0, x, y)
    mouse(0, x, y, True)
def goto(name):
    send("o")
    typ(name)
    send("\r", 0.4)
def help_to(query):
    send("?")
    send("/")
    typ(query)
    send("\r")
drain(1)

goto("Chores")
help_to("Buy milk")
check("Help: the filter's first example is selected; A puts it in Chores",
      "A: into Chores" in bottom(), bottom())
send("A", 0.4)
check("A: a task goes at the end, right under the list it follows (no blank line)",
      read("Chores") == "# Chores\n- [ ] sweep\n- [ ] Buy milk\n", read("Chores"))
check("  Help closes; the note shows, the line said", "added to Chores, line 3" in bottom() and
      not row(0).startswith(" Help"), bottom())
goto("Plain")
help_to("reminder at 14:30")
send("A", 0.4)
check("  after a paragraph: a blank line first; the date is tomorrow's",
      read("Plain") == "# Plain\nSome words\n\n- [ ] Call the plumber [due:: %s] [remind:: 14:30]\n"
      % day(1), read("Plain"))
goto("Shop")
help_to("rating")
send("A", 0.4)
check("properties go into the note's own, keeping the ones it has",
      read("Shop").startswith("---\ntype: shop\nrating: 4\nopen: true\nvisited: %s\n---\n# Shop" % day(0))
      and "kept its own type" in bottom(), (read("Shop"), bottom()))
help_to("rating")
send("A", 0.4)
check("  again: nothing added, and why", "nothing added to Shop: it has type, rating, open, "
      "visited already" in bottom(), bottom())
send("q")
goto("Chores")
help_to("1977")
send("A", 0.4)
check("  a note with none: they go at the top", read("Chores").startswith('---\nyear: "1977"\n---\n# Chores'),
      read("Chores"))
open(os.path.join(uv, "Chores.md"), "a").write("changed elsewhere\n")
help_to("Paint the shed")
send("A", 0.4)
check("a note changed on disk since it was read: nothing added, said",
      "changed on disk" in bottom() and "Paint the shed" not in read("Chores"), bottom())
send("q")
send("r", 0.4)
help_to("budget -draft")
send("\r", 0.4)
check("Enter on a search: searches for it", "searching for budget -draft" in bottom() and
      not row(0).startswith(" Help"), bottom())
send("\x1b")
help_to("tick the task")
send("\r", 0.3)
check("Enter on a key: copies it, and says it is a key", cb() == "x" and "copied" in bottom(),
      bottom())
send("y")
check("  y copies too", cb() == "x")
send("q")
send("T")
help_to("Buy milk")
send("A", 0.4)
daily = os.listdir(os.path.join(uv, "daily"))
check("from the trash view: into today's daily note", len(daily) == 1 and
      "- [ ] Buy milk" in open(os.path.join(uv, "daily", daily[0])).read(), daily)


# Enter on note text: asks which note; a new title makes it, an existing one gets it
goto("Chores")
before = read("Chores")
help_to("Buy milk")
send("\r", 0.4)
check("Enter on note text: asks which note (nothing written yet)",
      "Which note gets the example?" in text() and read("Chores") == before, text()[-900:])
send("\x1b", 0.3)
check("  Esc: back in Help, on the same example", row(0).startswith(" Help") and
      "A: into Chores" in bottom() and read("Chores") == before, (row(0), bottom()))
send("\r", 0.4)
typ("lists/Shopping")
send("\r", 0.5)
shop = os.path.join(uv, "lists", "Shopping.md")
check("  a new title: the note is made, the example at its end, said",
      os.path.exists(shop) and open(shop).read().rstrip().endswith("- [ ] Buy milk") and
      "made lists/Shopping" in bottom() and not row(0).startswith(" Help") and
      read("Chores") == before, (bottom(), os.path.exists(shop) and open(shop).read()))
help_to("Paint the shed")
send("\r", 0.4)
typ("Plain")
send("\r", 0.5)
check("  an existing note's title: it goes there", read("Plain").rstrip().endswith(
      "Paint the shed") and "added to Plain" in bottom() and read("Chores") == before,
      (read("Plain"), bottom()))
help_to("Pay rent")
send("\r", 0.4)
typ("shopp")
send("\t", 0.3)
check("  Tab completes a note's title, found by its title (lists/Shopping)",
      "lists/Shopping" in text(), text()[-900:])
send("\r", 0.5)
check("  and Enter puts it there", "Pay rent" in
      open(os.path.join(uv, "lists", "Shopping.md")).read() and "added to lists/Shopping" in bottom(),
      bottom())
help_to("Buy milk")
send("\r", 0.4)
send("\x1b", 0.3)
send("q")
send("n", 0.3)
check("  n after Esc there: an ordinary new note again", " New note " in text() and
      "Which note" not in text(), text()[-600:])
typ("Cho")
send("\t", 0.3)
check("  n: Tab completes notes too (an existing one opens)", "Chores" in text() and
      "nothing to complete" not in text(), text()[-600:])
send("\x1b")
help_to("ciw")
check("a Vim example says where it is typed", "in Vim, as you edit a note" in bottom(), bottom())
send("\r", 0.3)
check("  Enter copies it", cb() == "ciw", cb())
send("A", 0.3)
check("  A on it: says A is for note text", "A puts text for a note" in bottom(), bottom())
send("q")

# from the task list: ? opens Help, and closing it goes back there
send("a")
check("the task list says ? opens Help", "? help" in text(), text()[-400:])
send("?")
check("  ? there: Help", row(0).startswith(" Help"), row(0))
send("q")
check("  q: back in the task list", "Tasks" in row(0) or "x done" in text(), text()[:300])
ty = find("sweep")
send("e")
send("\x1b[Z")                               # Shift-Tab (xterm's)
check("  (the task list: Shift-Tab moves to the due date as Tab does)",
      "Due: " in text(), text())
send("\x1b")
click(ty[1] + 2, ty[0])
click(ty[1] + 2, ty[0])
check("  (a double-click on a task edits it in its line)", "Editing the task" in bottom(), bottom())
send("\x1b")
send("\x1b")

# the mouse
send("?")
send("\x1b[Z")
send("g")
y, x = find("[[Groceries|shopping list]]")
click(x + 4, y)
click(x + 4, y)
check("a double-click copies the word", cb() == "Groceries", bottom())
mouse(0, x, y)
mouse(32, x + 6, y)
mouse(32, x + 10, y)
mouse(0, x + 10, y, True)
check("a drag copies what it covers", cb() == "[[Groceries", bottom())
y2, x2 = find("[[Groceries#Monday]]")
click(x2 + 2, y2)
send("y")
check("a click selects that example (y copies it)", cb() == "[[Groceries#Monday]]")
ty, tx = find(" Tasks ")
click(tx + 2, ty)
check("a click on a topic shows it", row(0).startswith(" Help \u00b7 Tasks"), row(0))

# the guide, at the card's chapter
send("\t")
send("G")
check("the card's last line: its chapter of the guide", "Enter opens the guide" in bottom(), bottom())
send("\r", 1.5)
check("  Enter opens the guide there", "09 Tasks and reminders" in row(0), text()[:300])
send("q", 1.5)
check("  q comes back", "back in your notes, from cnotes guide" in bottom(), bottom())
send("q", 0.5)
os.waitpid(pid, 0)

san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:600] for f in san])
print("help: %s" % ("all tests passed" if not fails else "%d test(s) failed" % fails))
sys.exit(1 if fails else 0)
