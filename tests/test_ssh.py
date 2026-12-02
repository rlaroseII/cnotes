#!/usr/bin/env python3
"""cnotes ssh in a real (private) tmux, with a stand-in for ssh: the host
note and its visits, c capturing the session's screen, ! running a command
block, and the recorded session. From the project root, after `make`:
python3 tests/test_ssh.py   (needs tmux; skipped without it)"""
import glob, os, shutil, subprocess, sys, tempfile, time
os.environ["XDG_STATE_HOME"] = __import__("tempfile").mkdtemp(prefix="cnotes-state-")
# (cnotes remembers your place there: not in the real ~/.local/state)

if not shutil.which("tmux"):
    print("ssh: tmux not installed, skipped")
    sys.exit(0)

here = os.path.abspath(".")
cnotes = os.path.join(here, "cnotes")
# (/tmp, not macOS's long $TMPDIR: paths in the runbook box then fit on a
# line, and tmux's socket path stays well inside macOS's 104-byte limit)
tmp = tempfile.mkdtemp(dir="/tmp" if os.path.isdir("/tmp") else None)
vault = os.path.join(tmp, "vault")
os.makedirs(vault)
os.makedirs(os.path.join(tmp, "home", ".ssh"))
open(os.path.join(tmp, "home", ".ssh", "config"), "w").write("Host web01 db2\n  User ann\n")
open(os.path.join(vault, "Restart nginx.md"), "w").write(
    "# Restart nginx\n\nFirst:\n\n```sh\n# restart it\n$ echo restarted > %s/ran.txt\n"
    "echo checked >> %s/ran.txt\n```\n\nThen look at the logs.\n" % (tmp, tmp))
open(os.path.join(vault, "Long.md"), "w").write(
    "# Long\n\n```sh\necho " + "x" * 150 + " THE-END\n```\n\n```sh\necho shown\rrm -rf hidden\n```\n")
fake = os.path.join(tmp, "fakessh")            # prints a banner, then a shell
# (Fedora's sh is bash, which says "exit" as it leaves; Ubuntu's dash doesn't)
open(fake, "w").write('#!/bin/sh\n[ "$1" = nohost ] && { echo "ssh: connect to host nohost port 22: '
                       'Connection refused" >&2; exit 255; }\necho "Welcome to $1"\nPS1="$1\\$ " exec sh -i\n')
os.chmod(fake, 0o755)
conf = os.path.join(tmp, "conf")
open(conf, "w").write("ssh_command = %s\n" % fake)

env = dict(os.environ, TMUX_TMPDIR=os.path.join(tmp, "tmux"), HOME=os.path.join(tmp, "home"),
           CNOTES_CONFIG=conf, TERM="xterm-256color", CNOTES_NOW="1796047500", TZ="UTC")
env["ASAN_OPTIONS"] = "log_path=" + os.path.join(tmp, "asan")   # sanitizer reports, if any
env["UBSAN_OPTIONS"] = "log_path=" + os.path.join(tmp, "ubsan")
env.pop("TMUX", None)
env.pop("CNOTES_VAULT", None)
os.makedirs(env["TMUX_TMPDIR"])

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[:600]))
    fails += 0 if cond else 1

def tm(*args):
    return subprocess.run(["tmux"] + list(args), env=env, capture_output=True, text=True).stdout

def screen(pane):
    return tm("capture-pane", "-p", "-t", pane)

def status(pane):
    return [l for l in screen(pane).split("\n") if l.strip()][-1]

def keys(pane, *k, wait=0.3):
    for x in k:
        tm("send-keys", "-t", pane, x)
        time.sleep(wait)

def note():
    return open(os.path.join(vault, "hosts", "web01.md")).read()

def box(pane):
    """The lines of the box ! shows, or "" if none."""
    lines = screen(pane).split("\n")
    top = [i for i, l in enumerate(lines) if "Run on web01?" in l]
    end = [i for i, l in enumerate(lines) if "y  run them" in l]
    return "\n".join(lines[top[0]:end[0] + 1]) if top and end else ""

def cli(*args, **kw):
    e = dict(env, **kw)
    return subprocess.run([cnotes, "--vault", vault] + list(args), env=e, capture_output=True, text=True)

