#!/usr/bin/env python3
"""Drives the TUI through a pseudo-terminal and checks the screen and disk.
From the project root, after `make debug`:  python3 tests/drive_tui.py
Needs: pip install pyte"""
import fcntl, os, pty, select, shutil, struct, sys, tempfile, termios, time
import pyte
os.environ["XDG_STATE_HOME"] = __import__("tempfile").mkdtemp(prefix="cnotes-state-")
# (cnotes remembers your place there: not in the real ~/.local/state)

# One clock for the whole run (cnotes reads CNOTES_NOW), so a run that
# crosses midnight still agrees with itself about what "today" is.
os.environ.setdefault("CNOTES_NOW", str(int(time.time())))
TODAY = time.strftime("%Y-%m-%d", time.localtime(int(os.environ["CNOTES_NOW"])))

ROWS, COLS = 34, 112
tmp = tempfile.mkdtemp()
vault = os.path.join(tmp, "v")
shutil.copytree("sample-vault", vault)
conf = os.path.join(tmp, "empty.conf")
clip = os.path.join(tmp, "clipboard.txt")       # what y copies lands here
opened = os.path.join(tmp, "opened.txt")        # what the opener was given
opener = os.path.join(tmp, "opener")
open(opener, "w").write('#!/bin/sh\necho "$@" >> \'%s\'\n' % opened)
os.chmod(opener, 0o755)
open(conf, "w").write("clipboard = cat > '%s'\nopener = %s\n" % (clip, opener))

# Wide characters and accents: a long emoji line, a long Chinese line and
# title, and accented text to search for.
with open(os.path.join(vault, "Wide.md"), "w") as f:
    f.write("# Wide\nemoji " + "\U0001F389" * 60 + " end\n"
            "\u4f1a\u8bae\u8bb0\u5f55" * 15 + "\n"
            "Un \u00c9T\u00c9 chaud\n")
open(os.path.join(vault, "\u4e2d\u6587" * 20 + ".md"), "w").write("# CJK\n")
# Word wrap: a long paragraph (words of different lengths), then a word
# longer than the preview is wide.
PROSE = " ".join("w%d%s" % (i, "x" * (i % 7)) for i in range(60))
LONGWORD = "L" * 150
open(os.path.join(vault, "Prose.md"), "w").write("# Prose\n" + PROSE + "\n" + LONGWORD + "\n")

pid, fd = pty.fork()
if pid == 0:
    for k in ("VISUAL", "CNOTES_EDITOR", "CNOTES_VAULT"):
        os.environ.pop(k, None)
    os.environ.update(TERM="linux", EDITOR="touch", CNOTES_CONFIG=conf)
    os.environ.setdefault("ASAN_OPTIONS", "detect_leaks=1")
    os.execv("./cnotes", ["./cnotes", vault])
fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))
scr = pyte.Screen(COLS, ROWS)
stream = pyte.ByteStream(scr)
raw = b""

def drain(t=0.25):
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

def send(s, t=0.2):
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

def cell(y, text, shift=0):
    """The screen cell where `text` starts on row y (wide characters take two
    columns, so a string index is not a column), moved right by `shift`."""
    i = row(y).find(text) + shift
    seen = 0
    for x in range(COLS):
        if scr.buffer[y][x].data == "":
            continue                        # the second half of a wide character
        if seen == i:
            return scr.buffer[y][x]
        seen += 1
    return scr.buffer[y][0]

def status():
    return row(ROWS - 1)

def wait_file(path, words, secs=4):
    end = time.time() + secs
    while time.time() < end:
        try:
            if words in open(path).read():
                return True
        except OSError:
            pass
        time.sleep(0.1)
    return False

def status_says(words, secs=4):
    """Waits for the status line to say it (a slow fork, macOS under ASan)."""
    end = time.time() + secs
    while words not in status() and time.time() < end:
        drain(0.2)
    return words in status()

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + detail))
    fails += 0 if cond else 1

ESC, ENTER, TAB, DOWN = "\x1b", "\r", "\t", "\x1b[B"
drain(0.8)
check("twin titles show folder", "archive/Ideas" in text())

# Help (?): the topics and their examples
def help_title():
    return row(0).strip()
send("?")
check("? opens Help on Keys the first time", help_title().startswith("Help \u00b7 Keys") and
      "Repeats and reminders" in text() and "Commands (:)" in text(), text()[:400])
check("  each example: what it does, the example, its kind", "(key)" in text() and
      "quick switcher" in text(), text())
send("g")
check("  g: the first topic (the list scrolls: there are more than fit)", help_title().startswith("Help \u00b7 Links") and
      row(1).startswith(" Links"), text()[:400])
send("j")
check("  j: the next topic", help_title().startswith("Help \u00b7 Pictures and files"), help_title())
send("j")
send(TAB)
check("  Tab: into the examples; the bottom line says what Enter does",
      "Enter: into which note?" in row(ROWS - 1) and "Buy milk" in text(), row(ROWS - 1))
send("j")
plumber = "- [ ] Call the plumber [due:: %s]" % time.strftime(
    "%Y-%m-%d", time.localtime(int(os.environ["CNOTES_NOW"]) + 86400))
check("  dates in examples are real ones: tomorrow's", plumber in text(), text())
send("y")
check("  y copies the example", open(clip).read() == plumber, open(clip).read())
send("q")
check("q closes it", not help_title().startswith("Help"), help_title())
send("?")
check("  and it opens again where it was", help_title().startswith("Help \u00b7 Tasks"), help_title())
send("/")
typ("rating")
check("/ filters: the topics with a match, counted", row(1).startswith(" Tags and properties (1) ")
      and row(2)[:20].strip() == "" and "rating: 4" in text(), text())
