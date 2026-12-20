#!/usr/bin/env python3
"""cnotes nmap, import nmap and jobs, through a stand-in nmap that writes
nmap's own XML (-oA): the host notes made by address (properties, the
services table, script output whole, the host's details, the scans' lines
with what each changed, review tasks, the note's own text left alone, a
host note found by its host: property), a narrow scan not hiding what an
earlier one found, a probed version kept over a guess, entities decoded and
control characters dropped, <hosthint> and down hosts left out; profiles
(svc's ports from the notes), targets from notes, folders and #tags, -- passed
through, --dry-run, the refusals; --bg with jobs (progress, log, stop: what
it found imported), --resume; in the UI :nmap on a host's note and :jobs.
From the project root, after `make debug`: python3 tests/test_nmap.py
Needs: pip install pyte"""
import fcntl, os, pty, select, shutil, struct, subprocess, sys, tempfile, termios, time
import pyte

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
bindir = os.path.join(tmp, "bin")
os.makedirs(bindir)
for need in ("sh", "cat", "printf", "echo", "rm", "sleep", "head", "tr", "python3"):
    if shutil.which(need):
        os.symlink(shutil.which(need), os.path.join(bindir, need))
log = os.path.join(tmp, "log")
conf = os.path.join(tmp, "conf")
open(conf, "w").write("")
env = dict(os.environ, HOME=tmp, CNOTES_CONFIG=conf, LANG="C.UTF-8", LC_ALL="C.UTF-8",
           PATH=bindir, XDG_STATE_HOME=os.path.join(tmp, "state"), TERM="xterm-256color",
           ASAN_OPTIONS="log_path=%s/asan:detect_leaks=1" % tmp,
           UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
for k in ("CNOTES_VAULT", "VISUAL", "EDITOR", "TMUX", "PAGER"):
    env.pop(k, None)

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[-1200:]))
    fails += 0 if cond else 1
def run(*args, **kw):
    e = dict(env, **kw.get("extra", {}))
    p = subprocess.run([cnotes, "--vault", vault] + list(args), env=e, capture_output=True,
                       text=True, stdin=subprocess.DEVNULL)
    return p.returncode, p.stdout, p.stderr
def note(rel):
    return open(os.path.join(vault, rel + ".md")).read()
def logged():
    return open(log).read() if os.path.exists(log) else ""

# --- nmap's XML ------------------------------------------------------------
def port(proto, pid, state, reason, ttl, svc=None, scripts=(), cpes=()):
    s = '<port protocol="%s" portid="%d"><state state="%s" reason="%s" reason_ttl="%d"/>' % (
        proto, pid, state, reason, ttl)
    if svc:
        attrs = " ".join('%s="%s"' % kv for kv in svc.items())
        if cpes:
            s += "<service %s>%s</service>" % (attrs, "".join("<cpe>%s</cpe>" % c for c in cpes))
        else:
            s += "<service %s/>" % attrs
    for sid, out in scripts:
        s += '<script id="%s" output="%s"><elem key="x">y</elem>\n</script>' % (sid, out)
    return s + "</port>\n"

def host(addr, ports, start, names=(), mac=None, extra="", state="up", v6=None):
    s = '<host starttime="%d" endtime="%d"><status state="%s" reason="echo-reply" reason_ttl="63"/>\n' % (
        start, start + 5, state)
    s += '<address addr="%s" addrtype="ipv4"/>\n' % addr
    if v6:
        s += '<address addr="%s" addrtype="ipv6"/>\n' % v6
    if mac:
        s += '<address addr="%s" addrtype="mac" vendor="Dell"/>\n' % mac
    s += "<hostnames>\n" + "".join('<hostname name="%s" type="PTR"/>\n' % n for n in names) + "</hostnames>\n"
    s += "<ports>" + extra + "".join(ports) + "</ports>\n"
    return s + "</host>\n"

