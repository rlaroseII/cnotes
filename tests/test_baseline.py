#!/usr/bin/env python3
"""cnotes baseline and cnotes drift. A stand-in ssh runs the script cnotes
sends (the real one) on this computer, with files of our own put in front of
what it reads for users, ports and packages; and answers made up whole for
the rest: the baseline file, its SHA-256 in the log and the note, a second
one refused without --replace, no drift, drift told and put in the note
once, --last, --accept (what was seen, not what is there now), --quiet,
exit statuses, drift_ignore, several hosts at once with one that cannot be
reached, root and not root, a broken tool, a password asked; `here` by this
computer's name; :baseline and :drift. From the project root, after
`make debug`: python3 tests/test_baseline.py   Needs: pip install pyte"""
import fcntl, glob, hashlib, os, pty, re, select, shutil, struct, subprocess, sys, tempfile, termios, time
import pyte

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
log = os.path.join(tmp, "ssh.log")
ssh = os.path.join(tmp, "fakessh")
# Answers for HOST are in answers/HOST: a file per piece. A host with none
# gets the real script run here (answers/HOST/real; what is in answers/HOST/bin
# takes /usr/local/bin's place), or "Permission denied".
open(ssh, "w").write(r"""#!/bin/sh
echo "$*" >> '%s'
host= ; for a; do case "$a" in *@*) host=${a#*@} ;; esac; last=$a; done
d='%s'/answers/$host
[ -e "$d/real" ] && { sed "s#/usr/local/bin#$d/bin#g" | sh -s; exit; }
case "$last" in sudo*) [ -e "$d/nosudo" ] && { echo "sudo: a password is required" >&2; exit 1; } ;; esac
[ -d "$d" ] || { echo "Permission denied (publickey)." >&2; exit 255; }
tok=$(sed -n "s/^  printf '.n\([0-9a-f]*\) begin.*/\1/p" | head -n 1)
for f in "$d"/*; do
  n=${f##*/}
  printf '\n%%s begin %%s\n' "$tok" "$n"; cat "$f"; printf '\n%%s end %%s\n' "$tok" "$n"
done
""" % (log, tmp))
os.chmod(ssh, 0o755)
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
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[-1500:]))
    fails += 0 if cond else 1
V = os.path.join(tmp, "v")
os.makedirs(os.path.join(V, "hosts", "lab"))
open(os.path.join(V, "Home.md"), "w").write("# Home\n")
def rv(*args):
    p = subprocess.run([cnotes, "--vault", V] + list(args), env=env, capture_output=True, text=True,
                       stdin=subprocess.DEVNULL)
    return p.returncode, p.stdout, p.stderr
def read(rel):
    p = os.path.join(V, rel)
    return open(p).read() if os.path.exists(p) else ""
def host(name, addr, **more):
    open(os.path.join(V, "hosts", name + ".md"), "w").write(
        "---\nhost: root@%s\n%s---\n# %s\n\nMine.\n" % (addr, more.get("extra", ""), name))
def answer(addr, piece, text, ok=True):
    d = os.path.join(tmp, "answers", addr)
    os.makedirs(d, exist_ok=True)
    open(os.path.join(d, piece), "w").write(text + ("=ok\n" if ok else ""))
def bases(key):
    return sorted(glob.glob(os.path.join(V, "hosts", "baselines", key, "2*.txt")))
A, B = "a" * 64, "b" * 64
def machine(addr):
    answer(addr, "id", "0\n\n", ok=False)
    answer(addr, "users", "root\tuid 0, gid 0\nann\tuid 1000, gid 1000\n")
    answer(addr, "listening", "tcp 0.0.0.0:22\tsshd\n")
    answer(addr, "packages", "openssl\t3.1\nprocps\t4\n")
    answer(addr, "files", "/usr/bin/openssl\t%s 755 root:root ok openssl\n/usr/bin/ps\t%s 755 root:root ok procps\n"
           "/etc/hosts\t%s 644 root:root none -\n" % (A, A, A))
for name, addr in (("web01", "10.0.0.1"), ("lab/web02", "10.0.0.2"), ("lab/web03", "10.0.0.3")):
    host(name, addr)
    machine(addr)
host("gone", "10.0.0.9")

