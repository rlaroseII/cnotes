#!/usr/bin/env python3
"""The help desk and network tools: cnotes log, ticket, tickets, snip (the
command line and :log, :ticket, :snip in the UI); scan (with a listener on
loopback, and --add); snapshot, snapshots, snapshot-diff (a stand-in ssh);
certs (openssl s_server on loopback); and :runbook on this computer. A
private tmux. From the project root, after `make debug`:
python3 tests/test_helpdesk.py   (needs tmux and openssl)"""
import glob, json, os, re, shutil, socket, subprocess, sys, tempfile, threading, time

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
vault = os.path.join(tmp, "vault")
os.makedirs(os.path.join(vault, "snippets"))
os.makedirs(os.path.join(vault, "hosts"))
conf = os.path.join(tmp, "conf")
clip = os.path.join(tmp, "clip")
fakessh = os.path.join(tmp, "fakessh")
open(fakessh, "w").write('#!/bin/sh\nfor a; do last="$a"; done\ncase "$last" in\n'
                         '  "df -hP") cat %s/df ;;\n  "ip route") echo "default via 10.0.0.1";;\n'
                         '  *) echo "unknown: $last"; exit 3;;\nesac\n' % tmp)
os.chmod(fakessh, 0o755)
open(os.path.join(tmp, "df"), "w").write("Filesystem Size Used\n/dev/sda1 50G 20G\n")
open(conf, "w").write("clipboard = cat > %s\nssh_command = %s\n" % (clip, fakessh))
env = dict(os.environ, TMUX_TMPDIR=os.path.join(tmp, "tmux"), CNOTES_CONFIG=conf,
           XDG_STATE_HOME=os.path.join(tmp, "state"), LANG="C.UTF-8", LC_ALL="C.UTF-8",
           TERM="xterm-256color", ASAN_OPTIONS="log_path=%s/asan" % tmp,
           UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
for k in ("TMUX", "TMUX_PANE", "WAYLAND_DISPLAY", "DISPLAY"):
    env.pop(k, None)
os.makedirs(env["TMUX_TMPDIR"])

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[-700:]))
    fails += 0 if cond else 1

def run(*args, stdin=subprocess.DEVNULL):
    p = subprocess.run([cnotes, "--vault", vault] + list(args), env=env, capture_output=True,
                       text=True, stdin=stdin)
    return p.returncode, p.stdout, p.stderr

def read(rel):
    try:
        return open(os.path.join(vault, rel)).read()
    except OSError:
        return None

def daily():
    files = [f for f in os.listdir(vault) if re.match(r"\d{4}-\d\d-\d\d\.md$", f)]
    return read(files[0]) if files else None

# --- the work log and tickets
rc, out, err = run("log", "called Ann:", "printer offline")
check("log: a line in today's note, under Log", rc == 0 and "logged in" in out and
      re.search(r"## Log\n- \d\d:\d\d called Ann: printer offline\n", daily() or ""), daily())
rc, out, err = run("ticket", "4521", "Printer", "in", "B12")
t = read("tickets/4521.md") or ""
check("ticket: its note, made", rc == 0 and "made tickets/4521.md" in err and
      'ticket: "4521"' in t and "status: open" in t and "# 4521: Printer in B12" in t, (out, err, t))
rc, out, err = run("log", "--ticket", "4521", "--spent", "20m", "replaced the toner")
rc2, out, err = run("log", "--ticket", "4521", "--spent", "1h30m", "swapped the fuser")
t = read("tickets/4521.md") or ""
check("log --ticket --spent: in the ticket, with the date and time spent",
      rc == 0 and rc2 == 0 and re.search(r"- \d{4}-\d\d-\d\d \d\d:\d\d \(20 min\) replaced the "
                                          r"toner", t) and "(1 h 30 min) swapped" in t, t)
check("  and in the day's note, linking the ticket",
      "[[tickets/4521|4521]] replaced the toner" in (daily() or ""), daily())