def nmaprun(args, start, scanned, hosts, done=True, pre=""):
    s = ('<?xml version="1.0" encoding="UTF-8"?>\n<!DOCTYPE nmaprun>\n'
         '<?xml-stylesheet href="file:///usr/share/nmap/nmap.xsl" type="text/xsl"?>\n'
         '<!-- Nmap 7.94 scan initiated as: %s -->\n'
         '<nmaprun scanner="nmap" args="%s" start="%d" startstr="x" version="7.94" xmloutputversion="1.05">\n'
         % (args, args, start))
    for proto, svcs in scanned:
        s += '<scaninfo type="syn" protocol="%s" numservices="1" services="%s"/>\n' % (proto, svcs)
    s += pre
    s += "".join(hosts)
    if done:
        s += ('<runstats><finished time="%d" timestr="x" summary="Nmap done; %d IP addresses scanned" '
              'elapsed="5.00" exit="success"/><hosts up="2" down="1" total="3"/>\n</runstats>\n'
              '</nmaprun>\n' % (start + 9, len(hosts)))
    return s

T0 = 1797700000
SSH = {"name": "ssh", "product": "OpenSSH", "version": "9.6p1 Ubuntu 3ubuntu13",
       "extrainfo": "Ubuntu Linux; protocol 2.0", "method": "probed", "conf": "10"}
A = nmaprun("nmap -sV -sC -p 22,80,443 -oA scanA 10.0.0.0/24", T0,
            [("tcp", "22,80,443")],
            ['<hosthint><status state="up" reason="arp-response"/><address addr="10.0.0.99" addrtype="ipv4"/></hosthint>\n',
             host("10.0.0.5", [
                 port("tcp", 22, "open", "syn-ack", 63, SSH,
                      [("ssh-hostkey", "&#xa;  256 aa:bb (ECDSA)&#xa;  256 cc:dd (ED25519)")],
                      ["cpe:/a:openbsd:openssh:9.6p1"]),
                 port("tcp", 80, "open", "syn-ack", 63,
                      {"name": "http", "product": "nginx", "version": "1.24.0", "method": "probed", "conf": "10"},
                      [("http-title", "Welcome &lt;to&gt; nginx &amp; co&#x1b;[31m red")]),
             ], T0, names=["web01.example.com"], mac="00:11:22:33:44:55",
                  extra='<extraports state="closed" count="1"><extrareasons reason="reset" count="1" proto="tcp"/></extraports>'),
             host("10.0.0.7", [port("tcp", 443, "open", "syn-ack", 127,
                                    {"name": "https", "tunnel": "ssl", "method": "table", "conf": "3"})],
                  T0 + 1, names=["dc01.corp.example.com", "dc01"]),
             host("10.0.0.9", [], T0 + 2, state="down")],
            pre='<prescript><script id="broadcast-dhcp-discover" output="Response 1"/></prescript>\n')
B = nmaprun("nmap -sV -p 22,80,3389 -oA scanB 10.0.0.5", T0 + 86400,
            [("tcp", "22,80,3389")],
            [host("10.0.0.5", [
                port("tcp", 22, "open", "syn-ack", 63, dict(SSH, version="9.7p1")),
                port("tcp", 3389, "open", "syn-ack", 63,
                     {"name": "ms-wbt-server", "method": "table", "conf": "3"}),
            ], T0 + 86400)])
C = nmaprun("nmap -sS -p 22 -oA scanC 10.0.0.5", T0 + 2 * 86400, [("tcp", "22")],
            [host("10.0.0.5", [port("tcp", 22, "open", "syn-ack", 63,
                                    {"name": "ssh", "method": "table", "conf": "3"})], T0 + 2 * 86400)])
fixtures = os.path.join(tmp, "fx")
os.makedirs(fixtures)
for n, x in (("A", A), ("B", B), ("C", C)):
    open(os.path.join(fixtures, n + ".xml"), "w").write(x)

