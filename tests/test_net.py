#!/usr/bin/env python3
"""The network tools: cnotes capture (here and on a host's note over ssh,
through stand-in tcpdump and ssh: the .pcap kept in the attachment folder,
linked with what it holds; the ssh port left out; sudo; a capture that
fails or holds no packets; bad options), cnotes net (ping, trace, dns,
http through stand-ins; port, cnotes's own, against a real listening
socket; a host's note as the target; --note; --dry-run; mistakes), and in
the UI :ping, :port and :capture on a host's note and here, V on a
capture through a stand-in termshark, and a check with nothing to check.
From the project root, after `make debug`: python3 tests/test_net.py
Needs: pip install pyte"""
import fcntl, os, pty, select, shutil, socket, struct, subprocess, sys, tempfile, termios, time
import pyte

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
bindir = os.path.join(tmp, "bin")
os.makedirs(bindir)
for need in ("sh", "cat", "printf", "echo", "rm", "sleep", "head", "tr"):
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
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[-900:]))
    fails += 0 if cond else 1
def run(*args):
    p = subprocess.run([cnotes, "--vault", vault] + list(args), env=env, capture_output=True,
                       text=True, stdin=subprocess.DEVNULL)
    return p.returncode, p.stdout, p.stderr
def tool(name, body):
    p = os.path.join(bindir, name)
    open(p, "w").write("#!/bin/sh\necho \"%s $*\" >> '%s'\n" % (name, log) + body)
    os.chmod(p, 0o755)
def logged():
    return open(log).read() if os.path.exists(log) else ""
def note(rel):
    return open(os.path.join(vault, rel + ".md")).read()

# a pcap: its header and one packet (20 bytes of nothing)
pcap = struct.pack("<IHHiIII", 0xa1b2c3d4, 2, 4, 0, 0, 262144, 1) + \
       struct.pack("<IIII", 1700000000, 0, 20, 20) + bytes(20)
pcapfile = os.path.join(tmp, "one.pcap")
open(pcapfile, "wb").write(pcap)
header = os.path.join(tmp, "empty.pcap")
open(header, "wb").write(pcap[:24])
LINES = ("12:00:00.000001 IP 10.0.0.5.40000 > 10.0.0.1.53: 1+ A? example.com. (29)\\n"
         "12:00:00.100000 IP 10.0.0.1.53 > 10.0.0.5.40000: 1 1/0/0 A 1.2.3.4 (45)\\n"
         "12:00:02.000000 ARP, Request who-has 10.0.0.1 tell 10.0.0.5, length 28\\n")
# tcpdump: -r prints the lines; else writes what $TD_OUT names (and exits $TD_RC)
tool("tcpdump", """case " $* " in
  *" -r "*) printf '%s' ;;
  *) cat "${TD_OUT:-%s}"; exit ${TD_RC:-0} ;;
esac
""" % (LINES, pcapfile))
tool("ssh", """case "$1" in -G) exit 0 ;; esac
cat "${TD_OUT:-%s}"
""" % pcapfile)
tool("sudo", 'exec "$@"\n')
tool("ping", 'echo "4 packets transmitted, 4 received, 0% packet loss"\n')
tool("mtr", 'echo "HOST: here  Loss%  1.|-- 10.0.0.1  0.0%"\n')
tool("dig", 'echo "example.com. 300 IN MX 10 mail.example.com."\n')
tool("curl", 'echo "HTTP/2 200"; echo "200 after 0 redirect(s): https://example.com/"\n')
tool("termshark", 'echo "termshark shows it"\n')

vault = os.path.join(tmp, "v")
os.makedirs(os.path.join(vault, "hosts"))
open(os.path.join(vault, "Home.md"), "w").write("# Home\n")
listener = socket.socket()
listener.bind(("127.0.0.1", 0))
listener.listen(5)
lport = listener.getsockname()[1]
closed = socket.socket()
closed.bind(("127.0.0.1", 0))
cport = closed.getsockname()[1]
closed.close()
open(os.path.join(vault, "hosts", "web01.md"), "w").write(
    "---\nhost: ann@127.0.0.1\nport: %d\n---\n# web01\n" % lport)