rc, out, err = run("ticket", "4521")
check("ticket ID: its summary: status, entries, time spent, the timeline", rc == 0 and
      "Ticket 4521: Printer in B12" in out and "2 entries" in out and "1 h 50 min logged" in out
      and "(20 min) replaced the toner" in out, out)
rc, out, err = run("ticket", "4521", "--copy")
check("  --copy: to the clipboard", rc == 0 and "copied the summary" in err and
      (read("../clip") or open(clip).read()).startswith("Ticket 4521"), (err, open(clip).read()))
rc, out, err = run("tickets")
check("tickets: the open ones", rc == 0 and re.search(r"4521\s+open .*1 h 50 min\s+Printer", out),
      out)
rc, out, err = run("log", "--ticket", "4521", "--close", "user confirmed")
rc2, out2, err2 = run("tickets")
rc3, out3, err3 = run("tickets", "--all", "--json")
j = json.loads(out3) if rc3 == 0 else []
check("log --close: closed; tickets leaves it out, --all has it",
      rc == 0 and "status: closed" in read("tickets/4521.md") and "no open tickets" in out2 and
      j and j[0]["status"] == "closed" and j[0]["minutes"] == 110 and
      j[0]["entries"][-1]["text"] == "closed: user confirmed", (out, out2, out3))
rc, out, err = run("ticket", "4521", "--reopen")
check("  --reopen", rc == 0 and "status: open" in read("tickets/4521.md") and
      "reopened" in read("tickets/4521.md"), read("tickets/4521.md"))
rc, out, err = run("ticket", "../etc")
check("a ticket id is letters, digits, . _ -", rc == 2 and "not a ticket id" in err, err)
rc, out, err = run("log", "--spent", "lots", "x")
check("--spent must be a time", rc == 2 and "--spent needs a time" in err, err)
rc, out, err = run("log", "--close", "x")
check("--close needs --ticket", rc == 2 and "give --ticket" in err, err)

# --- snippets
open(os.path.join(vault, "snippets", "Password reset.md"), "w").write(
    "---\ndescription: after a reset\n---\nHi {{user}},\n\nReset for ticket {{ ticket }} on "
    "{{date}}. {{user}} is your login.\n")
rc, out, err = run("snip")
check("snip: the list, with each one's blanks", rc == 0 and
      "Password reset" in out and "user=" in out and "ticket=" in out, out)
rc, out, err = run("snip", "password reset", "user=jdoe", "ticket=4521")
check("snip NAME BLANK=TEXT: filled in (the date too)", rc == 0 and
      out.startswith("Hi jdoe,\n\nReset for ticket 4521 on 20") and "jdoe is your login" in out
      and "{{" not in out, out)
rc, out, err = run("snip", "password reset", "user=jdoe")
check("  a blank not given: says which (not at a terminal)", rc == 2 and
      "the snippet needs ticket=..." in err, err)
rc, out, err = run("snip", "password reset", "user=a", "ticket=b", "--copy")
check("  --copy", rc == 0 and open(clip).read().startswith("Hi a,"), open(clip).read())
rc, out, err = run("snip", "nope")
check("  no such snippet", rc == 1 and "no snippet 'nope'" in err, err)

# --- scan: a listener on loopback, a vnc-like port
srv = socket.socket()
srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(("127.0.0.1", 5907))
srv.listen(16)
def serve():
    while True:
        try:
            c, _ = srv.accept()
            c.close()
        except OSError:
            return
threading.Thread(target=serve, daemon=True).start()
rc, out, err = run("scan", "127.0.0.0/30", "--ports", "5907,1")
check("scan: who answers, on which ports", rc == 0 and re.search(r"127\.0\.0\.1\s+vnc 5907", out)
      and "2 of 2 answer" in out, out + err)
rc, out, err = run("scan", "127.0.0.0/30", "--ports", "5907", "--json")
j = json.loads(out) if rc == 0 else []
check("  --json", j and j[0]["address"] == "127.0.0.1" and j[0]["open"][0]["service"] == "vnc",
      out)