# the stand-in nmap: logs its arguments, writes $NM_XML (or the fixture
# that fits) as BASE.xml with its own command line, and .nmap, .gnmap
open(os.path.join(bindir, "nmap"), "w").write(r'''#!/usr/bin/env python3
import os, signal, sys, time
log = os.environ.get("NM_LOG")
open(log, "a").write("nmap " + " ".join(sys.argv[1:]) + "\n")
a = sys.argv[1:]
if "--resume" in a:
    g = a[a.index("--resume") + 1]
    base = g[:-6]
    src = open(os.environ["NM_RESUME_XML"]).read()
    open(base + ".xml", "w").write(src)
    print("Nmap done (resumed)")
    sys.exit(0)
base = a[a.index("-oA") + 1]
src = open(os.environ.get("NM_XML", os.path.join(os.environ["NM_FX"], "A.xml"))).read()
start = src.index('args="') + 6
end = src.index('"', start)
cmd = "nmap " + " ".join(a)
src = src[:start] + cmd.replace("&", "&amp;").replace('"', "&quot;") + src[end:]
open(base + ".gnmap", "w").write("# Nmap 7.94 scan initiated as: %s\n" % cmd)
open(base + ".nmap", "w").write("Nmap scan report\n")
sleep = float(os.environ.get("NM_SLEEP", "0"))
if sleep:
    cut = src.index("<host ")
    def stop(sig, frame):
        open(base + ".xml", "w").write(src[:src.index("</host>") + 8])
        sys.exit(130)
    signal.signal(signal.SIGINT, stop)
    print("Starting Nmap 7.94")
    print("Stats: 0:00:30 elapsed; 0 hosts completed (1 up), 1 undergoing SYN Stealth Scan")
    print("SYN Stealth Scan Timing: About 12.50% done; ETC: 15:30 (0:03:30 remaining)", flush=True)
    time.sleep(sleep)
open(base + ".xml", "w").write(src)
print("Nmap done: 3 IP addresses (2 hosts up)")
''')
os.chmod(os.path.join(bindir, "nmap"), 0o755)
env["NM_LOG"] = log
env["NM_FX"] = fixtures

vault = os.path.join(tmp, "v")
os.makedirs(os.path.join(vault, "hosts", "dmz"))
open(os.path.join(vault, "Home.md"), "w").write("# Home\n")
open(os.path.join(vault, "hosts", "web01.md"), "w").write(
    "---\nhost: admin@10.0.0.5\ntags: [dmz]\n---\n# web01\n\nMy own notes: the CMS is on 80.\n")
open(os.path.join(vault, "hosts", "dmz", "mail01.md"), "w").write("---\nhost: 10.0.0.20\n---\n# mail01\n")

# --- import ------------------------------------------------------------------
rc, out, err = run("import", "nmap", os.path.join(fixtures, "A.xml"))
check("import nmap: two hosts up", rc == 0 and "2 hosts up" in out, (rc, out, err))
w = note("hosts/web01")
check("  10.0.0.5 into web01's note, found by its host: property",
      "updated  hosts/web01" in out and "<!-- cnotes:nmap" in w, (out, w))
check("  the note's own text kept, before the part", w.index("My own notes") < w.index("<!-- cnotes:nmap"), w)
check("  properties: dns_name, mac, vendor, open_ports with protocols",
      "dns_name: web01.example.com" in w and "mac: 00:11:22:33:44:55" in w and "vendor: Dell" in w
      and "open_ports: 22/tcp, 80/tcp" in w, w[:400])
check("  the services table: version and reason with its TTL",
      "| 22/tcp | open | ssh | OpenSSH 9.6p1 Ubuntu 3ubuntu13 (Ubuntu Linux; protocol 2.0) | syn-ack ttl 63 |" in w, w)
