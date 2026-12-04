#!/usr/bin/env python3
"""cnotes handoff: a shift's handoff from what the vault already knows: hosts
that are down (or whose name does not resolve), open tickets with their
last entry, tasks due today or before, warranties (and certificates) ending
within --days, configurations and snapshots that changed since this time
yesterday (not a first version, not an older change), and today's work
log; as Markdown, --json, --xlsx, and --save into today's note. Hosts can
be narrowed (names, a folder, #tag) as status does.
From the project root, after `make debug`: python3 tests/test_handoff.py"""
import datetime, json, os, shutil, subprocess, sys, tempfile, zipfile

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
vault = os.path.join(tmp, "vault")
os.makedirs(os.path.join(vault, "hosts"))
conf = os.path.join(tmp, "conf")
open(conf, "w").write("vault = %s\n" % vault)
env = dict(os.environ, CNOTES_CONFIG=conf, HOME=tmp, XDG_STATE_HOME=os.path.join(tmp, "state"),
           LANG="C.UTF-8", LC_ALL="C.UTF-8", ASAN_OPTIONS="log_path=%s/asan" % tmp,
           UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
for k in ("TMUX", "DISPLAY", "WAYLAND_DISPLAY", "CNOTES_VAULT"):
    env.pop(k, None)

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[-900:]))
    fails += 0 if cond else 1

def run(*args):
    p = subprocess.run([cnotes] + list(args), env=env, capture_output=True, text=True,
                       stdin=subprocess.DEVNULL, cwd=tmp)
    return p.returncode, p.stdout, p.stderr

def note(rel, text):
    p = os.path.join(vault, rel)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    open(p, "w").write(text)

now = datetime.datetime.now()
day = lambda n: (now + datetime.timedelta(days=n)).strftime("%Y-%m-%d")
stamp = lambda hours: (now - datetime.timedelta(hours=hours)).strftime("%Y-%m-%d_%H%M%S")

# empty vault first
rc, out, err = run("handoff")
check("an empty vault: every section says none, no Down section without hosts",
      rc == 0 and "### Open tickets (0)\n\nno open tickets" in out and "Down" not in out,
      (out, err))

note("hosts/sw01.md", "---\nhost: 127.0.0.1\nport: 1\nwarranty: %s\nmodel: C9300\n"
     "backup: ios\nsnapshot: disk, routes\ntags: [core]\n---\n" % day(10))
note("hosts/sw02.md", "---\nhost: 127.0.0.1\nport: 1\nwarranty: %s\nbackup: ios\n---\n" % day(200))
note("hosts/old-nas.md", "---\nhost: gone.invalid\n---\n")
note("hosts/fw01.md", "---\nhost: 127.0.0.1\nport: 1\nwarranty: %s\n---\n" % day(-3))
def version(rel, hours, text):
    note("hosts/%s/%s.txt" % (rel, stamp(hours)), text)
version("configs/sw01", 72, "a")              # changed 2 h ago: counts
version("configs/sw01", 2, "b")
version("snapshots/sw01/disk", 48, "a")       # changed 30 h ago: too old
version("snapshots/sw01/disk", 30, "b")
version("snapshots/sw01/routes", 50, "a")     # changed 1 h ago: counts
version("snapshots/sw01/routes", 1, "b")
version("configs/sw02", 3, "first")           # the first one ever: not a change
note("projects/work.md", "- [ ] renew the VPN cert 📅 %s\n- [ ] due today 📅 %s\n"
     "- [ ] next week 📅 %s\n- [x] done already 📅 %s\n" % (day(-1), day(0), day(7), day(-2)))
run("ticket", "4521", "VPN down")
run("ticket", "4522", "printer")
run("log", "--ticket", "4521", "--spent", "20m", "called the user")
run("ticket", "4522", "--close")
run("log", "checked the backups")

rc, out, err = run("handoff")
check("runs", rc == 0, err)
check("down: a name that does not resolve",
      "- [[hosts/old-nas|old-nas]]: its name does not resolve (gone.invalid)" in out, out)
check("  a host that answers (refused) is not down", "sw01 is down" not in out, out)
check("open tickets, with the last entry; a closed one left out",
      "[[tickets/4521|4521]] VPN down" in out and "called the user" in out and
      "4522" not in out, out)
check("tasks: overdue and today, not later, not done",
      "renew the VPN cert (was due %s" % day(-1) in out and "due today (due today" in out and
      "next week" not in out and "done already" not in out, out)
check("ending: a warranty in 10 days and one ended, not one in 200",
      "warranty of [[hosts/sw01|sw01]] ends %s (in 10 days)" % day(10) in out and
      "warranty of [[hosts/fw01|fw01]] ended %s (3 days ago)" % day(-3) in out and
      "sw02" not in out.split("### Ending soon")[1].split("###")[0], out)
ch = out.split("### Changed since yesterday")[1].split("###")[0]
check("changed: sw01's configuration and its routes snapshot",
      "sw01|sw01]]: configuration (`cnotes backup-diff sw01`)" in ch and
      "snapshot routes (`cnotes snapshot-diff sw01 routes`)" in ch, ch)
check("  not a change older than a day, nor a first version",
      "disk" not in ch and "sw02" not in ch and ch.startswith(" (2)"), ch)
check("today's log, with the ticket and the time spent",
      "(20 min) [[tickets/4521|4521]] called the user" in out and "checked the backups" in out,
      out)

rc, out, err = run("handoff", "--days", "5")
check("--days 5: the warranty in 10 days is not ending yet",
      "sw01|sw01]] ends" not in out and "fw01" in out, out)
rc, out, err = run("handoff", "sw01")
check("handoff sw01: only that host's part (tickets and the log still there)",
      "old-nas" not in out and "fw01" not in out and "sw01" in out and "4521" in out, out)
rc, out, err = run("handoff", "#core")
check("handoff #core: by tag", "old-nas" not in out and "sw01" in out, out)

rc, out, err = run("handoff", "--json")
d = json.loads(out) if rc == 0 else {}
check("--json: every section, as lists",
      all(isinstance(d.get(k), list) for k in ("down", "tickets", "tasks", "ending", "changed",
                                                 "log")) and "made" in d, out)
check("  its values", d and d["down"][0]["state"] == "no-name" and
      d["changed"][0]["see"] == "cnotes backup-diff sw01" and d["log"][0]["minutes"] == "20" and
      d["tickets"][0]["id"] == "4521", d)

xl = os.path.join(tmp, "h.xlsx")
rc, out, err = run("handoff", "--xlsx", xl)
names = zipfile.ZipFile(xl).read("xl/workbook.xml").decode() if rc == 0 else ""
check("--xlsx: a sheet per section", rc == 0 and "Handoff changed" in names and
      "Handoff log" in names, (out, err))

rc, out, err = run("handoff", "--save")
daily = os.path.join(vault, now.strftime("%Y-%m-%d") + ".md")
text = open(daily).read() if os.path.exists(daily) else ""
check("--save: into today's note, under ## Handoff HH:MM",
      rc == 0 and "## Handoff %s" % now.strftime("%H:") in text and "### Down (1)" in text and
      "## Log" in text, (out, err, text))
check("  the work log there kept", text.count("called the user") >= 2, text)

san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:2000] for f in san])
shutil.rmtree(tmp, ignore_errors=True)
print("handoff: %s" % ("all passed" if not fails else "%d FAILED" % fails))
sys.exit(1 if fails else 0)
