#!/usr/bin/env python3
"""cnotes sync (two vaults and a bare repository standing in for GitHub:
setup, both ways, a note changed on both, deleted on one and changed on the
other, offline), sync = on in the UI, the prompts' cursor (keys and a
click), and Ctrl-Z / fg giving the terminal back and taking it again.
From the project root, after `make` or `make debug`:
python3 tests/test_sync.py   (needs git and tmux)"""
import os, pty, select, shutil, struct, subprocess, sys, tempfile, time, fcntl, termios

if not shutil.which("git") or not shutil.which("tmux"):
    print("sync: git or tmux not installed, skipped")
    sys.exit(0)

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
remote, work, home = (os.path.join(tmp, d) for d in ("remote.git", "work", "home"))
os.makedirs(work)
os.makedirs(home)
env = dict(os.environ, HOME=tmp, XDG_STATE_HOME=os.path.join(tmp, "state"), LANG="C.UTF-8",
           LC_ALL="C.UTF-8", TERM="xterm-256color", GIT_CONFIG_NOSYSTEM="1",
           ASAN_OPTIONS="log_path=%s/asan" % tmp, UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
env.pop("TMUX", None)
env.pop("CNOTES_CONFIG", None)
subprocess.run(["git", "init", "-q", "--bare", remote], check=True)

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[:400]))
    fails += 0 if cond else 1

def cn(vault, *args):
    p = subprocess.run([cnotes, "--vault", vault] + list(args), env=env, capture_output=True, text=True)
    return p.returncode, p.stdout + p.stderr

def write(vault, rel, text):
    path = os.path.join(vault, rel)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, "w").write(text)

def read(vault, rel):
    try:
        return open(os.path.join(vault, rel)).read()
    except OSError:
        return None

# --- the command line --------------------------------------------------------------------------

rc, out = cn(work, "sync")
check("not set up: says how", rc == 1 and "cnotes sync setup URL" in out, out)
write(work, "Plan.md", "# Plan\n\nwork\n")
write(work, "Shared.md", "# Shared\n\nfirst\n")
rc, out = cn(work, "sync", "setup", remote)
check("setup sends the vault", rc == 0 and "set up:" in out and "sent 3 files" in out, out)
check("a .gitignore for editor leftovers", ".obsidian/workspace.json" in (read(work, ".gitignore") or ""))
write(home, "Home.md", "# Home\n\nhome\n")
rc, out = cn(home, "sync", "setup", remote)
check("setup on a second computer merges both", rc == 0 and read(home, "Plan.md") == "# Plan\n\nwork\n", out)
rc, out = cn(work, "sync")
check("and the first one gets the second's", rc == 0 and read(work, "Home.md") is not None and
      "received 1" in out, out)
rc, out = cn(work, "sync")
check("nothing to do: up to date", out.strip() == "sync: up to date", out)

write(work, "Shared.md", "# Shared\n\nat work\n")
write(home, "Shared.md", "# Shared\n\nat home\n")
cn(work, "sync")
rc, out = cn(home, "sync")
copies = [f for f in os.listdir(home) if f.startswith("Shared (conflict ")]
check("changed on both: this computer's kept", read(home, "Shared.md") == "# Shared\n\nat home\n")
check("  the other's beside it", len(copies) == 1 and read(home, copies[0]) == "# Shared\n\nat work\n", copies)
check("  and it says so", "changed on both computers" in out and "Shared (conflict " in out, out)
st = subprocess.run(["git", "-C", home, "status", "--porcelain"], capture_output=True, text=True).stdout
check("  nothing left half-merged", st == "", st)
cn(work, "sync")
check("  the copy reaches the first computer too", copies and read(work, copies[0]) is not None)

def cn_as(name, vault, *args):
    p = subprocess.run([cnotes, "--vault", vault] + list(args), capture_output=True, text=True,
                       env=dict(env, CNOTES_SYNC_HOST=name))
    return p.returncode, p.stdout + p.stderr
write(work, "Named.md", "# Named\n")
cn(work, "sync")
cn(home, "sync")
write(work, "Named.md", "# Named\n\nat the desk\n")
write(home, "Named.md", "# Named\n\nat home\n")
cn_as("desk", work, "sync")
cn(home, "sync")
check("CNOTES_SYNC_HOST names the computer in the copy",
      os.path.exists(os.path.join(home, "Named (conflict desk " + time.strftime("%Y-%m-%d") +
                                  ").md")), os.listdir(home))