check("  script output whole, entities decoded, in a block",
      "**ssh-hostkey**\n```\n  256 aa:bb (ECDSA)\n  256 cc:dd (ED25519)\n```" in w and
      "Welcome <to> nginx & co[31m red" in w, w)
check("  control characters dropped (no escape from a scanned host)", "\x1b" not in w, repr(w)[:300])
check("  the CPE", "`cpe:/a:openbsd:openssh:9.6p1`" in w, w)
check("  what the scan left out", "Not shown (newest scan): 1 closed tcp ports (reset)." in w, w)
check("  the host: addresses, MAC with vendor, names",
      "- Addresses: 10.0.0.5, MAC 00:11:22:33:44:55 (Dell)" in w and "web01.example.com (PTR)" in w, w)
check("  the scan's line: command without -oA, its file, first seen",
      "`nmap -sV -sC -p 22,80,443 10.0.0.0/24` `evidence/nmap/A.xml`: first seen; new 22/tcp ssh" in w, w)
check("  review tasks for the open ports", "## To review\n- [ ] 22/tcp ssh OpenSSH" in w and
      "- [ ] 80/tcp http nginx 1.24.0 on 10.0.0.5 (opened, nmap" in w, w)
d = note("hosts/10.0.0.7")
check("  10.0.0.7: a note made, named by its address", "made     hosts/10.0.0.7: 443/tcp" in out and
      "host: 10.0.0.7" in d and "# 10.0.0.7" in d, (out, d))
check("  its names as aliases", "aliases: [dc01.corp.example.com, dc01]" in d, d[:300])
check("  ssl tunnel shown", "| 443/tcp | open | https (ssl) |" in d, d)
check("  the down host and the hosthint: no note", not os.path.exists(os.path.join(vault, "hosts", "10.0.0.9.md"))
      and not os.path.exists(os.path.join(vault, "hosts", "10.0.0.99.md")), os.listdir(os.path.join(vault, "hosts")))
check("  the file kept in the evidence folder", os.path.exists(os.path.join(vault, "evidence", "nmap", "A.xml")))
rc, out, err = run("import", "nmap", os.path.join(fixtures, "A.xml"))
check("again: the same file, nothing changes", rc == 0 and "same     hosts/web01" in out and
      not os.path.exists(os.path.join(vault, "evidence", "nmap", "A_2.xml")), (out, err))

rc, out, err = run("import", "nmap", os.path.join(fixtures, "B.xml"))
w = note("hosts/web01")
check("a later scan: what changed, said and kept",
      "22/tcp OpenSSH 9.6p1 Ubuntu 3ubuntu13 (Ubuntu Linux; protocol 2.0) -> OpenSSH 9.7p1" in out
      and "new 3389/tcp ms-wbt-server" in out and "gone 80/tcp http (closed)" in out, (out, err))
check("  the table: 22's new version, 3389, 80 gone from it",
      "| 22/tcp | open | ssh | OpenSSH 9.7p1" in w and "| 3389/tcp | open | ms-wbt-server |" in w and
      "| 80/tcp |" not in w, w)
check("  80's line, and a task for 3389 only", "gone 80/tcp http (closed)" in w and
      "- [ ] 3389/tcp ms-wbt-server on 10.0.0.5" in w and w.count("- [ ] 22/tcp") == 1, w)
check("  open_ports follows", "open_ports: 22/tcp, 3389/tcp" in w, w[:400])
check("  both scans listed, oldest first", w.index("`evidence/nmap/A.xml`") < w.index("`evidence/nmap/B.xml`"), w)
rc, out, err = run("import", "nmap", os.path.join(fixtures, "C.xml"))
w = note("hosts/web01")
check("a port-only scan keeps the probed version (no change)", "| 22/tcp | open | ssh | OpenSSH 9.7p1" in w
      and "updated  hosts/web01 (10.0.0.5): no change" in out and "3389/tcp" in w, (out, w))