# ---------------------------------------------------------------- capture
rc, out, err = run("capture", "--dry-run", "--filter", "port 53")
check("capture --dry-run: tcpdump here, to its output, any interface, at most 1000",
      rc == 0 and "would run: tcpdump -i any -nn -U -w - -c 1000 port 53" in out and
      "today's daily note" in out, (rc, out, err))
rc, out, err = run("capture", "web01", "--dry-run", "--filter", "port 53", "--sudo", "--seconds", "30")
check("  on a host: ssh -T, sudo -n, timeout, its session's port left out",
      rc == 0 and " -T " in out and "-p %d" % lport in out and "ann@127.0.0.1" in out and
      "sudo -n timeout -s INT 30 tcpdump -i any -nn -U -w - -c 1000 " in out and
      "'(port 53) and not port %d'" % lport in out and "hosts/web01" in out, (rc, out, err))
rc, out, err = run("capture", "web01", "--dry-run")
check("  no filter there: only the ssh port left out", "'not port %d'" % lport in out, out)

open(log, "w").close()
rc, out, err = run("capture", "--count", "5", "--note", "Home")
home = note("Home")
pc = [f for f in os.listdir(os.path.join(vault, "attachments"))] if os.path.isdir(
    os.path.join(vault, "attachments")) else []
check("capture here: the .pcap kept in the attachment folder", rc == 0 and len(pc) == 1 and
      pc[0].startswith("Capture ") and pc[0].endswith(".pcap") and
      open(os.path.join(vault, "attachments", pc[0]), "rb").read() == pcap, (rc, out, err, pc))
check("  the note: a dated heading, its link, what it holds, the first packets",
      "capture on this computer (any)" in home and "[[%s]]" % pc[0] in home and
      "- 3 packets over 2 s (12:00:00 to 12:00:02)" in home and "- Kinds: DNS 2 · ARP 1" in home and
      "10.0.0.5 ↔ 10.0.0.1:53 (DNS): 2" in home and "The first packets:" in home and
      "```\n12:00:00.000001 IP 10.0.0.5.40000" in home, home)
check("  tcpdump ran with -c 5, then read it (-r)", "tcpdump -i any -nn -U -w - -c 5" in logged() and
      " -r " in logged() and "kept attachments/" in out, (logged(), out))

open(log, "w").close()
rc, out, err = run("capture", "web01", "--sudo")
web = note("hosts/web01")
check("capture web01: over ssh, into web01's note", rc == 0 and "capture on web01 (any)" in web and
      "Capture " in web and " web01.pcap]]" in web and "ssh " in logged(), (rc, err, web, logged()))
check("  sudo there (-n: never asks), not here", "sudo -n timeout" in logged() and
      not logged().startswith("sudo"), logged())

env["TD_OUT"] = os.devnull
env["TD_RC"] = "1"
rc, out, err = run("capture", "--note", "Home")
check("tcpdump fails: nothing kept, setcap explained", rc == 1 and "did not start" in err and
      "setcap cap_net_raw" in err and len(os.listdir(os.path.join(vault, "attachments"))) == 2,
      (rc, err))
env["TD_OUT"] = header
env["TD_RC"] = "0"
rc, out, err = run("capture", "--note", "Home", "--filter", "port 9")
check("  no packets: said, nothing kept", rc == 1 and "no packets matched the filter" in err and
      len(os.listdir(os.path.join(vault, "attachments"))) == 2, (rc, err))
del env["TD_OUT"], env["TD_RC"]
for args, why in ((["-i", "eth0;x"], "an interface"), (["--filter", "-w /tmp/x"], "a filter"),
                  (["--count", "x"], "--count"), (["--seconds", "999999"], "--seconds"),
                  (["a", "b"], "two hosts"), (["nohost"], "no such host note")):
    rc, out, err = run("capture", *args, "--note", "Home")
    check("capture refuses %s" % why, rc in (1, 2) and err, (rc, err))

# -------------------------------------------------------------------- net
open(log, "w").close()
rc, out, err = run("net", "ping", "web01")
check("net ping web01: its host, through ping", rc == 0 and "$ ping -c 4 127.0.0.1" in out and
      "0% packet loss" in out and "ping -c 4 127.0.0.1" in logged(), (rc, out, err))