# hosts known: ~/.ssh/config and host notes
r = cli("ssh")
check("cnotes ssh lists hosts", r.stdout == "db2\nweb01\n", r.stdout)
r = cli("ssh", "--dry-run", "ann@web01", "-p", "2222")
check("dry run: the note and the visit", "note: hosts/web01 (new)" in r.stdout
      and "visit: ## 2026-11-30 14:05" in r.stdout, r.stdout)
check("dry run: ssh with its options in a new tmux session", "'new-session'" in r.stdout
      and "'%s' 'ann@web01' '-p' '2222'" % fake in r.stdout and "tmux attach-session" in r.stdout, r.stdout)
check("dry run: notes beside it, told where the session is", "'split-window'" in r.stdout
      and "'CNOTES_SSH_PANE=%1'" in r.stdout and "'CNOTES_SSH_NOTE=hosts/web01'" in r.stdout, r.stdout)
check("dry run: the session on the right by default", "'-h' '-b'" in r.stdout, r.stdout)
side = os.path.join(tmp, "left.conf")
open(side, "w").write("ssh_command = %s\nssh_side = left\n" % fake)
r2 = cli("ssh", "--dry-run", "web01", CNOTES_CONFIG=side)
check("ssh_side = left puts it on the left", "'-h' '-l'" in r2.stdout and "'-b'" not in r2.stdout, r2.stdout)
bindir = os.path.join(tmp, "bin")           # an "ssh" whose -G reports the config
os.makedirs(bindir)
plain = os.path.join(bindir, "ssh")
open(plain, "w").write('#!/bin/sh\n[ "$1" = -G ] && { echo "user ann"; echo "connecttimeout $SSH_CT"; }\n')
os.chmod(plain, 0o755)
pc = os.path.join(tmp, "plain.conf")
open(pc, "w").write("ssh_command = %s\n" % plain)
r2 = cli("ssh", "--dry-run", "web01", CNOTES_CONFIG=pc, SSH_CT="none")
check("plain ssh gets a connect timeout", "'%s' '-o' 'ConnectTimeout=15' 'web01'" % plain in r2.stdout, r2.stdout)
r2 = cli("ssh", "--dry-run", "web01", CNOTES_CONFIG=pc, SSH_CT="40")
check("unless ~/.ssh/config sets one", "ConnectTimeout" not in r2.stdout
      and "'%s' 'web01'" % plain in r2.stdout, r2.stdout)
r2 = cli("ssh", "--dry-run", "web01", "-o", "ConnectTimeout=3", CNOTES_CONFIG=pc, SSH_CT="none")
check("or the command line does", "ConnectTimeout=15" not in r2.stdout, r2.stdout)
check("another command is left alone", "ConnectTimeout" not in r.stdout, r.stdout)
check("dry run writes nothing", not os.path.exists(os.path.join(vault, "hosts")))
r = cli("ssh", "--dry-run", "--record", "web01", TMUX="/x,1,0")
check("inside tmux: a new window", "'new-window'" in r.stdout and "'new-session'" not in r.stdout, r.stdout)
check("recording: ssh waits for the recorder", "'wait-for'" in r.stdout and "'pipe-pane'" in r.stdout
      and "log: hosts/logs/web01 2026-11-30 1405" in r.stdout, r.stdout)
r = cli("ssh", "-oops")
check("an option is not a host", r.returncode == 2, r.stderr)

# a real session, from a shell inside tmux, recorded
tm("new-session", "-d", "-x", "180", "-y", "42", "-s", "main", "sh")
time.sleep(0.5)
tm("send-keys", "-t", "main", "%s --vault %s ssh --record web01" % (cnotes, vault), "Enter")
time.sleep(2)
def window_panes(name):
    """The panes of window `name`: (id, left edge, start command)."""
    out = tm("list-panes", "-a", "-F", "#{window_name}\t#{pane_id}\t#{pane_left}\t#{pane_start_command}")
    return [l.split("\t")[1:] for l in out.split("\n") if l.startswith(name + "\t")]
panes = window_panes("web01")
check("a window for the host with two panes", len(panes) == 2, panes)
if len(panes) != 2:
    tm("kill-server")
    sys.exit(1)
