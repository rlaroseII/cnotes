#!/usr/bin/env python3
"""Saved sessions from inside cnotes: S lists them, Enter or C connects
(a new tmux window when cnotes runs in tmux; otherwise the session takes the
terminal and cnotes comes back), n saves a new one, and a host note's
settings are checked before ssh sees them. Then the other protocols:
telnet and serial in tmux like ssh, RDP in a window of its own, x11, F for
sftp under a live session, and the protocols setting. Uses a private tmux
and stand-ins for ssh, sftp, telnet, picocom and xfreerdp that print what
they got. From the project root, after
`make debug`: python3 tests/test_sessions.py   (needs tmux)"""
import os, shutil, subprocess, sys, tempfile, time
os.environ["XDG_STATE_HOME"] = __import__("tempfile").mkdtemp(prefix="cnotes-state-")
# (cnotes remembers your place there: not in the real ~/.local/state)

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
keys("$", wait=1.0)
pn = [p.split() for p in tm("list-panes", "-t", "ui:notes", "-F",
                             "#{pane_id} #{pane_current_command} #{pane_current_path}").split("\n") if p]
me = [p[0] for p in pn if p[1] == "cnotes"]
check("$ opens a shell beside cnotes, in the vault's folder",
      len(pn) == 2 and any(p[1] != "cnotes" and p[2] == os.path.realpath(vault) for p in pn) and
      me and "shell beside cnotes" in status(me[0]), (pn, status(me[0]) if me else ""))
conn = [l.split() for l in tm("list-panes", "-a", "-F", "#{window_id} #{window_name} #{pane_id} "
                               "#{pane_current_command}").split("\n") if l and " notes " not in l]
remote = [c for c in conn if c[-1] == "sh"]
if remote:                                  # a connection ends; once left, its window goes
    wid = remote[0][0]
    tm("send-keys", "-t", remote[0][2], "exit", "Enter")
    tm("select-window", "-t", wid)
    check("an ended connection says so", wait_for(lambda: "(closed)" in " ".join(windows()), 6) and
          wait_for(lambda: "closed normally" in screen(wid) and "Visit noted" in screen(wid), 4),
          screen(wid)[-300:])
    host = remote[0][1]
    note = [os.path.join(dp, f) for dp, _, fs in os.walk(os.path.join(vault, "hosts"))
            for f in fs if f == host + ".md"]
    heads = [l for l in open(note[0]).read().split("\n") if l.startswith("## ")] if note else []
    check("  and its visit's heading says when it ended, and how long it was",
          heads and "\u2013" in heads[-1] and "(under a minute)" in heads[-1], heads)
    tm("select-window", "-t", "ui:notes")
    check("  and its window closes once left", wait_for(lambda: wid not in tm(
        "list-windows", "-a", "-F", "#{window_id}"), 6), windows())
tm("kill-server")
time.sleep(0.5)

# cnotes outside tmux: C moves it into a tmux session of its own ("cnotes"):
# cnotes at home in window 0, the connection beside it; nothing waits behind
tm("new-session", "-d", "-x", "140", "-y", "35", "-s", "outer", "env", "-u", "TMUX", cnotes,
   "--vault", vault)
tm("set-option", "-t", "outer", "remain-on-exit", "on")     # (to read its last words)
time.sleep(1.2)
keys("S", t="outer")
keys("Enter", t="outer", wait=2.5)
check("outside tmux: the session is in tmux", "ARGS:" in screen("outer"), screen("outer"))
check("  and tmux's bar says what happened", wait_for(lambda: "moved into tmux" in screen("outer"), 4),
      screen("outer")[-200:])
cw = lambda: [w for w in tm("list-windows", "-t", "=cnotes", "-F", "#{window_name}").split("\n") if w]
check("  in a session called cnotes: home, then the connection", cw()[:1] == ["notes"] and
      len(cw()) == 2, cw())
