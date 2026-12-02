#!/usr/bin/env python3
"""First-time setup: shown on the first start (only at a terminal, with no
settings file), not now / never, every screen with Enter on its default,
Esc keeping the rest, a rerun keeping the user's own settings, the
software check with the install offer (a stand-in dnf and sudo that write
down what they were asked), the policy that leaves installing to the
administrators, and cnotes setup --check. A private tmux and home folder.
From the project root, after `make debug`: python3 tests/test_setup.py
(needs tmux)"""
import os, shutil, subprocess, sys, tempfile, time

if not shutil.which("tmux"):
    print("setup: tmux not installed, skipped")
    sys.exit(0)

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
home = os.path.join(tmp, "home")
os.makedirs(home)
stub = os.path.join(tmp, "bin")             # the only programs cnotes can find
os.makedirs(stub)
asked = os.path.join(tmp, "asked")
for name, body in (("dnf", 'echo "dnf $*" >> %s; echo installing' % asked),
                   ("sudo", 'echo "sudo" >> %s; exec "$@"' % asked)):
    open(os.path.join(stub, name), "w").write("#!/bin/sh\n%s\n" % body)
    os.chmod(os.path.join(stub, name), 0o755)
etc = os.path.join(tmp, "etc")              # (test builds: a policy from here)
os.makedirs(etc)

env = dict(os.environ, TMUX_TMPDIR=os.path.join(tmp, "tmux"), HOME=home, LANG="C.UTF-8",
           LC_ALL="C.UTF-8", TERM="xterm-256color", EDITOR="no-such-editor",
           CNOTES_SYSCONFDIR=etc, XDG_STATE_HOME=os.path.join(tmp, "state"),
           ASAN_OPTIONS="log_path=%s/asan" % tmp, UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
for k in ("CNOTES_CONFIG", "CNOTES_VAULT", "XDG_CONFIG_HOME", "TMUX", "VISUAL", "WAYLAND_DISPLAY"):
    env.pop(k, None)
os.makedirs(env["TMUX_TMPDIR"])
config = os.path.join(home, ".config", "cnotes", "config")

sudo = "" if os.geteuid() == 0 else "sudo "  # (as root: no sudo, rightly)

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[:500]))
    fails += 0 if cond else 1

def tm(*a):
    return subprocess.run(["tmux"] + list(a), env=env, capture_output=True, text=True).stdout

def keys(*k, wait=0.5):
    for x in k:
        before = screen()
        tm("send-keys", "-t", "s", "--", x)
        time.sleep(wait)
        end = time.time() + 3               # (a slow machine: until it answers)
        while screen() == before and time.time() < end:
            time.sleep(0.1)

def screen():
    return tm("capture-pane", "-p", "-t", "s")

def wait_for(cond, secs=6):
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

def start(*args, path=None):
    tm("kill-server")
    time.sleep(0.2)
    e = ["env", "PATH=" + path] if path else []
    tm("new-session", "-d", "-s", "s", "-x", "110", "-y", "34", "-c", home, *e, cnotes, *args)
    wait_for(lambda: screen().strip(), 6)
    last, end = None, time.time() + 6       # (until it has finished drawing)
    while time.time() < end:
        time.sleep(0.25)
        now = screen()
        if now == last:
            break
        last = now

# the first start
start()
check("the first start: setup welcomes you", "Welcome to cnotes" in screen(), screen()[:300])
keys("Down", "Enter")                       # Not now
check("not now: the notes, as before", wait_for(lambda: "Notes (" in screen()), screen()[:200])
check("  and no settings file", not os.path.exists(config))
start()
check("  so it asks again next time", "Welcome to cnotes" in screen())
keys("Down", "Down", "Enter")               # Never ask again
check("never: the notes", wait_for(lambda: "Notes (" in screen()), screen()[:200])
start()
check("  and it does not ask again", wait_for(lambda: "Notes (" in screen()) and
      "Welcome" not in screen(), screen()[:200])
shutil.rmtree(env["XDG_STATE_HOME"])
start("--vault", home)
check("a vault named on the command line: no setup", wait_for(lambda: "Notes (" in screen()),
      screen()[:200])
r = subprocess.run([cnotes, "setup"], env=env, capture_output=True, text=True, stdin=subprocess.DEVNULL)
check("cnotes setup needs a terminal, and says so", r.returncode == 2 and "terminal" in r.stderr,
      r.stderr)

# all the way through, Enter on each default, with nothing installed
start(path=stub)
keys("Enter")                               # Set up cnotes
check("your notes: ~/Notes, chosen already", "> ~/Notes" in screen(), screen()[:400])
keys("Enter")
check("your editor: none found, and it says what to install",
      "no editor found" in screen(), screen()[:400])