open(os.path.join(fixtures, "bad.xml"), "w").write("<html>not nmap</html>")
rc, out, err = run("import", "nmap", os.path.join(fixtures, "bad.xml"))
check("not nmap's XML: refused, said", rc == 1 and "not nmap's XML output" in err, (rc, out, err))
cut = A[:A.index("</host>") + 8]
open(os.path.join(fixtures, "cut.xml"), "w").write(cut)
rc, out, err = run("import", "nmap", os.path.join(fixtures, "cut.xml"))
check("a scan cut short: read as far as it goes, and said", rc == 0 and "cut short" in out, (rc, out, err))

# --- running ---------------------------------------------------------------
rc, out, err = run("nmap", "profiles")
check("nmap profiles: built in, with what each does", rc == 0 and "top    -sS --top-ports 1000" in out
      and "svc    -sV -sC" in out and "raw sockets:" in out, out)
open(log, "w").close()
rc, out, err = run("nmap", "top", "10.0.0.0/24", extra={"NM_XML": os.path.join(fixtures, "A.xml")})
L = logged()
syn = "-sS" if os.geteuid() == 0 else "-sT"
check("nmap top NET: the profile, -oA into evidence/nmap, the target",
      rc == 0 and "nmap %s --top-ports 1000 -oA %s/evidence/nmap/top-" % (syn, vault) in L and
      L.strip().endswith(" 10.0.0.0/24"), (rc, L, err))
check("  then each host into its note", "updated  hosts/web01" in out and "hosts/10.0.0.7" in out, out)
if os.geteuid() != 0:
    check("  no raw sockets: a connect scan, and said", "connect scan (-sT)" in err, err)
open(log, "w").close()
rc, out, err = run("nmap", "svc", "web01", extra={"NM_XML": os.path.join(fixtures, "C.xml")})
check("nmap svc NOTE: versions and scripts on the note's open ports, at its address",
      "nmap -sV -sC -p T:22,3389 -oA" in logged() and logged().strip().endswith(" 10.0.0.5"), (logged(), err))
open(log, "w").close()
rc, out, err = run("nmap", "#dmz", "--", "-sS", "-p-", "-T4", "--min-rate", "2000",
                   extra={"NM_XML": os.path.join(fixtures, "C.xml")})
check("nmap #tag -- ARGS: every argument passed as it is, the tag's addresses",
      "nmap -sS -p- -T4 --min-rate 2000 -oA" in logged() and logged().strip().endswith(" 10.0.0.5"),
      (logged(), err))
open(log, "w").close()
rc, out, err = run("nmap", "dmz", "--label", "dmz-sweep", "--dry-run")
check("nmap FOLDER --label --dry-run: what would run, nothing run",
      rc == 0 and "would run: nmap -sS --top-ports 1000" in out.replace("-sT", "-sS") and
      "/evidence/nmap/dmz-sweep-" in out and "10.0.0.20" in out and logged() == "", (out, err))
for args, what in ((["nmap", "10.0.0.1", "-p", "22"], "nmap's own option"),
                   (["nmap", "top"], "no target"), (["nmap", "#nosuch"], "no host has the tag"),
                   (["nmap", "x", "--label", "../up"], "a bad label"),
                   (["nmap", "svc", "10.9.9.9"], "svc with no known port")):
    rc, out, err = run(*args)
    check("refused: %s" % what, rc != 0 and err.strip(), (rc, out, err))
rc, out, err = run("nmap", "10.0.0.1", extra={"PATH": os.path.join(tmp, "nobin")})
check("no nmap here: says how to get it, and import for scans made elsewhere",
      rc == 1 and "not installed" in err and "import nmap" in err, err)

# --- jobs -----------------------------------------------------------------------
open(log, "w").close()
rc, out, err = run("nmap", "full", "10.0.0.5", "--bg", "--label", "long",
                   extra={"NM_XML": os.path.join(fixtures, "A.xml"), "NM_SLEEP": "30"})