send(ENTER)
check("  Enter: into its examples", "Enter: into which note?" in row(ROWS - 1), row(ROWS - 1))
send(ESC)
check("  Esc clears the filter (Help stays)", help_title().startswith("Help \u00b7 Tags") and
      "Links" in text(), help_title())
send(ESC)
check("  Esc again closes it", not help_title().startswith("Help"), help_title())
send(":")
typ("help search")
send(ENTER)
check(":help search opens that topic", help_title().startswith("Help \u00b7 Search"), help_title())
send("q")

# quick switcher
send("o")
check("switcher opens", "Open note" in text())
typ("cnot")
check("fuzzy finds C Notes", "C Notes" in text() and "projects/C Notes" in text())
send(ENTER, 0.3)
check("switcher selects note", row(0)[37:].lstrip().startswith("C Notes"), row(0))
send("\x10")                                            # Ctrl-P also opens
check("Ctrl-P opens switcher", "Open note" in text())
send(ESC)
check("Esc closes switcher", "Open note" not in text())

# search: counts, highlight, auto-scroll
send("/"); typ("Later"); send(ENTER)
check("search count in list", "Home (1)" in text(), text())
hl = [(y, x) for y in range(1, 20) for x in range(37, COLS)
      if scr.buffer[y][x].data == "L" and scr.buffer[y][x].bg != "default"]
check("match highlighted", bool(hl))
check("filter shown in status bar", "filter: Later" in status())
send(ESC)
check("Esc clears filter", "filter:" not in status())

# links pane: attachment and missing attachment
send("o"); typ("index"); send(ENTER, 0.3)
send(TAB); send(TAB); send(TAB)                          # focus Links (past the preview)
check("links pane lists attachment", "diagram.png" in text())
for _ in range(4):
    send("j", 0.08)
send(ENTER)
check("Enter on an attachment opens it, with the opener",
      status_says("opened diagram.png") and wait_file(opened, "diagram.png"), status())
send("j"); send(ENTER)
check("missing attachment not created", "missing attachment: missing.png" in status(), status())
check("no note made for it", not os.path.exists(os.path.join(vault, "missing.png.md")))
send(TAB)                                               # back to the list

# tags
send("t")
check("tag pane", "Tags (" in text() and "#demo (2)" in text())
send(ESC)

# template picker: templates from .obsidian/templates.json
send("N")
check("template picker", "Template" in text() and "meeting" in text() and "daily" in text())
send("j"); send(ENTER)                                  # daily, meeting -> meeting
typ("Standup"); send(ENTER, 0.5)
note = os.path.join(vault, "Standup.md")
body = open(note).read() if os.path.exists(note) else ""
check("note from template", "Attendees:" in body, body)
check("title and weekday expanded", body.startswith("# Standup") and "{{" not in body, body)

# daily note from .obsidian/daily-notes.json
send("d", 0.5)
today = TODAY
dpath = os.path.join(vault, "daily", today + ".md")
check("daily note created", os.path.exists(dpath))
check("daily template applied", os.path.exists(dpath) and "## Tasks" in open(dpath).read())

# rename the daily note
send("R"); send("X"); send(ENTER, 0.4)
check("rename message", "renamed; updated" in status(), status())
check("renamed on disk", os.path.exists(os.path.join(vault, "daily", today + "X.md")))

# new notes: folders, and creating from the switcher
send("n"); typ("deep/er/Note"); send(ENTER, 0.5)
check("note created in new folders", os.path.exists(os.path.join(vault, "deep", "er", "Note.md")))
send("o"); typ("Brand New Idea zz")
check("switcher offers create", "Enter creates it" in text())
send(ENTER, 0.5)
check("switcher created note", os.path.exists(os.path.join(vault, "Brand New Idea zz.md")))

# delete: the prompt counts links, any key but y cancels, y moves to .trash
import re
def note_count():
    m = re.search(r"Notes \((\d+)\)", text())
    return int(m.group(1)) if m else -1
send("o"); typ("home"); send(ENTER, 0.3)
send("D")
check("delete prompt counts links", "Delete 'Home'? 4 notes link to it." in status(), status())
check("delete asks in a box mid-screen", "Delete note?" in text() and "4 notes link to it." in text()
      and "y  delete" in text())
send("n")
check("any other key cancels", "not deleted" in status() and os.path.exists(os.path.join(vault, "Home.md")))
send("o"); typ("markdown"); send(ENTER, 0.3)
before = note_count()
send("D")
check("delete prompt", "Delete 'Markdown'?  y: yes" in status(), status())
send("y", 0.5)
check("delete message", "moved Markdown to the trash" in status() and "u: undo" in status(), status())
check("file moved to .trash", os.path.exists(os.path.join(vault, ".trash", "Markdown.md"))
      and not os.path.exists(os.path.join(vault, "Markdown.md")))
check("one note fewer", note_count() == before - 1, (before, note_count()))
check("next note selected", row(0)[37:].lstrip() != "" and "Markdown" not in row(0))

# wide characters stay inside their pane; accents match ignoring case
def divider_intact():
    """The pane divider column is a line on every row with list text."""
    return all(scr.buffer[y][36].data in ("\u2502", " ") for y in range(1, ROWS - 1))
def left_pane_clean():
    """No text from the preview (the emoji or the Chinese line) has spilled
    into the note list on the left."""
    return not any(scr.buffer[y][x].data in ("\U0001F389", "\u4f1a", "\u8bae")
                   for y in range(ROWS) for x in range(0, 36))