notes_p = [p for p in panes if p[2].startswith(cnotes)][0]
ssh_p = [p for p in panes if p is not notes_p][0]
ssh, notes = ssh_p[0], notes_p[0]
check("the notes on the left, the session on the right", int(ssh_p[1]) > int(notes_p[1]), panes)
check("ssh runs in the first", "Welcome to web01" in screen(ssh), screen(ssh))
text = note()
check("the host note, made for the first visit", text.startswith(
    "---\nhost: web01\nlast_connected: 2026-11-30T14:05\n---\n# web01\n\n## 2026-11-30 14:05\n"), text)
check("the visit links the recording", "Session log: [[hosts/logs/web01 2026-11-30 1405]]" in text, text)
check("cnotes opens on the host note", "## 2026-11-30 14:05" in screen(notes), screen(notes))
check("the status line names the host", "web01: c capture screen" in status(notes), status(notes))

keys(ssh, "echo hello from web01", "Enter")
keys(notes, "c", wait=0.6)
text = note()
check("c captures the screen into the note", "```\nWelcome to web01\nweb01$ echo hello from web01\n"
      "hello from web01\nweb01$\n```\n" in text, text)
check("and says so", "captured 4 lines from web01 into hosts/web01" in status(notes), status(notes))
check("the preview shows it", "hello from web01" in screen(notes), screen(notes))

# secrets on the screen are hidden in what is kept
keys(ssh, "clear", "Enter", wait=0.4)
keys(ssh, "echo password=hunter2 key AKIAIOSFODNN7EXAMPLE", "Enter")
keys(notes, "c", wait=0.6)
text = note()
check("c hides secrets", "hunter2" not in text and "AKIAIOSFODNN7" not in text
      and "password=[redacted] key [redacted]" in text, text)

# a runbook: ! on a command block asks, then y sends it
keys(notes, "o", wait=0.2)
tm("send-keys", "-t", notes, "-l", "Restart nginx")
time.sleep(0.2)
keys(notes, "Enter", "Right")
keys(notes, "!")
check("! off a code block says where to put the bar", "put the bar on a command block" in status(notes),
      status(notes))
keys(notes, "j", "j", "j", "j", wait=0.1)
keys(notes, "!", wait=0.4)
s = box(notes)
check("! shows the commands and the host first", s
      and "$ echo restarted > %s/ran.txt" % tmp in s and "# restart it" not in s, s)
keys(notes, "n", wait=0.4)
check("any other key: nothing sent", "not run" in status(notes) and not os.path.exists(tmp + "/ran.txt"),
      status(notes))
keys(notes, "!", "y", wait=0.6)
ran = open(tmp + "/ran.txt").read() if os.path.exists(tmp + "/ran.txt") else None
check("y runs the block in the session", ran == "restarted\nchecked\n", ran)
check("and says so", "sent 2 commands to web01" in status(notes), status(notes))
active = tm("list-panes", "-t", ssh, "-F", "#{pane_id} #{pane_active}")
check("the session gets the focus, to watch it", "%s 1" % ssh in active, active)
keys(notes, "j", "j", wait=0.1)                # the bar on "$ echo restarted"
keys(notes, "v", "!", wait=0.3)                # just the selected line
s = box(notes)
check("v selects lines to run instead", s and "echo checked" not in s
      and "echo restarted" in s, s or screen(notes))
keys(notes, "Escape", wait=0.5)

# a long command wraps, whole; a control character is refused
keys(notes, "o", wait=0.2)
tm("send-keys", "-t", notes, "-l", "Long")
time.sleep(0.2)
keys(notes, "Enter", "Right")
keys(notes, "j", "j", "j", wait=0.1)
keys(notes, "!", wait=0.4)
s = box(notes)
check("a long command is shown whole, wrapped", "THE-END" in s and s.count("x" * 20) >= 2, s or screen(notes))
keys(notes, "n", wait=0.3)
keys(notes, "j", "j", "j", "j", wait=0.1)
keys(notes, "!", wait=0.4)
check("a control character in a command: not sent", "not sent: a command there has a control" in status(notes)
      and not box(notes), status(notes))