log = subprocess.run(["git", "-C", work, "log", "-1", "--format=%s"], capture_output=True,
                     text=True).stdout
check("  and in its commits", log.startswith("cnotes: desk "), log)
write(work, "Named.md", "# Named\n\nagain\n")
cn_as("a b; rm", work, "sync")
log = subprocess.run(["git", "-C", work, "log", "-1", "--format=%s"], capture_output=True,
                     text=True).stdout
check("  a name with other characters: the host name instead",
      log.startswith("cnotes: ") and "a b" not in log and "rm" not in log.split()[1], log)
cn(home, "sync")
cn(work, "sync")

os.remove(os.path.join(work, "Plan.md"))
write(home, "Plan.md", "# Plan\n\nchanged at home\n")
cn(work, "sync")
cn(home, "sync")
cn(work, "sync")
check("deleted on one, changed on the other: kept", read(work, "Plan.md") == "# Plan\n\nchanged at home\n")

rc, out = cn(work, "sync", "status")
check("status: the remote and what waits", rc == 0 and remote in out and "0 changed files here" in out, out)
subprocess.run(["git", "-C", work, "remote", "set-url", "origin", os.path.join(tmp, "nowhere.git")])
write(work, "Offline.md", "# Offline\n")
rc, out = cn(work, "sync")
check("offline: kept here, said plainly", rc == 1 and "could not reach the remote" in out and
      "go with the next sync" in out, out)
subprocess.run(["git", "-C", work, "remote", "set-url", "origin", remote])
rc, out = cn(work, "sync")
check("  and sent with the next one", rc == 0 and "sent" in out, out)
rc, out = cn(work, "sync", "create", "bad name!")
check("create refuses a name like an option", rc == 1 and "repository name" in out, out)

# --- a terminal: the UI on a pty ---------------------------------------------------------------

class Tty:
    def __init__(self, vault, extra_env=None):
        e = dict(env, **(extra_env or {}))
        self.pid, self.fd = pty.fork()
        if self.pid == 0:
            os.execve(cnotes, [cnotes, "--vault", vault], e)
        fcntl.ioctl(self.fd, termios.TIOCSWINSZ, struct.pack("HHHH", 30, 120, 0, 0))
        self.out = b""
        self.drain(1.5)

    def drain(self, t=0.4):
        end = time.time() + t
        while time.time() < end:
            r, _, _ = select.select([self.fd], [], [], 0.05)
            if r:
                try:
                    self.out += os.read(self.fd, 65536)
                except OSError:
                    return

    def send(self, b, t=0.35):
        os.write(self.fd, b if isinstance(b, bytes) else b.encode())
        self.drain(t)

    def quit(self):
        try:
            os.kill(self.pid, 9)
            os.waitpid(self.pid, 0)
        except OSError:
            pass

ui = os.path.join(tmp, "ui")
os.makedirs(ui)
write(ui, "Existing.md", "# Existing\n")
t = Tty(ui, {"CNOTES_EDITOR": "touch"})
t.send("n")
t.send("helo wrld")
t.send(b"\x1bOD\x1bOD\x1bOD")           # Left x3 (xterm's keypad form): before "rld"
t.send("o")
t.send(b"\x1bOH")                        # Home
t.send(b"\x1bOC\x1bOC\x1bOC")           # Right x3
t.send("l")
t.send(b"\r", 1.0)
check("prompt: Left/Right/Home edit in the middle", read(ui, "hello world.md") is not None, os.listdir(ui))
t.send("n")
t.send("one two three")
t.send(b"\x17")                          # Ctrl-W: a word back
t.send(b"\x01\x0b")                      # Ctrl-A, Ctrl-K
t.send("fresh")
t.send(b"\r", 1.0)
check("prompt: Ctrl-W, Ctrl-A, Ctrl-K", read(ui, "fresh.md") is not None, os.listdir(ui))
t.send("n")
t.send("abcdef")
text = t.out.decode("utf-8", "replace")
t.quit()

# a click: where the field is depends on the box, so find "abcdef" on a tmux screen
tdir = os.path.join(tmp, "tmux")
os.makedirs(tdir)
tenv = dict(env, TMUX_TMPDIR=tdir, CNOTES_EDITOR="true")
def tm(*a):
    return subprocess.run(["tmux"] + list(a), env=tenv, capture_output=True, text=True).stdout