send("o"); typ("wide"); send(ENTER, 0.4)
check("wide: emoji and CJK lines stay in the preview", left_pane_clean(), text()[:400])
check("wide: divider intact", divider_intact())
check("wide: long line wrapped, end visible", " end" in text())
check("wide: CJK title cut at the pane edge",
      any(row(y)[:36].strip().startswith("\u4e2d\u6587") for y in range(ROWS)) and divider_intact())
send("/"); typ("\u00e9t\u00e9"); send(ENTER)
pos = [(y, x) for y in range(1, 20) for x in range(37, COLS)
       if scr.buffer[y][x].data == "\u00c9" and scr.buffer[y][x].bg != "default"]
check("accented search highlights ÉTÉ for été", bool(pos), text()[:300])
send(ESC)

# task list: a opens it, x ticks a task off in the file, Enter opens the note
today_iso = TODAY
open(os.path.join(vault, "Chores.md"), "w").write(
    "# Chores\n- [ ] Take out the bins [due:: %s]\n- [ ] Fix the gate\n" % today_iso)
send("r", 0.4)
send("a")
check("task list opens", "Tasks (" in text() and "Take out the bins" in text() and "today" in text())
send("x", 0.5)
check("x ticks it off in the file",
      "- [x] Take out the bins" in open(os.path.join(vault, "Chores.md")).read())
check("ticked task leaves the list",
      not any("Take out the bins" in row(y) for y in range(ROWS - 1))
      and "done: Take out the bins" in status(), status())
for _ in range(30):                       # move to "Fix the gate"
    if any("Fix the gate" in row(y) and cell(y, "Fix the gate").reverse
           for y in range(ROWS)):
        break
    send("j", 0.05)
send(ENTER, 0.3)
check("Enter opens the task's note", row(0)[37:].lstrip().startswith("Chores"), row(0))

# the task list edits in place: n opens a new line at the top, e edits the
# task under the bar there (words, and Tab: its due date), d starts at the
# date; Del deletes (after a y)
def field(text_):
    """the row with text_, and whether text_ is drawn as the field with the cursor"""
    for y in range(ROWS):
        if text_ in row(y):
            return y, cell(y, text_).reverse
    return None, False
send("a")
send("n")
y_new, _ = field("today's daily note")
check("n: a new line on top of the list, for today's daily note, the cursor in its words",
      y_new == 2 and "no date" in row(y_new) and "New task" in status() and
      "It goes into today's daily note" in text(), text()[:600])
typ("Order toner")
y_, rev = field("Order toner")
check("  what is typed is in that line", y_ == y_new and rev, row(y_new))
send(TAB)
typ("someday")
y_, rev = field("someday")
check("  Tab: into its due date, in the same line", y_ == y_new and rev and
      "Due: today, tomorrow" in text(), row(y_new))
send(ENTER)
check("  a date it cannot read: said, and the cursor stays in the date",
      "is not a date" in status() and field("someday")[1], status())
send("\x15")                               # Ctrl-U: clear the field
typ("tomorrow")
send(ENTER, 0.5)
tomorrow = time.strftime("%Y-%m-%d", time.localtime(int(os.environ["CNOTES_NOW"]) + 86400))
daily = os.path.join(vault, "daily", TODAY + ".md")     # (the sample vault's daily folder)
check("Enter: under ## Tasks in today's daily note, in the template's empty - [ ]",
      wait_file(daily, "## Tasks\n- [ ] Order toner [due:: %s]\n\nCreated" % tomorrow),
      open(daily).read() if os.path.exists(daily) else "(no daily note)")
check("  the new task is selected in the list, with its real date",
      any("Order toner" in row(y) and cell(y, "Order toner").reverse and tomorrow in row(y)
          for y in range(ROWS)), text()[:900])
y_sel = [y for y in range(ROWS) if "Order toner" in row(y)][0]
send("e")
y_, rev = field("Order toner")
check("e: that line becomes its fields, the cursor in its words",
      y_ == y_sel and rev and tomorrow in row(y_) and "Editing the task" in status(), row(y_sel))
send("\x15")
typ("Order toner for the 3rd floor")
send(ENTER, 0.5)
check("  Enter rewrites the words, keeping the due date",
      wait_file(daily, "- [ ] Order toner for the 3rd floor [due:: %s]" % tomorrow), open(daily).read())
send("e")
typ(" now")
send(ESC, 0.4)
check("  Esc leaves it as it was", "3rd floor now" not in open(daily).read() and
      "Editing" not in status(), status())
send("d")
y_, rev = field(tomorrow)
check("d: the same, the cursor in its due date", rev, row(y_ or 0))
send("\x15")
send(ENTER, 0.5)
check("  an empty date removes it", wait_file(daily, "- [ ] Order toner for the 3rd floor\n"),
      open(daily).read())
send("d")
typ("+3")
send(TAB)                                   # Tab again: back to the words
y_, rev = field("Order toner for the 3rd floor")
check("  Tab again: back to its words, what was typed in the date kept", rev and "+3" in row(y_),
      row(y_ or 0))
send(ENTER, 0.5)
in3 = time.strftime("%Y-%m-%d", time.localtime(int(os.environ["CNOTES_NOW"]) + 3 * 86400))
check("  +3: three days on", wait_file(daily, "3rd floor [due:: %s]" % in3), open(daily).read())
send("d")
typ("+5")
send(ENTER, 0.5)
in5 = time.strftime("%Y-%m-%d", time.localtime(int(os.environ["CNOTES_NOW"]) + 5 * 86400))
check("  d, then typing: replaces the date shown (not added to it)",
      wait_file(daily, "3rd floor [due:: %s]" % in5), open(daily).read())