# the session ends: the recording is complete
keys(ssh, "printf 'abc\\bd\\r\\n'", "Enter")
keys(ssh, "exit", "Enter", wait=1.0)
log = open(glob.glob(os.path.join(vault, "hosts", "logs", "*.md"))[0]).read()
check("the recording has the whole session, as plain text",
      log.startswith("# web01 session 2026-11-30 14:05\n\nRecorded by cnotes ssh, for [[hosts/web01]].\n\n~~~~~\n"
                     "Welcome to web01\nweb01$ echo hello from web01\n") and "\nabd\nweb01$ exit\n" in log
      and log.endswith("\n~~~~~\n")
      and "\x1b" not in log, log)
check("the recording hides secrets", "hunter2" not in log and "AKIAIOSFODNN7" not in log
      and "password=[redacted] key [redacted]" in log, log)
check("after logout the window says closed", window_panes("web01 (closed)") != [],
      tm("list-windows", "-a", "-F", "#{window_name}"))
keys(notes, "c", wait=0.5)
check("c after the session ends says so", "the session to web01 has ended" in status(notes),
      status(notes))
keys(notes, "q", wait=0.5)

# a second visit, an hour later: same note, a new entry
tm("send-keys", "-t", "main", "CNOTES_NOW=1796051100 %s --vault %s ssh ann@web01" % (cnotes, vault), "Enter")
time.sleep(2)
text = note()
check("a later visit adds its own entry", "## 2026-11-30 15:05\n" in text and text.count("## 2026") == 2, text)
check("and updates last_connected", "last_connected: 2026-11-30T15:05\n" in text and "host: web01" in text, text)
check("not recorded unless asked", "Session log" not in text.split("## 2026-11-30 15:05")[1], text)

# ssh fails: its side stays, with the error, until Enter
tm("send-keys", "-t", "main", "%s --vault %s ssh nohost" % (cnotes, vault), "Enter")
time.sleep(2)
panes = window_panes("nohost (failed)")
check("a failed ssh renames the window", len(panes) == 2,
      tm("list-windows", "-a", "-F", "#{window_name}"))
failed = [p for p in panes if not p[2].startswith(cnotes)]
s = screen(failed[0][0]) if failed else ""
check("a failed ssh leaves its error on screen", "Connection refused" in s
      and "ssh ended with status 255: press Enter to close this side" in s, (panes, s))
check("it said it was connecting first", s.startswith("Connecting to nohost... (Ctrl-C gives up)"), s)
if failed:
    keys(failed[0][0], "Enter", wait=0.8)
check("Enter closes that side", len(window_panes("nohost (failed)")) == 1, window_panes("nohost (failed)"))

# cnotes on its own: c and ! say what they need
tm("kill-server")
time.sleep(0.3)
tm("new-session", "-d", "-x", "120", "-y", "30", "-s", "solo", cnotes, "--vault", vault)
time.sleep(1)
keys("solo", "c", wait=0.4)
check("c without a session says how to start one", "cnotes ssh HOST" in status("solo"), status("solo"))
tm("kill-server")
time.sleep(0.3)
off = os.path.join(tmp, "off.conf")
open(off, "w").write("ssh_runbooks = off\nssh_capture = off\n")
tm("new-session", "-d", "-x", "120", "-y", "30", "-s", "solo", "env", "CNOTES_CONFIG=" + off,
   cnotes, "--vault", vault)
time.sleep(1)
keys("solo", "!", wait=0.4)
check("ssh_runbooks = off: ! says so", "! (running a note's commands) is turned off (ssh_runbooks = off)"
      in status("solo"), status("solo"))
keys("solo", "c", wait=0.4)
check("ssh_capture = off: c says so", "is turned off (ssh_capture = off)" in status("solo"),
      status("solo"))
tm("kill-server")
time.sleep(0.5)
reports = glob.glob(os.path.join(tmp, "asan*")) + glob.glob(os.path.join(tmp, "ubsan*"))
check("no sanitizer reports", not reports, [open(f).read()[:400] for f in reports])

print("ssh: all tests passed" if not fails else "ssh: %d test(s) failed" % fails)
sys.exit(1 if fails else 0)
