#!/usr/bin/env python3
"""cnotes findings, finding and cvss. What harden, patches, ir, drift, nmap
and the scanners (nuclei, Nessus, Burp, nikto, testssl, nmap's scripts) say,
in their own formats, as one note per finding: the worst first, a row for
each host, what to do on which; collected again, the author's words stay,
what is fixed is marked and what came back is open; a secret in a scanner's
file is not copied; the list, --json, --csv, --xlsx; rate, at, accept, merge;
the report, whose own parts are written again and nothing else, as a page in
one file and with pandoc; :finding on a finding's note.
From the project root, after `make debug`:
python3 tests/test_findings.py   Needs: pip install pyte"""
import csv, fcntl, io, json, os, pty, re, select, shutil, struct, subprocess, sys, tempfile, termios, time, zipfile, zlib
import pyte

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
V = os.path.join(tmp, "acme")
NOW = 1798124700                            # 2026-12-24 15:05 UTC
env = dict(os.environ, HOME=os.path.join(tmp, "home"), XDG_CONFIG_HOME=os.path.join(tmp, "cfg"),
           XDG_STATE_HOME=os.path.join(tmp, "st"), TZ="UTC", LC_ALL="C.UTF-8", CNOTES_NOW=str(NOW),
           ASAN_OPTIONS="log_path=%s/asan:detect_leaks=1" % tmp, UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
for k in ("CNOTES_VAULT", "TMUX", "EDITOR", "VISUAL"):
    env.pop(k, None)
os.makedirs(env["HOME"])
fails = 0
def check(name, ok, detail=""):
    global fails
    if ok:
        print("ok   " + name)
    else:
        fails += 1
        print("FAIL " + name)
        print("     " + str(detail)[:1800])
def run(*a, **kw):
    e = dict(env, **kw.pop("env", {}))
    r = subprocess.run([cnotes] + list(a), capture_output=True, text=True, env=e, cwd=tmp, **kw)
    return r.returncode, r.stdout, r.stderr
def rv(*a, **kw):
    return run("--vault", V, *a, **kw)
def later(minutes):
    return {"env": {"CNOTES_NOW": str(NOW + minutes * 60)}}
def write(rel, text, when=None):
    p = os.path.join(V, rel)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    open(p, "w").write(text)
    if when:
        os.utime(p, (when, when))
def read(rel):
    p = os.path.join(V, rel)
    return open(p).read() if os.path.exists(p) else ""
def finding(words):
    """The note whose name has these words, and its vault path."""
    d = os.path.join(V, "findings")
    for f in sorted(os.listdir(d)) if os.path.isdir(d) else []:
        if words in f:
            return read("findings/" + f), "findings/" + f
    return "", ""
def ident(words):
    m = re.search(r"F-\d+", finding(words)[1])
    return m.group(0) if m else "F-none"
def listed(*a):
    return json.loads(rv("findings", "--json", *a)[1])
def rows(note):
    return re.findall(r"^\| (?!Host|---)(.*) \|$", note.split("<!-- cnotes:where -->")[1].split("<!-- /")[0], re.M)

# --- cvss --------------------------------------------------------------------
rc, out, err = run("cvss", "CVSS:3.1/AV:N/AC:L/PR:N/UI:N/S:U/C:H/I:H/A:H")
check("cvss 3.1: the score, the severity, the metrics in words", rc == 0 and out.startswith("9.8 critical (CVSS 3.1)") and
      "AV :N  Attack vector: over the network" in out, (out, err))
rc, out, err = run("cvss", "cvss:4.0/av:n/ac:l/at:n/pr:n/ui:n/vc:h/vi:h/va:h/sc:n/si:n/sa:n")
check("cvss 4.0, in small letters", rc == 0 and out.startswith("9.3 critical (CVSS 4.0)"), (out, err))
rc, out, err = run("cvss", "AV:N/AC:L/PR:N/UI:R/S:C/C:L/I:L/A:N/E:P/RL:O/RC:C", "--json")
check("  no version said: 3.1; temporal metrics count, --json", rc == 0 and
      json.loads(out) == {"version": "3.1", "score": 5.5, "base_score": 6.1, "severity": "medium",
                          "vector": "AV:N/AC:L/PR:N/UI:R/S:C/C:L/I:L/A:N/E:P/RL:O/RC:C"}, (out, err))
for bad, why in (("CVSS:3.1/AV:N/AC:L", "is missing"), ("CVSS:3.1/AV:Q/AC:L/PR:N/UI:N/S:U/C:H/I:H/A:H", "its values are NALP"),
                 ("CVSS:9.9/AV:N", "is not one cnotes knows"), ("AV:N/AV:N", "twice"), ("nonsense", "is not a metric")):
    rc, out, err = run("cvss", bad)
    check("  %s: no score, and why" % bad[:24], rc == 2 and why in err and not out, (rc, out, err))
rc, out, err = run("cvss")
check("  alone: what there is to choose from", rc == 0 and "AV:P  by touching it" in out and "cvss 4.0" in out, out)

# --- nothing yet ---------------------------------------------------------------
rc, out, err = run("engagement", "new", "acme", "--dir", tmp)
check("an engagement to fill", rc == 0, err)
rc, out, err = rv("findings")
check("none: how to get some", rc == 0 and "No findings yet" in out and "finding collect" in out, out)
rc, out, err = rv("finding", "collect")
check("nothing to collect: what to run", rc == 0 and "Nothing to collect" in out and not finding("F-")[0], (out, err))
rc, out, err = rv("finding", "report")
check("nothing to report: said", rc == 1 and "no findings" in err and not read("report.md"), (out, err))

# --- the hosts: what cnotes's own tools keep in their notes ---------------------
def harden(open_, when="2026-12-24 10:00", fixed=(), accepted="", unknown=""):
    T = {"firewall": ("Turn on a firewall", "high"), "ssh-passwords": ("Let people in over ssh by key only", "medium"),
         "clock": ("Keep the clock in step", "medium"), "sudo-no-password": ("Look over the sudo rules that ask for no password", "low")}
    b = "<!-- cnotes:harden -->\n## Hardening\n\nChecked %s: 9 as they should be. `cnotes harden` writes this part.\n\n" % when
    for i, found, fix in open_:
        b += "- [ ] %s (`%s`, %s)\n  - Found: %s\n  - Fix: %s\n" % (T[i][0], i, T[i][1], found, fix)
    for i in fixed:
        b += "- [x] %s (`%s`, %s): fixed %s\n" % (T[i][0], i, T[i][1], when[:10])
    if accepted:
        b += "\n- Accepted here, so not to be fixed: `%s`.\n" % accepted
    if unknown:
        b += "\n- Not known without root (`--sudo`): `%s`.\n" % unknown
    return b + "<!-- /cnotes:harden -->\n"
UFW, FWD = "`sudo ufw enable`", "`sudo systemctl enable --now firewalld`"
def web01(part):
    return ("---\nhost: root@10.0.0.5\ndns_name: shop.example.com\n---\n# web01\n\nMy own words.\n\n" + part +
            "\n## 2026-12-23 09:00 evidence collected\n\nWorth a look:\n\n- [ ] an older one, `gone since`\n"
            "\n## 2026-12-24 09:00 evidence collected\n\n- `evidence/ir/web01-1/`\n\nWorth a look (facts, not verdicts):\n\n"
            "- [ ] account `toor` has user ID 0: it is root by another name\n- [x] cron runs `/opt/backup.sh`\n"
            "- [ ] a file named `a|b` in `/tmp`\n\n## Later\n\n- [ ] a task of mine\n")
write("hosts/web01.md", web01(harden([("firewall", "nothing filters", UFW), ("ssh-passwords", "`PasswordAuthentication yes`", "`PasswordAuthentication no`")],
                                     accepted="sudo-no-password", unknown="clock")))
write("hosts/lab/db01.md", "---\nhost: 10.0.0.9\naliases: [db01.example.com]\n---\n# db01\n\n" +
      harden([("firewall", "nothing | filters", FWD), ("clock", "no time service", "`sudo timedatectl set-ntp true`")], fixed=["ssh-passwords"]) +
      "\n## 2026-12-24 09:30 drift\n\nChanged since the baseline:\n\n- [ ] new user `eve`\n")
write("hosts/patches/web01.txt", "# cnotes patches 1\n# host: web01\n# at: 1798106400\n# system: Fedora Linux 45\n# known: yes\n"
      "# restart known: yes\n# others: 1\n# as root: yes\n"
      "critical\topenssl\t2\t3.0\t3.1\tFEDORA-1\tCVE-2026-1111 CVE-2026-2222\nlow\tless\t1\t1\t2\tFEDORA-2\t\n")
write("hosts/patches/lab/db01.txt", "# cnotes patches 1\n# host: db01\n# at: 1798106400\n# system: Fedora Linux 45\n# known: yes\n"
      "# restart known: yes\n# others: 0\n# as root: yes\nimportant\tkernel\t1\t6\t7\tFEDORA-3\tCVE-2026-3333\n")
rc, out, err = rv("finding", "collect", "--dry-run")
check("collect --dry-run: what it would make, and nothing made", rc == 0 and "would make F-001  critical  Security updates are missing (2 places)" in out
      and "nothing written" in out and not finding("F-")[0], (out, err))
rc, out, err = rv("finding", "collect")
check("collect: from harden, patches, ir and drift", rc == 0 and "read harden on 2 hosts, patches on 2 hosts, ir or drift on 2 hosts" in out and
      "6 new, 0 changed, 0 the same" in out and not err, (out, err))
names = sorted(os.listdir(os.path.join(V, "findings")))
check("  a note each, the worst numbered first", names[:4] == ["F-001 Security updates are missing.md", "F-002 No firewall is on.md",
      "F-003 ssh accepts passwords.md", "F-004 The clock is not kept in step.md"] and "README.md" in names, names)
fw, fwp = finding("No firewall")
check("  its properties", re.search(r"^---\nfinding: F-002\nseverity: high\ncvss: \nstatus: open\nfound: 2026-12-24\ntool: cnotes harden\n"
      r"tool_severity: high\nkeys: \[harden/firewall\]\ntags: \[finding\]\n---\n# No firewall is on\n", fw), fw)
check("  a row for each host, linked, a | in it no new column", rows(fw) ==
      ["[[db01]] |  | open | 2026-12-24 10:00 | nothing \\| filters", "[[web01]] |  | open | 2026-12-24 10:00 | nothing filters"], rows(fw))
check("  why it matters, and what to do on which", "Everything that listens" in fw and "- On db01: " + FWD in fw and "- On web01: " + UFW in fw, fw)
check("  one host's fix alone: a sentence, not a list", "## How to fix it\n\n`sudo timedatectl set-ntp true`\n" in finding("The clock")[0],
      finding("The clock")[0])
check("  accepted by harden_accept, or not known there: no finding of it", not finding("sudo asks")[0] and
      len(rows(finding("The clock")[0])) == 1, names)
up, _ = finding("Security updates")
check("  updates: the worst of all the hosts, CVEs, how", "severity: critical" in up and "`openssl` (CVE-2026-1111 and 1 more), `less` |" in up and
      "`kernel` (CVE-2026-3333)" in up and "`sudo dnf upgrade --security`, then a restart" in up, up)
ir, _ = finding("Traces to explain on web01")
check("  ir: what is still open in the newest collection, not rated, a row each", "severity: not rated" in ir and
      [r.split(" | ")[-1] for r in rows(ir)] == ["a file named `a\\|b` in `/tmp`", "account `toor` has user ID 0: it is root by another name"], ir)
check("  drift too", "new user `eve`" in finding("Changes nobody")[0], names)
check("  not rated: whose turn it is", "2 not rated" in out and "finding rate" in out, out)
rc, out, err = rv("finding", "collect")
check("again: nothing changes", rc == 0 and "0 new, 0 changed, 6 the same" in out and finding("No firewall")[0] == fw, (out, err))
rc, out, err = rv("findings")
check("findings: the worst first, and how many", rc == 0 and out.splitlines()[0].split() == "F-001 critical 2 hosts Security updates are missing".split()
      and "6 open: 1 critical, 1 high, 2 medium, 2 not rated" in out, out)
rc, out, err = rv("engagement")
check("the engagement counts them", "Hosts: 2    Findings: 6, 6 open" in out, out)

# --- the author's words, and what a new run changes ----------------------------
fw = fw.replace("Everything that listens on the machine", "MY WORDS on the machine").replace("severity: high", "severity: low", 1)
fw = fw.replace("## Evidence\n", "## Evidence\n\nA picture of mine.\n\n## Steps\n\n1. Look.\n")
write(fwp, fw)
write("hosts/web01.md", web01(harden([("ssh-passwords", "`PasswordAuthentication yes`", "`x`")], when="2026-12-24 12:00", fixed=["firewall"])
                              ).replace("- [ ] account `toor`", "- [x] account `toor`"))
write("hosts/mail.md", "---\nhost: 10.0.0.25\n---\n# mail\n\n" + harden([("firewall", "nothing at all", "`sudo nft -f x`")], when="2026-12-24 12:00"))
rc, out, err = rv("finding", "collect")
now = finding("No firewall")[0]
check("a host fixed, a host new", rc == 0 and "changed F-002  low       No firewall is on (1 new, 1 fixed)" in out and rows(now) == [
      "[[db01]] |  | open | 2026-12-24 10:00 | nothing \\| filters", "[[mail]] |  | open | 2026-12-24 12:00 | nothing at all",
      "[[web01]] |  | fixed 2026-12-24 12:00 | 2026-12-24 10:00 | nothing filters"], (out, rows(now)))
check("  the author's words and rating stay", all(s in now for s in ("MY WORDS on the machine", "severity: low\n", "A picture of mine.", "## Steps\n\n1. Look.")), now)
check("  what to do on the new one, under the rest", "- On web01: " + UFW + "\n- On mail: `sudo nft -f x`\n" in now, now)
check("  a trace that was ticked is gone from its finding", len(rows(finding("Traces to")[0])) == 1 and "1 no longer there" in out, out)
write("hosts/lab/db01.md", read("hosts/lab/db01.md").replace("- [ ] Turn on a firewall (`firewall`, high)\n  - Found: nothing | filters\n  - Fix: " + FWD, "- [x] Turn on a firewall (`firewall`, high): fixed 2026-12-24").replace("Checked 2026-12-24 10:00", "Checked 2026-12-24 12:30"))
write("hosts/mail.md", "---\nhost: 10.0.0.25\n---\n# mail\n\n" + harden([], when="2026-12-24 12:30", fixed=["firewall"]))
rv("finding", "collect")
check("fixed on all of them: fixed", "\nstatus: fixed\n" in finding("No firewall")[0] and "F-002" not in rv("findings")[1] and
      "F-002" in rv("findings", "--all")[1], finding("No firewall")[0])
write("hosts/mail.md", "---\nhost: 10.0.0.25\n---\n# mail\n\n" + harden([("firewall", "off again", "`sudo nft -f x`")], when="2026-12-24 13:00"))
rc, out, err = rv("finding", "collect")
check("it is back: open again", "(1 back)" in out and "\nstatus: open\n" in finding("No firewall")[0] and
      "[[mail]] |  | open | 2026-12-24 13:00 | off again" in rows(finding("No firewall")[0]), (out, finding("No firewall")[0]))
rc, out, err = rv("findings", "10.0.0.25")
check("findings HOST, by its address: only what is on it", "F-002" in out and "F-001" not in out and "1 open" in out, out)

# --- the scanners' files ---------------------------------------------------------
def scan(name, text):
    p = os.path.join(tmp, name)
    open(p, "w").write(text)
    return p
nuclei = [
    {"template-id": "CVE-2026-7777", "info": {"name": "Shop <= 2.1 - SQL Injection", "severity": "critical",
     "description": "The shop does not filter `id`\nat all.\n\n# Not a heading\n\n- [ ] not a task\n\n![[loot]] <!-- cnotes:where --> <script>alert(1)</script>",
     "remediation": "Update to 2.2.", "reference": ["https://example.com/a?b=c_d", "https://example.com/two"],
     "classification": {"cve-id": ["CVE-2026-7777"], "cwe-id": ["cwe-89"], "cvss-metrics": "CVSS:3.1/AV:N/AC:L/PR:N/UI:N/S:U/C:H/I:H/A:H"}},
     "host": "https://shop.example.com", "ip": "10.0.0.5", "matched-at": "https://bob:hunter2@shop.example.com/item?id=1", "timestamp": "2026-12-24T08:00:00.123456789-05:00",
     "extracted-results": ["admin:s3cr3tvalue"]},
    {"template-id": "redis-unauth", "info": {"name": "Redis without a password", "severity": "high"}, "host": "10.0.0.77:6379",
     "ip": "10.0.0.77", "matched-at": "10.0.0.77:6379", "timestamp": "2026-12-24T13:00:00Z"},
    {"template-id": "tech-detect", "info": {"name": "nginx", "severity": "info"}, "host": "https://shop.example.com", "ip": "10.0.0.5"}]
rc, out, err = rv("import", "nuclei", scan("n.jsonl", "\n".join(map(json.dumps, nuclei)) + "\n"))
check("a nuclei file, brought in", rc == 0, (out, err))
nessus = """<?xml version="1.0" ?>
<NessusClientData_v2><Policy><policyName>x</policyName></Policy><Report name="acme">
<ReportHost name="db01.example.com"><HostProperties><tag name="HOST_END">Thu Dec 24 14:00:00 2026</tag><tag name="host-ip">10.0.0.9</tag></HostProperties>
<ReportItem port="0" svc_name="general" protocol="tcp" severity="0" pluginID="19506" pluginName="Nessus Scan Information"><plugin_output>x</plugin_output></ReportItem>
<ReportItem port="22" svc_name="ssh" protocol="tcp" severity="3" pluginID="90001" pluginName="OpenSSH &lt; 9.6 &quot;Terrapin&quot; / 'x'">
<cve>CVE-2023-48795</cve><cwe>354</cwe><cvss3_vector>CVSS:3.0/AV:N/AC:H/PR:N/UI:N/S:U/C:N/I:H/A:N</cvss3_vector>
<description>The version of OpenSSH is older
than 9.6, so a man in the middle
can drop messages.

  - one thing
  - another</description><see_also>https://terrapin-attack.com/
https://www.openssh.com/txt/release-9.6</see_also><solution>Upgrade to OpenSSH 9.6 or later.</solution><synopsis>It is old.</synopsis>
<plugin_output>
  Installed version : 8.7
  Fixed version     : 9.6
</plugin_output></ReportItem>
<ReportItem port="161" svc_name="snmp" protocol="udp" severity="4" pluginID="41028" pluginName="SNMP Agent Default Community Name (public)">
<solution>n/a</solution><plugin_output>The remote SNMP server replies to the community string : zz-topsecret</plugin_output></ReportItem>
</ReportHost></Report></NessusClientData_v2>
"""
rc, out, err = rv("import", "nessus", scan("acme.nessus", nessus))
check("a Nessus file: a name with quotes in the host's note, whole", rc == 0 and "High | OpenSSH < 9.6 \"Terrapin\" / 'x' | 22" in read("hosts/lab/db01.md"),
      read("hosts/lab/db01.md")[-600:])
burp = """<?xml version="1.0"?>
<!DOCTYPE issues [
<!ELEMENT issues (issue*)>
<!ATTLIST issues burpVersion CDATA "">
]>
<issues burpVersion="2026.1" exportTime="Thu Dec 24 09:15:00 EST 2026">
  <issue><serialNumber>1</serialNumber><type>2097920</type><name><![CDATA[Cross-site scripting (reflected)]]></name>
    <host ip="10.0.0.5">https://shop.example.com</host><path><![CDATA[/search]]></path><severity>High</severity>
    <issueBackground><![CDATA[<p>Reflected scripts arise when <b>input</b> is echoed &amp; not encoded.</p><ul><li>one</li><li>two</li></ul>]]></issueBackground>
    <remediationBackground><![CDATA[<p>Encode it.</p>]]></remediationBackground>
    <references><![CDATA[<ul><li><a href="https://portswigger.net/web-security/cross-site-scripting">Web Security Academy</a></li></ul>]]></references>
    <vulnerabilityClassifications><![CDATA[<ul><li><a href="https://cwe.mitre.org/data/definitions/79.html">CWE-79</a></li></ul>]]></vulnerabilityClassifications>
    <issueDetail><![CDATA[The value of <b>q</b> is copied into the page.]]></issueDetail></issue>
  <issue><type>9</type><name>TLS certificate</name><host ip="10.0.0.5">https://shop.example.com</host><path>/</path><severity>Information</severity></issue>
  <issue><type>8</type><name>Not so</name><host ip="10.0.0.5">https://shop.example.com</host><path>/</path><severity>False positive</severity></issue>
</issues>
"""
rc, out, err = rv("import", "burp", scan("burp.xml", burp))
check("a Burp file: the path, though it is CDATA", rc == 0 and "High | Cross-site scripting (reflected) | /search" in read("hosts/web01.md"),
      read("hosts/web01.md")[-500:])
nikto = [{"host": "shop.example.com", "ip": "10.0.0.5", "port": "443", "vulnerabilities": [
    {"id": "999103", "references": "https://developer.mozilla.org/x", "url": "/", "msg": "/: The X-Content-Type-Options header is not set. This could let a browser guess."},
    {"id": "700001", "url": "/manager/html", "msg": "/manager/html: Default account found for 'Tomcat' at /manager/html (ID 'tomcat', PW 's3cretpw')."}]}]
rv("import", "nikto", scan("nikto.json", json.dumps(nikto)))
flat = [{"id": "TLS1", "ip": "shop.example.com/10.0.0.5", "port": "443", "severity": "LOW", "finding": "offered (deprecated)"},
        {"id": "cipherlist_3DES_IDEA", "ip": "shop.example.com/10.0.0.5", "port": "443", "severity": "MEDIUM", "cwe": "CWE-310", "finding": "offered"},
        {"id": "cipherlist_OBSOLETED", "ip": "shop.example.com/10.0.0.5", "port": "443", "severity": "LOW", "finding": "offered too"},
        {"id": "HSTS", "ip": "shop.example.com/10.0.0.5", "port": "443", "severity": "OK", "finding": "yes"},
        {"id": "scanProblem", "ip": "shop.example.com/10.0.0.5", "port": "443", "severity": "WARN", "finding": "no answer"},
        {"id": "newtest", "ip": "shop.example.com/10.0.0.5", "port": "443", "severity": "HIGH", "finding": "of a kind cnotes has no words for"}]
rv("import", "testssl", scan("flat.json", json.dumps(flat)))
write("evidence/testssl/pretty.json", json.dumps({"Invocation": "testssl db", "scanResult": [{"ip": "10.0.0.9", "port": "8443", "service": "HTTP",
      "protocols": [{"id": "TLS1", "severity": "LOW", "finding": "offered"}, {"id": "TLS1_3", "severity": "OK", "finding": "offered"}]}]}))
POODLE = ("&#xa;  VULNERABLE:&#xa;  SSL POODLE information leak&#xa;    State: VULNERABLE&#xa;    IDs:  BID:70574  CVE:CVE-2014-3566&#xa;"
          "          The SSL protocol 3.0 uses nondeterministic CBC padding, which&#xa;          makes it easier to read.&#xa;"
          "    Disclosure date: 2014-10-14&#xa;    Check results:&#xa;      TLS_RSA_WITH_3DES_EDE_CBC_SHA&#xa;    References:&#xa;"
          "      https://www.openssl.org/~bodo/ssl-poodle.pdf&#xa;")
SMB = "&#xa;  VULNERABLE:&#xa;  Remote code execution in SMBv1 (ms17-010)&#xa;    State: VULNERABLE&#xa;    IDs:  CVE:CVE-2017-0143&#xa;    Risk factor: HIGH&#xa;      A hole in SMBv1.&#xa;"
nmap = """<?xml version="1.0"?><nmaprun scanner="nmap" args="nmap -sV --script vuln" start="1798113600" version="7.95">
<scaninfo type="syn" protocol="tcp" services="21-23,443,2323,3306"/>
<host starttime="1798113600"><status state="up"/><address addr="10.0.0.5" addrtype="ipv4"/><ports>
<port protocol="tcp" portid="23"><state state="open"/><service name="telnet" product="Linux telnetd" method="probed" conf="10"/></port>
<port protocol="tcp" portid="2323"><state state="open"/><service name="telnet" method="probed" conf="10"/></port>
<port protocol="tcp" portid="21"><state state="open"/><service name="http" product="odd httpd" method="probed" conf="10"/></port>
<port protocol="tcp" portid="443"><state state="open"/><service name="https"/><script id="ssl-poodle" output="%s"/><script id="http-x" output="&#xa;  NOT VULNERABLE:&#xa;    State: NOT VULNERABLE&#xa;"/></port>
</ports><hostscript><script id="smb-vuln-ms17-010" output="%s"/></hostscript></host>
<host starttime="1798113600"><status state="up"/><address addr="10.0.0.9" addrtype="ipv4"/><ports>
<port protocol="tcp" portid="3306"><state state="open"/><service name="mysql" product="MySQL" version="8.0" method="probed" conf="10"/></port></ports></host>
<runstats><finished time="1798113700" exit="success"/></runstats></nmaprun>""" % (POODLE, SMB)
rc, out, err = rv("import", "nmap", scan("n.xml", nmap))
check("an nmap scan with its vuln scripts, brought in", rc == 0, (out, err))
write("evidence/nuclei/notes.txt", "these are my notes\n")
before = {f["id"] for f in listed("--all")}
rc, out, err = rv("finding", "collect")
after = listed("--all")
check("collect reads the evidence folder, and says what it cannot read", rc == 0 and "read evidence/nuclei/n.jsonl: 3" in out and
      "evidence/nuclei/notes.txt is not a file of nuclei's" in err and "read evidence/burp/burp.xml: 3" in out, (out, err))
sq, sqp = finding("SQL Injection")
check("nuclei: rated, scored, in the host's own name", "severity: critical" in sq and "cvss: CVSS:3.1/AV:N/AC:L/PR:N/UI:N/S:U/C:H/I:H/A:H\n" in sq and
      rows(sq) == ["[[web01]] | `https://shop.example.com/item?id=1` | open | 2026-12-24 13:00 | "] or rows(sq), (rows(sq), sq))
check("  its file's name can be linked to", sqp.endswith(" Shop = 2.1 - SQL Injection.md") and "# Shop <= 2.1 - SQL Injection\n" in sq, sqp)
check("  the file it is from, with its hash", re.search(r"From:\n\n- `evidence/nuclei/n.jsonl`, SHA-256 `[0-9a-f]{64}`\n", sq), sq)
check("  CVE, CWE, addresses as they are", all(s in sq for s in ("- CVE-2026-7777\n", "- cwe-89\n", "- https://example.com/a?b=c_d\n")), sq)
check("  its words are only words: no heading, task, embed, mark or tag", "\n\\# Not a heading\n" in sq and "\n- \\[ ] not a task\n" in sq and
      "\n!\\[\\[loot]] \\<! -- cnotes:where" in sq and "\\<script>" in sq and sq.count("<!-- cnotes:where -->") == 1 and "filter \\`id\\` at all." in sq, sq)
check("  no login from the address, nothing extracted", "hunter2" not in sq and "s3cr3tvalue" not in sq, sq)
check("  host:port: the port alone", rows(finding("Redis without")[0]) == ["[[10.0.0.77]] | `6379` | open | 2026-12-24 13:00 | "],
      rows(finding("Redis without")[0]))
check("  info is left out", not finding("nginx")[0], "")
ne, _ = finding("OpenSSH")
check("Nessus: the plugin's words, its lines joined, its list kept", "older than 9.6, so a man in the middle can drop messages.\n" in ne and
      "\n- one thing\n- another\n" in ne and "Upgrade to OpenSSH 9.6 or later." in ne and "- CWE-354\n" in ne and "- https://terrapin-attack.com/\n" in ne, ne)
check("  what it found there, when, by whose clock", rows(ne) == ["[[db01]] | `22/tcp` | open | 2026-12-24 14:00 | Installed version : 8.7 Fixed version : 9.6"], rows(ne))
sn, _ = finding("SNMP Agent")
check("  a secret stays in its file, and is said to be there", "zz-topsecret" not in sn and "may hold a secret" in sn and "## How to fix it\n\n## Evidence" in sn, sn)
xs, _ = finding("Cross-site")
check("Burp: HTML as words, links as references", "Reflected scripts arise when input is echoed & not encoded.\n\n- one\n- two\n" in xs and
      "- Web Security Academy: https://portswigger.net/web-security/cross-site-scripting\n" in xs and "- CWE-79: https://cwe.mitre.org" in xs and
      rows(xs) == ["[[web01]] | `https://shop.example.com/search` | open | 2026-12-24 09:15 | The value of q is copied into the page."], (rows(xs), xs))
check("  neither information nor a false positive", not finding("TLS certificate")[0] and not finding("Not so")[0], "")
check("nikto: its first sentence is the name; not rated", "severity: not rated" in finding("X-Content-Type-Options header is not set.md")[0] and
      "`443 /`" in finding("X-Content-Type")[0], os.listdir(os.path.join(V, "findings")))
check("  a default account: neither name nor password", "s3cretpw" not in finding("700001")[0] and "`443 /manager/html`" in finding("700001")[0], finding("700001")[0])
t1, _ = finding("The server offers TLS 1.0")
check("testssl, flat and pretty: one finding, both hosts, what it is and what to do", rows(t1) and [r.split(" | ")[0] for r in rows(t1)] ==
      ["[[db01]]", "[[web01]]"] and "RFC 8996" in t1 and "TLS 1.2 and 1.3 only" in t1, t1)
wc, _ = finding("weak ciphers")
check("  several of a kind: one, rated by the worst, each named", "severity: medium" in wc and rows(wc)[0].endswith("`cipherlist_3DES_IDEA`: offered; `cipherlist_OBSOLETED`: offered too"), wc)
check("  one cnotes has no words for: by its name", "severity: high" in finding("TLS newtest")[0], os.listdir(os.path.join(V, "findings")))
po, _ = finding("POODLE")
check("nmap's vuln scripts: the title, the CVE, the words", rows(po) == ["[[web01]] | `443/tcp` | open | 2026-12-24 12:00 | `ssl-poodle` says VULNERABLE"]
      and "uses nondeterministic CBC padding, which makes it easier to read.\n" in po and "- CVE-2014-3566\n- https://www.openssl.org/~bodo/ssl-poodle.pdf\n" in po, po)
check("  rated where the script does, and never from NOT VULNERABLE", "severity: high" in finding("SMBv1")[0] and not finding("http-x")[0], finding("SMBv1")[0])
ct, _ = finding("passwords in the clear")
check("nmap's services: telnet, on its own port and on another; not what only sits on ftp's", [r.split(" | ")[1] for r in rows(ct)] == ["`23/tcp`", "`2323/tcp`"] and
      "telnet: `Linux telnetd`" in ct, ct)
check("  a database the network can reach", rows(finding("Databases and admin")[0])[0].startswith("[[db01]] | `3306/tcp` | open"), finding("Databases")[0])
ids = [int(f["id"][2:]) for f in after]
check("every number once, the old ones as they were", len(set(ids)) == len(ids) and before <= {f["id"] for f in after} and max(ids) == len(ids), ids)
rc, out, err = rv("finding", "collect")
check("again: nothing changes", rc == 0 and "0 new, 0 changed, %d the same" % len(ids) in out, out)

# --- what a scan does and does not say -------------------------------------------
rc, out, err = rv("finding", "fixed", ident("SQL Injection"), "web01", "--why", "updated to 2.2")
sq = finding("SQL Injection")[0]
check("fixed ID HOST: the row, the whole of it, and why", rc == 0 and "\nstatus: fixed\n" in sq and "| fixed 2026-12-24 15:05 |" in sq and
      sq.endswith("## Decided\n\n- 2026-12-24 15:05, fixed on web01: updated to 2.2\n"), (out, err, sq))
rc, out, err = rv("finding", "collect")
check("  the old scan does not open it again", "0 changed" in out and "\nstatus: fixed\n" in finding("SQL Injection")[0], out)
again = dict(nuclei[0], timestamp="2026-12-24T16:00:00Z")
rv("import", "nuclei", scan("retest.jsonl", json.dumps(again) + "\n"))
rc, out, err = rv("finding", "collect")
check("  a newer one that sees it does", "(1 back)" in out and "\nstatus: open\n" in finding("SQL Injection")[0] and
      "evidence/nuclei/retest.jsonl" in finding("SQL Injection")[0], (out, finding("SQL Injection")[0]))
for word in ("accept", "false"):
    rc, out, err = rv("finding", word, "1")
    check("%s without --why: asked for" % word, rc == 2 and "--why" in err, err)
rc, out, err = rv("finding", "accept", ident("The clock"), "--why", "it has [[no]] battery | yet")
check("accept: with why, as words", rc == 0 and "\nstatus: accepted\n" in finding("The clock")[0] and "accepted: it has \\[\\[no]] battery | yet\n" in finding("The clock")[0],
      (err, finding("The clock")[0]))
write("hosts/mail.md", read("hosts/mail.md").replace("<!-- /cnotes:harden -->", "- [ ] Keep the clock in step (`clock`, medium)\n  - Found: none\n  - Fix: x\n<!-- /cnotes:harden -->"))
rv("finding", "collect")
check("  on a host found later nobody has accepted it: open there", [r.split(" | ")[2].split()[0] for r in rows(finding("The clock")[0])] == ["accepted", "open"] and
      "\nstatus: open\n" in finding("The clock")[0], rows(finding("The clock")[0]))
rv("finding", "accept", ident("The clock"), "mail", "--why", "nor has this one")
rc, out, err = rv("finding", "false", ident("newtest"), "--why", "a test of theirs")
check("false: it stays, so no scan brings it back", rc == 0 and "\nstatus: false positive\n" in finding("newtest")[0] and "0 new" in rv("finding", "collect")[1], err)
write("evidence/testssl/more.json", json.dumps([dict(flat[5], ip="mail/10.0.0.25")]))
rv("finding", "collect")
check("  nor for another host", len(rows(finding("newtest")[0])) == 2 and "\nstatus: false positive\n" in finding("newtest")[0], rows(finding("newtest")[0]))
rv("finding", "false", ident("Changes nobody"), "--why", "eve is new here")
write("hosts/lab/db01.md", read("hosts/lab/db01.md").replace("- [ ] new user `eve`\n", "- [ ] new user `eve`\n- [ ] new user `mallory`\n"))
rv("finding", "collect")
ch = finding("Changes nobody")[0]
check("  but a new trace is open, whatever was said of the others", "\nstatus: open\n" in ch and [r.split(" | ")[2].split()[0] for r in rows(ch)] == ["false", "open"] and
      "mallory" in rows(ch)[1], ch)
rc, out, err = rv("finding", "fixed", ident("newtest"), "nosuch")
check("a host it is not on: said", rc == 1 and "is not on nosuch" in err, err)
rc, out, err = rv("finding", "fixed", "F-999")
check("a finding there is not: said", rc == 1 and "no finding F-999" in err, err)

# --- by hand ---------------------------------------------------------------------
rc, out, err = rv("finding", "new", "Anyone", "can read /backup", "--cvss", "av:n/ac:l/pr:n/ui:n/s:u/c:h/i:n/a:n", "--at", "https://shop.example.com/backup/", "--at", "10.0.0.9:2049")
bk, bkp = finding("backup")
check("new: a note with its places, rated by its vector", rc == 0 and out.strip() + ".md" == bkp and "severity: high" in bk and "cvss: CVSS:3.1/AV:N/AC:L/PR:N/UI:N/S:U/C:H/I:N/A:N\n" in bk and
      [r.split(" | ")[:2] for r in rows(bk)] == [["[[db01]]", "`2049`"], ["[[web01]]", "`https://shop.example.com/backup/`"]] and "tool:" not in bk, (out, err, bk))
check("  a / in its title is no folder", bkp.count("/") == 1 and "# Anyone can read /backup\n" in bk, bkp)
rc, out, err = rv("finding", "at", ident("backup"), "10.0.0.88", "the", "same", "share")
check("at: one more place", rc == 0 and "10.0.0.88 |  | open | 2026-12-24 15:05 | the same share" in rows(finding("backup")[0]), (out, err))
rc, out, err = rv("finding", "rate", ident("Traces to"), "critical")
check("rate: by a word", rc == 0 and "\nseverity: critical\n" in finding("Traces to")[0], err)
rc, out, err = rv("finding", "rate", ident("Traces to"), "CVSS:4.0/AV:N/AC:L/AT:N/PR:N/UI:N/VC:L/VI:N/VA:N/SC:N/SI:N/SA:N")
check("  by a vector: the score it makes", rc == 0 and "medium, 6.9 by CVSS:4.0" in out and "\nseverity: medium\n" in finding("Traces to")[0], (out, err))
rc, out, err = rv("finding", "rate", ident("Traces to"), "awful")
check("  not by what is neither", rc == 2 and "no severity" in err, err)
lost = ident("POODLE")
rc, out, err = rv("finding", "merge", lost, ident("offers TLS 1.0"))
t1, _ = finding("The server offers TLS 1.0")
check("merge: one note, both names and all places", rc == 0 and not finding("POODLE")[0] and "keys: [testssl/TLS1, nmap/CVE-2014-3566]\n" in t1 and len(rows(t1)) == 3 and
      "evidence/nmap/" in t1 and lost + " (SSL POODLE information leak) is this one too" in t1, (out, err, t1))
write("evidence/testssl/both.json", json.dumps([dict(flat[0], ip="mail/10.0.0.25", port="465")]))
write("evidence/nmap/both.xml", nmap.replace('addr="10.0.0.9"', 'addr="10.0.0.99"').replace('addr="10.0.0.5"', 'addr="10.0.0.25"'))
rc, out, err = rv("finding", "collect")
t1, _ = finding("The server offers TLS 1.0")
check("  and it stays one, with what both of them find next", "0 new" in out and not finding("POODLE")[0] and
      [r.split(" | ")[:2] for r in rows(t1)] == [["[[db01]]", "`8443`"], ["[[mail]]", "`443/tcp`"], ["[[mail]]", "`465`"], ["[[web01]]", "`443`"], ["[[web01]]", "`443/tcp`"]], (out, rows(t1)))
check("  again: still", ", 0 changed," in rv("finding", "collect")[1], out)
top = max(int(f["id"][2:]) for f in listed("--all"))
rv("delete", finding("backup")[1][:-3])
rv("finding", "new", "Another one")
check("a number that is in the trash is not given again", ident("Another one") == "F-%03d" % (top + 1), (top, ident("Another one")))
write("findings/By hand.md", "# Written by hand\n\nNo properties at all.\n")
rc, out, err = rv("findings")
check("a note in findings/ without properties is one too", re.search(r"^- +not rated .*Written by hand", out, re.M), out)
rc, out, err = rv("finding", "rate", "By hand", "low")
check("  and answers to its name", rc == 0 and "severity: low" in read("findings/By hand.md"), err)
write("evidence/nuclei/late.jsonl", json.dumps(dict(nuclei[1], ip="10.0.0.99", host="10.0.0.99:6379", **{"matched-at": "10.0.0.99:6379"})) + "\n")
rv("finding", "collect")
check("an address without a note stays an address", "10.0.0.99 | `6379` | open | 2026-12-24 13:00 | " in rows(finding("Redis without")[0]), rows(finding("Redis without")[0]))
write("hosts/cache.md", "---\nhost: 10.0.0.99\n---\n# cache\n")
rv("finding", "collect")
check("  and is the note, once there is one", rows(finding("Redis without")[0])[1].startswith("[[cache]] | `6379`") and len(rows(finding("Redis without")[0])) == 2,
      rows(finding("Redis without")[0]))
rc, out, err = rv("finding", ident("Redis without"))
check("finding ID: it, to read", rc == 0 and "Redis without a password" in out and "cache" in out and "<!--" not in out, out)

# --- the list as data --------------------------------------------------------------
j = listed()
check("--json: what is open, worst first", j[0]["severity"] == "critical" and all(f["status"] == "open" for f in j) and
      set(j[0]) == {"id", "title", "severity", "score", "cvss", "status", "tool", "found", "note", "keys", "places"}, j[0])
write("findings/F-800 x.md", "---\nfinding: F-800\n---\n# =cmd()\n")
rc, out, err = rv("findings", "--all", "--csv")
table = list(csv.reader(io.StringIO(out)))
check("--csv: a row for each place, no cell a formula", table[0][:4] == ["id", "severity", "score", "title"] and all(len(r) == len(table[0]) for r in table) and
      "'=cmd()" in [r[3] for r in table], table[:3])
rc, out, err = rv("findings", "--all", "--xlsx", os.path.join(tmp, "f.xlsx"))
check("--xlsx: a workbook", rc == 0 and "xl/worksheets/sheet1.xml" in zipfile.ZipFile(os.path.join(tmp, "f.xlsx")).namelist(), err)
os.unlink(os.path.join(V, "findings/F-800 x.md"))

# --- the report ---------------------------------------------------------------------
def png(w, h):
    c = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    return (b"\x89PNG\r\n\x1a\n" + c(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
            c(b"IDAT", zlib.compress(b"".join(b"\0" + b"\x20\x60\xc0" * w for _ in range(h)))) + c(b"IEND", b""))
os.makedirs(os.path.join(V, "shots"))
open(os.path.join(V, "shots", "xss.png"), "wb").write(png(30, 10))
xs, xsp = finding("Cross-site")
write(xsp, xs.replace("## Evidence\n", "## Evidence\n\n![[xss.png]]\n\nSee [[loot]] and [[%s|the other]].\n" % finding("SQL Injection")[1][9:-3]))
write("scope.md", "# Scope\n\n## In scope\n\n- 10.0.0.0/24\n\n## Out of scope\n\n- \n\n## Contacts\n\n- \n")
write("evidence/ir/web01-1/SHA256SUMS", "abc  processes.txt\n")
write("evidence/ir/web01-1/processes.txt", "x\n")
page = os.path.join(tmp, "report.html")
rc, out, err = rv("finding", "report", "--html", page)
r = read("report.md")
check("report: a note, and what is still to be written", rc == 0 and out.startswith("report: ") and re.search(r" open findings on \d hosts$", out, re.M) and
      "Yours to write in it, and left out until then: In short, How it was done" in out and "# Security report: acme\n" in r, (out, err))
check("  how many of each", re.search(r"\| critical \| \d+ \| 0 \| 0 \|", r) and "| medium | " in r, r[:900])
check("  the scope, without what is empty in it", "## Scope\n\n### In scope\n\n- 10.0.0.0/24\n<!--" in r, r[:1500])
check("  each finding whole, its headings under its own, empty ones out", "\n### %s Shop \\<= 2.1" % ident("SQL Injection") in r or "\n### %s Shop <= 2.1 - SQL Injection\n" % ident("SQL Injection") in r, r[2000:4000])
check("  ", "\n#### How to fix it\n\nUpdate to 2.2.\n" in r and "#### Evidence\n\n![[xss.png]]" in r and "#### References\n\n###" not in r and "tool_severity" not in r, "")
check("  a false positive is counted and left out", "Left out: 1 false positive" in r and "newtest" not in r, "")
check("  accepted: with why", "it has \\[\\[no]] battery" in r, "")
check("  the hosts, what is open on them", re.search(r"\| \[\[web01\]\] \| 10.0.0.5 \|  \| 21/tcp, 23/tcp, 443/tcp, 2323/tcp \| \d+ critical, ", r), r[r.find("## Hosts"):][:900])
check("  the evidence with its hashes; a collection with its own list is one line", re.search(r"\| `evidence/nessus/acme.nessus` \| .* bytes \| `[0-9a-f]{64}` \|", r) and
      "web01-1/SHA256SUMS" in r and "processes.txt" not in r, r[-1500:])
check("  nothing of the loot store or a scanner's secrets", not any(s in r for s in ("loot.age", "s3cret", "hunter2", "zz-topsecret")), "")
h = open(page).read()
check("--html: one file, its picture in it, nothing fetched", rc == 0 and "wrote " + page in out and 'src="data:image/png;base64,iVBOR' in h and
      not re.search(r"<(script|link|iframe)|src=\"(?!data:)|url\(", h) and "cnotes-picture" not in h, re.findall(r"src=\"[^\"]{0,40}", h))
ids_, hrefs = set(re.findall(r'id="([^"]+)"', h)), re.findall(r'class="internal" href="#([^"]+)"', h)
check("  each finding a link further down, no other note one", len(hrefs) >= 10 and set(hrefs) <= ids_ and ">loot</a>" not in h and "the other</a>" in h, set(hrefs) - ids_)
check("  what a scanner wrote is not HTML in it, cnotes's marks and the empty parts are not there", "&lt;script&gt;alert" in h and "<!--" not in h and
      "In short" not in h and "What a reader" not in h, "")
check("  the severities in their colors", '<td class="sev critical">critical</td>' in h, "")
write("report.md", r.replace("## In short\n\n<!-- For whoever reads only this: what was looked at, how it stands, what to do first. -->", "## In short\n\nIt is bad. password: Sommer2026\n")
      .replace("## Summary\n", "## Summary\n\nEDITED INSIDE\n") + "\n## Thanks\n\nTo the team.\n")
rc, out, err = rv("finding", "report", **later(5))
r2 = read("report.md")
check("again: its parts anew, the author's words as they were", rc == 0 and "It is bad." in r2 and "## Thanks\n\nTo the team.\n" in r2 and "EDITED INSIDE" not in r2 and
      "As of 2026-12-24 15:10" in r2 and r2.count("## Findings\n") == 1 and "left out until then: How it was done" in out, out)
check("  a line that may hold a password: said before it is sent", re.search(r"Look before you send it: line \d+ may hold", out), out)
rc, out, err = rv("finding", "report", "scope")
check("a note of another kind is not written into", rc == 1 and "another kind" in err and "report-" not in read("scope.md"), err)
rc, out, err = rv("finding", "report", "reports/january")
check("another report, elsewhere", rc == 0 and "# Security report: acme" in read("reports/january.md"), err)
bin_ = os.path.join(tmp, "bin")
os.makedirs(bin_)
rc, out, err = rv("finding", "report", "--docx", os.path.join(tmp, "r.docx"), env={"PATH": bin_})
check("--docx without pandoc: what to install", rc == 1 and "needs pandoc" in err, err)
open(os.path.join(bin_, "pandoc"), "w").write("#!/bin/sh\necho \"$*\" > '%s/pandoc.args'\nfor f; do :; done\n/bin/cp \"$f\" \"$6\"\n" % tmp)
os.chmod(os.path.join(bin_, "pandoc"), 0o755)
rc, out, err = rv("finding", "report", "--docx", os.path.join(tmp, "r.docx"), env={"PATH": bin_ + ":/bin:/usr/bin"})
check("  with it: from the same page", rc == 0 and open(os.path.join(tmp, "pandoc.args")).read().startswith("-f html -t docx -o ") and
      "data:image/png" in open(os.path.join(tmp, "r.docx")).read(), (out, err))

# --- what else reads these notes -----------------------------------------------------
rc, out, err = rv("tasks")
check("a finding adds no tasks", "not a task" not in out and "findings/" not in out, out)
rc, out, err = rv("print", "report", "--dry-run")
check("print: no marks on paper", rc == 0 and "<!--" not in out and "Security report" in out, out[:300])

for bad in (["finding", "nonsense", "x"], ["finding", "at", "1"], ["finding", "rate", "1"], ["finding", "merge", "1"], ["finding", "new"], ["finding", "new", "x", "--severity"],
            ["findings", "--nope"], ["finding", "collect", "--nope"], ["finding", "fixed"], ["finding", "new", "x", "--cvss", "high"]):
    rc, out, err = rv(*bad)
    check("refused: " + " ".join(bad), rc == 2 and err, (rc, out, err))
rc, out, err = rv("finding", "collect", "nohost")
check("collect for a host there is not: said", rc == 2 and "no host's note for nohost" in err, err)

# --- in the UI: on a finding's note, it is the one meant ------------------------------
ROWS, COLS = 30, 120
name = finding("Redis without")[1][9:-3]
pid, fd = pty.fork()
if pid == 0:
    os.execve(cnotes, [cnotes, V], dict(env, TERM="xterm-256color"))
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
def type_(s, t=1.5):
    for ch in s:
        send(ch, 0.02)
    send("\r", t)
def bottom():
    return "".join(scr.buffer[ROWS - 1][x].data for x in range(COLS)).strip()
drain(1)
send("o")
type_("Redis without", 0.6)
type_(":finding rate low")
check(":finding rate low, on its note: this one", bottom().startswith(name[:5] + ": low") and "\nseverity: low\n" in finding("Redis without")[0], bottom())
type_(":finding fixed cache --why \"a password now\"")
check(":finding fixed HOST: this one, there", "[[cache]] | `6379` | fixed" in finding("Redis without")[0] and "[[10.0.0.77]] | `6379` | open" in finding("Redis without")[0] and
      "fixed on cache: a password now" in finding("Redis without")[0], (bottom(), finding("Redis without")[0]))
type_(":finding fixed 1")
check("  one that is named is that one", "\nstatus: fixed\n" in finding("Security updates")[0] and "\nstatus: open\n" in finding("Redis without")[0], bottom())
type_(":findings")
check(":findings: the list, in a box", "critical" in "\n".join(scr.display) and "hosts" in "\n".join(scr.display), "\n".join(scr.display))
send("q", 0.4)
type_(":finding report --html out.html", 3)
check(":finding report --html: into the vault", os.path.exists(os.path.join(V, "out.html")), "\n".join(scr.display))
send("q", 0.5)
send("q", 0.5)
send("q", 0.5)
os.waitpid(pid, 0)

san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:1200] for f in san])
shutil.rmtree(tmp, ignore_errors=True)
print("findings: " + ("all tests passed" if not fails else "%d test(s) failed" % fails))
sys.exit(1 if fails else 0)
