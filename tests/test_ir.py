#!/usr/bin/env python3
"""cnotes ir and cnotes case. A stand-in ssh runs the script cnotes sends
(the real one) on this computer: each piece kept read-only with its SHA-256,
the activity log, the host's note, a planted process and setuid program
found, a note made for an address, --only, --history, --dry-run, no login,
sudo refused, a connection cut short, hostile output; case new, add (in time
order), its report; :ir on a host's note. From the project root, after
`make debug`: python3 tests/test_ir.py   Needs: pip install pyte"""
import fcntl, glob, hashlib, os, pty, re, select, shutil, stat, struct, subprocess, sys, tempfile, termios, time
import pyte

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
log = os.path.join(tmp, "ssh.log")
ssh = os.path.join(tmp, "fakessh")
open(ssh, "w").write("""#!/bin/sh
echo "$*" >> '%s'
mode=$(cat '%s/mode' 2>/dev/null)
for last; do :; done
case "$mode" in
  nologin) echo "Permission denied (publickey)." >&2; exit 255 ;;
  nosudo) case "$last" in sudo*) echo "sudo: a password is required" >&2; exit 1 ;; esac ;;
  cut) sh -s 2>/dev/null | head -c 900; exit 255 ;;
  hostile) tok=$(sed -n "s/^  printf '.n\\([0-9a-f]*\\) begin.*/\\1/p" | head -n 1)
     printf '\\n%%s begin executables\\n5\\t0\\t/tmp/a\\033]0;x\\007`[[b]]\\tz\\n0000 end executables\\n\\n%%s end executables\\n' "$tok" "$tok"
     exit 0 ;;
esac
echo "Welcome to the banner"
exec sh -s
""" % (log, tmp))
os.chmod(ssh, 0o755)
def mode(m):
    open(os.path.join(tmp, "mode"), "w").write(m)
mode("")
conf = os.path.join(tmp, "conf")
open(conf, "w").write("ssh_command = %s\n" % ssh)
env = dict(os.environ, HOME=tmp, CNOTES_CONFIG=conf, LANG="C.UTF-8", LC_ALL="C.UTF-8",
           XDG_STATE_HOME=os.path.join(tmp, "state"), TERM="xterm-256color",
           ASAN_OPTIONS="log_path=%s/asan:detect_leaks=1" % tmp,
           UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
for k in ("CNOTES_VAULT", "VISUAL", "EDITOR", "TMUX", "PAGER"):
    env.pop(k, None)
fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[-1200:]))
    fails += 0 if cond else 1
def run(*args):
    p = subprocess.run([cnotes] + list(args), env=env, capture_output=True, text=True,
                       stdin=subprocess.DEVNULL)
    return p.returncode, p.stdout, p.stderr
V = os.path.join(tmp, "2026-12-web01")
def rv(*args):
    return run("--vault", V, *args)
def read(rel):
    p = os.path.join(V, rel)
    return open(p).read() if os.path.exists(p) else ""
def dirs():
    return sorted(glob.glob(os.path.join(V, "evidence", "ir", "*")))

# --- a case ------------------------------------------------------------------
rc, out, err = run("case", "new", "2026-12-web01", "--dir", tmp)
check("case new: made", rc == 0 and all(os.path.exists(os.path.join(V, f)) for f in (
    "README.md", "timeline.md", "indicators.md", "hosts/README.md", "findings/README.md",
    "evidence/README.md", ".cnotes/config")), (rc, out, err))
check("  again: refused", run("case", "new", "2026-12-web01", "--dir", tmp)[0] == 1)
check("  a bad name: refused", run("case", "new", "../x", "--dir", tmp)[0] == 2)
rc, out, err = rv("case", "add", "Took", "it", "offline")
rv("case", "add", "--at", "2026-01-02 03:10", "First login")
t = read("timeline.md")
check("case add: lines in time order", rc == 0 and
      re.search(r"- 2026-01-02T03:10:00Z First login\n- \S+Z Case opened\n- \S+Z Took it offline\n", t), t)
check("  a bad time: refused, nothing added", rv("case", "add", "--at", "yesterday", "x")[0] == 2 and
      read("timeline.md") == t)
rc, out, err = rv("case")
check("case: where it stands", "Case: 2026-12-web01" in out and "First login" in out and
      "Open tasks: 2" in out and "Findings: 0" in out, out)

