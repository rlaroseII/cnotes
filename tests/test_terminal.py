#!/usr/bin/env python3
"""cnotes and the terminal: handing it over (to the editor, to a session)
and getting it back, even when the window is resized meanwhile; taking it
back when something else puts it in line mode; and leaving it clean (no
mouse modes, the shell's screen back) when cnotes is killed or crashes.
A private tmux plays the terminal, so its mouse modes and the terminal's
line mode can be read at each step. From the project root, after
`make debug`: python3 tests/test_terminal.py   (needs tmux and stty)"""
import os, shutil, subprocess, sys, tempfile, time
os.environ["XDG_STATE_HOME"] = __import__("tempfile").mkdtemp(prefix="cnotes-state-")
# (cnotes remembers your place there: not in the real ~/.local/state)

if not shutil.which("tmux") or not shutil.which("stty"):
    print("terminal: tmux or stty not installed, skipped")
    sys.exit(0)

here = os.path.abspath(".")
cnotes = os.path.join(here, "cnotes")
tmp = tempfile.mkdtemp()
vault = os.path.join(tmp, "vault")
os.makedirs(os.path.join(vault, "hosts"))
open(os.path.join(vault, "hosts", "web01.md"), "w").write("---\nhost: web01\n---\n# web01\n")
open(os.path.join(vault, "Welcome.md"), "w").write("# Welcome\nhello\n")
bindir = os.path.join(tmp, "bin")
os.makedirs(bindir)
editor = os.path.join(bindir, "slow-editor")   # an editor that takes the terminal for 4 s
open(editor, "w").write("#!/bin/sh\nstty -echo -icanon\nsleep 4\nstty sane\n")
ssh = os.path.join(bindir, "ssh")              # a session that lasts until it is told to end
open(ssh, "w").write('#!/bin/sh\n[ "$1" = -G ] && exit 0\necho connected\nexec sh -c "read x"\n')
for f in (editor, ssh):
    os.chmod(f, 0o755)
conf = os.path.join(tmp, "conf")
open(conf, "w").write("ssh_command = %s\n" % ssh)

outer = os.path.join(tmp, "outer")
inner = os.path.join(tmp, "inner")
os.makedirs(outer)
os.makedirs(inner)
env = dict(os.environ, TMUX_TMPDIR=outer)
env.pop("TMUX", None)
shell_env = ("env -u TMUX -u CNOTES_VAULT TERM=xterm-256color TMUX_TMPDIR=%s CNOTES_CONFIG=%s "
             "CNOTES_EDITOR=%s ASAN_OPTIONS=log_path=%s/asan UBSAN_OPTIONS=log_path=%s/ubsan "
             "bash --norc" % (inner, conf, editor, tmp, tmp))

STTY_F = "-f" if sys.platform == "darwin" else "-F"     # (the BSD stty's flag)

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[:500]))
    fails += 0 if cond else 1

def tm(*args):
    return subprocess.run(["tmux"] + list(args), env=env, capture_output=True, text=True).stdout

def screen():
    return tm("capture-pane", "-p", "-t", "term")

def keys(*k, wait=0.4):
    for x in k:
        tm("send-keys", "-t", "term", "--", x)
        time.sleep(wait)

def click(x, y):
    seq = b"\x1b[<0;%d;%dM\x1b[<0;%d;%dm" % (x + 1, y + 1, x + 1, y + 1)
    tm("send-keys", "-t", "term", "-H", *["%02x" % c for c in seq])
    time.sleep(0.5)

def mouse():
    return tm("display", "-p", "-t", "term",
              "#{mouse_any_flag}#{mouse_button_flag}#{mouse_sgr_flag}").strip()

def line_mode():
    tty = tm("display", "-p", "-t", "term", "#{pane_tty}").strip()
    st = subprocess.run(["stty", STTY_F, tty, "-a"], capture_output=True, text=True).stdout
    return " icanon" in st and " echo " in st

def command():
    return tm("display", "-p", "-t", "term", "#{pane_current_command}").strip()

def wait_for(cond, secs=8):
    end = time.time() + secs
    while time.time() < end:
        if cond():
            return True
        time.sleep(0.2)
    return cond()

def resize(x, y):
    tm("resize-window", "-t", "term", "-x", str(x), "-y", str(y))
    time.sleep(0.5)

