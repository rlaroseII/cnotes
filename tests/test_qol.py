#!/usr/bin/env python3
"""Everyday conveniences in the terminal UI: Backspace / [ / ] through the
notes you jumped between, Enter on an attachment or web link opens it (or
copies it with no desktop), Y copies a link to the note (Y again: its
path), g/G in lists, / filters Sessions, and cnotes starts where it was
left. A private tmux, a private state folder, and stand-ins for the opener
and the clipboard that write down what they were given. From the project
root, after `make debug`: python3 tests/test_qol.py   (needs tmux)"""
import os, shutil, subprocess, sys, tempfile, time

if not shutil.which("tmux"):
    print("qol: tmux not installed, skipped")
    sys.exit(0)

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
vault = os.path.join(tmp, "vault")
for d in ("hosts/net", "files"):
    os.makedirs(os.path.join(vault, d))
def write(rel, text):
    open(os.path.join(vault, rel), "w").write(text)
write("A.md", "# A\nGo to [[B]]\n")
write("B.md", "# B\nGo to [[C]]\n")
write("C.md", "# C\nDocs: [guide](https://example.com/guide), <https://wiki.corp/x>, "
      "https://bare.example/y.\nDiagram: ![[diagram.png]]\n")
write("files/diagram.png", "PNG")
write("files/run.desktop", "[Desktop Entry]\nExec=touch /tmp/pwned\n")
write("files/tool.sh", "#!/bin/sh\n")
os.chmod(os.path.join(vault, "files/tool.sh"), 0o755)
write("D.md", "# D\n[[run.desktop]] and [[tool.sh]]\n")
write("hosts/web01.md", "---\nhost: admin@web01.corp\n---\n")
write("hosts/db01.md", "---\nhost: db01\n---\n")
write("hosts/net/sw-core.md", "---\nprotocol: telnet\nhost: con1\n---\n")
opened, clip = os.path.join(tmp, "opened"), os.path.join(tmp, "clip")
for name, body in (("opener", 'echo "$@" >> %s' % opened), ("clipboard", "cat > %s" % clip)):
    open(os.path.join(tmp, name), "w").write("#!/bin/sh\n%s\n" % body)
    os.chmod(os.path.join(tmp, name), 0o755)
conf = os.path.join(tmp, "conf")
open(conf, "w").write("opener = %s/opener\nclipboard = %s/clipboard\n" % (tmp, tmp))
state = os.path.join(tmp, "state")

env = dict(os.environ, TMUX_TMPDIR=os.path.join(tmp, "tmux"), CNOTES_CONFIG=conf,
           XDG_STATE_HOME=state, LANG="C.UTF-8", LC_ALL="C.UTF-8", TERM="xterm-256color",
           ASAN_OPTIONS="log_path=%s/asan" % tmp, UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
env.pop("TMUX", None)
os.makedirs(env["TMUX_TMPDIR"])

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[:400]))
    fails += 0 if cond else 1

def tm(*a):
    return subprocess.run(["tmux"] + list(a), env=env, capture_output=True, text=True).stdout

def keys(*k, wait=0.35):
    for x in k:
        tm("send-keys", "-t", "q", "--", x)
        time.sleep(wait)

def screen():
    return tm("capture-pane", "-p", "-t", "q")

def status():
    lines = [l for l in screen().split("\n") if l.strip()]
    return lines[-1].strip() if lines else ""

def note_shown():
    """The title over the right side: the note being shown."""
    first = screen().split("\n")[0]
    return first.split("│")[-1].strip()

def left_rows(n=5):
    return [l.split("│")[0].strip() for l in screen().split("\n")[:n]]

def wait_for(cond, secs=4):
    end = time.time() + secs
    while time.time() < end:
        if cond():
            return True
        time.sleep(0.15)
    return cond()

def read(path):
    try:
        return open(path).read()
    except OSError:
        return ""

def start():
    tm("kill-server")
    time.sleep(0.2)
    tm("new-session", "-d", "-s", "q", "-x", "130", "-y", "30", cnotes, "--vault", vault)
    wait_for(lambda: "Notes" in screen() or "Sessions" in screen(), 6)

start()
check("first start: the first note", note_shown() == "A", note_shown())

