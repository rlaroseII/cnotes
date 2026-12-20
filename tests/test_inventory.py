#!/usr/bin/env python3
"""The host inventory, end to end: cnotes import (ssh-config, csv, ansible,
nmap, --update, --dry-run), status (up, closed, no such name, serial; the
exit status; --tsv, --json; when each last answered), inventory (--csv
back into import), fanout and backup with a stand-in ssh (output into the
notes, timeouts, skipped hosts, redaction, profiles, diffs), and the
Sessions view: up or DOWN beside each host, its model and site, the check
turned off, and the : commands. A private home, tmux and state folder.
From the project root, after `make debug`: python3 tests/test_inventory.py
(the Sessions part needs tmux)"""
import json, os, shutil, socket, subprocess, sys, tempfile, threading, time

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp(dir="/tmp" if os.path.isdir("/tmp") else None)
vault = os.path.join(tmp, "v")
os.makedirs(vault)
conf = os.path.join(tmp, "config")
fake = os.path.join(tmp, "fakessh")
extra = os.path.join(tmp, "extra")
open(fake, "w").write("""#!/bin/sh
# ssh's stand-in: the last argument is the command, the one before the host
for a; do prev=$cmd; cmd=$a; done
host=$prev
case "$host" in
  *bad*) echo "ssh: connect to host $host port 22: Connection refused" >&2; exit 255 ;;
  *slow*) sleep 30 ;;
esac
case "$cmd" in
  "show running-config")
    printf 'Building configuration...\\r\\nCurrent configuration : %s bytes\\r\\n!\\r\\nhostname %s\\r\\n%s\\r\\nsnmp-server community password: hunter2 RO\\r\\nend\\r\\n%s#' "$$" "$host" "$(cat EXTRA 2>/dev/null)" "$host" ;;
  "show version") echo "version of $host" ;;
  *) echo "on $host: $cmd"; echo "args: $*" ;;
esac
""".replace("EXTRA", extra))
os.chmod(fake, 0o755)
open(conf, "w").write("ssh_command = %s\n" % fake)
env = dict(os.environ, HOME=tmp, XDG_STATE_HOME=os.path.join(tmp, "state"), CNOTES_CONFIG=conf,
           LANG="C.UTF-8", LC_ALL="C.UTF-8", TERM="xterm-256color",
           TMUX_TMPDIR=os.path.join(tmp, "tmux"), CNOTES_SYSCONFDIR=os.path.join(tmp, "etc"),
           ASAN_OPTIONS="log_path=%s/asan" % tmp, UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
for k in ("TMUX", "TMUX_PANE", "CNOTES_VAULT", "XDG_CONFIG_HOME"):
    env.pop(k, None)
os.makedirs(env["TMUX_TMPDIR"])

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[-900:]))
    fails += 0 if cond else 1

def run(*args, stdin=None):
    r = subprocess.run([cnotes, "--vault", vault] + list(args), env=env, capture_output=True,
                       text=True, input=stdin, timeout=120)
    return r.returncode, r.stdout, r.stderr

def note(rel):
    try:
        return open(os.path.join(vault, rel + ".md")).read()
    except OSError:
        return None

def write(rel, text):
    p = os.path.join(vault, rel)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    open(p, "w").write(text)

# --- import ---------------------------------------------------------------
sshc = os.path.join(tmp, "sshc")
open(sshc, "w").write("Host web01 web02\n  HostName 10.0.0.5\n  User admin\n  Port 2222\n"
                      "Host *.lan\n  User x\nHost db01\n  ProxyJump bastion\n")
rc, out, err = run("import", "ssh-config", sshc, "--dry-run")
check("import --dry-run: says, makes nothing", rc == 0 and "would make hosts/web01" in out and
      note("hosts/web01") is None, out + err)
rc, out, err = run("import", "ssh-config", sshc)
check("import ssh-config: a note per host, patterns left out",
      rc == 0 and "3 new" in out and "host: 10.0.0.5\nuser: admin\nport: 2222\n" in
      (note("hosts/web01") or "") and note("hosts/db01") is not None, out + err)
open(sshc, "a").write("Host web01\n  IdentityFile ~/.ssh/k\n")
rc, out, err = run("import", "ssh-config", sshc)
check("again: kept, not changed", "0 new, 0 updated, 3 already there" in out, out)
rc, out, err = run("import", "ssh-config", sshc, "--update")
check("--update: what a note lacks is added", "updated  hosts/web01 (1 added)" in out and
      "identity: ~/.ssh/k" in note("hosts/web01"), out + err)