rc, out, err = run("scan", "127.0.0.1/32", "--ports", "5907", "--add", "--folder", "found")
h = read("hosts/found/127.0.0.1.md") or ""
check("  --add: a host note, its session from the port", rc == 0 and "protocol: vnc" in h and
      "host: 127.0.0.1" in h and "port: 5907" in h, (out, err, h))
rc, out, err = run("scan", "10.0.0.0/8")
check("  a /16 at most", rc == 2 and "a /16" in err, err)
srv.close()

# --- snapshots
open(os.path.join(vault, "hosts", "web01.md"), "w").write(
    "---\nhost: web01\nsnapshot: disk, routes\n---\n# web01\n")
rc, out, err = run("snapshot", "web01")
check("snapshot: each named one kept, the first time", rc == 0 and "kept     web01 disk" in out
      and "kept     web01 routes" in out, out + err)
time.sleep(1.1)
open(os.path.join(tmp, "df"), "w").write("Filesystem Size Used\n/dev/sda1 50G 30G\n")
rc, out, err = run("snapshot", "web01")
check("  again: only what changed is kept", rc == 0 and "changed  web01 disk changed: +1 -1" in out
      and "same     web01 routes" in out, out)
rc, out, err = run("snapshot-diff", "web01", "disk")
check("snapshot-diff: what changed", rc == 0 and "-/dev/sda1 50G 20G" in out and
      "+/dev/sda1 50G 30G" in out, out)
rc, out, err = run("snapshots", "web01")
check("snapshots: the kept ones", rc == 0 and "disk (2 kept)" in out and "routes (1 kept)" in out,
      out)
check("  the note lists them", "## Snapshots" in read("hosts/web01.md") and
      "disk changed: +1 -1 lines" in read("hosts/web01.md"), read("hosts/web01.md"))
open(os.path.join(vault, "hosts", "web02.md"), "w").write(
    "---\nhost: web02\nsnapshot: ../etc, bogus\n---\n")
rc, out, err = run("snapshot", "web02")
check("  a name that is not a profile, or not a name: skipped, said", rc == 1 and
      "no snapshot '../etc'" in out and "no snapshot 'bogus'" in out, out)

