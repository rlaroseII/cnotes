#!/usr/bin/env python3
"""The network tools: cnotes subnet (IPv4, IPv6, a netmask, --split,
--json, mistakes), :subnet in the UI, and ! with no session open, which
runs a note's command block on this computer: the box asks first, the
output shows as it comes and lands at the end of the note with secrets
hidden, Ctrl-C stops a command (and the note says so), and local_run = off
turns it off. A private tmux. From the project root, after `make debug`:
python3 tests/test_nettools.py   (needs tmux)"""
import glob, json, os, shutil, subprocess, sys, tempfile, time

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
vault = os.path.join(tmp, "vault")
os.makedirs(vault)
conf = os.path.join(tmp, "conf")
open(conf, "w").write("")
env = dict(os.environ, TMUX_TMPDIR=os.path.join(tmp, "tmux"), CNOTES_CONFIG=conf,
           XDG_STATE_HOME=os.path.join(tmp, "state"), LANG="C.UTF-8", LC_ALL="C.UTF-8",
           TERM="xterm-256color", ASAN_OPTIONS="log_path=%s/asan" % tmp,
           UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
env.pop("TMUX", None)
os.makedirs(env["TMUX_TMPDIR"])

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[:500]))
    fails += 0 if cond else 1

def run(*args):
    p = subprocess.run([cnotes] + list(args), env=env, capture_output=True, text=True)
    return p.returncode, p.stdout, p.stderr

# --- cnotes subnet: no vault needed (run from an empty folder)
rc, out, err = run("subnet", "10.20.1.5/22")
check("subnet: the network, mask, broadcast and hosts", rc == 0 and
      "network     10.20.0.0/22" in out and "netmask     255.255.252.0" in out and
      "wildcard    0.0.3.255" in out and "broadcast   10.20.3.255" in out and
      "hosts       10.20.0.1 - 10.20.3.254" in out and "1022 (of 1024" in out and
      "private (RFC 1918)" in out, out + err)
rc, out, err = run("subnet", "10.20.1.5", "255.255.252.0")
check("  a netmask as its own word", rc == 0 and "10.20.0.0/22" in out, out + err)
rc, out, err = run("subnet", "192.168.1.0/31", "8.8.8.8", "100.64.0.0/10")
check("  /31 (point-to-point), a bare address, carrier-grade NAT", rc == 0 and
      "RFC 3021" in out and "8.8.8.8/32" in out and "1 (a single host)" in out and
      "public" in out and "carrier-grade NAT" in out, out)
rc, out, err = run("subnet", "10.0.0.0/22", "--split", "24")
check("  --split 24: each /24 with its hosts", rc == 0 and "4 subnets of /24" in out and
      "10.0.3.0/24          10.0.3.1 - 10.0.3.254" in out, out)
rc, out, err = run("subnet", "10.0.0.0/8", "--split", "/30")
check("  a long split stops at 1024 and says how many more", rc == 0 and
      "4194304 subnets of /30" in out and "and 4193280 more" in out, out[-300:])
rc, out, err = run("subnet", "2001:db8::1/48", "--split", "64")
check("  IPv6: first, last, how many, kind", rc == 0 and "2001:db8::/48" in out and
      "2001:db8:0:ffff:ffff:ffff:ffff:ffff" in out and "65536 /64 networks" in out and
      "documentation (RFC 3849)" in out and "2001:db8:0:3ff::/64" in out, out[:900])
rc, out, err = run("subnet", "fe80::1%eth0/64", "10.1.2.3/24", "--json")
try:
    j = json.loads(out)
except ValueError:
    j = None
check("  --json: one object each", rc == 0 and j and j[0]["kind"] == "link-local" and
      j[1]["network"] == "10.1.2.0" and j[1]["broadcast"] == "10.1.2.255" and
      j[1]["usable"] == "254" and j[1]["prefix"] == 24, out)
rc, out, err = run("subnet", "10.0.0.0/33", "1.2.3", "10.0.0.1", "255.0.255.0")
check("  mistakes say what is wrong, exit 2", rc == 2 and "'33' is not a prefix length" in err
      and "'1.2.3' is not an IPv4 or IPv6 address" in err and
      "'255.0.255.0' is not a netmask" in err, (rc, err))
rc, out, err = run("subnet", "10.0.0.0/24", "--split", "16")
check("  a split must be longer", rc == 2 and "longer prefix than /24" in err, err)
rc, out, err = run("subnet")
check("  with nothing: how to use it", rc == 2 and "cnotes subnet 10.20.1.5/22" in err, err)