csvf = os.path.join(tmp, "inv.csv")
open(csvf, "w").write("Device Name,IP Address,Model,Location,Warranty End,Tags,backup\n"
                      "core1,10.1.0.1,\"C9300, 48p\",HQ,05/01/2027,core,ios\n"
                      ",10.9.9.9,,,,,\n")
rc, out, err = run("import", "csv", csvf, "--folder", "hq")
c1 = note("hosts/hq/core1") or ""
check("import csv: into --folder, details as properties",
      rc == 0 and 'model: "C9300, 48p"' not in c1 and "model: C9300, 48p" in c1 and
      "site: HQ" in c1 and "backup: ios" in c1 and "tags: [core]" in c1, c1 + out + err)
check("  a warranty date becomes a task a month before",
      "warranty: 2027-05-01" in c1 and "\U0001F4C5 2027-04-01" in c1, c1)
rc, out, err = run("tasks")
check("  which cnotes tasks lists", "Renew or replace core1" in out, out)
check("  a row without a name: its address", note("hosts/hq/10.9.9.9") is not None)
rc, out, err = run("import", "csv", csvf, "--folder", "../up")
check("--folder must stay inside", rc == 2 and "not a folder name" in err, err)

ini = os.path.join(tmp, "hosts.ini")
open(ini, "w").write("[web]\nweb[1:2].lab ansible_user=deploy\n[routers]\n"
                     "rt1 ansible_host=10.0.0.1 ansible_network_os=cisco.ios.ios\n[web:vars]\nx=1\n")
rc, out, err = run("import", "ansible", ini, "--folder", "ans")
check("import ansible: ranges, groups as tags, network os as backup profile",
      "3 new" in out and "tags: [web]" in (note("hosts/ans/web2.lab") or "") and
      "backup: ios" in (note("hosts/ans/rt1") or ""), out + err)

xml = os.path.join(tmp, "scan.xml")
open(xml, "w").write('<nmaprun><host><status state="up"/><address addr="10.3.0.9" addrtype="ipv4"/>'
                     '<ports><port protocol="tcp" portid="3389"><state state="open"/></port>'
                     '</ports></host><host><status state="down"/><address addr="10.3.0.8" '
                     'addrtype="ipv4"/></host></nmaprun>')
rc, out, err = run("import", "nmap", xml, "--folder", "scan")
check("import nmap: up hosts, rdp from its open port",
      "1 made" in out and "protocol: rdp" in (note("hosts/scan/10.3.0.9") or ""), out + err)
rc, out, err = run("import", "nmap", sshc)
check("a file of the wrong kind says so", rc == 1 and "not nmap's XML output" in err, err)
rc, out, err = run("import", "yaml", sshc)
check("an unknown kind: usage", rc == 2 and "usage: cnotes import" in err, err)

# --- status ---------------------------------------------------------------
lsock = socket.socket()
lsock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
lsock.bind(("127.0.0.1", 0))
lsock.listen(50)
port = lsock.getsockname()[1]
def accept_all():
    while True:
        try:
            c, _ = lsock.accept()
            c.close()
        except OSError:
            return
threading.Thread(target=accept_all, daemon=True).start()
write("hosts/st/up1.md", "---\nhost: 127.0.0.1\nport: %d\nmodel: Catalyst 9300\nsite: HQ\n---\n" % port)
write("hosts/st/closed1.md", "---\nhost: 127.0.0.1\nport: 1\n---\n")
write("hosts/st/ghost.md", "---\nhost: no-such-host.invalid\n---\n")
write("hosts/st/con1.md", "---\nprotocol: serial\ndevice: /dev/ttyUSB0\n---\n")
rc, out, err = run("status", "st", "--timeout", "2")
lines = {l.split()[1]: l.split()[0] for l in out.splitlines() if len(l.split()) > 1 and
         l.split()[0] in ("up", "closed", "no-name", "local", "down")}
check("status: up, closed (it answers), no such name, serial not checked",
      lines == {"up1": "up", "closed1": "closed", "ghost": "no-name", "con1": "local"},
      out + err)
check("  a summary, and exit 1 when one does not answer",
      "2 of 3 answering (and 1 local: serial consoles and database files, not checked)" in out and rc == 1, out)
rc, out, err = run("status", "up1", "--tsv")
f = out.strip().split("\t")
check("--tsv: name, state, ms, when it last answered", rc == 0 and f[0] == "up1" and
      f[1] == "up" and int(f[3]) > 1700000000, out)
