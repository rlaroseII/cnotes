#!/usr/bin/env python3
"""cnotes harden. A stand-in ssh answers for made-up machines, or runs the
real script here: what is to be fixed as tasks in the note's own part, the
fix in that system's words, ticked when fixed and open again when it is
back, --accept into the note's properties, the note's own text left alone,
several at once with one down, --quiet, exit statuses, root and not, a
broken tool, a Lynis report, `here`, harden checks, harden alone, and
:harden. From the project root, after `make debug`:
python3 tests/test_harden.py   Needs: pip install pyte"""
import fcntl, os, pty, re, select, shutil, socket, struct, subprocess, sys, tempfile, termios, time
import pyte

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
log = os.path.join(tmp, "ssh.log")
ssh = os.path.join(tmp, "fakessh")
open(ssh, "w").write(r"""#!/bin/sh
echo "$*" >> '%s'
host= ; for a; do case "$a" in *@*) host=${a#*@} ;; esac; last=$a; done
d='%s'/answers/$host
[ -e "$d/real" ] && exec sh -s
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
def host(name, addr):
    open(os.path.join(V, "hosts", name + ".md"), "w").write(
        "---\nhost: root@%s\ntags: [srv]\n---\n# %s\n\nMine.\n" % (addr, name))
def answer(addr, piece, text, ok=True):
    d = os.path.join(tmp, "answers", addr)
    os.makedirs(d, exist_ok=True)
    open(os.path.join(d, piece), "w").write(text + ("=ok\n" if ok else ""))
GOOD_SSH = ("there\tyes\nrunning\tyes\ndropin\tyes\nport\t22\npermitrootlogin\twithout-password\n"
            "passwordauthentication\tno\nkbdinteractiveauthentication\tno\nusepam\tyes\npermitemptypasswords\tno\n"
            "x11forwarding\tno\nciphers\taes256-ctr\nauthenticationmethods\tany\nsettings\tread\n")
def machine(addr):
    answer(addr, "id", "0\n\n", ok=False)
    answer(addr, "system", "id\trhel\nlike\tfedora\nsystemd\tyes\n")
    answer(addr, "sshd", GOOD_SSH)
    answer(addr, "firewall", "firewalld\trunning\nzone public\tdefault\nall\tread\n")
    answer(addr, "access", "selinux\tEnforcing\nselinux-config\tenforcing\ncrypto\tDEFAULT\n")
    answer(addr, "accounts", "shadow\tread\n")
    answer(addr, "sudo", "")
    answer(addr, "keys", "")
    answer(addr, "modes", "secret /etc/shadow\t0 root root\n")
    answer(addr, "files", "")
    answer(addr, "kernel", "kernel/randomize_va_space\t2\nnet/ipv4/conf/all/accept_source_route\t0\n")
    answer(addr, "upkeep", "clock\tchronyd\nlogs\trsyslog\naudit\trunning\n")
    answer(addr, "ports", "tcp 22\t0.0.0.0 sshd\n")
    answer(addr, "lynis", "")
for name, addr in (("web01", "10.0.0.1"), ("lab/web02", "10.0.0.2"), ("lab/web03", "10.0.0.3")):
    host(name, addr)
    machine(addr)
host("gone", "10.0.0.9")

# --- one machine -------------------------------------------------------------
check("harden checks: each with its level", rv("harden", "checks")[1].count("\n") == 26 and
      re.search(r"^firewall +high ", rv("harden", "checks")[1], re.M), rv("harden", "checks")[1])
check("harden alone, before any: says how", "no host checked yet" in rv("harden")[1])
rc, out, err = rv("harden", "web01")
w = read("hosts/web01.md")
check("all as it should be: 0", rc == 0 and "web01: 26 as they should be, 0 to fix" in out, (rc, out, err))
check("  a part of the note, its own text kept", "Mine.\n\n<!-- cnotes:harden -->\n## Hardening\n\nChecked " in w and
      w.endswith("<!-- /cnotes:harden -->\n") and "- [ ]" not in w, w)
answer("10.0.0.1", "sshd", GOOD_SSH.replace("without-password", "yes").replace("passwordauthentication\tno", "passwordauthentication\tyes"))
answer("10.0.0.1", "firewall", "all\tread\n")
answer("10.0.0.1", "ports", "tcp 6379\t0.0.0.0 redis-server\n")
rc, out, err = rv("harden", "web01")
w = read("hosts/web01.md")
check("three things wrong, and one more: 1", rc == 1 and "4 to fix" in out, (rc, out, err))
check("  the worst first, each with what was found and how to fix it", out.index("ssh-root-login") <
      out.index("firewall)") < out.index("open-databases") < out.index("ssh-passwords") and
      "Found: `PermitRootLogin yes`" in out and "Fix: `sudo systemctl enable --now firewalld`" in out, out)
check("  as tasks in the note", w.count("- [ ] ") == 4 and
      "- [ ] Turn on a firewall (`firewall`, high)\n  - Found: nothing filters" in w and "\n  - Fix: " in w, w)
check("  one part, not two", w.count("## Hardening") == 1 and "Mine." in w)
check("  cnotes tasks has them", "Turn on a firewall" in rv("tasks")[1], rv("tasks")[1])
check("  the log", re.search(r"\| harden web01: 21 as they should be, 4 to fix \| exit 1", read("log.md")), read("log.md"))
check("--quiet, nothing new: not a word, still 1", rv("harden", "web01", "--quiet")[:2] == (1, ""))
answer("10.0.0.1", "firewall", "firewalld\trunning\nzone public\tdefault\nall\tread\n")
answer("10.0.0.1", "upkeep", "logs\trsyslog\naudit\trunning\n")
rc, out, err = rv("harden", "web01", "--quiet")
w = read("hosts/web01.md")
check("one fixed, one new: --quiet speaks", rc == 1 and re.search(r"\(clock\)  \(new\)", out) and
      "(open-databases)  (new)" not in out, out)
check("  the fixed one ticked, with the day", re.search(r"- \[x\] Turn on a firewall \(`firewall`, high\): fixed \d{4}-\d\d-\d\d\n", w), w)
answer("10.0.0.1", "firewall", "all\tread\n")
open(os.path.join(V, "hosts", "web01.md"), "w").write(w.replace("- [ ] Keep the clock", "- [x] Keep the clock") + "\nAfter it.\n")
rc, out, err = rv("harden", "web01")
w = read("hosts/web01.md")
check("back again, and one ticked by hand: open, and said", "(`firewall`, high): it is back" in w and
      "(`clock`, medium): it was ticked, but it is still so" in w, w)
check("  what is after the part stays", w.endswith("<!-- /cnotes:harden -->\n\nAfter it.\n"), w[-300:])

# --- accepting ---------------------------------------------------------------
rc, out, err = rv("harden", "web01", "--accept", "ssh-passwords,open-databases")
w = read("hosts/web01.md")
check("--accept: in the note's properties, no longer a task", "harden_accept: [ssh-passwords, open-databases]\n" in w and
      "(`ssh-passwords`, medium)" not in w and "2 accepted" in out, (out, w))
check("  and said each time", "Accepted here, so not to be fixed: `open-databases`, `ssh-passwords`." in w, w)
rc, out, err = rv("harden", "web01")
check("  kept for the next run", "2 accepted" in out and "accepted there: open-databases ssh-passwords" in out, out)
check("  tags and host kept", "host: root@10.0.0.1\ntags: [srv]\n" in read("hosts/web01.md"))
check("--accept of no check: refused", rv("harden", "web01", "--accept", "nope")[0] == 2)
check("--accept with no host: refused", rv("harden", "--accept", "clock")[0] == 2)
check("--accept with --no-note: refused", rv("harden", "web01", "--no-note", "--accept", "clock")[0] == 2)
w = read("hosts/web01.md")
open(os.path.join(V, "hosts", "web01.md"), "w").write(w.replace("[ssh-passwords,", "[ssh-pasword,"))
rc, out, err = rv("harden", "web01")
check("a misspelt one in the note: said, not taken for one", "'ssh-pasword', which is not a check" in err and
      "1 accepted" in out, (out, err))

# --- several -----------------------------------------------------------------
answer("10.0.0.3", "access", "selinux\tPermissive\nselinux-config\tenforcing\n")
rc, out, err = rv("harden", "lab/", "gone")
check("several: each in short, the one that is down said, 2", rc == 2 and "web02: 26 as they should be" in out and
      "(mandatory-access)" in out and "Fix:" not in out and "failed   gone: Permission denied" in err, (rc, out, err))
check("  each its own note", "setenforce 1" in read("hosts/lab/web03.md") and "- [ ]" not in read("hosts/lab/web02.md"))
rc, out, err = rv("harden")
check("harden alone: how each stood", re.search(r"^web03 +\d{4}-.*1 to fix", out, re.M) and "gone" not in out, out)
check("#tag", rv("harden", "#srv", "--quiet")[0] == 2)

# --- without root, broken, Lynis ---------------------------------------------
answer("10.0.0.2", "id", "1000\n\n", ok=False)
answer("10.0.0.2", "sshd", "there\tyes\nrunning\tyes\n")
rc, out, err = rv("harden", "web02")
check("without root: what it could not see is not known, never passed", rc == 0 and "(without root)" in out and
      "not known without root (--sudo):" in out and "ssh-passwords" in out and "Checked" in read("hosts/lab/web02.md") and
      "without root" in read("hosts/lab/web02.md"), (rc, out))
answer("10.0.0.2", "id", "0\nawk\n", ok=False)
before = read("hosts/lab/web02.md")
rc, out, err = rv("harden", "web02")
check("a broken tool: 2, said, the note left alone", rc == 2 and "its own awk does not work" in err and
      read("hosts/lab/web02.md") == before, (rc, out, err))
machine("10.0.0.2")
answer("10.0.0.2", "lynis", "there\tyes\nreport\tread\nreport_datetime_start\t2026-12-22 14:00:00\nhardening_index\t63\n"
       "warning[]\tAUTH-9308|No password set|-|-|\n" + "".join("suggestion[]\tKRNL-%d|Do this|-|-|\n" % i for i in range(14)))
rc, out, err = rv("harden", "web02")
w = read("hosts/lab/web02.md")
check("Lynis: its warnings as tasks, its suggestions not, and not all", "- [ ] `No password set` (AUTH-9308)" in w and
      w.count("(KRNL-") == 10 and "- and 4 more, in `/var/log/lynis-report.dat`" in w and "index 63" in out, (out, w))
answer("10.0.0.2", "lynis", "there\tyes\n")
rv("harden", "web02")
check("  there with no report: how to make one", "sudo lynis audit system" in read("hosts/lab/web02.md"))

# --- the real script ---------------------------------------------------------
os.makedirs(os.path.join(tmp, "answers", "10.0.0.7"))
open(os.path.join(tmp, "answers", "10.0.0.7", "real"), "w").close()
rc, out, err = rv("harden", "root@10.0.0.7", "--sudo")
t = read("hosts/10.0.0.7.md")
check("the real script, for an address: a note made, checks made", rc in (0, 1) and "made hosts/10.0.0.7" in out and
      "Checked " in t and int(re.search(r": (\d+) as ", out).group(1)) >= 1, (rc, out, err))
check("  asked for with sudo", "root@10.0.0.7 sudo -n sh -s" in open(log).read())
check("  no password's hash in it", not re.search(r"\$[1-9y]\$", t + out), t)
rc, out, err = rv("harden", "here", "--no-note")
check("here: no ssh, --no-note", rc in (0, 1) and "this computer: " in out and "under Hardening" not in out, (rc, out, err))
name = socket.gethostname()
check("here, --accept with no note for this computer: says what to do", rv("harden", "here", "--accept", "clock")[0] == 2)
open(os.path.join(V, "hosts", name + ".md"), "w").write("---\nhost: localhost\n---\n# me\n")
rc, out, err = rv("harden", "here", "--accept", "clock")
check("here, with a note by this computer's name: in that note", "## Hardening" in read("hosts/%s.md" % name) and
      "harden_accept: [clock]" in read("hosts/%s.md" % name), (rc, out, err))
rc, out, err = rv("harden", "web01", "--dry-run")
script = out[out.index("# cnotes: reads"):]
check("--dry-run: the script, good sh, nothing run", rc == 0 and "would run: " in out and
      subprocess.run(["sh", "-n"], input=script, text=True).returncode == 0)
for bad in (["web01", "--nope"], ["--jobs", "0"], ["-oProxyCommand=x"], ["#nope"]):
    check("refused: " + " ".join(bad), rv("harden", *bad)[0] == 2)

# --- in the UI ---------------------------------------------------------------
host("ui01", "10.0.0.4")
machine("10.0.0.4")
answer("10.0.0.4", "firewall", "all\tread\n")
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
drain(1)
send("o")
for ch in "ui01":
    send(ch, 0.03)
send("\r", 0.5)
send(":")
for ch in "harden":
    send(ch, 0.03)
send("\r", 2)
screen = "\n".join(scr.display)
send("\r", 1)
check("something to fix is an answer, not a failure", "Done. Press Enter" in screen and "did not work" not in screen, screen)
check(":harden on a host's note: into it, and said", "- [ ] Turn on a firewall" in read("hosts/ui01.md") and
      "under Hardening" in bottom(), bottom())
send("q", 0.5)
send("q", 0.5)
os.waitpid(pid, 0)

san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:800] for f in san])
shutil.rmtree(tmp, ignore_errors=True)
print("harden: " + ("all tests passed" if not fails else "%d test(s) failed" % fails))
sys.exit(1 if fails else 0)