# --- the first baseline ------------------------------------------------------
check("no baselines yet: says how", "takes one" in rv("baseline")[1] and rv("drift")[0] == 2)
rc, out, err = rv("drift", "web01")
check("drift with no baseline: 2, and how", rc == 2 and "cnotes baseline web01" in err, (rc, err))
rc, out, err = rv("baseline", "web01")
b = bases("web01")
check("baseline: kept", rc == 0 and len(b) == 1 and "baseline kept in hosts/baselines/web01/" in out, (rc, out, err))
text = open(b[0]).read() if b else ""
sha = hashlib.sha256(text.encode()).hexdigest()
check("  as text: when, as whom, what was read, the facts", text.startswith("# cnotes baseline 1\n# host: web01\n")
      and "# as root: yes\n" in text and "# read: users listening files packages\n" in text and
      "\nlistening\ttcp 0.0.0.0:22\tsshd\n" in text, text)
check("  what could not be read is said", "could not be read there: " in out and "groups" in out, out)
check("  its SHA-256: whole in the note, its start in the log", sha in read("hosts/web01.md") and
      "Mine." in read("hosts/web01.md") and "sha256 " + sha[:16] in read("log.md"), read("hosts/web01.md"))
rc, out, err = rv("baseline", "web01")
check("again: refused, nothing changed", rc == 1 and "--replace" in err and bases("web01") == b, (rc, err))
rc, out, err = rv("drift", "web01")
check("drift, nothing changed: 0, the note left alone", rc == 0 and "no drift since the baseline of " in out and
      "drift" not in read("hosts/web01.md"), (rc, out, err))
check("  drift --quiet: not a word", rv("drift", "web01", "--quiet")[:2] == (0, ""))

# --- drift -------------------------------------------------------------------
answer("10.0.0.1", "users", "root\tuid 0, gid 0\nann\tuid 1000, gid 1000\ntoor\tuid 0, gid 0\n")
answer("10.0.0.1", "listening", "tcp 0.0.0.0:22\tsshd\ntcp 0.0.0.0:4444\tnc\n")
answer("10.0.0.1", "packages", "openssl\t3.2\nprocps\t4\n")
answer("10.0.0.1", "files", "/usr/bin/openssl\t%s 755 root:root ok openssl\n"
       "/usr/bin/ps\t%s 755 root:root differs procps\n/etc/hosts\t%s 644 root:root none -\n" % (B, B, A))
rc, out, err = rv("drift", "web01")
w = read("hosts/web01.md")
check("drift: 1, and what changed", rc == 1 and "web01: 3 changes since the baseline of" in out, (rc, out, err))
check("  as tasks in its note", "- [ ] root by another name: new user `toor`" in w and
      "- [ ] new listening port `tcp 0.0.0.0:4444`: `nc`" in w and
      "- [ ] system file `/usr/bin/ps` changed, and does not match its package `procps`" in w, w)
check("  the update only said", "- 1 package updated: `openssl`" in w and "- 1 file changed with those" in w and
      "[ ] 1 package" not in w, w)
rc, out, err = rv("drift", "web01")
check("again: still 1, told before, not in the note twice", rc == 1 and "all told before" in out and
      read("hosts/web01.md") == w, (rc, out))
check("  --quiet: nothing new, not a word, still 1", rv("drift", "web01", "--quiet")[:2] == (1, ""))
answer("10.0.0.1", "listening", "tcp 0.0.0.0:22\tsshd\ntcp 0.0.0.0:4444\tnc\ntcp 0.0.0.0:5555\tnc\n")
rc, out, err = rv("drift", "web01", "--quiet")
w2 = read("hosts/web01.md")[len(w):]
check("one more: --quiet speaks, the note gets that one", rc == 1 and "5555" in out and "5555" in w2 and
      "4444" not in w2 and "3 told before still stand" in w2, (out, w2))
answer("10.0.0.1", "listening", "tcp 0.0.0.0:22\tsshd\ntcp 0.0.0.0:6666\tnc\n")       # after the look
rc, out, err = rv("drift", "web01", "--last")
check("--last: what was seen, no new look", rc == 1 and "5555" in out and "6666" not in out, out)
check("baseline alone: what there is to review", re.search(r"web01 .*; 4 changes to review", rv("baseline")[1]),
      rv("baseline")[1])
rc, out, err = rv("drift", "web01", "--accept")
nb = open(bases("web01")[-1]).read()
check("--accept: what was seen is the baseline, the old one kept", rc == 0 and len(bases("web01")) == 2 and
      "5555" in nb and "6666" not in nb and "accepted" in out, (rc, out, nb))
rc, out, err = rv("drift", "web01")
check("  what changed after that look is still told", rc == 1 and "new listening port `tcp 0.0.0.0:6666`" in out and
      "no longer listening: `tcp 0.0.0.0:5555`" in out, out)