rc, out, err = run("status", "ghost", "--json")
j = json.loads(out)
check("--json", j[0]["name"] == "ghost" and j[0]["state"] == "no-name" and j[0]["why"], out)
rc, out, err = run("status", "nothing-here")
check("a name that picks nothing says so", "'nothing-here' is not a host, folder or #tag" in err,
      err)

# --- inventory --------------------------------------------------------------
rc, out, err = run("inventory", "hq", "--csv")
check("inventory --csv: a header, a row per host",
      out.startswith("name,folder,protocol,host,") and '"C9300, 48p"' in out and
      out.count("\n") == 3, out)
v2 = os.path.join(tmp, "v2")
os.makedirs(v2)
open(os.path.join(tmp, "out.csv"), "w").write(out)
r = subprocess.run([cnotes, "--vault", v2, "import", "csv", os.path.join(tmp, "out.csv")],
                   env=env, capture_output=True, text=True)
got = open(os.path.join(v2, "hosts/hq/core1.md")).read() if os.path.exists(
    os.path.join(v2, "hosts/hq/core1.md")) else ""
check("  which import csv reads back the same", "model: C9300, 48p" in got and
      "host: 10.1.0.1" in got and "site: HQ" in got, r.stdout + r.stderr + got)
rc, out, err = run("inventory", "st")
check("inventory: a table", "up1" in out and "Catalyst 9300" in out and "4 hosts" in out, out)

# --- fanout -------------------------------------------------------------------
for h in ("r1", "r2", "bad1"):
    write("hosts/fan/%s.md" % h, "---\nhost: %s\nbackup: ios\ntags: [routers]\n---\n# %s\n" % (h, h))
write("hosts/fan/slow1.md", "---\nhost: slow1\n---\n")
write("hosts/fan/t1.md", "---\nprotocol: telnet\nhost: t1\n---\n")
rc, out, err = run("fanout", "fan", "--dry-run", "--", "uptime", "-p")
check("fanout --dry-run: the commands, telnet skipped",
      "r1: '%s' 'r1' 'uptime -p'" % fake in out and "t1: skipped: a telnet session" in out, out)
t0 = time.time()
rc, out, err = run("fanout", "fan", "--timeout", "3", "--", "uptime", "-p")
took = time.time() - t0
check("fanout: each host's output, at once (the slow one ends at --timeout)",
      "== r1 (exit 0" in out and "on r1: uptime -p" in out and "== bad1 (ssh failed (255))" in out
      and "== slow1 (timed out after 3 s)" in out and took < 10 and rc == 1, out + err)
check("  the output in each host's note", "ran `uptime -p` (exit 0" in note("hosts/fan/r1") and
      "on r1: uptime -p" in note("hosts/fan/r1"), note("hosts/fan/r1"))
rc, out, err = run("fanout", "r2", "--no-note", "--", "hostname")
check("--no-note: only printed", "on r2: hostname" in out and "hostname" not in
      note("hosts/fan/r2"), out)
rc, out, err = run("fanout", "#routers", "--command", "show version", "--jobs", "1", "--no-note")
check("--command and a #tag", "version of r1" in out and "version of r2" in out and
      "bad1" in out, out)
rc, out, err = run("fanout", "r1")
check("no command: usage", rc == 2 and "usage: cnotes fanout" in err, err)

# --- backup -------------------------------------------------------------------
rc, out, err = run("backup", "#routers")
check("backup: first backups, a failure said",
      "kept     r1 (first backup)" in out and "failed   bad1: ssh: connect" in out and rc == 1,
      out + err)
cfg_dir = os.path.join(vault, "hosts/configs/fan/r1")
files = sorted(os.listdir(cfg_dir)) if os.path.isdir(cfg_dir) else []
kept = open(os.path.join(cfg_dir, files[-1])).read() if files else ""
check("  kept beside the notes, cleaned: no 'Current configuration', no prompt, no CR",
      len(files) == 1 and kept.startswith("!\nhostname r1\n") and "Current configuration" not in
      kept and "\r" not in kept and not kept.rstrip().endswith("#"), kept)
check("  secrets hidden", "hunter2" not in kept and "[redacted]" in kept, kept)
check("  and a line in its note", "## Config backups" in note("hosts/fan/r1") and
      "first backup, [[hosts/configs/fan/r1/" in note("hosts/fan/r1"), note("hosts/fan/r1"))