send("e")
send("\x15")
send(ENTER)
check("  no words: said, nothing written", "needs words" in status() and
      "3rd floor [due:: %s]" % in5 in open(daily).read(), status())
send(ESC)
y_ = [y for y in range(ROWS) if "3rd floor" in row(y)][0]
x_ = row(y_).index("3rd floor")
for _ in range(2):                         # a double-click: edit it there
    send(b"\x1b[M" + bytes([32, 33 + x_, 33 + y_]), 0.05)
    send(b"\x1b[M" + bytes([35, 33 + x_, 33 + y_]), 0.05)
drain(0.3)
check("a double-click on a task edits it in place", field("Order toner for the 3rd floor")[1] and
      "Editing the task" in status(), status())
send(ESC)
send("\x1b[3~")                              # Delete
check("Del asks first", "Delete the task" in text(), text()[-600:])
send("n", 0.3)
check("anything but y keeps it", "Order toner" in open(daily).read() and "not deleted" in status(), status())
send("X")
send("y", 0.5)
check("y deletes the line", "Order toner" not in open(daily).read() and "deleted from" in status(), status())
send(ESC)

# repeating task: x adds the next one; a routine refuses to be ticked off
def pick(label):
    for _ in range(40):
        if any(label in row(y) and cell(y, label).reverse
               for y in range(ROWS)):
            return True
        send("j", 0.05)
    return False
rp = os.path.join(vault, "Repeat.md")
open(rp, "w").write("# Repeat\n- [ ] Pay rent [due:: 2001-01-01] [repeat:: every month on the 1st]\n"
                    "- [ ] Bedtime [remind:: 22:30] [repeat:: every day]\n")
send("r", 0.4)
send("a")
check("routine shown with its time and rule",
      any("22:30 every day" in row(y) and "Bedtime" in row(y) for y in range(ROWS)), text()[:600])
check("repeating task shows its rule",
      any("Pay rent" in row(y) and "every month on the 1st" in row(y) for y in range(ROWS)))
pick("Pay rent")
send("x", 0.5)
body = open(rp).read()
check("x on a repeating task adds the next", "[ ] Pay rent [due:: " in body and
      "- [x] Pay rent [due:: 2001-01-01]" in body and "\u2705 " + today_iso in body, body)
check("status names the next date", "next one is due" in status(), status())
pick("Bedtime")
send("x", 0.5)
check("routine is not ticked off", "- [ ] Bedtime" in open(rp).read()
      and "never ticked off" in status(), status())
send(ESC)

# search operators in the TUI: the list narrows, both words are highlighted
os.makedirs(os.path.join(vault, "qx"), exist_ok=True)
open(os.path.join(vault, "qx", "Alpha.md"), "w").write("# Alpha\nzebra and quagga\n")
open(os.path.join(vault, "Beta.md"), "w").write("# Beta\nzebra only\n")
send("r", 0.4)
send("/"); typ("quagga zebra"); send(ENTER, 0.3)
check("two words: notes with both", "Notes (1)" in row(0) and "Alpha" in text(), row(0))
lit = {scr.buffer[2][x].data for x in range(37, COLS) if scr.buffer[2][x].bg != "default"}
check("both words highlighted", {"z", "q"} <= lit, repr(row(2)))
send(ESC)
send("/"); typ("zebra -path:qx"); send(ENTER, 0.3)
check("negated path", "Notes (1)" in row(0) and any(r_.strip().startswith("Beta") for r_ in
      (row(y)[:35] for y in range(1, 5))), text()[:300])
send(ESC)

# Tab completes tags and operators in search, and folders for a new note
open(os.path.join(vault, "qx", "Tagged.md"), "w").write("#zz-alpha #zz-beta\n")
send("r", 0.4)
send("/"); typ("#zz")
send(TAB, 0.3)
check("Tab fills in what the tags share", status().rstrip().endswith("/#zz-"), status())
check("and lists the choices", "Tab: #zz-alpha  #zz-beta" in row(ROWS - 2), row(ROWS - 2))
send(TAB, 0.3)
check("next Tab picks the first", status().rstrip().endswith("/#zz-alpha"), status())
send(TAB, 0.3)
check("and the next", status().rstrip().endswith("/#zz-beta"), status())
send(ESC)
send("/"); typ("task-to"); send(TAB, 0.3)
check("operator completed", status().rstrip().endswith("/task-todo:"), status())
send(ESC)
open(os.path.join(vault, "qx", "Prop.md"), "w").write("---\nzstatus: Drafty\n---\nx\n")
send("r", 0.4)
send("/"); typ("[zst"); send(TAB, 0.3)
check("Tab completes a property name", status().rstrip().endswith("/[zstatus:"), status())
send(TAB, 0.3)
check("then its value", status().rstrip().endswith("/[zstatus:Drafty]"), status())
check("and the search finds it", "Notes (1)" in row(0) and "Prop" in text(), row(0))
send(ESC)
send("n"); typ("q"); send(TAB, 0.3)
check("new note: Tab completes a folder", any("\u2502  qx/" in row(y) for y in range(ROWS)), text()[:800])
send(ESC)

# heading links jump to the heading; embeds show the embedded text
open(os.path.join(vault, "Long.md"), "w").write(
    "# Long\n" + "filler line\n" * 60 + "## Far heading\nfar text ^blk\n" + "more\n" * 40)
open(os.path.join(vault, "Jumps.md"), "w").write(
    "# Jumps\n[[Long#Far heading]] [[Long#^blk]] [[#Down here]] [[Long#Missing]]\n"
    "![[Long#Far heading]]\n" + "pad\n" * 50 + "## Down here\nbottom\n" + "tail\n" * 30)