home = tm("list-panes", "-t", "=cnotes:0", "-F", "#{pane_id}").split()
check("  the home is cnotes", home and "Notes" in screen(home[0]), home)
opid = tm("display", "-p", "-t", "outer", "#{pane_pid}").strip()
def comm(pid):                              # (no ps in some containers: /proc first)
    try:
        return open("/proc/%s/comm" % pid).read().strip()
    except OSError:
        return subprocess.run(["ps", "-o", "comm=", "-p", pid], capture_output=True,
                              text=True).stdout.strip()
ocmd = comm(opid)
check("  and the outside cnotes is gone, not waiting", ocmd in ("sh", "dash", "bash", "tmux"), ocmd)
if home:
    keys("q", t=home[0], wait=0.8)
    check("q at home with a connection open asks first", "still open" in status(home[0]),
          status(home[0]))
    keys("q", t=home[0], wait=1.5)
check("  q again closes it all", "cnotes" not in tm("list-sessions", "-F", "#{session_name}").split(),
      tm("list-sessions"))
check("  and the shell is told", wait_for(lambda: "closed the cnotes tmux session" in screen("outer"), 4),
      screen("outer")[-300:])
tm("kill-server")
time.sleep(0.5)

# the other protocols, with stand-ins that write down what they got
v2 = os.path.join(tmp, "vault2")
os.makedirs(os.path.join(v2, "hosts", "net"))
os.makedirs(os.path.join(v2, "hosts", "win"))
got = os.path.join(tmp, "got")
os.makedirs(got)
def stand_in(name, then):
    path = os.path.join(tmp, "bin", name)
    open(path, "w").write('#!/bin/sh\n[ "$1" = -G ] && exit 0\necho "$*" > %s/%s\n'
                          'echo "ARGS: $*"\n%s\n' % (got, name, then))
    os.chmod(path, 0o755)
    return path
for n in ("telnet", "picocom", "sftp"):
    stand_in(n, 'PS1="%s$ " exec sh -i' % n)
stand_in("xfreerdp", "sleep 2")
ssh2 = stand_in("ssh", 'PS1="remote$ " exec sh -i')
def write(rel, text):
    open(os.path.join(v2, "hosts", rel), "w").write(text)
write("net/con7.md", "---\nprotocol: telnet\nhost: admin@con1\nport: 7003\n---\n")
write("net/sw01.md", "---\nprotocol: serial\ndevice: /dev/null\nbaud: 115200\n---\n")
write("win/win01.md", "---\nprotocol: rdp\nhost: CORP-ann@win01\n---\n")
write("lab1.md", "---\nhost: ops@lab1\nx11: yes\n---\n")
bindir = os.path.join(tmp, "bin")
conf2 = os.path.join(tmp, "conf2")
open(conf2, "w").write("ssh_command = %s\ntelnet_command = %s/telnet\nserial_command = %s/picocom\n"
                       "rdp_command = %s/xfreerdp\n" % (ssh2, bindir, bindir, bindir))
env["CNOTES_CONFIG"] = conf2
env["PATH"] = bindir + ":" + os.environ["PATH"]
env["DISPLAY"] = ":99"
def got_args(name):
    try:
        return open(os.path.join(got, name)).read().strip()
    except OSError:
        return ""

def pick(where):
    """The bar onto the Sessions row whose status line says `where`."""
    keys(*["k"] * 8, wait=0.05)
    for _ in range(10):
        if where in status():
            return
        keys("j", wait=0.15)

tm("new-session", "-d", "-x", "150", "-y", "35", "-s", "ui", "-n", "notes", cnotes, "--vault", v2)
time.sleep(1.2)
keys("S")
s = "\n".join(l.split("│")[0] for l in screen().split("\n"))
rows = {l.split()[0]: l.split()[1:] for l in s.split("\n")[1:] if l.strip()}
check("S shows each session's protocol", rows.get("net/con7") == ["telnet"] and
      rows.get("net/sw01") == ["serial"] and rows.get("win/win01") == ["rdp"] and
      rows.get("lab1") == [], rows)
