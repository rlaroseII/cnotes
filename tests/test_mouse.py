#!/usr/bin/env python3
"""The mouse in the terminal UI, inside a private tmux that passes cnotes
real mouse reports: both the old (X10) encoding, as under TERM=screen-256color,
and the SGR one, as under TERM=xterm-256color. From the project root, after
`make`:  python3 tests/test_mouse.py   (needs tmux; skipped without it)"""
import glob, os, shutil, subprocess, sys, tempfile, time
os.environ["XDG_STATE_HOME"] = __import__("tempfile").mkdtemp(prefix="cnotes-state-")
# (cnotes remembers your place there: not in the real ~/.local/state)

if not shutil.which("tmux"):
    print("mouse: tmux not installed, skipped")
    sys.exit(0)

here = os.path.abspath(".")
tmp = tempfile.mkdtemp()
vault = os.path.join(tmp, "vault")
os.makedirs(vault)
open(os.path.join(vault, "Server.md"), "w").write(
    "---\nstatus: active\nowner: Ann\n---\n# Server\n\nThe address is 10.0.4.21 on vlan 20.\n"
    "Path: /etc/nginx/nginx.conf\nSecond line here\n日本語 text\n"
    + "".join("row %02d\n" % i for i in range(1, 41)) + "\nLinks: [[Other]]\n")
open(os.path.join(vault, "Other.md"), "w").write("# Other\n")
open(os.path.join(vault, "Third.md"), "w").write("# Third\n")
os.makedirs(os.path.join(vault, "hosts"))
open(os.path.join(vault, "hosts", "web01.md"), "w").write("---\nhost: web01\n---\n# web01\n")
clip = os.path.join(tmp, "clip.txt")
conf = os.path.join(tmp, "conf")
open(conf, "w").write("clipboard = cat > '%s'\n" % clip)

env = dict(os.environ, TMUX_TMPDIR=os.path.join(tmp, "tmux"), CNOTES_CONFIG=conf,
           TERM="xterm-256color", LANG="C.UTF-8")
editor = os.path.join(tmp, "editor")
open(editor, "w").write("#!/bin/sh\necho \"$1\" >> '%s'\n" % os.path.join(tmp, "edited"))
os.chmod(editor, 0o755)
env["EDITOR"] = editor
env.pop("VISUAL", None)
env.pop("CNOTES_EDITOR", None)
env["CNOTES_LOG"] = os.path.join(tmp, "cnotes.log")
env["ASAN_OPTIONS"] = "log_path=" + os.path.join(tmp, "asan")
env.pop("TMUX", None)
os.makedirs(env["TMUX_TMPDIR"])

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[:500]))
    fails += 0 if cond else 1

def restart():
    """A fresh tmux server (the old one may take a moment to go)."""
    tm("kill-server")
    for _ in range(20):
        if subprocess.run(["tmux", "has-session"], env=env, capture_output=True).returncode != 0:
            break
        time.sleep(0.1)
    time.sleep(0.2)

def tm(*args):
    return subprocess.run(["tmux"] + list(args), env=env, capture_output=True, text=True).stdout

def screen():
    return tm("capture-pane", "-p", "-t", "m")

def lines():
    return screen().split("\n")

def status():
    return [l for l in lines() if l.strip()][-1]

def find(text, start=0):
    """Column and row of `text` on the screen (columns as cells)."""
    for y, l in enumerate(lines()):
        i = l.find(text, start if y == 0 else 0)
        if i >= 0:
            pre = l[:i]
            return sum(2 if ord(ch) > 0x2e7f else 1 for ch in pre), y
    raise SystemExit("not on screen: %r\n%s" % (text, screen()))

def find_in_list(text):
    """Column and row of `text` in the left list (the first 36 columns)."""
    for y, l in enumerate(lines()):
        i = l[:36].find(text)
        if i >= 0 and y > 0:
            return i, y
    raise SystemExit("not in the list: %r\n%s" % (text, screen()))

def reversed_text(y):
    """The reverse-video text on row y."""
    out = tm("capture-pane", "-p", "-e", "-t", "m").split("\n")[y]
    got, on, i = "", False, 0
    while i < len(out):
        if out[i] == "\x1b":
            j = out.index("m", i)
            codes = out[i + 2:j].split(";")
            if "7" in codes:
                on = True
            if "0" in codes or "27" in codes or codes == [""]:
                on = False
            i = j + 1
            continue
        if on:
            got += out[i]
        i += 1
    return got

# (the pane split is at column 36: the list is cols / 3, at most 36 wide)

def key(k, wait=0.3):
    tm("send-keys", "-t", "m", k)
    time.sleep(wait)

def clipboard():
    return open(clip).read() if os.path.exists(clip) else None