send("r", 0.4)
send("o"); typ("Jumps"); send(ENTER, 0.3)
check("embed shows the section under the line",
      any("\u2502 ## Far heading" in row(y) for y in range(ROWS))
      and any("\u2502 far text" in row(y) for y in range(ROWS)), text()[:900])
check("links pane lists headings", "Long#Far heading" in text() and "#Down here" in text())
def link_to(label):                         # focus the Links pane and select a link
    for _ in range(3):
        if any(" Links (" in row(y) and cell(y, " Links (", 1).reverse
               for y in range(ROWS)):
            break
        send(TAB, 0.1)
    for _ in range(10):
        send("k", 0.03)                     # to the top of the list, then down
    for _ in range(10):
        if pick_row(label):
            return
        send("j", 0.05)
def pick_row(label):
    return any(label in row(y) and cell(y, label).reverse for y in range(ROWS))
def preview_top():
    return row(1)[37:].strip()
link_to("#Down here")
send(ENTER, 0.3)
check("[[#heading]] scrolls this note", preview_top().startswith("## Down here"), preview_top())
link_to("Long#Far heading")
send(ENTER, 0.3)
check("[[Note#heading]] opens the note at the heading",
      row(0)[37:].lstrip().startswith("Long") and preview_top().startswith("## Far heading"),
      row(0) + " / " + preview_top())
send("o"); typ("Jumps"); send(ENTER, 0.3)
link_to("Long#^blk")
send(ENTER, 0.3)
check("[[Note#^block]] opens at the block", preview_top().startswith("far text"), preview_top())
send("o"); typ("Jumps"); send(ENTER, 0.3)
link_to("Long#Missing")
send(ENTER, 0.3)
check("missing heading: opens the note and says so",
      row(0)[37:].lstrip().startswith("Long") and "no heading 'Missing' in Long" in status(), status())
for _ in range(3):                          # back to the notes list
    if " Notes (" in row(0) and scr.buffer[0][1].reverse:
        break
    send(TAB, 0.1)

# unlinked mentions: listed under the backlinks; Enter goes there; L links it
open(os.path.join(vault, "Gadget.md"), "w").write("# Gadget\n")
open(os.path.join(vault, "Diary.md"), "w").write(
    "# Diary\n" + "line\n" * 40 + "bought a gadget today\n" + "end\n" * 20)
send("r", 0.4)
send("o"); typ("Gadget"); send(ENTER, 0.3)
check("backlinks header counts unlinked", "Backlinks (0) + 1 unlinked" in text(), text()[-900:])
check("mention listed with its words", any("Diary: " in row(y) and "gadget" in row(y) for y in range(ROWS)))
for _ in range(3):
    if any(" Backlinks (" in row(y) and cell(y, " Backlinks (", 1).reverse
           for y in range(ROWS)):
        break
    send(TAB, 0.1)
check("hint for a selected mention", "L link it" in status(), status())
send(ENTER, 0.3)
hl = [(y, x) for y in range(1, 20) for x in range(37, COLS)
      if scr.buffer[y][x].data == "g" and scr.buffer[y][x].bg != "default"]
check("Enter opens the note scrolled to the mention, highlighted",
      row(0)[37:].lstrip().startswith("Diary") and bool(hl), text()[:600])
send("o"); typ("Gadget"); send(ENTER, 0.3)
for _ in range(3):
    if any(" Backlinks (" in row(y) and cell(y, " Backlinks (", 1).reverse
           for y in range(ROWS)):
        break
    send(TAB, 0.1)
send("L", 0.5)
check("L links the mention in the file",
      "bought a [[gadget]] today" in open(os.path.join(vault, "Diary.md")).read())
check("it becomes a backlink", "Backlinks (1)" in text() and "unlinked" not in text()
      and "linked in Diary, line 42" in status(), status())
for _ in range(3):
    if " Notes (" in row(0) and scr.buffer[0][1].reverse:
        break
    send(TAB, 0.1)

# new note and rename open a centred box; Esc cancels without changes
send("n")
long_title = "Box test \u00e9t\u00e9 \u4f1a\u8bae " + "x" * 80 + " END"
typ(long_title)
box = [y for y in range(ROWS) if "New note" in row(y) and "\u250c" in row(y)]
check("new note opens a box", bool(box) and "Enter  create" in text(), text()[:400])
check("long title scrolls to show its end",
      any(row(y).rstrip(" \u2502").endswith("END") for y in range(ROWS)), text()[:600])
check("cursor at end of the typed title",
      row(scr.cursor.y)[:scr.cursor.x].rstrip().endswith("END"), (scr.cursor.y, scr.cursor.x))
send(ESC)
check("Esc closes the box, no note made",
      "Enter  create" not in text() and
      not any(f.startswith("Box test") for f in os.listdir(vault)))
send("o"); typ("Chores"); send(ENTER, 0.3)
send("R")
check("rename box shows the name", "Rename 'Chores'" in text() and "Enter  rename" in text(), text()[:500])
send(ESC)
check("Esc cancels rename", os.path.exists(os.path.join(vault, "Chores.md"))
      and "Enter  rename" not in text())

# properties: a table at the top of the preview; p lists them all; R renames
open(os.path.join(vault, "qx", "Shopx.md"), "w").write(
    "---\nzkind: place\nzrating: 4.5\nzopen: true\nzshut: false\nzpeople:\n  - Ann\n  - Bo\nzempty:\n---\n# Shopx body\n")