keys("Enter")
check("how it looks: the cursor on Next, so Enter keeps them",
      "> Next" in screen() and "Mouse: on" in screen(), screen()[:500])
keys("Up", "Up", "Up", "Enter")             # Mouse: off
check("  Enter on a setting changes it", "Mouse: off" in screen())
keys("Down", "Down", "Down", "Enter")       # Next
keys("Enter")                               # daily notes: Next
check("what you will use: sessions, copying and opening ticked",
      "[x] Copying" in screen() and "[x] Opening" in screen() and "[ ] Serial" in screen(),
      screen()[:900])
for _ in range(7):                          # up to Serial consoles, the second row
    keys("Up", wait=0.15)
keys("Enter")
check("  Enter ticks one", "[x] Serial" in screen(), screen()[:900])
keys("Down", "Down", "Down", "Down", "Down", "Down", "Down", "Enter")   # Next
check("software: what is missing, and the command for it",
      sudo + "dnf install -y picocom xclip xdg-utils" in screen() and
      "Serial consoles: needs picocom" in screen() and "Install them now" in screen(),
      screen()[:1200])
check("  the cursor on Carry on, so Enter-through installs nothing",
      "> Carry on without them" in screen(), screen()[-700:])
keys("Down", "Enter", wait=1)               # Install them now
check("  installing: the command runs where you can see it (and sudo can ask)",
      wait_for(lambda: "Press Enter to go back to setup" in screen()) and "installing" in screen(),
      screen()[-600:])
check("  %sdnf install -y and the packages" % sudo,
      read(asked) == ("sudo\n" if sudo else "") + "dnf install -y picocom xclip xdg-utils\n",
      read(asked))
keys("Enter")
check("  then it looks again", "software" in screen() and "Install them now" in screen(),
      screen()[:300])
keys("Enter")                               # Carry on without them
check("done: where things are, and the tutorial offered",
      "~/Notes" in screen() and "Start the tutorial" in screen(), screen()[:900])
keys("Down", "Enter", wait=1.2)             # Open my notes
check("then the notes, in the new vault", wait_for(lambda: "Notes (0)" in screen()), screen()[:300])
cfg = read(config)
check("the settings file says what it is, and holds the answers",
      cfg.startswith("# cnotes settings") and "\nvault = %s/Notes\n" % home in cfg and
      "\nmouse = off\n" in cfg and "\ndaily_folder = daily\n" in cfg, cfg)
check("  and the vault's folder was made", os.path.isdir(os.path.join(home, "Notes")))

# again, by hand: the settings as they are, and Esc keeps the rest
open(config, "a").write("# mine\nssh_folder = servers\neditor = vi\n")
start("setup", path=stub)
check("cnotes setup: straight to the questions", "your notes" in screen() and
      "Welcome" not in screen(), screen()[:300])
check("  your vault now, chosen", "your vault now" in screen(), screen()[:400])
keys("Escape")
check("Esc: straight to the software check", "software" in screen(), screen()[:300])
keys("Down", "Enter", "Down", "Enter", wait=0.8)
cfg = read(config)
check("  and your own settings and lines are kept", "# mine\n" in cfg and
      "ssh_folder = servers" in cfg and "editor = vi\n" in cfg and "mouse = off" in cfg, cfg)

# the policy leaves installing to the administrators
open(os.path.join(etc, "policy"), "w").write("install_offers = off\n")
os.chmod(etc, 0o755)
os.chmod(os.path.join(etc, "policy"), 0o644)
start("setup", path=stub)
keys("Escape")
check("install_offers = off: the command to give them, no offer",
      "leaves installing to your administrators" in screen() and "Install them now" not in screen(), screen()[:900])
tm("kill-server")
os.remove(os.path.join(etc, "policy"))

# cnotes setup --check, for scripts and after IT has installed things
r = subprocess.run([cnotes, "setup", "--check"], env=dict(env, PATH=stub),
                   capture_output=True, text=True, stdin=subprocess.DEVNULL)
check("setup --check: each feature, and what it needs", r.returncode == 1 and
      "needs tmux, ssh" in r.stdout and sudo + "dnf install -y tmux openssh-clients" in r.stdout,
      r.stdout)
r = subprocess.run([cnotes, "setup", "--check"], env=env, capture_output=True, text=True,
                   stdin=subprocess.DEVNULL)
check("  works with any PATH", "What cnotes" in r.stdout, r.stdout + r.stderr)

reports = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not reports, [read(os.path.join(tmp, f))[:400] for f in reports])
shutil.rmtree(tmp, ignore_errors=True)
print("setup: all tests passed" if not fails else "setup: %d test(s) failed" % fails)
sys.exit(1 if fails else 0)
