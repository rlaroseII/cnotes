#!/usr/bin/env python3
"""Accessibility settings in the terminal UI: NO_COLOR and theme = mono
(no colour, missing links said in words), theme = colorblind (no red),
and key = FROM TO remaps. From the project root, after `make debug`:
python3 tests/test_access.py   (needs pyte)"""
import fcntl, os, pty, select, shutil, struct, sys, tempfile, termios, time
import pyte
os.environ["XDG_STATE_HOME"] = __import__("tempfile").mkdtemp(prefix="cnotes-state-")
# (cnotes remembers your place there: not in the real ~/.local/state)

ROWS, COLS = 30, 110
tmp = tempfile.mkdtemp()
vault = os.path.join(tmp, "v")
shutil.copytree("sample-vault", vault)
# the first note in the list links to a note that does not exist
open(os.path.join(vault, "Aaa.md"), "w").write("# Aaa\nsee [[Nowhere at all]]\n")
fails = 0

def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[:300]))
    fails += not cond

class Ui:
    def __init__(self, conf_text, env=None):
        conf = os.path.join(tmp, "c%d.conf" % id(self))
        open(conf, "w").write(conf_text)
        self.pid, self.fd = pty.fork()
        if self.pid == 0:
            for k in ("VISUAL", "CNOTES_EDITOR", "CNOTES_VAULT", "NO_COLOR"):
                os.environ.pop(k, None)
            os.environ.update(TERM="xterm-256color", EDITOR="true", CNOTES_CONFIG=conf, **(env or {}))
            os.environ.setdefault("ASAN_OPTIONS", "detect_leaks=1")
            os.execv("./cnotes", ["./cnotes", vault])
        fcntl.ioctl(self.fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))
        self.scr = pyte.Screen(COLS, ROWS)
        self.stream = pyte.ByteStream(self.scr)
        self.drain(0.8)

    def drain(self, t=0.25):
        while select.select([self.fd], [], [], t)[0]:
            try:
                d = os.read(self.fd, 65536)
            except OSError:
                return
            if not d:
                return
            self.stream.feed(d)

    def send(self, s, t=0.25):
        os.write(self.fd, s.encode())
        self.drain(t)

    def text(self):
        return "\n".join("".join(self.scr.buffer[y][x].data for x in range(COLS)).rstrip()
                         for y in range(ROWS))

    def colours(self):
        return {c.fg for y in range(ROWS) for c in self.scr.buffer[y].values()} | \
               {c.bg for y in range(ROWS) for c in self.scr.buffer[y].values()}

    def fg_of(self, text):
        """Its colour in the lowest row it is on (the Links pane, not the preview)."""
        for y in reversed(range(ROWS)):
            line = "".join(self.scr.buffer[y][x].data for x in range(COLS))
            i = line.find(text)
            if i >= 0:
                return self.scr.buffer[y][i].fg
        return None

    def quit(self):
        self.send("q", 0.5)
        try:
            os.waitpid(self.pid, 0)
        except ChildProcessError:
            pass

# the usual colours: a missing link in red, no words added
u = Ui("")
check("default: Aaa is first", "Aaa" in u.text(), u.text())
check("default: a missing link is red", u.fg_of("Nowhere at all") == "red", u.fg_of("Nowhere at all"))
check("default: no '(missing)' words", "(missing)" not in u.text(), u.text())
u.quit()

# NO_COLOR: no colour at all, and the missing link said in words
u = Ui("", {"NO_COLOR": "1"})
check("NO_COLOR: no colours on screen", u.colours() <= {"default"}, u.colours())
check("NO_COLOR: missing link marked in words", "Nowhere at all  (missing)" in u.text(), u.text())
u.quit()

# a theme in the settings wins over NO_COLOR
u = Ui("theme = colorblind\n", {"NO_COLOR": "1"})
check("colorblind: missing link is not red", u.fg_of("Nowhere at all") == "magenta",
      u.fg_of("Nowhere at all"))
check("colorblind: and marked in words", "(missing)" in u.text(), u.text())
check("colorblind: no red or green anywhere", not (u.colours() & {"red", "green"}), u.colours())
u.quit()

u = Ui("theme = mono\n")
check("theme = mono: no colours", u.colours() <= {"default"}, u.colours())
u.quit()

# key remaps: J moves down like j; a bad name is reported
u = Ui("key = J j\nkey = ^n j\n")
first = u.text()
u.send("J")
check("key = J j: J moves the bar down", u.text() != first, u.text()[:200])
sel = u.text()
u.send("\x0e")
check("key = ^n j: Ctrl-N too", u.text() != sel, u.text()[:200])
u.send("/")
u.send("J")
check("remaps do not apply while typing", "/J" in u.text(), u.text().splitlines()[-1])
u.send("\x1b")
u.quit()

u = Ui("key = J nosuchkey\n")
check("a key name not understood is reported", "'nosuchkey' is not a key name" in u.text(),
      u.text().splitlines()[-1])
u.quit()

shutil.rmtree(tmp)
print("access: all tests passed" if not fails else "access: %d test(s) failed" % fails)
sys.exit(1 if fails else 0)