for enc in ("x10", "sgr"):
    def mouse(button, x, y, release=False):
        if enc == "x10":
            b = 3 if release else button
            seq = b"\x1b[M" + bytes([32 + b, 33 + x, 33 + y])
        else:
            seq = b"\x1b[<%d;%d;%d%s" % (button, x + 1, y + 1, b"m" if release else b"M")
        tm("send-keys", "-t", "m", "-H", *["%02x" % c for c in seq])
        time.sleep(0.12)
    def drag(x1, y1, x2, y2):
        mouse(0, x1, y1)
        mouse(32, (x1 + x2) // 2, y1)
        mouse(32, x2, y2)
        mouse(0, x2, y2, release=True)
        time.sleep(0.3)
    def click(x, y):
        mouse(0, x, y)
        mouse(0, x, y, release=True)
        time.sleep(0.2)
    def double(x, y):
        for _ in range(2):
            mouse(0, x, y)
            mouse(0, x, y, release=True)
        time.sleep(0.4)

    if os.path.exists(clip):
        os.remove(clip)
    restart()
    tm("new-session", "-d", "-x", "110", "-y", "34", "-s", "m", "env",
       "TERM=" + ("screen-256color" if enc == "x10" else "xterm-256color"),
       os.path.join(here, "cnotes"), "--vault", vault)
    time.sleep(1.2)
    flags = tm("display", "-p", "-t", "m", "#{mouse_any_flag} #{mouse_button_flag} #{mouse_sgr_flag}").split()
    check(enc + ": cnotes asks for the mouse, drags included", "1" in flags[:2]
          and flags[2] == ("1" if enc == "sgr" else "0"), flags)

    x, y = find("Server")
    click(x, y)
    check(enc + ": a click selects a note", lines()[0][37:].strip() == "Server", lines()[0])

    x, y = find("10.0.4.21")
    drag(x, y, x + 8, y)
    check(enc + ": a drag selects exactly those characters", reversed_text(y) == "10.0.4.21",
          reversed_text(y))
    check(enc + ": and copies them on release", clipboard() == "10.0.4.21", clipboard())
    check(enc + ": saying what was copied", 'copied "10.0.4.21"' in status(), status())
    drag(x + 8, y, x, y)
    check(enc + ": backwards too", clipboard() == "10.0.4.21", clipboard())
    os.remove(clip)
    mouse(0, x, y)                             # some terminals send no moves at all
    mouse(0, x + 3, y, release=True)
    time.sleep(0.3)
    check(enc + ": a drag reported only as press and release", clipboard() == "10.0",
          (clipboard(), status()))
    os.remove(clip)
    key("C-c")
    check(enc + ": Ctrl-C copies the selection again, and cnotes stays",
          clipboard() == "10.0" and reversed_text(y) == "10.0", (clipboard(), status()))
    os.remove(clip)
    mouse(2, x, y)                             # right button
    mouse(2, x, y, release=True)
    time.sleep(0.3)
    check(enc + ": so does a right-click", clipboard() == "10.0", clipboard())
    key("j")
    check(enc + ": a key clears the selection", reversed_text(y) == "", reversed_text(y))

    x, y = find("nginx.conf")
    double(x + 2, y)
    check(enc + ": a double-click takes a word, a path whole", clipboard() == "/etc/nginx/nginx.conf",
          clipboard())

    x1, y1 = find("status")
    x2, y2 = find("Second")
    drag(x1, y1, x2 + 5, y2)
    check(enc + ": across lines, properties as name: value",
          clipboard() == "status: active\nowner: Ann\n\n# Server\n\nThe address is 10.0.4.21 on vlan 20.\n"
                         "Path: /etc/nginx/nginx.conf\nSecond", clipboard())
    check(enc + ": several lines: says how many", "copied 8 lines" in status(), status())

    x, y = find("本")
    drag(x, y, x + 2, y)
    check(enc + ": wide characters", clipboard() == "本語", clipboard())

    x, y = find("Second line")
    click(x, y)
    check(enc + ": a click in the text moves the bar there", "Second line here" in reversed_text(y)
          or reversed_text(y).strip() == "", reversed_text(y))
    key("v", 0.1)
    key("y")
    check(enc + ": so v and y work from where you clicked", clipboard() == "Second line here\n", clipboard())
    key("v", 0.1)
    key("C-c")
    check(enc + ": Ctrl-C copies a v selection too", clipboard() == "Second line here\n"
          and "copied line" in status(), status())

    x, y = find("row 01")
    top = lines()[1][37:].strip()
    mouse(65, x, y)
    mouse(65, x, y)
    time.sleep(0.3)
    now = lines()[1][37:].strip()
    check(enc + ": the wheel scrolls the text, 3 lines a notch", top.startswith("status") and now.startswith("Path"),
          (top, now))
    mouse(64, x, y)
    mouse(64, x, y)
    time.sleep(0.3)
    check(enc + ": and back", lines()[1][37:].strip().startswith("status"), lines()[1])

    key("#")                                   # line numbers: the gutter moves the text
    x, y = find("10.0.4.21")
    drag(x, y, x + 3, y)
    check(enc + ": with line numbers on", clipboard() == "10.0", clipboard())
    key("#")

    key("z", 0.4)                              # full screen
    x, y = find("vlan 20")
    drag(x, y, x + 6, y)
    check(enc + ": in full screen", clipboard() == "vlan 20", clipboard())
    key("Escape", 0.6)

    x, y = find("Third")
    open(editor, "w").write("#!/bin/sh\necho \"$1\" >> '%s'\nsleep 1\n" % os.path.join(tmp, "edited"))
    double(x, y)
    off = tm("display", "-p", "-t", "m", "#{mouse_any_flag}#{mouse_button_flag}#{mouse_standard_flag}")
    check(enc + ": the editor gets the terminal without mouse reports", off.strip() == "000", off)
    time.sleep(1.2)
    back = tm("display", "-p", "-t", "m", "#{mouse_any_flag}#{mouse_button_flag}").strip()
    check(enc + ": and cnotes takes the mouse back after", "1" in back, back)
    edited = open(os.path.join(tmp, "edited")).read() if os.path.exists(os.path.join(tmp, "edited")) else ""
    check(enc + ": a double-click on a note opens it", edited.strip().endswith("Third.md"), edited)
    if os.path.exists(os.path.join(tmp, "edited")):
        os.remove(os.path.join(tmp, "edited"))
    # right-click a note in the list: its menu
    key("Escape", 0.2)
    x, y = find_in_list("Third")
    mouse(2, x, y)
    mouse(2, x, y, release=True)
    time.sleep(0.4)
    s = screen()
    check(enc + ": right-click on a note opens its menu", "Read" in s and "Edit" in s and
          "Rename" in s and "Delete" in s and "Connect" not in s, s)
    check(enc + ": and selects that note", "Third" in lines()[0][36:], lines()[0])
    key("Escape", 0.3)
    check(enc + ": Esc closes it", "Rename" not in screen(), screen())
    mouse(2, x, y)
    mouse(2, x, y, release=True)
    time.sleep(0.4)
    mx, my = find("Rename")
    click(mx, my)
    time.sleep(0.4)
    check(enc + ": clicking Rename does it", "Rename 'Third'" in screen(), screen())
    key("Escape", 0.3)
    mouse(2, x, y)
    mouse(2, x, y, release=True)
    time.sleep(0.4)
    click(100, 30)
    time.sleep(0.3)
    check(enc + ": a click elsewhere closes it, doing nothing",
          "Rename" not in screen() and "Delete '" not in screen(), screen())
    hx, hy = find_in_list("web01")
    mouse(2, hx, hy)
    mouse(2, hx, hy, release=True)
    time.sleep(0.4)
    menu = [l for l in lines() if "Connect" in l or "Read" in l]
    check(enc + ": a host note's menu starts with Connect",
          len(menu) == 2 and "Connect" in menu[0], menu)
    key("Down", 0.2)
    key("Enter", 0.6)
    check(enc + ": keys work in it (Down, Enter: Read, into the note)",
          "Connect" not in screen() and "\u2190 back" in status(), status())
    key("Escape", 0.2)
    key("Escape", 0.2)
    key("Escape", 0.2)
    key("C-c", 0.6)
    gone = "m:" not in tm("list-sessions")
    check(enc + ": Ctrl-C with nothing selected quits, as before", gone, tm("list-sessions"))
    tm("kill-server")

# off: the terminal keeps the mouse
open(conf, "a").write("mouse = off\n")
restart()
tm("new-session", "-d", "-x", "110", "-y", "34", "-s", "m", "env", "TERM=xterm-256color",
   os.path.join(here, "cnotes"), "--vault", vault)
time.sleep(1)
flags = tm("display", "-p", "-t", "m", "#{mouse_any_flag} #{mouse_standard_flag}").split()
check("mouse = off leaves the mouse to the terminal", flags == ["0", "0"], flags)
tm("kill-server")
time.sleep(0.3)
log = open(env["CNOTES_LOG"]).read() if os.path.exists(env["CNOTES_LOG"]) else ""
check("CNOTES_LOG records the mouse, keys and programs run, not letters typed",
      "mouse: the terminal reports" in log and "mouse: x " in log and "key ^[" in log
      and "copy " in log and "editor on " in log and "key (a letter)" in log, log[-800:])
reports = glob.glob(os.path.join(tmp, "asan*"))
check("no sanitizer reports", not reports, [open(f).read()[:400] for f in reports])

print("mouse: all tests passed" if not fails else "mouse: %d test(s) failed" % fails)
sys.exit(1 if fails else 0)