check("--accept without a host: refused", rv("drift", "--accept")[0] == 2)
rc, out, err = rv("baseline", "web01", "--replace")
check("--replace: says what it takes in", rc == 0 and "takes in 3 changes" in out and len(bases("web01")) == 3, out)
check("  and nothing is left to review", rv("drift", "web01")[0] == 0 and "to review" not in rv("baseline")[1])

# --- the setting -------------------------------------------------------------
open(conf, "a").write("drift_ignore = /etc/hosts\ndrift_ignore = listening udp *\n")
answer("10.0.0.1", "files", "/usr/bin/openssl\t%s 755 root:root ok openssl\n"
       "/usr/bin/ps\t%s 755 root:root differs procps\n/etc/hosts\t%s 644 root:root none -\n" % (B, B, B))
rc, out, err = rv("drift", "web01")
check("drift_ignore: left out, and said", rc == 0 and "left out: 1 change" in out, (rc, out))
check("  shown by config", "drift_ignore" in rv("config")[1])
bad = os.path.join(tmp, "bad")
open(bad, "w").write("drift_ignore = hosts\n")
p = subprocess.run([cnotes, "--vault", V, "list"], env=dict(env, CNOTES_CONFIG=bad), capture_output=True, text=True)
check("  a bad one: refused, with an example", p.returncode != 0 and "/etc/resolv.conf" in p.stderr, p.stderr)

# --- several at once ---------------------------------------------------------
open(log, "w").close()
rc, out, err = rv("baseline", "lab/", "gone")
check("several: those that answer are kept, the one that does not is said", rc == 1 and
      len(bases("lab/web02")) == 1 and len(bases("lab/web03")) == 1 and
      "failed   gone: Permission denied (publickey)." in err, (rc, out, err))
check("  and no baseline for it", not bases("gone"))
rc, out, err = rv("baseline", "all", "--replace", "--no-note")
check("  all, and --no-note: the notes left alone", rc == 1 and
      read("hosts/lab/web02.md").count("baseline taken") == 1, (rc, out, err))
answer("10.0.0.3", "users", "root\tuid 0, gid 0\nann\tuid 0, gid 1000\n")
rc, out, err = rv("drift")
check("drift alone: every machine with a baseline", rc == 1 and "web01: no drift" in out and
      "web02: no drift" in out and "web03: 1 change" in out and "gone" not in out + err, (rc, out, err))
rc, out, err = rv("drift", "all")
check("drift all: those without one left out, and said", rc == 1 and "1 host without a baseline left out" in out,
      (rc, out, err))
check("an unknown #tag: refused", rv("drift", "#nope")[0] == 2)

# --- root, sudo, broken tools ------------------------------------------------
answer("10.0.0.2", "id", "1000\n\n", ok=False)
rc, out, err = rv("drift", "web02")
check("root then, not now: not compared, 2", rc == 2 and "cannot be compared" in err, (rc, out, err))
open(log, "w").close()
answer("10.0.0.2", "id", "0\n\n", ok=False)
rv("baseline", "web02", "--sudo", "--replace")
rv("drift", "web02")
check("--sudo is remembered for drift", open(log).read().count("sudo -n sh -s") == 2, open(log).read())
answer("10.0.0.2", "nosudo", "", ok=False)
rc, out, err = rv("drift", "web02")
check("sudo asks a password: 2, says what to do", rc == 2 and "sudo -n" in err, (rc, err))
os.remove(os.path.join(tmp, "answers", "10.0.0.2", "nosudo"))
answer("10.0.0.2", "id", "0\nawk\n", ok=False)
answer("10.0.0.2", "users", "garbage from a broken tool\n", ok=False)
rc, out, err = rv("drift", "web02")
check("a broken tool: 2, a task, nothing it said believed", rc == 2 and "its own `awk` does not work" in
      read("hosts/lab/web02.md") and "garbage" not in out and "is gone" not in out, (rc, out, err))
check("  not to be accepted", rv("drift", "web02", "--accept")[0] == 2)
rc, out, err = rv("baseline", "web02", "--replace")
check("  nor made a baseline", rc == 1 and "no baseline was taken" in err, (rc, err))