open(os.path.join(vault, "qx", "Cafex.md"), "w").write("---\nzkind: cafe\n---\nx\n")
send("r", 0.4)
send("o"); typ("Shopx"); send(ENTER, 0.3)
pv = "\n".join(row(y)[37:] for y in range(1, 12))
check("properties table: text and number", "zkind    place" in pv and "zrating  4.5" in pv, pv)
check("checkboxes, lists, empty", "zopen    \u2611" in pv and "zshut    \u2610" in pv
      and "zpeople  Ann, Bo" in pv and "zempty   \u2014" in pv, pv)
check("then the note's text", "# Shopx body" in pv, pv)
send("p", 0.3)
check("p lists all properties", "Properties (" in row(0) and any("zkind (2) text" in row(y) for y in range(ROWS)),
      text()[:800])
for _ in range(60):
    if any("zkind (2)" in row(y) and cell(y, "zkind (2)").reverse for y in range(ROWS)):
        break
    send("j", 0.03)
send("R", 0.3)
check("R asks to rename the property", "Rename property 'zkind'" in text() and "In 2 notes" in text(), text()[-900:])
send("\x15"); typ("zsort"); send(ENTER, 0.5)
check("renamed in every note", "zsort: place" in open(os.path.join(vault, "qx", "Shopx.md")).read()
      and "zsort: cafe" in open(os.path.join(vault, "qx", "Cafex.md")).read(), status())
check("and the pane shows the new name", any("zsort (2) text" in row(y) for y in range(ROWS)), text()[:800])
send(ENTER, 0.3)
check("Enter lists the notes with it", "[zsort]" in status() and "Notes (2)" in row(0), status())
send(ESC, 0.3)

# u undoes deletes one after another, newest first
for name in ("Undoa", "Undob"):
    open(os.path.join(vault, "qx", name + ".md"), "w").write("# %s\n" % name)
send("r", 0.4)
for name in ("Undoa", "Undob"):
    send("o"); typ(name); send(ENTER, 0.3); send("D", 0.3); send("y", 0.4)
send("u", 0.4)
check("u brings back the latest delete", os.path.exists(os.path.join(vault, "qx", "Undob.md"))
      and not os.path.exists(os.path.join(vault, "qx", "Undoa.md")) and "u again" in status(), status())
send("u", 0.4)
check("u again, the one before", os.path.exists(os.path.join(vault, "qx", "Undoa.md")), status())

# the files change on disk: cnotes notices and reloads, keeping its place
open(os.path.join(vault, "qx", "Live.md"), "w").write("# Live\n" + "".join("line %02d\n" % i for i in range(40)))
send("r", 0.4)
send("o"); typ("qx/Live"); send(ENTER, 0.3)
send(b"\x1b[C", 0.3)
for _ in range(30):
    send("j", 0.02)
drain(0.3)
was_top = row(1)[37:].strip()
open(os.path.join(vault, "qx", "Live.md"), "a").write("an edit from outside\n")
open(os.path.join(vault, "qx", "Newcomer.md"), "w").write("# Newcomer\n")
drain(3.5)
check("after a reload the view stays where it was", row(1)[37:].strip() == was_top
      and "\u2191\u2193 move" in status(), (was_top, row(1), status()))
send(b"\x1b[4~", 0.3)                     # End
check("and the edit made elsewhere is there", "an edit from outside" in text(), text()[-600:])
send(ESC, 0.2)
send("o"); typ("Newcomer")
check("a new note is in the switcher", "Newcomer" in text(), text()[:300])
send(ESC, 0.2)

# delete, u undoes it; T shows the trash, Enter puts a note back, D deletes it for good
open(os.path.join(vault, "qx", "Binme.md"), "w").write("# Binme\nbin text\n")
open(os.path.join(vault, "qx", "Binme2.md"), "w").write("# Binme2\nsecond\n")
send("r", 0.4)
send("o"); typ("Binme"); send(ENTER, 0.3)
send("D", 0.3); send("y", 0.4)
check("delete says how to undo", "u: undo" in status() and not os.path.exists(os.path.join(vault, "qx", "Binme.md")), status())
send("u", 0.4)
check("u puts it back", os.path.exists(os.path.join(vault, "qx", "Binme.md")) and "restored qx/Binme" in status(), status())
for name in ("Binme", "Binme2"):
    send("o"); typ(name); send(ENTER, 0.3); send("D", 0.3); send("y", 0.4)
send("T", 0.4)
check("T lists the trash, newest first", "Trash (3)" in row(0) and row(1).startswith(" qx/Binme2 ")
      and row(2).startswith(" qx/Binme "), text()[:400])
check("preview shows the deleted note", "second" in text() and "deleted just now" in row(0), row(0))
send("j", 0.2)
check("moving shows the other", "bin text" in text(), text()[:600])
send(ENTER, 0.3)
check("Enter asks where to put it back", "Put back 'qx/Binme'" in text(), text()[-900:])
send("\x15"); typ("qx/Binme restored"); send(ENTER, 0.5)
check("restored where asked", os.path.exists(os.path.join(vault, "qx", "Binme restored.md")) and
      "restored qx/Binme restored" in status() and "Binme restored" in row(0), status())
send("T", 0.4)
for _ in range(5):
    send("k", 0.03)
for _ in range(5):                          # select the other deleted note
    if any(row(y).startswith(" qx/Binme2 ") and cell(y, "qx/Binme2").reverse for y in range(ROWS)):
        break
    send("j", 0.05)
send("D", 0.3)
check("D asks before deleting for good", "Delete for good?" in text() and "cannot be undone" in text())
send("y", 0.4)
check("deleted for good", "deleted qx/Binme2 for good" in status() and "Trash (1)" in row(0)
      and not os.path.exists(os.path.join(vault, ".trash", "qx", "Binme2.md")), status())
