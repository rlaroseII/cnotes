#!/usr/bin/env python3
"""Presses Tab in real interactive bash and zsh shells with the cnotes
completion scripts loaded, and checks what the command line becomes.
From the project root, after `make`:  python3 tests/test_completion.py
(needs pyte; a shell that is not installed is skipped)"""
import fcntl, os, pty, select, shutil, struct, sys, tempfile, termios, time
import pyte
os.environ["XDG_STATE_HOME"] = __import__("tempfile").mkdtemp(prefix="cnotes-state-")
# (cnotes remembers your place there: not in the real ~/.local/state)

ROWS, COLS = 30, 120
here = os.path.abspath(".")
tmp = tempfile.mkdtemp()
vault = os.path.join(tmp, "vault")
os.makedirs(os.path.join(vault, "projects"))
os.makedirs(os.path.join(vault, "templates"))
for rel, text in {"Groceries": "#home\n", "projects/C Notes": "#work\n", "Home": "",
                  "templates/meeting": ""}.items():
    open(os.path.join(vault, rel + ".md"), "w").write(text)

os.makedirs(os.path.join(tmp, ".ssh"))
open(os.path.join(tmp, ".ssh", "config"), "w").write("Host webserver01 db2\n  User ann\n")
os.makedirs(os.path.join(vault, "hosts"))
open(os.path.join(vault, "hosts", "printer7.md"), "w").write("# printer7\n")

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[:300]))
    fails += 0 if cond else 1

class Shell:
    def __init__(self, argv, setup):
        self.pid, self.fd = pty.fork()
        if self.pid == 0:
            env = dict(PATH=here + ":/usr/bin:/bin", HOME=tmp, TERM="linux",
                       CNOTES_CONFIG="/dev/null", PS1="$ ", PROMPT="$ ", LANG="C.UTF-8")
            os.chdir(tmp)
            os.execvpe(argv[0], argv, env)
        fcntl.ioctl(self.fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))
        self.scr = pyte.Screen(COLS, ROWS)
        self.st = pyte.ByteStream(self.scr)
        self.drain(0.8)
        self.send(setup + "\r", 1.2)

    def drain(self, t):
        end = time.time() + t
        while time.time() < end:
            if select.select([self.fd], [], [], 0.05)[0]:
                try:
                    self.st.feed(os.read(self.fd, 65536))
                except OSError:
                    return

    def send(self, s, t=0.4):
        os.write(self.fd, s.encode())
        self.drain(t)

    def line(self):
        return self.scr.display[self.scr.cursor.y].rstrip()

    def tab(self, typed, times=1):
        """Types `typed`, presses Tab, returns the command line and screen."""
        self.send(typed, 0.2)
        for _ in range(times):
            self.send("\t", 0.8)
        got = self.line(), "\n".join(self.scr.display)
        self.send("\x03", 0.3)              # Ctrl-C: a fresh prompt
        return got

    def close(self):
        self.send("exit\r", 0.3)
        try:
            os.waitpid(self.pid, 0)
        except ChildProcessError:
            pass

V = "cnotes --vault " + vault + " "
cases = [
    ("command",            "cnotes backl",       1, "cnotes backlinks"),
    ("note name",          V + "backlinks Gro",  1, V + "backlinks Groceries"),
    ("ignoring case",      V + "links groc",     1, V + "links Groceries"),
    ("name without folder", V + "links c\\ no",  1, V + "links projects/C\\ Notes"),
    ("option",             V + "rename --dr",    1, V + "rename --dry-run"),
    ("template",           V + "new x --template mee", 1, V + "new x --template meeting"),
    ("tag in a search",    V + "search \\#ho",   1, V + "search \\#home"),
    ("search operator",    V + "search task-t",  1, V + "search task-todo:"),
    ("ssh host from ~/.ssh/config", V + "ssh webs", 1, V + "ssh webserver01"),
    ("ssh host from its note", V + "ssh pri",     1, V + "ssh printer7"),
    ("ssh user@host",      V + "ssh ann@we",     1, V + "ssh ann@webserver01"),
    ("ssh option",         V + "ssh --rec",      1, V + "ssh --record"),
    ("print a note",       V + "print Gro",      1, V + "print Groceries"),
    ("print's option",     V + "print --brow",   1, V + "print --browser"),
    ("a note after print's option", V + "print --copies 2 Gro", 1,
     V + "print --copies 2 Groceries"),
]

for shell, argv, setup in (
        ("bash", ["bash", "--norc", "--noprofile", "-i"],
         ". %s/contrib/completion/cnotes.bash" % here),
        ("zsh", ["zsh", "-f", "-i"],
         "fpath=(%s/contrib/completion $fpath); autoload -U compinit; compinit -u -D" % here)):
    if not shutil.which(argv[0]):
        print("%s: not installed, skipped" % shell)
        continue
    sh = Shell(argv, setup)
    for name, typed, times, want in cases:
        line, screen = sh.tab(typed, times)
        check("%s: %s" % (shell, name), line.rstrip().endswith(want.rstrip()) or
              line.rstrip().endswith(want.rstrip().replace("\\#", "#")), (line, want))
    line, screen = sh.tab(V + "links ", 2)          # a list of every note
    check("%s: lists every note" % shell, "Groceries" in screen and "C" in screen and "Home" in screen, screen[-600:])
    sh.close()

print("completion: all tests passed" if not fails else "completion: %d test(s) failed" % fails)
sys.exit(1 if fails else 0)