# --- the real script, here ---------------------------------------------------
os.makedirs(os.path.join(tmp, "answers", "10.0.0.7"))
open(os.path.join(tmp, "answers", "10.0.0.7", "real"), "w").close()
# commands that are links to one program elsewhere, by several names (as
# Ubuntu 26.04 has its coreutils and sudo)
cargo, local = os.path.join(tmp, "cargo dir"), os.path.join(tmp, "answers", "10.0.0.7", "bin")
os.makedirs(cargo)
os.makedirs(local)
def program(text):
    open(os.path.join(cargo, "ls"), "w").write(text)      # (the same file: cat changes with it)
    return hashlib.sha256(text.encode()).hexdigest()
first = program("one\n")
os.link(os.path.join(cargo, "ls"), os.path.join(cargo, "cat"))
for n in ("ls", "cat"):
    os.symlink(os.path.join(cargo, n), os.path.join(local, n))
os.symlink("ls", os.path.join(local, "dir"))
os.symlink("/nowhere/at/all", os.path.join(local, "broken"))
rc, out, err = rv("baseline", "root@10.0.0.7")
t = open(bases("10.0.0.7")[0]).read() if bases("10.0.0.7") else ""
check("the real script, for an address: a note made, the facts there", rc == 0 and "made hosts/10.0.0.7" in out and
      "\nusers\troot\tuid 0, " in t and len(re.findall(r"\nfiles\t/usr/bin/\S+\t[0-9a-f]{64} ", t)) > 100,
      (rc, out, err, t[:600]))
env_is = os.path.realpath("/usr/bin/env")
real = hashlib.sha256(open(env_is, "rb").read()).hexdigest()
check("  a file's SHA-256 is right", "\nfiles\t%s\t%s " % (env_is, real) in t, (env_is, real))
got = {n: re.findall(r"\nfiles\t%s\t(\S+) " % re.escape(os.path.join(cargo, n)), t) for n in ("ls", "cat")}
check("  what a command is a link to, elsewhere: each name once, with its SHA-256",
      got == {"ls": [first], "cat": [first]} and "\nfiles\t%s\tlink " % os.path.join(local, "ls") in t, got)
check("  nothing it could not do taken for an answer", "No such file" not in t and "not found" not in t)
rc, out, err = rv("drift", "10.0.0.7")
check("  and no drift a moment later", rc in (0, 1) and "users" not in out and "system file" not in out and
      "cargo dir" not in out, (rc, out, err))
program("two\n")
rc, out, err = rv("drift", "10.0.0.7")
check("  that program changed, its links not: drift", rc == 1 and os.path.join(cargo, "ls") in out and
      os.path.join(cargo, "cat") in out, (rc, out, err))
rc, out, err = rv("baseline", "here", "--no-note")
check("here: by this computer's name, no ssh", rc == 0 and glob.glob(os.path.join(V, "hosts/baselines/here-*/2*.txt")),
      (rc, out, err))
rc, out, err = rv("drift", "web01", "--dry-run")
check("--dry-run: the script, nothing run", rc == 0 and "would run: " in out and "piece files " in out, out[:300])
script = out[out.index("# cnotes: reads"):]
check("  it is good sh", subprocess.run(["sh", "-n"], input=script, text=True).returncode == 0)
for bad in (["baseline", "web01", "--nope"], ["drift", "--jobs", "0"], ["baseline", "-oProxyCommand=x"]):
    check("refused: " + " ".join(bad), rv(*bad)[0] == 2)

# --- in the UI ---------------------------------------------------------------
host("ui01", "10.0.0.4")
machine("10.0.0.4")
ROWS, COLS = 30, 110
pid, fd = pty.fork()
if pid == 0:
    os.execve(cnotes, [cnotes, V], env)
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
def cmd(s, wait=2.0):
    send(":")
    for ch in s:
        send(ch, 0.03)
    send("\r", wait)
drain(1)
send("o")
for ch in "ui01":
    send(ch, 0.03)
send("\r", 0.5)
cmd("baseline")
send("\r", 1)
check(":baseline on a host's note: that host", len(bases("ui01")) == 1 and "the baseline is kept" in bottom(), bottom())
answer("10.0.0.4", "users", "root\tuid 0, gid 0\nann\tuid 1000, gid 1000\nbob\tuid 5, gid 5\n")
cmd("drift")
send("\r", 1)
check(":drift: into its note, and said", "new user `bob`" in read("hosts/ui01.md") and
      "changed since the baseline" in bottom(), bottom())
send("q", 0.5)
send("q", 0.5)
os.waitpid(pid, 0)

san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:800] for f in san])
shutil.rmtree(tmp, ignore_errors=True)
print("baseline: " + ("all tests passed" if not fails else "%d test(s) failed" % fails))
sys.exit(1 if fails else 0)
