#!/usr/bin/env python3
"""Saved SSH sessions from inside cnotes: S lists them, Enter or C connects
(a new tmux window when cnotes runs in tmux; otherwise the session takes the
terminal and cnotes comes back), n saves a new one, and a host note's
settings are checked before ssh sees them. Uses a private tmux and a
stand-in ssh that prints its arguments. From the project root, after
`make debug`: python3 tests/test_sessions.py   (needs tmux)"""
import os, shutil, subprocess, sys, tempfile, time

if not shutil.which("tmux"):
    print("sessions: tmux not installed, skipped")
    sys.exit(0)

here = os.path.abspath(".")
cnotes = os.path.join(here, "cnotes")
tmp = tempfile.mkdtemp()
vault = os.path.join(tmp, "vault")
os.makedirs(os.path.join(vault, "hosts", "work"))
os.makedirs(os.path.join(tmp, "home", ".ssh"))
os.makedirs(os.path.join(tmp, "bin"))
open(os.path.join(tmp, "home", ".ssh", "config"), "w").write("Host db2\n  User ann\n")
open(os.path.join(vault, "hosts", "work", "web01.md"), "w").write(
    "---\nhost: admin@10.0.0.5\nport: 2222\nidentity: ~/.ssh/work_key\njump: gw\n"
    "last_connected: 2026-11-01T10:00\n---\n# web01\n")
open(os.path.join(vault, "hosts", "evil.md"), "w").write(
    "---\nhost: -oProxyCommand=touch %s/pwned\nlast_connected: 2026-10-01T10:00\n---\n" % tmp)
open(os.path.join(vault, "Plain.md"), "w").write("# Plain\njust a note\n")
ssh = os.path.join(tmp, "bin", "ssh")          # a stand-in: says what it got, then a shell
open(ssh, "w").write('#!/bin/sh\n[ "$1" = -G ] && exit 0\necho "ARGS: $*"\nPS1="remote$ " exec sh -i\n')
os.chmod(ssh, 0o755)
conf = os.path.join(tmp, "conf")
open(conf, "w").write("ssh_command = %s\n" % ssh)

env = dict(os.environ, TMUX_TMPDIR=os.path.join(tmp, "tmux"), HOME=os.path.join(tmp, "home"),
           CNOTES_CONFIG=conf, TERM="xterm-256color", CNOTES_NOW="1796047500", TZ="UTC")
env["ASAN_OPTIONS"] = "log_path=" + os.path.join(tmp, "asan")
env["UBSAN_OPTIONS"] = "log_path=" + os.path.join(tmp, "ubsan")
env.pop("TMUX", None)
env.pop("CNOTES_VAULT", None)
os.makedirs(env["TMUX_TMPDIR"])

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[:700]))
    fails += 0 if cond else 1

def tm(*args):
    return subprocess.run(["tmux"] + list(args), env=env, capture_output=True, text=True).stdout

def screen(t="ui:notes"):
    return tm("capture-pane", "-p", "-t", t)

def status(t="ui:notes"):
    return [l for l in screen(t).split("\n") if l.strip()][-1]

def keys(*k, t="ui:notes", wait=0.4):
    for x in k:
        tm("send-keys", "-t", t, "--", x)
        time.sleep(wait)

def windows():
    return [w for w in tm("list-windows", "-a", "-F", "#{window_name}").split("\n") if w]

def wait_for(cond, secs=6):
    end = time.time() + secs
    while time.time() < end:
        if cond():
            return True
        time.sleep(0.2)
    return cond()

# cnotes inside tmux: connecting opens a new window
tm("new-session", "-d", "-x", "140", "-y", "35", "-s", "ui", "-n", "notes", cnotes, "--vault", vault)
time.sleep(1.2)
keys("S")
s = screen()
check("S lists the sessions", "Sessions" in s and "work/web01" in s and "db2" in s and "evil" in s, s)
left = [l.split("\u2502")[0] for l in s.split("\n")]     # the list, not the preview
lines = [l for l in left if "web01" in l or "evil" in l or "db2" in l]
order = [("web01" if "web01" in l else "evil" if "evil" in l else "db2") for l in lines[:3]]
check("last used first, never used last", order == ["web01", "evil", "db2"], lines)
check("the status line says where it goes", "admin@10.0.0.5:2222 via gw" in status(), status())
check("its note shows on the right", "host" in s and "10.0.0.5" in s, s)