# Backspace, [ and ]: back and forward through the jumps
keys("BTab", "Enter")                       # (the Links pane: A's link to B)
keys("Enter")                               # B's link to C
check("following links: A, then B, then C", note_shown() == "C", note_shown())
keys("BSpace")
check("Backspace: back to B", note_shown() == "B" and "back to B" in status(), status())
keys("[")
check("[: back to A", note_shown() == "A", note_shown())
keys("[")
check("  with nothing before, it says so", "nothing to go back to" in status(), status())
keys("]")
check("]: forward to B", note_shown() == "B", note_shown())
keys("]")
check("  and C, still in the Links pane", note_shown() == "C", note_shown())

# the Links pane: the attachment, then the note's web links; Enter opens
rows = [l.split("│")[-1].strip() for l in screen().split("\n")]
urls = [r for r in rows if r.startswith("↗")]
check("the Links pane lists the note's web links, each once, without their punctuation",
      urls == ["↗ https://example.com/guide", "↗ https://wiki.corp/x",
               "↗ https://bare.example/y"], urls)
keys("g", "Enter")
check("Enter on an attachment opens it", wait_for(lambda: "diagram.png" in read(opened)) and
      "opened diagram.png" in status(), (read(opened), status()))
check("  as a file in the vault", os.path.join(vault, "files", "diagram.png") in read(opened),
      read(opened))
keys("G", "Enter")
check("G, then Enter on a web link opens it",
      wait_for(lambda: "https://bare.example/y" in read(opened)), read(opened))

# a link to a program or any other file: not opened
keys("Tab", "o", "D", "Enter", "BTab", "g", "Enter")
check("a .desktop file is not opened", "run.desktop not opened" in status() and
      "run.desktop" not in read(opened), (status(), read(opened)))
keys("j", "Enter")
check("  nor a script", "tool.sh not opened" in status() and "tool.sh" not in read(opened),
      (status(), read(opened)))
keys("Tab", "o", "C", "Enter")

# Y: a link to the note; Y again: its path
keys("Y")
check("Y copies a link to the note", wait_for(lambda: read(clip) == "[[C]]") and
      "Y again copies its path" in status(), (read(clip), status()))
keys("Y")
check("Y again copies its path", wait_for(lambda: read(clip).endswith("/C.md")), read(clip))
keys("j", "Y")
check("  only right after Y: otherwise the link", wait_for(lambda: read(clip).startswith("[[")),
      read(clip))

# g/G in a list
keys("G")
check("G: the end of the list", note_shown() == "web01", note_shown())
keys("g")
check("g: the top", note_shown() == "A", note_shown())

# / in Sessions narrows the hosts
keys("S")
check("Sessions lists the hosts", "db01" in left_rows() and "web01" in left_rows(), left_rows())
keys("/", "db")
check("/db: only the hosts that match", left_rows(3)[:2] == ["Sessions /db (1)", "db01"],
      left_rows(3))
keys("Enter", "Escape")
check("Esc clears the filter first", left_rows(1) == ["Sessions (3)"], left_rows(1))
keys("/", "telnet", "Enter")
check("  it matches where a host connects, too", "net/sw-core  telnet" in left_rows(3), left_rows(3))
keys("Escape")

# where you were, next time
keys("G", "q", wait=1)
check("on quitting, cnotes remembers where it was",
      any(f.startswith("place-") for f in os.listdir(os.path.join(state, "cnotes"))))
start()
check("  and starts there: Sessions, on that host", left_rows(1)[0].startswith("Sessions") and
      note_shown() == "web01", (left_rows(1), note_shown()))
keys("S", "k", "q", wait=0.6)
start()
check("  or a note, if that is where it was left", left_rows(1)[0].startswith("Notes") and
      note_shown() != "web01", (left_rows(1), note_shown()))

# no desktop: Enter on a web link copies it instead
tm("kill-server")
open(conf, "w").write("clipboard = %s/clipboard\n" % tmp)
env.pop("DISPLAY", None)
env.pop("WAYLAND_DISPLAY", None)
if sys.platform != "darwin":                # (macOS always has open)
    start()
    keys("o")
    keys("C", "Enter")
    keys("BTab", "G", "Enter")
    check("with no desktop, Enter on a web link copies it", wait_for(
        lambda: read(clip) == "https://bare.example/y") and "copied it instead" in status(),
        (read(clip), status()))
tm("kill-server")

reports = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not reports, [read(os.path.join(tmp, f))[:400] for f in reports])
shutil.rmtree(tmp, ignore_errors=True)
print("qol: all tests passed" if not fails else "qol: %d test(s) failed" % fails)
sys.exit(1 if fails else 0)