job = out.split()[1] if out.startswith("started ") else ""
check("--bg: started in the background, how to follow it", rc == 0 and job.startswith("long-") and
      "cnotes jobs" in out, (rc, out, err))
time.sleep(1.5)
rc, out, err = run("jobs")
check("jobs: running, with nmap's latest progress", job in out and "running: About 12.50% done; ETC: 15:30"
      in out and "--stats-every 30s" in out, (out, err))
rc, out, err = run("jobs", "log", job)
check("jobs log: its output", "Starting Nmap" in out, out)
rc, out, err = run("jobs", "stop", job)
check("jobs stop: stopped as on Ctrl-C", rc == 0 and "stopped" in out, (out, err))
time.sleep(2)
rc, out, err = run("jobs")
lg = open(os.path.join(vault, "evidence", "nmap", job + ".log")).read()
check("  what it found imported, and the job done", "done (exit 130)" in out and "cut short" in lg and
      "hosts/web01" in lg, (out, lg))
rc, out, err = run("jobs", "clear")
check("jobs clear: the finished ones forgotten", "cleared 1" in out and "no jobs" in run("jobs")[1], out)
gn = os.path.join(vault, "evidence", "nmap", job + ".gnmap")
rc, out, err = run("nmap", "--resume", gn, extra={"NM_RESUME_XML": os.path.join(fixtures, "A.xml")})
check("--resume: nmap --resume FILE, then imported", rc == 0 and "nmap --resume %s" % gn in logged() and
      "2 hosts up" in out, (rc, logged(), out, err))
open(gn, "w").write("")
rc, out, err = run("nmap", "--resume", gn)
check("  nothing to resume from: said, not run", rc == 1 and "nothing nmap can resume" in err, err)

# --- UI -----------------------------------------------------------------------
ROWS, COLS = 34, 120
pid, fd = pty.fork()
if pid == 0:
    os.environ.clear()
    os.environ.update(env)
    os.environ["NM_XML"] = os.path.join(fixtures, "C.xml")
    os.execv(cnotes, [cnotes, vault])
fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))
scr = pyte.Screen(COLS, ROWS)
stream = pyte.ByteStream(scr)
def drain(t=0.3):
    while select.select([fd], [], [], t)[0]:
        try:
            d = os.read(fd, 65536)
        except OSError:
            return
        if not d:
            return
        stream.feed(d)
def send(s, t=0.3):
    os.write(fd, s.encode())
    drain(t)
def typ(s):
    for ch in s:
        send(ch, 0.03)
def text():
    return "\n".join("".join(scr.buffer[y][x].data for x in range(COLS)).rstrip()
                     for y in range(ROWS))
def bottom():
    return "".join(scr.buffer[ROWS - 1][x].data for x in range(COLS)).strip()
def cmd(s, wait=1.0):
    send(":")
    typ(s)
    send("\r", wait)
drain(1)
send("o")
typ("Home")
send("\r", 0.5)
cmd("nmap")
check(":nmap with no target, not on a host's note: says what it needs", "TARGET" in bottom(), bottom())
send("o")
typ("web01")
send("\r", 0.5)
open(log, "w").close()
cmd("nmap svc", 2)
check(":nmap svc on a host's note: that host, after the profile", "nmap -sV -sC -p T:22,3389" in logged()
      and logged().strip().endswith(" 10.0.0.5"), (logged(), text()[-600:]))
send("\r", 1)
check("  back in cnotes, said", "Services, Scans" in bottom(), bottom())
cmd("jobs", 1.5)
check(":jobs: in a box", "no jobs" in text(), text()[-400:])
send("q", 0.5)
send("q", 0.5)
os.waitpid(pid, 0)

san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:800] for f in san])
print("nmap: " + ("all tests passed" if not fails else "%d test(s) failed" % fails))
sys.exit(1 if fails else 0)