# --- the UI
open(os.path.join(vault, "Checks.md"), "w").write(
    "# Checks\n\n```sh\n$ echo hello from here\nprintf 'password: hunter2\\n'\npwd\n"
    "printf '\\033[1mbold\\033[0m 10%%\\r100%%\\n'\nseq 1 1000\n```\n\n"
    "```sh\nsleep 30\necho not reached\n```\n")

def tm(*a):
    return subprocess.run(["tmux"] + list(a), env=env, capture_output=True, text=True).stdout

def keys(*k, wait=0.35):
    for x in k:
        tm("send-keys", "-t", "q", "--", x)
        time.sleep(wait)

def screen():
    return tm("capture-pane", "-p", "-t", "q")

def status():
    lines = [l for l in screen().split("\n") if l.strip()]
    return lines[-1].strip() if lines else ""

def wait_for(cond, secs=5):
    end = time.time() + secs
    while time.time() < end:
        if cond():
            return True
        time.sleep(0.15)
    return False

def note():
    return open(os.path.join(vault, "Checks.md")).read()

def start():
    tm("kill-server")
    time.sleep(0.2)
    tm("new-session", "-d", "-s", "q", "-x", "130", "-y", "30", cnotes, "--vault", vault)
    wait_for(lambda: "Notes" in screen(), 6)

start()
keys(":")
tm("send-keys", "-t", "q", "-l", "subnet 172.16.5.0/20")
keys("Enter", wait=1.5)
check(":subnet shows it in a box", wait_for(lambda: "172.16.0.0/20" in screen() and
                                            "255.255.240.0" in screen()), screen())
keys("Escape", wait=0.5)

keys("Right", "j", "j", "j", wait=0.15)            # the bar on the first block
keys("!", wait=0.5)
s = screen()
check("! with no session: the box says this computer", "Run on this computer?" in s and
      "$ echo hello from here" in s and "Ctrl-C stops" in s, s)
keys("n", wait=0.4)
check("  any other key: not run", "not run" in status() and "## " not in note(), status())
keys("!", "y", wait=0.3)
check("  y runs it with the terminal, the output as it comes",
      wait_for(lambda: "Enter: back to cnotes" in screen()) and "\n1000\n" in screen() and
      "exit 0" in screen(), screen())
keys("Enter", wait=1.0)
t = note()
check("  the output goes at the end of the note, under a dated heading",
      "on this computer (exit 0)" in t and "$ echo hello from here\nhello from here\n" in t
      and vault in t, t)
check("  secrets hidden, as in captures", "hunter2" not in t.split("## ")[1] and "password: [redacted]" in t, t)
out = t.split("## ")[1]
check("  colours and progress meters cleaned up", "\n100%\n$ seq" in out and "\nbold" not in out and
      "\x1b" not in out, out[-200:])
check("  a long output keeps its first and last 200 lines", "lines left out" in out and
      "\n1000\n" in out and "\n500\n" not in out and "\n150\n" in out, out[-300:])
check("  back in cnotes, saying so", wait_for(lambda: "(exit 0): the output is at the end"
                                              in status()), status())

keys("g", wait=0.3)                                 # the bar on the sleep block
for _ in range(11):
    keys("j", wait=0.1)
keys("!", wait=0.5)
check("  the second block", "$ sleep 30" in screen(), screen())
keys("y", wait=1.5)
keys("C-c", wait=1.0)
check("  Ctrl-C stops it (and not cnotes)", wait_for(lambda: "stopped" in screen()) and
      "Enter: back to cnotes" in screen(), screen())
keys("Enter", wait=1.0)
t = note()
check("  the note says it was stopped, and what did not run did not",
      "on this computer (stopped)" in t and "not reached\n" not in t.split("(stopped)")[1], t)
check("  cnotes is still running", "Notes" in screen(), screen())
keys("q", wait=0.6)

open(conf, "w").write("local_run = off\n")
start()
keys("Right", "j", "j", "j", wait=0.15)
keys("!", wait=0.5)
check("local_run = off: ! says so", "is turned off (local_run = off)" in status(), status())
tm("kill-server")
time.sleep(0.4)

reports = glob.glob(os.path.join(tmp, "asan*")) + glob.glob(os.path.join(tmp, "ubsan*"))
check("no sanitizer reports", not reports, [open(f).read()[:400] for f in reports])
shutil.rmtree(tmp, ignore_errors=True)
print("nettools: all tests passed" if not fails else "nettools: %d test(s) failed" % fails)
sys.exit(1 if fails else 0)