# --- certs
if shutil.which("openssl"):
    key, crt = os.path.join(tmp, "k.pem"), os.path.join(tmp, "c.pem")
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", key,
                    "-out", crt, "-days", "10", "-subj", "/CN=localhost"],
                   capture_output=True)
    sv = subprocess.Popen(["openssl", "s_server", "-accept", "18443", "-cert", crt, "-key", key,
                           "-quiet"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                          stdin=subprocess.PIPE)
    time.sleep(1)
    open(os.path.join(vault, "hosts", "tls.md"), "w").write(
        "---\nhost: localhost\ncert: 18443\n---\n# tls\n")
    rc, out, err = run("certs", "tls")
    check("certs: when it ends, and soon (within 30 days)", rc == 1 and
          re.search(r"soon\s+localhost:18443\s+ends \d{4}-\d\d-\d\d \(9 days\)", out), out + err)
    n = read("hosts/tls.md")
    check("  a renewal task in the host's note", "## Certificates" in n and
          "- [ ] Renew the certificate for localhost:18443: it ends" in n, n)
    rc, out, err = run("certs", "tls")
    check("  once", read("hosts/tls.md").count("Renew the certificate") == 1, read("hosts/tls.md"))
    rc, out, err = run("certs", "tls", "--days", "5", "--json")
    j = json.loads(out) if out.startswith("[") else []
    check("  --days 5: fine; --json", rc == 0 and j and j[0]["state"] == "ok" and
          j[0]["days"] == 9, out)
    rc, out, err = run("certs", "tls", "--ports", "18444")
    check("  nothing there: said", rc == 1 and "failed" in out and "no certificate" in out, out)
    sv.kill()
else:
    print("certs: openssl not installed, skipped")

# --- the UI: :log in a ticket, :ticket, :snip, :runbook
open(os.path.join(vault, "Patch.md"), "w").write(
    "# Patch\n\n```sh\necho one > %s/one\n```\n\n```yaml\nnot: a step\n```\n\n```bash\n"
    "echo two\n```\n\n```sh\necho three\n```\n" % tmp)

def tm(*a):
    return subprocess.run(["tmux"] + list(a), env=env, capture_output=True, text=True).stdout

def keys(*k, wait=0.4):
    for x in k:
        tm("send-keys", "-t", "h", "--", x)
        time.sleep(wait)

def typed(s, wait=0.4):
    tm("send-keys", "-t", "h", "-l", s)
    time.sleep(wait)

def screen():
    return tm("capture-pane", "-p", "-t", "h")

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

tm("new-session", "-d", "-s", "h", "-x", "130", "-y", "34", cnotes, "--vault", vault)
wait_for(lambda: "Notes" in screen(), 6)
keys("o")
typed("4521")
keys("Enter")
keys(":")
typed("log called back: all good")
keys("Enter", wait=1.2)
t = read("tickets/4521.md")
check(":log in a ticket's note: to that ticket", t and "called back: all good" in t and
      "[[tickets/4521|4521]] called back" in (daily() or ""), (status(), t))
keys(":")
typed("snip password reset user=ann ticket=9")
keys("Enter", wait=1.2)
check(":snip: filled in, copied", "copied password" in status() and
      open(clip).read().startswith("Hi ann,"), (status(), open(clip).read()))
keys(":")
typed("ticket 777 VPN down")
keys("Enter", wait=1.2)
check(":ticket: made, its summary shown", read("tickets/777.md") is not None and
      "Ticket 777: VPN down" in screen(), screen()[-500:])
keys("q", wait=0.5)
keys("o")
typed("patch")
keys("Enter")
keys(":")
typed("runbook")
keys("Enter", wait=0.8)
s = screen()
check(":runbook: the first step, in a box, on this computer",
      "Runbook: step 1 of 3, on this computer" in s and "$ echo one" in s and
      "s  skip it" in s, s)
keys("y", wait=1.5)
check("  y runs it with the terminal", wait_for(lambda: "Enter: back to cnotes" in screen()) and
      os.path.exists(os.path.join(tmp, "one")), screen())
keys("Enter", wait=1.0)
check("  then the next step (the yaml block is not one)", "step 2 of 3" in screen() and
      "$ echo two" in screen(), screen())
keys("s", wait=0.6)
check("  s skips it", "step 3 of 3" in screen(), screen())
keys("Escape", wait=1.0)
p = read("Patch.md")
check("  Esc stops; the run is recorded in the note",
      re.search(r"## Run \d{4}-\d\d-\d\d \d\d:\d\d–\d\d:\d\d, on this computer: 1 of 3 done "
                r"\(stopped\)", p) and re.search(r"- \[x\] \d\d:\d\d step 1: `echo one", p) and
      "- [ ] step 2: `echo two` (skipped)" in p and "- [ ] step 3: `echo three` (not run)" in p, p)
check("  and says so", "runbook: 1 of 3 done" in status(), status())
keys(":")
typed("runbook")
keys("Enter", wait=0.8)
check(":runbook again: the steps, not the output it kept", "step 1 of 3" in screen(), screen())
keys("Escape", wait=0.8)
tm("kill-server")
time.sleep(0.4)

reports = glob.glob(os.path.join(tmp, "asan*")) + glob.glob(os.path.join(tmp, "ubsan*"))
check("no sanitizer reports", not reports, [open(f).read()[:400] for f in reports])
shutil.rmtree(tmp, ignore_errors=True)
print("helpdesk: all tests passed" if not fails else "helpdesk: %d test(s) failed" % fails)
sys.exit(1 if fails else 0)