# --- the whole collection ----------------------------------------------------
os.makedirs(os.path.join(V, "hosts"), exist_ok=True)
open(os.path.join(V, "hosts", "web01.md"), "w").write("---\nhost: ann@10.0.0.5\nport: 2222\n---\n# web01\n\nMine.\n")
bad = tempfile.mkdtemp(prefix="ir-planted-", dir="/tmp")
# (a shell that waits, not sleep: Ubuntu 26.04's coreutils go by the name they are called by)
shutil.copy(shutil.which("sh"), os.path.join(bad, "kworkerd"))
proc = subprocess.Popen([os.path.join(bad, "kworkerd"), "-c", "read x"], stdin=subprocess.PIPE)
shutil.copy(shutil.which("true"), os.path.join(bad, "su"))
os.chmod(os.path.join(bad, "su"), 0o4755)
try:
    rc, out, err = rv("ir", "web01")
finally:
    proc.kill()
    proc.wait()
    shutil.rmtree(bad)
check("ir: every piece came", rc == 0 and "kept 22 of 22 pieces" in out, (rc, out[-600:], err[-600:]))
sent = open(log).read().strip()
check("  one ssh session, to the note's host and port, no terminal", sent.count("\n") == 0 and
      "-T -p 2222 ann@10.0.0.5 sh -s" in sent, sent)
d = dirs()[0] if dirs() else tmp
files = sorted(os.listdir(d))
check("  a file per piece, the script, the sums", len(files) == 25 and
      {"clock.txt", "script.sh", "SHA256SUMS", "collection.txt"} <= set(files), files)
sums = dict(reversed(l.split("  ", 1)) for l in open(os.path.join(d, "SHA256SUMS")).read().splitlines())
check("  each file's SHA-256 is right", len(sums) == 24 and all(
    hashlib.sha256(open(os.path.join(d, f), "rb").read()).hexdigest() == s for f, s in sums.items()), sums)
check("  read-only", all(stat.S_IMODE(os.stat(os.path.join(d, f)).st_mode) == 0o400 for f in files))
top = hashlib.sha256(open(os.path.join(d, "SHA256SUMS"), "rb").read()).hexdigest()
check("  the log: that file and its SHA-256", "/SHA256SUMS | exit 0" in read("log.md") and
      "sha256 " + top[:16] in read("log.md"), read("log.md"))
w = read("hosts/web01.md")
check("  the note: its own text, the folder, the whole SHA-256", "Mine." in w and top in w and
      "evidence/ir/web01-" in w, w)
check("  the banner is not evidence", "Welcome to the banner" not in open(os.path.join(d, "clock.txt")).read())
check("  the planted process, as a task", re.search(
    r"- \[ \] process %d runs from a scratch folder: `/tmp/ir-planted-\w+/kworkerd`, as `\S+ -c read x`" % proc.pid, w), w)
check("  the planted setuid program, once", len(re.findall(r"setuid or setgid.*`/tmp/ir-planted-\w+/su`", w)) == 1, w)
check("  the timeline", "Collected evidence from web01 (22 pieces)" in read("timeline.md"), read("timeline.md"))
check("  no shell history unless asked", "shell-history.txt" not in files and
      "piece shell-history" not in open(os.path.join(d, "script.sh")).read())
check("  the script is good sh", subprocess.run(["sh", "-n", os.path.join(d, "script.sh")]).returncode == 0)

# --- options -----------------------------------------------------------------
rc, out, err = rv("ir", "bob@192.0.2.9", "--only", "clock,preload", "--sudo", "--days", "30")
check("ir ADDRESS --only: a note made for it", rc == 0 and "made hosts/192.0.2.9" in out and
      "host: bob@192.0.2.9" in read("hosts/192.0.2.9.md"), (rc, out, err))
check("  --sudo, asking no password there", "bob@192.0.2.9 sudo -n sh -s" in open(log).read())
new = [x for x in dirs() if "192.0.2.9" in x][0]
check("  only those pieces", sorted(os.listdir(new)) == ["SHA256SUMS", "clock.txt", "collection.txt",
      "preload.txt", "script.sh"], os.listdir(new))