pick("con1:7003")
check("telnet is called unencrypted", "unencrypted" in status(), status())
keys("F")
check("F on a telnet session says sftp needs ssh", "sftp needs ssh" in status(), status())
keys("Enter", wait=1.5)
check("telnet connects in a tmux window", wait_for(lambda: "con7" in windows()), windows())
check("  with the user and port", wait_for(lambda: got_args("telnet") == "-l admin con1 7003"),
      got_args("telnet"))
tm("select-window", "-t", "ui:notes")
pick("/dev/null")
check("serial: the device and speed", "/dev/null at 115200" in status(), status())
keys("Enter", wait=1.5)
check("serial connects in a tmux window", wait_for(lambda: "sw01" in windows()), windows())
check("  with picocom's arguments", wait_for(lambda: got_args("picocom") == "-b 115200 /dev/null"),
      got_args("picocom"))
tm("select-window", "-t", "ui:notes")
pick("CORP-ann@win01")
before = len(windows())
keys("Enter", wait=1.5)
check("rdp opens a window of its own, not a tmux one", len(windows()) == before and
      "opened in" in status(), status())
check("  with FreeRDP's arguments", wait_for(lambda: got_args("xfreerdp") == "/v:win01 /u:CORP-ann"),
      got_args("xfreerdp"))
check("  and the visit is in its note", "\n## " in open(os.path.join(v2, "hosts", "win",
                                                                    "win01.md")).read())
pick("ops@lab1")
keys("Enter", wait=1.5)
check("x11: yes adds -X", wait_for(lambda: got_args("ssh") == "-X ops@lab1"), got_args("ssh"))
panes = lambda: [p for p in tm("list-panes", "-t", "ui:lab1", "-F",
                               "#{pane_id} #{pane_current_command}").split("\n") if p]
side = [p.split()[0] for p in panes() if p.endswith("cnotes")]
check("the session has cnotes beside it", len(side) == 1, panes())
if side:
    keys("F", t=side[0], wait=1.5)
    check("F beside a session opens sftp under it", wait_for(lambda: len(panes()) == 3), panes())
    check("  with the note's settings, and no -X", wait_for(lambda: got_args("sftp") == "ops@lab1"),
          got_args("sftp"))
    check("  and says so", "sftp opened under the session" in status(side[0]), status(side[0]))
tm("select-window", "-t", "ui:notes")
keys("n", wait=0.4)
keys("net/serial:/dev/ttyUSB1@57600", "Enter", wait=0.6)
made = os.path.join(v2, "hosts", "net", "ttyUSB1.md")
text = open(made).read() if os.path.exists(made) else ""
check("n saves a serial session", "protocol: serial" in text and "device: /dev/ttyUSB1" in text and
      "baud: 57600" in text, text)
keys("n", wait=0.4)
keys("serial:/etc/passwd", "Enter", wait=0.6)
check("n refuses a device outside /dev", "not saved" in status(), status())
keys("Escape", "q", wait=0.4)
tm("kill-server")
time.sleep(0.5)

# protocols: what this machine allows
open(conf2, "a").write("protocols = ssh, serial\n")
r = subprocess.run([cnotes, "--vault", v2, "connect", "--dry-run", "con7"], env=env,
                   capture_output=True, text=True)
check("protocols turns telnet off", r.returncode == 2 and "telnet is turned off" in r.stderr,
      r.stderr)
r = subprocess.run([cnotes, "--vault", v2, "sftp", "--pane", "%1;x", "lab1"], env=env,
                   capture_output=True, text=True)
check("sftp --pane takes only a pane id", r.returncode == 2, r.stderr)

reports = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not reports, reports)
shutil.rmtree(tmp)
print("sessions: all tests passed" if not fails else "sessions: %d test(s) failed" % fails)
sys.exit(1 if fails else 0)