send(ESC, 0.3)

# the preview as a pane: -> goes in; the arrows move a cursor line and the
# text follows it; v/y copy, :5-15 picks lines, # numbers them, z fills the window
open(os.path.join(vault, "qx", "Scrolly.md"), "w").write(
    "---\nzstate: live\n---\n# Scrolly\n" + "".join("row %02d here\n" % i for i in range(1, 81)))
send("r", 0.4)
send("o"); typ("Scrolly"); send(ENTER, 0.3)
send(b"\x1b[C", 0.3)                       # the right arrow
def top():
    return row(1)[37:].strip()
def cursor_rows():
    return [y for y in range(1, 23) if scr.buffer[y][45].reverse]
check("-> moves into the preview", "\u2191\u2193 move" in status() and "\u2190 back" in status()
      and cell(0, "Scrolly").reverse, status())
check("the cursor starts on the first line", cursor_rows() == [1], repr(cursor_rows()))
send(b"\x1b[B", 0.2); send(b"\x1b[B", 0.2)     # down twice
check("down arrow moves the cursor", cursor_rows() == [3] and top().startswith("zstate"), repr(cursor_rows()))
send("k", 0.2)
check("k moves it back up", cursor_rows() == [2], repr(cursor_rows()))
for _ in range(25):
    send("j", 0.03)
drain(0.2)
check("the text follows the cursor", not top().startswith("zstate") and cursor_rows() == [22],
      repr((top(), cursor_rows())))
send(" ", 0.3)
check("space pages down", int(top()[4:6]) > 20, top())
send(b"\x1b[4~", 0.3)                      # End
check("End goes to the bottom", "row 80 here" in text(), text()[:400])
send(b"\x1b[1~", 0.3)                      # Home
check("Home goes to the top", top().startswith("zstate"), top())

send("#", 0.3)                              # line numbers
check("# shows line numbers, the file's", row(1)[37:].split()[:2] == ["2", "zstate"] and row(3)[37:].split()[:3] == ["4", "#", "Scrolly"],
      "\n".join(row(y)[37:60] for y in range(1, 5)))
check("and says Vim follows", "line numbers on (here and in Vim)" in status(), status())
send(":", 0.2); typ("6-8"); send(ENTER, 0.3)
check(":6-8 selects those lines", "lines 6-8 selected" in status() and cursor_rows() == [5, 6, 7],
      repr((status(), cursor_rows())))
send("y", 0.4)
check("y copies them from the file", open(clip).read() == "row 02 here\nrow 03 here\nrow 04 here\n"
      and "copied lines 6-8" in status(), repr(open(clip).read() if os.path.exists(clip) else None))
send(":", 0.2); typ("2"); send(ENTER, 0.3)
send("v", 0.2)
check("v starts a selection at the cursor", "selecting lines" in status() and cursor_rows() == [1], status())
send("y", 0.4)
check("a property row copies as written", open(clip).read() == "zstate: live\n", repr(open(clip).read()))
send(":", 0.2); typ("500"); send(ENTER, 0.3)
check(":500 says how long the note is", "the note has 84 lines" in status(), status())
send("y", 0.4)
check("y with no selection copies the whole note", open(clip).read().startswith("---\nzstate: live\n---\n# Scrolly")
      and "copied the note (84 lines)" in status(), status())
# several chunks, like Ctrl-click: + keeps one, y copies them with a blank line between
def kept_rows():
    return [y for y in range(1, 23) if scr.buffer[y][45].bg == "cyan"]
send(":", 0.2); typ("6-7"); send(ENTER, 0.3)
send("+", 0.3)
check("+ keeps the selection, in its own colour", kept_rows() == [5] and cursor_rows() == [6] and "1 chunk kept" in status(),
      repr((kept_rows(), status())))
send(":", 0.2); typ("10"); send(ENTER, 0.3)
send("v", 0.1); send("j", 0.2); send("+", 0.3)
check("and another", kept_rows() == [5, 6, 9] and cursor_rows() == [10] and "2 chunks kept" in status(), repr((kept_rows(), status())))
send("k", 0.1); send("k", 0.1); send("+", 0.2); send("+", 0.3)
check("+ twice on a line drops it again", "chunk dropped: 2 kept" in status(), status())
send(":", 0.2); typ("2"); send(ENTER, 0.3); send("+", 0.3)
send("y", 0.4)
check("y copies the chunks top to bottom, a blank line between",
      open(clip).read() == "zstate: live\n\nrow 02 here\nrow 03 here\n\nrow 06 here\nrow 07 here\n",
      repr(open(clip).read()))
check("and says which", "copied 3 chunks (line 2, lines 6-7, lines 10-11)" in status() and kept_rows() == [],
      status())
send(":", 0.2); typ("8-9 4 20"); send(ENTER, 0.3)
check(":8-9 4 20 keeps those chunks", "kept lines 8-9, 4, 20" in status() and kept_rows() == [3, 8, 19],
      repr((status(), kept_rows())))
send(ESC, 1.2)
check("Esc clears them", kept_rows() == [] and "kept chunks cleared" in status(), repr((kept_rows(), status())))
send(":", 0.2); typ("8-9 20"); send(ENTER, 0.3)
send(":", 0.2); typ("30"); send(ENTER, 0.3); send("v", 0.1); send("j", 0.2)
send("y", 0.4)
check("a selection still open is copied with them",
      open(clip).read() == "row 04 here\nrow 05 here\n\nrow 16 here\n\nrow 26 here\nrow 27 here\n", repr(open(clip).read()))