time.sleep(1.1)
rc, out, err = run("backup", "r1")
check("again, the same: no new file", "same     r1" in out and len(os.listdir(cfg_dir)) == 1, out)
open(extra, "w").write(" ip address 10.0.0.1 255.255.255.0")
time.sleep(1.1)
rc, out, err = run("backup", "fan/r1")
check("changed: a new file, the lines counted", "changed  r1 (changed: +1 -1 lines)" in out and
      len(os.listdir(cfg_dir)) == 2, out + err)
rc, out, err = run("backups", "fan/r1")
check("backups: newest first", out.splitlines()[0].startswith(" 1  hosts/configs/fan/r1/") and
      len(out.splitlines()) == 2, out)
rc, out, err = run("backup-diff", "fan/r1")
check("backup-diff: a unified diff of the last two",
      "+ ip address 10.0.0.1 255.255.255.0" in out and out.startswith("--- hosts/configs/"), out)
rc, out, err = run("backup", "slow1")
check("no profile: says how to add one", "add backup: ios" in out, out)
open(conf, "a").write("backup_profile = ios: show version\nbackup_redact = off\n")
time.sleep(1.1)
rc, out, err = run("backup", "r2")
latest = sorted(os.listdir(os.path.join(vault, "hosts/configs/fan/r2")))[-1]
check("backup_profile overrides the built-in one",
      "changed" in out and open(os.path.join(vault, "hosts/configs/fan/r2", latest)).read() ==
      "version of r2\n", out)
rc, out, err = run("config")
check("config shows the settings", "backup_profile     ios: show version" in out and
      "backup_redact      off" in out and "host_status        on" in out, out)
open(conf, "w").write("ssh_command = %s\nbackup_profile = nothing\n" % fake)
rc, out, err = run("backup", "r1")
check("a profile without a command is refused", rc == 2 and "backup_profile is NAME: COMMAND" in
      err, err)
open(conf, "w").write("ssh_command = %s\n" % fake)

# --- the Sessions view -----------------------------------------------------------
def tm(*a):
    return subprocess.run(["tmux"] + list(a), env=env, capture_output=True, text=True).stdout

def screen():
    return tm("capture-pane", "-p", "-t", "s")

def wait_for(cond, secs=8):
    end = time.time() + secs
    while time.time() < end:
        if cond():
            return True
        time.sleep(0.2)
    return cond()

if shutil.which("tmux"):
    tm("new-session", "-d", "-s", "s", "-x", "150", "-y", "45", cnotes, "--vault", vault)
    wait_for(lambda: "Notes (" in screen())
    tm("send-keys", "-t", "s", "S")
    check("S: up beside a host that answers, with its model and site",
          wait_for(lambda: "st/up1  ▲ up  Catalyst 9300 · HQ" in screen()), screen())
    check("  and one with no such name said so", "st/ghost  ? no such name" in screen(), screen())
    tm("send-keys", "-t", "s", ":")
    tm("send-keys", "-t", "s", "-l", "status st")
    tm("send-keys", "-t", "s", "Enter")
    check(":status: its report in a box", wait_for(lambda: ":status st" in screen() and
          "answering" in screen()), screen())
    tm("send-keys", "-t", "s", "q")
    tm("send-keys", "-t", "s", "/")             # the bar to fan/r1: filter by it
    tm("send-keys", "-t", "s", "-l", "fan/r1")
    tm("send-keys", "-t", "s", "Enter")
    time.sleep(0.5)
    tm("send-keys", "-t", "s", ":")
    tm("send-keys", "-t", "s", "-l", "backups")
    tm("send-keys", "-t", "s", "Enter")
    check(":backups in S: the selected host's", wait_for(lambda: "hosts/configs/fan/r1/" in
          screen()), screen()[:1500])
    tm("send-keys", "-t", "s", "q")
    tm("kill-server")
    open(conf, "a").write("host_status = off\n")
    os.remove(os.path.join(tmp, "state", "cnotes", [f for f in os.listdir(
        os.path.join(tmp, "state", "cnotes")) if f.startswith("seen-")][0]))
    time.sleep(0.3)
    tm("new-session", "-d", "-s", "s", "-x", "150", "-y", "45", cnotes, "--vault", vault)
    wait_for(lambda: "Notes (" in screen())
    tm("send-keys", "-t", "s", "S")
    time.sleep(3)
    check("host_status = off: no checks", "st/up1" in screen() and "▲" not in screen(),
          screen())
    tm("kill-server")
else:
    print("(tmux not installed: the Sessions part skipped)")

lsock.close()
san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:2000] for f in san])
shutil.rmtree(tmp, ignore_errors=True)
print("inventory: %s" % ("all passed" if not fails else "%d FAILED" % fails))
sys.exit(1 if fails else 0)
