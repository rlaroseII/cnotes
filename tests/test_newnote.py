#!/usr/bin/env python3
"""A note made for the editor (n, N, Enter on a link to a note that does not
exist) is not kept when the editor never wrote it (:q! in Vim, nano left
without saving): no file, no folder made for it, and the bottom line says
so. One the editor wrote is kept, even unchanged (:wq); notes that existed
are never removed. A stand-in editor does what a file next to it says.
From the project root, after `make debug`: python3 tests/test_newnote.py"""
import fcntl, os, pty, select, struct, sys, tempfile, termios, time
try:
    import pyte
except ImportError:
    print("newnote: pyte not installed, skipped")
    sys.exit(0)

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
vault = os.path.join(tmp, "v")
os.makedirs(os.path.join(vault, "kept"))
open(os.path.join(vault, "Home.md"), "w").write("# Home\nSee [[Missing]].\n")
open(os.path.join(vault, "Old.md"), "w").write("# Old\ntext\n")
mode = os.path.join(tmp, "mode")
editor = os.path.join(tmp, "ed")
open(editor, "w").write("""#!/bin/sh
case "$(cat '%s')" in
  save) cat "$1" > "$1.t" && cat "$1.t" > "$1" && rm -f "$1.t" ;;   # :wq, unchanged
  type) echo "my words" >> "$1" ;;
  *) : ;;                                                           # :q!
esac
""" % mode)
os.chmod(editor, 0o755)
conf = os.path.join(tmp, "conf")
open(conf, "w").write("editor = %s\n" % editor)
env = dict(os.environ, LANG="C.UTF-8", LC_ALL="C.UTF-8", CNOTES_CONFIG=conf, TERM="xterm-256color",
           XDG_STATE_HOME=os.path.join(tmp, "state"), XDG_CONFIG_HOME=os.path.join(tmp, "cfg"),
           ASAN_OPTIONS="log_path=%s/asan:detect_leaks=1" % tmp,
           UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
for k in ("CNOTES_VAULT", "TMUX", "VISUAL", "EDITOR"):
    env.pop(k, None)

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[-600:]))
    fails += 0 if cond else 1

ROWS, COLS = 30, 110
pid, fd = pty.fork()
if pid == 0:
    os.environ.clear()
    os.environ.update(env)
    os.execv(cnotes, [cnotes, vault])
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
def send(s, t=0.3):
    os.write(fd, s.encode())
    drain(t)
def typ(s):
    for ch in s:
        send(ch, 0.04)
def bottom():
    return "".join(scr.buffer[ROWS - 1][x].data for x in range(COLS)).strip()
def exists(rel):
    return os.path.exists(os.path.join(vault, rel))
def new(name, how):
    open(mode, "w").write(how)
    send("n")
    typ(name)
    send("\r", 0.8)
drain(1)

new("Soup", "quit")
check("n, then :q!: the note is not kept, and that is said",
      not exists("Soup.md") and "Soup was not kept: nothing was saved" in bottom(), bottom())
new("recipes/soups/Leek", "quit")
check("  nor the folders made for it", not exists("recipes"), os.listdir(vault))
new("kept/Pea", "quit")
check("  a folder that was there stays", exists("kept") and not exists("kept/Pea.md"),
      os.listdir(vault))
new("Stew", "save")
check(":wq on the untouched note: kept", exists("Stew.md") and "not kept" not in bottom(),
      bottom())
new("Chili", "type")
check("written: kept, with the words", exists("Chili.md") and
      "my words" in open(os.path.join(vault, "Chili.md")).read(), os.listdir(vault))
new("Old", "quit")
check("a note that existed: :q! leaves it alone",
      open(os.path.join(vault, "Old.md")).read() == "# Old\ntext\n" and "not kept" not in bottom(),
      bottom())
new("Stew", "quit")
check("  nor one made earlier and kept", exists("Stew.md"), os.listdir(vault))
open(mode, "w").write("quit")
send("o")
typ("Home")
send("\r", 0.4)
send("\t")
send("\t")
send("\t", 0.3)                                 # the Links pane
send("\r", 0.8)
check("Enter on a link to a note that does not exist, then :q!: not kept",
      not exists("Missing.md") and "Missing was not kept" in bottom(), bottom())
send("e", 0.8)
check("e on a note, then :q!: kept as it was", exists("Home.md"), bottom())
send("q", 0.5)
os.waitpid(pid, 0)

san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:600] for f in san])
print("newnote: " + ("all tests passed" if not fails else "%d test(s) failed" % fails))
sys.exit(1 if fails else 0)