check("  --days reached the script", "D=30;" in open(os.path.join(new, "script.sh")).read())
rv("ir", "192.0.2.9", "--only", "clock", "--no-note")
rv("ir", "192.0.2.9", "--only", "clock", "--no-note")
check("two at once: two folders", len([x for x in dirs() if "192.0.2.9" in x]) == 3, dirs())
check("  --no-note: the note left alone", read("hosts/192.0.2.9.md").count("evidence collected") == 1)
n = len(dirs())
rc, out, err = rv("ir", "web01", "--dry-run", "--history")
check("--dry-run: the command and the script, nothing run", rc == 0 and "would run: " in out and
      "piece shell-history" in out and len(dirs()) == n, out[:300])
check("an unknown piece: refused", rv("ir", "web01", "--only", "nope")[0] == 2)
check("--days 0: refused", rv("ir", "web01", "--days", "0")[0] == 2)
check("an option as a host: refused", rv("ir", "-oProxyCommand=x")[0] == 2)
check("ir pieces lists them", rv("ir", "pieces")[1].count("\n") == 23)
rc, out, err = rv("ir", "here", "--only", "clock,preload", "--note", "indicators")
check("ir here: this computer, no ssh", rc == 0 and "this-computer-" in read("indicators.md") and
      "evidence collected" in read("indicators.md"), (out, err))

# --- when it goes wrong ------------------------------------------------------
n = len(dirs())
mode("nologin")
rc, out, err = rv("ir", "ghost.example.com")
check("no login: says so, no evidence, no note", rc == 1 and "could not log in" in err and
      len(dirs()) == n and not read("hosts/ghost.example.com.md"), (rc, out, err))
mode("nosudo")
rc, out, err = rv("ir", "web01", "--sudo")
check("sudo asks a password: says what to do", rc == 1 and "sudo -n" in err and len(dirs()) == n, err)
mode("cut")
rc, out, err = rv("ir", "web01")
check("cut short: what came is kept, and said", rc == 1 and "(cut short)" in out and
      "not whole:" in read("hosts/web01.md") and len(dirs()) == n + 1, (rc, out, err))
mode("hostile")
rc, out, err = rv("ir", "web01", "--only", "executables")
w = read("hosts/web01.md")
check("hostile output: escapes and backticks out of the note", "`/tmp/a?]0;x??[[b]]`" in w and
      "\x1b" not in w and "\x1b" not in out, (w[-500:], out))
mode("")
plain = os.path.join(tmp, "plain")
os.makedirs(os.path.join(plain, "hosts"))
open(os.path.join(plain, "hosts", "db01.md"), "w").write("---\nhost: 10.0.0.7\n---\n# db01\n")
open(os.path.join(plain, "Home.md"), "w").write("# Home\n")
check("case add outside a case: refused", run("--vault", plain, "case", "add", "x")[0] == 1 and
      not os.path.exists(os.path.join(plain, "timeline.md")))

# --- in the UI ---------------------------------------------------------------
ROWS, COLS = 30, 110
pid, fd = pty.fork()
if pid == 0:
    os.execve(cnotes, [cnotes, plain], env)
fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))
scr = pyte.Screen(COLS, ROWS)
stream = pyte.ByteStream(scr)
def drain(t=0.3):
    end = time.time() + t
    while time.time() < end:
        if select.select([fd], [], [], 0.05)[0]:
            try:
                stream.feed(os.read(fd, 65536))
            except OSError:
                return
def send(s, t=0.3):
    os.write(fd, s.encode())
    drain(t)
def bottom():
    return "".join(scr.buffer[ROWS - 1][x].data for x in range(COLS)).strip()
def cmd(s, wait=1.0):
    send(":")
    for ch in s:
        send(ch, 0.03)
    send("\r", wait)
def opened(name):
    send("o")
    for ch in name:
        send(ch, 0.03)
    send("\r", 0.5)
drain(1)
opened("Home")
cmd("ir")
check(":ir, not on a host's note: says what it needs", ":ir HOST or here" in bottom(), bottom())
opened("db01")
cmd("ir --only clock,preload", 3)
send("\r", 1)
note = open(os.path.join(plain, "hosts", "db01.md")).read()
check(":ir on a host's note: that host, into its note", "evidence/ir/db01-" in note and
      "the evidence is kept" in bottom(), (note, bottom()))
send("q", 0.5)
send("q", 0.5)
os.waitpid(pid, 0)

san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:800] for f in san])
subprocess.run(["chmod", "-R", "u+w", tmp])
shutil.rmtree(tmp, ignore_errors=True)
print("ir: " + ("all tests passed" if not fails else "%d test(s) failed" % fails))
sys.exit(1 if fails else 0)