rc, out, err = run("net", "trace", "8.8.8.8", "--note", "Home")
check("net trace --note: mtr's report, kept in the note", rc == 0 and "mtr -r -n -c 5 8.8.8.8" in out and
      "trace 8.8.8.8 (exit 0)" in note("Home") and "10.0.0.1  0.0%" in note("Home"), (rc, out, err))
rc, out, err = run("net", "dns", "example.com", "MX", "@1.1.1.1")
check("net dns: dig with the type and the server", rc == 0 and
      "dig +noall +answer +stats example.com MX @1.1.1.1" in out and "mail.example.com" in out, out)
rc, out, err = run("net", "http", "example.com", "--dry-run")
check("net http --dry-run: curl on https://", rc == 0 and "would run: curl -sS" in out and
      "https://example.com" in out and "curl" not in logged().split("dig")[-1], out)
rc, out, err = run("net", "port", "127.0.0.1", str(lport), str(cport))
check("net port: open and refused, exit 1 when one is not open",
      rc == 1 and "port %d: open" % lport in out and "port %d: refused" % cport in out, (rc, out, err))
rc, out, err = run("net", "port", "web01", "--note", "hosts/web01")
check("  a host's note alone: its session's port; kept in the note", rc == 0 and
      "127.0.0.1 port %d: open" % lport in out and "port 127.0.0.1" in note("hosts/web01"), (rc, out, err))
for args in (["net"], ["net", "bogus", "x"], ["net", "ping"], ["net", "ping", "-x"],
             ["net", "port", "web01x"], ["net", "dns", "a", "$(id)"], ["net", "port", "h", "99999"]):
    rc, out, err = run(*args)
    check("net refuses: %s" % " ".join(args[1:]), rc == 2 and err, (rc, out, err))

# --------------------------------------------------------------------- UI
ROWS, COLS = 34, 120
pid, fd = pty.fork()
if pid == 0:
    os.environ.clear()
    os.environ.update(env)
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
cmd("ping 10.0.0.9")
check(":ping: runs in the terminal, as it comes", "$ ping -c 4 10.0.0.9" in text() and
      "Enter: back to cnotes" in text(), text()[-600:])
send("\r", 0.8)
check("  and the answer is at the end of the note", "ping 10.0.0.9 (exit 0)" in note("Home") and
      "0% packet loss" in note("Home") and "output is at the end" in bottom(), (note("Home"), bottom()))
cmd("dns")
check(":dns with nothing to look up: says what it needs", "dns what?" in bottom() and
      "on a host's note" in bottom(), bottom())
send("o")
typ("web01")
send("\r", 0.5)
cmd("port")
send("\r", 0.8)
check(":port on a host's note: its host and port, kept there", "port web01 (exit 0)" in
      note("hosts/web01") and "127.0.0.1 port %d: open" % lport in note("hosts/web01"),
      note("hosts/web01")[-400:])
before = len(os.listdir(os.path.join(vault, "attachments")))
open(log, "w").close()
cmd("capture --count 3", 2)
check(":capture on a host's note: cnotes capture on that host, into its note",
      "capture web01 --count 3 --note hosts/web01" in text() and "ssh " in logged(), (text()[-700:], logged()))
send("\r", 1)
check("  back: kept, at the end, and said", len(os.listdir(os.path.join(vault, "attachments"))) ==
      before + 1 and note("hosts/web01").count("capture on web01") == 2 and
      "the capture is at the end" in bottom(), bottom())
open(log, "w").close()
send("V", 1)
check("V on it: termshark -r the capture", "termshark -r %s/attachments/Capture " % vault in logged()
      and "termshark shows it" in text(), (logged(), text()[-500:]))
send("\r", 0.8)
send("o")
typ("Home")
send("\r", 0.5)
open(log, "w").close()
cmd("capture here --filter arp", 2)
check(":capture here: on this computer, with the filter", "tcpdump -i any -nn -U -w - -c 1000 arp"
      in logged() and "ssh" not in logged(), logged())
send("\r", 1)
check("  into the note on screen", "capture on this computer (any, arp)" in note("Home"), note("Home")[-500:])
send("q", 0.5)
os.waitpid(pid, 0)
listener.close()

san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:800] for f in san])
print("net: " + ("all tests passed" if not fails else "%d test(s) failed" % fails))
sys.exit(1 if fails else 0)