def start():
    tm("kill-server")
    subprocess.run(["tmux", "kill-server"], env=dict(env, TMUX_TMPDIR=inner), capture_output=True)
    time.sleep(0.3)
    tm("new-session", "-d", "-s", "term", "-x", "120", "-y", "30", shell_env)
    time.sleep(0.5)
    keys("PS1='$ '", "Enter")
    # (sh writes down its process id, then becomes cnotes: the id to signal)
    keys("sh -c 'echo $$ > %s/pid; exec \"$0\" --vault \"$1\"' %s %s; echo EXIT=$?"
         % (tmp, cnotes, vault), "Enter", wait=1.5)

# 1. the editor has the terminal, and the window is resized meanwhile
start()
keys("j", wait=0.3)                         # (Welcome)
keys("e", wait=1.0)
check("e: the editor has the terminal", line_mode() is False and mouse() == "000", mouse())
resize(100, 26)
resize(120, 30)
check("a resize does not end cnotes' wait for the editor",
      "Notes" not in screen() and mouse() == "000", (mouse(), screen()[:200]))
check("cnotes is back after the editor", wait_for(lambda: "Notes" in screen(), 8), screen()[:200])
check("  in its own mode, not line mode", not line_mode())
check("  with the mouse", mouse() == "111", mouse())
click(3, 1)                                 # (web01's row)
check("  and a click works (not echoed)", wait_for(lambda: "web01" in screen().split("\n")[0], 4) and
      "^[[" not in screen(), screen()[:300])

# 2. something else puts the terminal in line mode: cnotes takes it back
tty = tm("display", "-p", "-t", "term", "#{pane_tty}").strip()
subprocess.run(["stty", STTY_F, tty, "sane"])
check("line mode set from outside", line_mode())
check("cnotes takes the terminal back within 2 s", wait_for(lambda: not line_mode(), 2.5))
click(3, 2)                                 # (Welcome's row)
check("  and clicks work again", wait_for(lambda: "Welcome" in screen().split("\n")[0], 4) and
      "^[[" not in screen(), screen()[:300])

# 3. C outside tmux: cnotes moves into a tmux session ("cnotes"), resizes and
#    all; when the connection has ended, q at home gives back a clean shell
def ti(*args):
    return subprocess.run(["tmux"] + list(args), env=dict(env, TMUX_TMPDIR=inner),
                          capture_output=True, text=True).stdout
keys("k", "C", wait=2.5)
in_tmux = lambda: command() in ("tmux", "sh", "dash", "bash") and command() != "cnotes"
check("C: the connection is open, in tmux", wait_for(lambda: "connected" in screen(), 6) and
      in_tmux(), (command(), screen()[-300:]))
resize(100, 26)
resize(120, 30)
check("resizes change nothing", "connected" in screen() and in_tmux(), screen()[-300:])
for p in ti("list-panes", "-a", "-F", "#{pane_id} #{pane_current_command}").split("\n"):
    if p and not p.endswith("cnotes"):      # end the connection
        ti("send-keys", "-t", p.split()[0], "Enter")
time.sleep(1.5)
home = ti("list-panes", "-t", "=cnotes:0", "-F", "#{pane_id}").split()
if home:
    ti("send-keys", "-t", home[0], "q")
check("q at home (the connection ended): the shell is back", wait_for(lambda: command() == "bash", 6),
      (command(), screen()[-300:]))
check("  with no mouse modes", mouse() == "000", mouse())
check("  and no tmux session left", "cnotes" not in ti("list-sessions", "-F", "#{session_name}"))

# 4. killed, or crashing: the terminal is given back clean
for sig in ("TERM", "HUP", "INT", "SEGV"):
    start()
    subprocess.run(["kill", "-" + sig, open(os.path.join(tmp, "pid")).read().strip()])
    check("SIG%s: the shell is back" % sig, wait_for(lambda: command() == "bash", 4), command())
    check("  with no mouse modes", mouse() == "000", mouse())
    check("  and its own screen", "Notes (" not in screen(), screen()[:200])
    for f in os.listdir(tmp):               # (the crash's own report is expected)
        if f.startswith(("asan", "ubsan")) and sig == "SEGV":
            os.remove(os.path.join(tmp, f))
tm("kill-server")
subprocess.run(["tmux", "kill-server"], env=dict(env, TMUX_TMPDIR=inner), capture_output=True)

reports = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not reports,
      [open(os.path.join(tmp, f)).read()[:400] for f in reports])
shutil.rmtree(tmp, ignore_errors=True)
print("terminal: all tests passed" if not fails else "terminal: %d test(s) failed" % fails)
sys.exit(1 if fails else 0)