send(b"\x1b[1~", 0.3)                      # Home
send("#", 0.3)
check("# hides them again", top().startswith("zstate"), top())
send("z", 0.4)
check("z fills the window with the note", row(0).strip() == "Scrolly" and "Notes (" not in text(), text()[:300])
send(ESC, 1.2)
check("Esc leaves full screen", "Notes (" in row(0), row(0))
send(b"\x1b[D", 0.3)                       # the left arrow
check("<- goes back to the list", "\u2190 back" not in status() and cursor_rows() == [], status())

# the preview wraps by word: no word is cut, a too-long word is broken
send("o"); typ("Prose"); send(ENTER, 0.4)
rows = [row(y)[37:].rstrip() for y in range(1, 20)]
start = next(i for i, r in enumerate(rows) if r.strip().startswith("w0"))
para = []
for r in rows[start:]:
    if r.strip().startswith("L"):
        break
    para.append(r.strip())
check("word wrap: the paragraph's rows hold whole words, in order",
      len(para) > 2 and " ".join(para) == PROSE, para)
check("  and no row starts with a space", all(not r.startswith(" ") for r in para), para)
longrows = [r.strip() for r in rows if r.strip() and set(r.strip()) == {"L"}]
check("  a word longer than the width is broken at the edge",
      "".join(longrows) == LONGWORD and len(longrows) >= 2, longrows)

# resize to a tiny terminal and back
scr.resize(10, 40)                                      # resize the model first
fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", 10, 40, 0, 0))
os.kill(pid, 28); drain(0.5)                            # SIGWINCH
narrow = "\n".join("".join(scr.buffer[y][x].data for x in range(40)) for y in range(10))
check("a narrow window: the note, the width of it (no panes)",
      narrow.split("\n")[0].strip() == "Prose" and "Notes (" not in narrow and
      "\u2502" not in narrow, repr(narrow[:200]))
scr.resize(5, 15)
fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", 5, 15, 0, 0))
os.kill(pid, 28); drain(0.5)
tiny = "\n".join("".join(scr.buffer[y][x].data for x in range(15)) for y in range(5))
check("tiny terminal handled", "Terminal too" in tiny, repr(tiny[:80]))
scr.resize(ROWS, COLS)
fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))
os.kill(pid, 28); drain(0.5)
check("full size redrawn", "Notes (" in text(), text()[:200])

send("q", 0.6)
_, st = os.waitpid(pid, 0)
check("clean exit", os.WIFEXITED(st) and os.WEXITSTATUS(st) == 0)
check("no sanitizer output", b"ERROR: " not in raw and b"runtime error" not in raw)
# properties = source: the frontmatter as written
conf2 = os.path.join(tmp, "source.conf")
open(conf2, "w").write("properties = source\n")
pid, fd = pty.fork()
if pid == 0:
    os.environ.update(TERM="linux", EDITOR="true", CNOTES_CONFIG=conf2)
    for k in ("WAYLAND_DISPLAY", "DISPLAY"):
        os.environ.pop(k, None)
    os.execv("./cnotes", ["./cnotes", vault])
fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))
scr = pyte.Screen(COLS, ROWS)
stream = pyte.ByteStream(scr)
drain(0.8)
send("o"); typ("Shopx"); send(ENTER, 0.3)
check("source mode shows the YAML", row(1)[37:].strip() == "---" and row(2)[37:].strip() == "zsort: place",
      "\n".join(row(y) for y in range(1, 4)))
raw = b""                                   # no clipboard program: OSC 52
send(b"\x1b[C", 0.3); send("y", 0.4)
if sys.platform == "darwin":                # (macOS always has pbcopy)
    check("without a clipboard setting, macOS's pbcopy", status_says("(pbcopy)"), status())
else:
    check("without a clipboard program, the terminal gets it (OSC 52)",
          status_says("OSC 52") and b"\x1b]52;c;" in raw, status())
send("q", 0.6)
os.waitpid(pid, 0)

# Markdown links: [shown](path.md) found, coloured, embedded, followed
os.makedirs(os.path.join(vault, "mdl"), exist_ok=True)
open(os.path.join(vault, "mdl", "From.md"), "w").write(
    "# From\nSee [the target](Target%20Two.md#Part) here.\n![](../mdl/Target%20Two.md#Part)\n")
open(os.path.join(vault, "mdl", "Target Two.md"), "w").write("# Target Two\n## Part\nembedded words\n")
pid, fd = pty.fork()
if pid == 0:
    os.environ.update(TERM="linux", EDITOR="true", CNOTES_CONFIG=os.path.join(tmp, "empty.conf"))
    os.execv("./cnotes", ["./cnotes", vault])
fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))
scr = pyte.Screen(COLS, ROWS)
stream = pyte.ByteStream(scr)
drain(0.8)
send("o"); typ("mdl/From"); send(ENTER, 0.3)
check("a Markdown embed shows the section", "embedded words" in text(), text()[:500])
y = [y for y in range(ROWS) if "[the target]" in row(y)]
check("a Markdown link is coloured as a link", bool(y) and cell(y[0], "[the target]", 1).fg == "cyan",
      repr(y))
send(TAB); send(TAB); send(TAB)                          # the Links pane
check("the Links pane lists it", "mdl/Target Two" in text(), text())
send(ENTER, 0.3)
check("Enter follows it", row(0)[37:].lstrip().startswith("Target Two"), row(0))
check("and From is among its backlinks", "mdl/From" in text() or "From" in text().split("Backlinks")[1],
      text())
send("q", 0.6)
os.waitpid(pid, 0)

shutil.rmtree(tmp)
print("tui: all tests passed" if not fails else "tui: %d test(s) failed" % fails)
sys.exit(1 if fails else 0)