keys("Enter", wait=1.0)
check("Enter connects: a new tmux window", wait_for(lambda: "web01" in windows()), windows())
check("  and you land in it", tm("display", "-p", "-t", "ui", "#{window_name}").strip() == "web01")
check("the first window's cnotes says so", "web01: connected in a new tmux window" in status(),
      status())
time.sleep(1.0)
w = screen("web01")
check("ssh got the saved settings, as separate arguments",
      "ARGS: -o ConnectTimeout=15 -p 2222 -i ~/.ssh/work_key -J gw admin@10.0.0.5" in w
      or "ARGS: -p 2222 -i ~/.ssh/work_key -J gw admin@10.0.0.5" in w, w)
text = open(os.path.join(vault, "hosts", "work", "web01.md")).read()
check("the visit went into the note where it is (work/)", "\n## " in text and
      "last_connected: 2026-" in text and "2026-11-01" not in text, text)
check("no new note was made at hosts/web01", not os.path.exists(os.path.join(vault, "hosts", "web01.md")))
keys("r", wait=0.8)
check("a host with a window open is marked", "● work/web01" in screen(), screen())

keys("j", wait=0.4)                          # evil
check("on evil", "evil" in status() or "not allowed" in status(), status())
keys("C", wait=1.5)
check("a host note that tries to add an ssh option is refused",
      "is not a host name" in status() and "evil" not in windows(), (status(), windows()))
check("  and nothing ran", not os.path.exists(os.path.join(tmp, "pwned")))

keys("n", wait=0.5)
check("n asks for a new session", "New session" in screen(), screen())
keys("lab/ann@db9:2200", "Enter", wait=1.0)
made = os.path.join(vault, "hosts", "lab", "db9.md")
check("n saves it as a host note", os.path.exists(made) and
      "host: ann@db9\nport: 2200\n" in open(made).read(), os.listdir(os.path.join(vault, "hosts")))
check("  and it is in the list", "lab/db9" in screen(), screen())
keys("n", "-oProxyCommand=x", "Enter", wait=0.6)
check("n refuses an option", "not saved" in status(), status())

keys("Escape", wait=0.4)
check("Esc leaves S", "Notes" in screen() and "Sessions" not in screen(), screen())
keys("/", "Plain", "Enter", wait=0.6)
keys("C", wait=0.6)
check("C on a note that is not a host says how", "C connects to a host" in status(), status())
keys("Escape", "/", "web01", "Enter", wait=0.6)
before = len(windows())
keys("C", wait=1.5)
check("C on a host note in the notes list connects too", len(windows()) == before + 1, windows())
tm("kill-server")
time.sleep(0.5)

# cnotes outside tmux: the session takes the terminal, then cnotes comes back
inner = dict(env)
tm("new-session", "-d", "-x", "140", "-y", "35", "-s", "outer", "env", "-u", "TMUX", cnotes,
   "--vault", vault)
time.sleep(1.2)
keys("S", t="outer")
keys("Enter", t="outer", wait=2.0)
check("outside tmux: the session takes over the terminal", "ARGS:" in screen("outer"), screen("outer"))
sessions = [x for x in tm("list-sessions", "-F", "#{session_name}").split("\n") if x and x != "outer"]
for x in sessions:
    tm("kill-session", "-t", x)
check("  and when it ends, cnotes is back", wait_for(lambda: "Sessions" in screen("outer")),
      screen("outer"))
keys("q", t="outer", wait=0.5)
tm("kill-server")

reports = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not reports, reports)
shutil.rmtree(tmp)
print("sessions: all tests passed" if not fails else "sessions: %d test(s) failed" % fails)
sys.exit(1 if fails else 0)