tm("new-session", "-d", "-s", "q", "-x", "120", "-y", "30", "%s --vault %s" % (cnotes, ui))
time.sleep(1.5)
tm("send-keys", "-t", "q", "n")
time.sleep(0.3)
tm("send-keys", "-t", "q", "-l", "abcdef")
time.sleep(0.4)
rows = tm("capture-pane", "-p", "-t", "q").split("\n")
row = next((i for i, l in enumerate(rows) if "abcdef" in l), -1)
col = rows[row].index("abcdef") if row >= 0 else -1
tm("kill-server")
t = Tty(ui, {"CNOTES_EDITOR": "touch"})
t.send("n")
t.send("abcdef")
x, y = col + 3, row + 1                  # (1-based: on the "c")
t.send("\x1b[<0;%d;%dM\x1b[<0;%d;%dm" % (x, y, x, y))
t.send("Z")
t.send(b"\r", 1.0)
check("prompt: a click puts the cursor there", read(ui, "abZcdef.md") is not None, (row, col, os.listdir(ui)))
t.quit()

# Ctrl-Z, then fg: through tmux, which keeps the shell's job control
tm("new-session", "-d", "-s", "z", "-x", "120", "-y", "30", "bash --norc -i")
time.sleep(0.5)
tm("send-keys", "-t", "z", "%s --vault %s" % (cnotes, ui), "Enter")
time.sleep(1.5)
tty = tm("display", "-p", "-t", "z", "#{pane_tty}").strip()
def stty():
    return subprocess.run("stty -a < %s" % tty, shell=True, capture_output=True, text=True).stdout
def flag(f):
    return tm("display", "-p", "-t", "z", "#{%s}" % f).strip()
before = (flag("mouse_button_flag"), flag("alternate_on"))
tm("send-keys", "-t", "z", "C-z")
time.sleep(1)
s = stty()
check("Ctrl-Z: the shell gets Ctrl-C and Ctrl-Z back", "intr = ^C" in s and "susp = ^Z" in s, s[:200])
check("  no mouse reports, the normal screen", flag("mouse_button_flag") == "0" and flag("alternate_on") == "0")
check("  the job is stopped", "Stopped" in tm("capture-pane", "-p", "-t", "z"))
tm("send-keys", "-t", "z", "fg", "Enter")
time.sleep(1.5)
s = stty()
check("fg: Ctrl-C is a key again (copy), not a signal", "intr = <undef>" in s, s[:200])
check("  mouse drags and the full screen as before",
      (flag("mouse_button_flag"), flag("alternate_on")) == before == ("1", "1"), before)
check("  drawn again", "Notes (" in tm("capture-pane", "-p", "-t", "z"))
tm("send-keys", "-t", "z", "q")
time.sleep(0.5)
tm("kill-server")

# --- sync = on ----------------------------------------------------------------------------------

conf = os.path.join(tmp, "conf")
open(conf, "w").write("sync = on\n")
write(home, "From home.md", "# From home\n")
cn(home, "sync")
edscript = os.path.join(tmp, "ed.sh")
open(edscript, "w").write("#!/bin/sh\necho 'edited in the UI' >> \"$1\"\n")
os.chmod(edscript, 0o755)
t = Tty(work, {"CNOTES_CONFIG": conf, "CNOTES_EDITOR": edscript})
t.drain(2)
check("sync = on: what changed elsewhere arrives at start", read(work, "From home.md") is not None)
check("  and it says so", b"received 1" in t.out)
t.send("o")
t.send("From home")
t.send(b"\r", 0.5)
t.send(b"\r", 2.5)                       # Enter: edit it
rc, out = cn(home, "sync")
check("  an edit goes out by itself", "edited in the UI" in (read(home, "From home.md") or ""), out)
t.quit()

for f in os.listdir(tmp):
    if f.startswith(("asan", "ubsan")):
        check("no sanitizer reports", False, open(os.path.join(tmp, f)).read()[:300])
shutil.rmtree(tmp, ignore_errors=True)
print("sync: %s" % ("all tests passed" if not fails else "%d failed" % fails))
sys.exit(1 if fails else 0)
