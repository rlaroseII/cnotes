#!/usr/bin/env python3
"""Change records: cnotes change ID HOSTS opens a change's note (plan,
steps, rollback, checks), keeping each host's configuration (backup:) and
snapshots (snapshot:) first and listing them under ## Before; a host with
neither says so. cnotes change ID --close keeps them again and puts what
changed under ## What changed as diffs (no change said as such), closes it,
and both ends are lines in today's log. cnotes changes lists them. Against
a stand-in ssh whose answers change between the two.
From the project root, after `make debug`: python3 tests/test_change.py"""
import json, os, shutil, subprocess, sys, tempfile, time

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
vault = os.path.join(tmp, "vault")
os.makedirs(os.path.join(vault, "hosts"))
state = os.path.join(tmp, "device")
os.makedirs(state)
fake = os.path.join(tmp, "fake-ssh")
open(fake, "w").write("""#!/bin/sh
for a; do prev=$cmd; cmd=$a; done
host=$prev
case "$cmd" in
  "show running-config") printf 'hostname %%s\\nvlan 10\\n%%s\\nend\\n' "$host" "$(cat %s/extra-$host 2>/dev/null)" ;;
  *) echo "routes of $host"; cat %s/routes-$host 2>/dev/null; true ;;
esac
""" % (state, state))
os.chmod(fake, 0o755)
conf = os.path.join(tmp, "conf")
open(conf, "w").write("vault = %s\nssh_command = %s\n" % (vault, fake))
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

def read(rel):
    try:
        return open(os.path.join(vault, rel)).read()
    except OSError:
        return ""

def note(rel, text):
    open(os.path.join(vault, rel), "w").write(text)

note("hosts/sw01.md", "---\nhost: 10.0.0.1\nbackup: ios\nsnapshot: routes\ntags: [core]\n---\n")
note("hosts/sw02.md", "---\nhost: 10.0.0.2\nbackup: ios\ntags: [core]\n---\n")
note("hosts/web01.md", "---\nhost: 10.0.0.3\n---\n")

rc, out, err = run("change")
check("no id: the usage", rc == 2 and "usage: cnotes change ID HOSTS" in err, err)
rc, out, err = run("change", "CHG1")
check("no hosts: asks which", rc == 2 and "which hosts?" in err, err)
rc, out, err = run("change", "-x", "sw01")
check("an id like an option is refused", rc == 2, (rc, err))
rc, out, err = run("change", "../x", "sw01")
check("an id with a path is refused", rc == 2 and "is not a change's id" in err, err)
rc, out, err = run("change", "CHG1", "nosuch")
check("an unknown host is named", rc == 2 and "'nosuch' is not a host" in err, err)
check("  and nothing made", not os.path.exists(os.path.join(vault, "changes")))

rc, out, err = run("change", "CHG42", "#core", "web01", "--title", "Add VLAN 20")
t = read("changes/CHG42.md")
check("open: the note made", rc == 0 and "opened CHG42 (3 hosts)" in out, (out, err))
check("  its properties", "change: CHG42\n" in t and 'title: "Add VLAN 20"' in t and
      "status: open" in t and "hosts: [sw01, sw02, web01]" in t, t)
check("  plan, steps, rollback, checks", all(h in t for h in ("## Plan", "## Steps\n\n```sh",
      "## Rollback", "## Checks")), t)
check("  the hosts linked", "[[hosts/sw01|sw01]]" in t, t)
before = t.split("## Before")[1] if "## Before" in t else ""
check("  kept before: configurations and the snapshot",
      "- sw01 configuration: hosts/configs/sw01/" in before and
      "- sw01 snapshot routes: hosts/snapshots/sw01/routes/" in before and
      "- sw02 configuration: hosts/configs/sw02/" in before, before)
check("  a host with nothing to keep says so", "- web01: nothing kept" in before, before)
rc, out, err = run("change", "CHG42", "sw01")
check("the same id again: refused", rc == 2 and "exists" in err and "--close" in err, err)
rc, out, err = run("changes")
check("changes: the open one", "CHG42" in out and "open" in out and "Add VLAN 20" in out, out)

open(os.path.join(state, "extra-10.0.0.1"), "w").write("vlan 20\n")
open(os.path.join(state, "routes-10.0.0.1"), "w").write("10.20.0.0/24 via vlan20\n")
time.sleep(1.1)                             # (a new version's name is the second)
rc, out, err = run("change", "CHG42", "sw01", "--close")
check("--close takes no hosts", rc == 2 and "takes its hosts from the note" in err, err)
rc, out, err = run("change", "CHG42", "--close")
t = read("changes/CHG42.md")
check("close: 2 changes found", rc == 0 and "closed CHG42: 2 changes found" in out, (out, err))
wc = t.split("## What changed")[1] if "## What changed" in t else ""
check("  the configuration's diff", "### sw01 configuration\n\n1 line added, 1 removed:" in wc
      and "```diff" in wc and "+vlan 20" in wc, wc)
check("  the snapshot's diff", "### sw01 snapshot routes" in wc and
      "+10.20.0.0/24 via vlan20" in wc, wc)
check("  sw02: no change", "### sw02 configuration\n\nNo change." in wc, wc)
check("  ## After lists the new versions", "## After" in t and
      t.split("## After")[1].split("## What changed")[0].count("hosts/configs/") == 2, t)
check("  status closed, with the time", "status: closed" in t and "\nclosed: " in t, t)
rc, out, err = run("change", "CHG42", "--close")
check("closing again: refused", rc == 2 and "closed already" in err, err)
rc, out, err = run("changes")
check("changes: a closed one not listed", "CHG42" not in out and "no open changes" in out, out)
rc, out, err = run("changes", "--all", "--json")
d = json.loads(out) if rc == 0 else []
check("changes --all --json", d and d[0]["id"] == "CHG42" and d[0]["status"] == "closed" and
      d[0]["hosts"] == "sw01, sw02, web01", out)
day = [f for f in os.listdir(vault) if f.endswith(".md")]
log = read(day[0]) if day else ""
check("both ends in today's log", "change [[changes/CHG42|CHG42]] opened" in log and
      "change [[changes/CHG42|CHG42]] closed (2 changes)" in log, log)

# a host's note gone before the close: said, the rest still compared
run("change", "CHG43", "sw01", "sw02")
os.remove(os.path.join(vault, "hosts", "sw02.md"))
rc, out, err = run("change", "CHG43", "--close")
check("a host gone by the close: named, the others compared",
      rc == 0 and "'sw02' is not a host" in err and "### sw01 configuration" in
      read("changes/CHG43.md"), (out, err))

# a Before line pointing outside the hosts folder is not read
run("change", "CHG44", "sw01")
t = read("changes/CHG44.md")
note("changes/CHG44.md", t.replace("- sw01 configuration: hosts/configs/sw01/",
                                   "- sw01 configuration: ../../etc/x"))
rc, out, err = run("change", "CHG44", "--close")
check("a Before path outside the hosts folder: not read",
      rc == 0 and "A kept version is missing" in read("changes/CHG44.md"), (out, err))

san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:2000] for f in san])
shutil.rmtree(tmp, ignore_errors=True)
print("change: %s" % ("all passed" if not fails else "%d FAILED" % fails))
sys.exit(1 if fails else 0)
