#!/usr/bin/env python3
"""cnotes playground: the tutorial's vault with every lab ready (the lab,
the shop's database, a practice pass store) and no lessons, opened on its
Playground note; --reset puts back what lessons make, and keeps the
person's own notes, the Playground note and the lessons' progress; p in
the tutorial's Ctrl-T menu goes there. Also :spell in the UI, and the
status line saying so when the cnotes program on disk is replaced while
it runs. From the project root, after `make debug`:
python3 tests/test_playground.py (needs tmux)"""
import os, shutil, subprocess, sys, tempfile, time

if not shutil.which("tmux"):
    print("playground: tmux not installed, skipped")
    sys.exit(0)
cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
home = os.path.join(tmp, "home")
os.makedirs(home)
state = os.path.join(tmp, "state")
env = dict(os.environ, TMUX_TMPDIR=os.path.join(tmp, "tmux"), HOME=home, LANG="C.UTF-8",
           LC_ALL="C.UTF-8", TERM="xterm-256color", EDITOR="true", XDG_STATE_HOME=state,
           CNOTES_SYSCONFDIR=os.path.join(tmp, "etc"),
           ASAN_OPTIONS="log_path=%s/asan" % tmp, UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
for k in ("CNOTES_CONFIG", "CNOTES_VAULT", "XDG_CONFIG_HOME", "TMUX", "TMUX_PANE", "VISUAL",
          "WAYLAND_DISPLAY", "DISPLAY", "CNOTES_TUTORIAL", "GNUPGHOME", "PASSWORD_STORE_DIR"):
    env.pop(k, None)
os.makedirs(env["TMUX_TMPDIR"])
vault = os.path.join(state, "cnotes", "tutorial-vault")
progress = os.path.join(state, "cnotes", "tutorial")

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[-700:]))
    fails += 0 if cond else 1
def tm(*a):
    return subprocess.run(["tmux"] + list(a), env=env, capture_output=True, text=True).stdout
def screen():
    return tm("capture-pane", "-p", "-J", "-t", "s:0.0")
def wait_for(cond, secs=10):
    end = time.time() + secs
    while time.time() < end:
        if cond():
            return True
        time.sleep(0.2)
    return cond()
def keys(*k):
    for x in k:
        tm("send-keys", "-t", "s:0.0", "--", x)
        time.sleep(0.4)
def type_in(text):
    tm("send-keys", "-t", "s:0.0", "-l", "--", text)
    time.sleep(0.3)
def start(*args, prog=None):
    tm("kill-server")
    time.sleep(0.3)
    tm("new-session", "-d", "-s", "s", "-x", "120", "-y", "34", "-c", home, prog or cnotes,
       *args)
def exists(rel):
    return os.path.exists(os.path.join(vault, rel))

start("playground")
check("opens on the Playground note", wait_for(lambda: "# Playground" in screen(), 20), screen())
check("  no lesson box", "Lesson " not in screen(), screen())
check("  the lab ready", exists("hosts/lab/r1.md") and exists("hosts/practice.md"))
if shutil.which("sqlite3"):
    check("  the shop's database made", exists("files/shop.db") and exists("hosts/shop-db.md"))
if shutil.which("pass") and shutil.which("gpg"):
    check("  the practice pass store", exists("hosts/locked.md") and
          os.path.exists(os.path.join(state, "cnotes", "tutorial-pass", "store", "practice",
                                      "locked.gpg")))
    keys(":")
    type_in("secret --check locked")
    keys("Enter")
    check("  :secret --check works there", wait_for(lambda: "has its password" in screen()),
          screen())
    keys("q")
check("  the starter word list for :spell", exists(".spelling"))
if shutil.which("hunspell") or shutil.which("aspell"):
    keys(":")
    type_in("spell")
    keys("Enter")
    check(":spell on the note on screen: in a box", wait_for(
        lambda: "does not know" in screen() or "no words" in screen()), screen())
    keys("q")

# yours stays, what lessons make goes
open(os.path.join(vault, "Mine.md"), "w").write("my own\n")
with open(os.path.join(vault, "Playground.md"), "a") as f:
    f.write("- an idea of mine\n")
os.makedirs(os.path.join(vault, "changes"), exist_ok=True)
open(os.path.join(vault, "changes", "CHG9.md"), "w").write("x\n")
os.makedirs(os.path.dirname(progress), exist_ok=True)
open(progress, "w").write("lesson 12 step 2 done fff set 2\n")
tm("kill-server")
start("playground", "--reset")
wait_for(lambda: "# Playground" in screen(), 20)
check("--reset: what lessons make is gone", not exists("changes"))
check("  your notes stay", exists("Mine.md"))
check("  the Playground note and your ideas in it stay",
      "an idea of mine" in open(os.path.join(vault, "Playground.md")).read())
check("  the lessons' progress stays", "lesson 12 step 2 done fff" in open(progress).read(),
      open(progress).read())
check("  and the lab made again", exists("hosts/lab/r1.md"))

start("tutorial")
check("the tutorial's Ctrl-T menu offers it", wait_for(lambda: "Lesson 13/" in screen(), 15) and
      (keys("C-t") or True) and wait_for(lambda: "p playground" in screen()), screen())
keys("p")
check("  p: the playground, no box", wait_for(lambda: "# Playground" in screen()) and
      "Lesson " not in screen(), screen())

# the program replaced while it runs
copy = os.path.join(tmp, "cnotes-copy")
shutil.copy(cnotes, copy)
other = os.path.join(tmp, "v")
os.makedirs(other)
start("-V", other, prog=copy)
time.sleep(7)
shutil.copy(cnotes, copy + ".new")
os.utime(copy + ".new", (time.time() + 5, time.time() + 5))
os.replace(copy + ".new", copy)
check("a new cnotes installed while it runs: the status line says so",
      wait_for(lambda: "a new cnotes was installed" in screen(), 15), screen())
tm("kill-server")

san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:2000] for f in san])
shutil.rmtree(tmp, ignore_errors=True)
print("playground: %s" % ("all passed" if not fails else "%d FAILED" % fails))
sys.exit(1 if fails else 0)
