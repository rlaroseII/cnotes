#!/usr/bin/env python3
"""Engagements, the encrypted loot store, the activity log, and the tool
importers. From the project root, after `make debug`: python3 tests/test_engage.py
Needs: age, age-keygen (for the loot store). Skips the loot parts if absent."""
import json, os, shutil, struct, subprocess, sys, tempfile

cnotes = os.path.abspath("cnotes")
have_age = shutil.which("age") and shutil.which("age-keygen")
tmp = tempfile.mkdtemp()
cfg = os.path.join(tmp, "cfg")
conf = os.path.join(tmp, "config"); open(conf, "w").write("")
env = dict(os.environ, HOME=tmp, CNOTES_CONFIG=conf,
           XDG_CONFIG_HOME=cfg, XDG_STATE_HOME=os.path.join(tmp, "state"),
           LANG="C.UTF-8", LC_ALL="C.UTF-8",
           ASAN_OPTIONS="log_path=%s/asan:detect_leaks=1" % tmp,
           UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
for k in ("CNOTES_VAULT", "VISUAL", "EDITOR", "TMUX"):
    env.pop(k, None)
fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[-1000:]))
    fails += 0 if cond else 1
def run(*args, **kw):
    e = dict(env)
    inp = kw.get("input")
    p = subprocess.run([cnotes] + list(args), env=e, capture_output=True, text=True,
                       input=inp, stdin=None if inp is not None else subprocess.DEVNULL)
    return p.returncode, p.stdout, p.stderr

# --- engagement new --------------------------------------------------------
rc, out, err = run("engagement", "new", "acme-2027-01", "--dir", tmp)
V = os.path.join(tmp, "acme-2027-01")
check("engagement new: made the vault", rc == 0 and os.path.isdir(V), (rc, out, err))
check("  the scaffold", all(os.path.exists(os.path.join(V, f)) for f in
      ("scope.md", "roe.md", "loot.md", "README.md", ".cnotes/config",
       "findings/README.md", "hosts/README.md", "evidence/README.md")), os.listdir(V))
check("  .cnotes/config marks it an engagement with a credential store",
      "engagement = acme-2027-01" in open(os.path.join(V, ".cnotes/config")).read() and
      "credentials = local:loot.age" in open(os.path.join(V, ".cnotes/config")).read())
check("  the start says where credentials go", "Credentials: local" in out, out)
rc, out, err = run("engagement", "new", "acme-2027-01", "--dir", tmp)
check("engagement new again: refused", rc == 1 and "already exists" in err, err)
rc, out, err = run("engagement", "new", "../evil", "--dir", tmp)
check("a bad name: refused", rc == 2 and "name is" in err, err)

def rv(*a, **k):
    return run("--vault", V, *a, **k)

rc, out, err = rv("engagement")
check("engagement: reports name, credentials, counts, scope", rc == 0 and
      "Engagement: acme-2027-01" in out and "Credentials: local" in out and "Hosts:" in out and
      "In scope" in out, out)
rc, out, err = rv("config")
check("config shows the engagement and credential settings", "engagement" in out and
      "acme-2027-01" in out and "credentials" in out, out)

# --- the activity log ------------------------------------------------------
# a scan (needs no tools: cnotes's own sweep of an empty range is fine to log)
rc, out, err = rv("scan", "127.0.0.1/32")
log = os.path.join(V, "log.md")
check("scan writes the activity log (UTC, src, command, exit)", os.path.exists(log) and
      "## Activity" in open(log).read() and "| scan 127.0.0.1/32 | exit" in open(log).read() and
      "src " in open(log).read(), open(log).read() if os.path.exists(log) else "no log")
import re
check("  the line is UTC ISO 8601", re.search(r"\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ \| src ",
      open(log).read()), open(log).read())

# --- importers -------------------------------------------------------------
def host(rel):
    p = os.path.join(V, "hosts", rel + ".md")
    return open(p).read() if os.path.exists(p) else ""

# naabu -> services table (through the nmap importer)
open(os.path.join(tmp, "naabu.json"), "w").write(
    '{"ip":"10.0.0.5","port":22,"protocol":"tcp"}\n{"ip":"10.0.0.5","port":80,"protocol":"tcp"}\n'
    '{"ip":"10.0.0.9","port":53,"protocol":"udp"}\n')
rc, out, err = rv("import", "naabu", os.path.join(tmp, "naabu.json"))
check("import naabu: open ports into the services table", rc == 0 and
      "| 22/tcp | open |" in host("10.0.0.5") and "| 80/tcp | open |" in host("10.0.0.5") and
      "| 53/udp | open |" in host("10.0.0.9"), (out, host("10.0.0.5")))
check("  kept in evidence/naabu and logged with a sha",
      os.path.isdir(os.path.join(V, "evidence", "naabu")) and
      "import naabu" in open(log).read() and "sha256 " in open(log).read(), open(log).read()[-400:])

# masscan nmap-compatible XML (no <status>)
open(os.path.join(tmp, "masscan.xml"), "w").write(
    '<?xml version="1.0"?>\n<nmaprun scanner="masscan" start="1797700000">\n'
    '<host endtime="1797700000"><address addr="10.0.0.5" addrtype="ipv4"/><ports>'
    '<port protocol="tcp" portid="443"><state state="open" reason="syn-ack"/></port>'
    '</ports></host></nmaprun>\n')
rc, out, err = rv("import", "masscan", os.path.join(tmp, "masscan.xml"))
check("import masscan: a host with no <status> but an open port is up",
      rc == 0 and "| 443/tcp | open |" in host("10.0.0.5"), (out, err))

# nuclei -> a findings section; a URL host is reduced to its address
open(os.path.join(tmp, "nuclei.jsonl"), "w").write(
    '{"template-id":"CVE-2021-1","info":{"severity":"high","name":"RCE"},"ip":"10.0.0.5","matched-at":"http://10.0.0.5/x"}\n'
    '{"template-id":"t","info":{"severity":"info","name":"nginx"},"host":"http://10.0.0.9:8080","matched-at":"10.0.0.9:8080"}\n')
rc, out, err = rv("import", "nuclei", os.path.join(tmp, "nuclei.jsonl"))
check("import nuclei: a section, URL host reduced to the address",
      "<!-- cnotes:nuclei -->" in host("10.0.0.5") and "CVE-2021-1" in host("10.0.0.5") and
      "nginx" in host("10.0.0.9"), host("10.0.0.5"))
# re-import replaces the section, not the note's own text
with open(os.path.join(V, "hosts", "10.0.0.5.md"), "a") as f:
    f.write("\nMy own note line.\n")
rc, out, err = rv("import", "nuclei", os.path.join(tmp, "nuclei.jsonl"))
check("  re-import keeps the note's own text and one section",
      host("10.0.0.5").count("<!-- cnotes:nuclei -->") == 1 and "My own note line." in host("10.0.0.5"),
      host("10.0.0.5"))

# httpx
open(os.path.join(tmp, "httpx.jsonl"), "w").write(
    '{"url":"https://10.0.0.5","host":"10.0.0.5","status_code":200,"title":"Admin","webserver":"nginx","tech":["nginx","PHP"]}\n')
rc, out, err = rv("import", "httpx", os.path.join(tmp, "httpx.jsonl"))
check("import httpx: a Web section", "Web (httpx)" in host("10.0.0.5") and
      "Admin" in host("10.0.0.5") and "nginx, PHP" in host("10.0.0.5"), host("10.0.0.5"))

# ffuf
open(os.path.join(tmp, "ffuf.json"), "w").write(
    '{"results":[{"url":"http://10.0.0.5/admin","status":301,"length":169,"host":"10.0.0.5"},'
    '{"url":"http://10.0.0.5/login","status":200,"length":1200,"host":"10.0.0.5"}]}')
rc, out, err = rv("import", "ffuf", os.path.join(tmp, "ffuf.json"))
check("import ffuf: a Content table", "## Content" in host("10.0.0.5") and
      "/admin" in host("10.0.0.5") and "301" in host("10.0.0.5"), host("10.0.0.5"))

# testssl (keeps problems, drops OK/INFO)
open(os.path.join(tmp, "testssl.json"), "w").write(
    '[{"ip":"web/10.0.0.5","port":"443","id":"SSLv3","severity":"HIGH","finding":"SSLv3 offered"},'
    '{"ip":"web/10.0.0.5","port":"443","id":"ok","severity":"OK","finding":"fine"}]')
rc, out, err = rv("import", "testssl", os.path.join(tmp, "testssl.json"))
check("import testssl: problems kept, OK dropped", "TLS (testssl)" in host("10.0.0.5") and
      "SSLv3 offered" in host("10.0.0.5") and "fine" not in host("10.0.0.5"), host("10.0.0.5"))

# nessus (severity 0 dropped, names mapped)
open(os.path.join(tmp, "s.nessus"), "w").write(
    '<?xml version="1.0"?><NessusClientData_v2><Report name="r">'
    '<ReportHost name="10.0.0.5"><HostProperties><tag name="host-ip">10.0.0.5</tag></HostProperties>'
    '<ReportItem port="445" svc_name="cifs" severity="4" pluginName="MS17-010"/>'
    '<ReportItem port="0" svc_name="general" severity="0" pluginName="Info"/></ReportHost>'
    '</Report></NessusClientData_v2>')
rc, out, err = rv("import", "nessus", os.path.join(tmp, "s.nessus"))
check("import nessus: findings by host-ip, severity named, info dropped",
      "Findings (Nessus)" in host("10.0.0.5") and "Critical | MS17-010" in host("10.0.0.5") and
      "Info" not in host("10.0.0.5").split("cnotes:nessus")[1].split("/cnotes:nessus")[0],
      host("10.0.0.5"))

# burp
open(os.path.join(tmp, "burp.xml"), "w").write(
    '<issues><issue><name>SQL injection</name><host ip="10.0.0.5">http://10.0.0.5</host>'
    '<path>/search</path><severity>High</severity></issue></issues>')
rc, out, err = rv("import", "burp", os.path.join(tmp, "burp.xml"))
check("import burp: a Web (Burp) section", "Web (Burp)" in host("10.0.0.5") and
      "SQL injection" in host("10.0.0.5"), host("10.0.0.5"))

# nikto
open(os.path.join(tmp, "nikto.json"), "w").write(
    '{"host":"10.0.0.5","ip":"10.0.0.5","vulnerabilities":[{"id":"999","url":"/admin","msg":"Admin page"}]}')
rc, out, err = rv("import", "nikto", os.path.join(tmp, "nikto.json"))
check("import nikto: a Web (nikto) section", "Web (nikto)" in host("10.0.0.5") and
      "Admin page" in host("10.0.0.5"), host("10.0.0.5"))

rc, out, err = rv("import", "nonsense", os.path.join(tmp, "nikto.json"))
check("an unknown kind: usage", rc == 2 and "usage: cnotes import" in err, err)

# --- the loot store (age) --------------------------------------------------
if have_age:
    rc, out, err = rv("loot", "add", "admin", "--where", "10.0.0.5 SMB", "--type", "NTLM",
                      "--value", "aad3b435:8846f7eaee8fb117ad06bdd830b7586c")
    check("loot add: made the age identity and stored it", rc == 0 and "stored admin" in out and
          "Credentials: local" in out, (out, err))
    check("  the store is an age file, no plaintext in it",
          os.path.exists(os.path.join(V, "loot.age")) and
          open(os.path.join(V, "loot.age"), "rb").read(21) == b"age-encryption.org/v1" and
          b"8846f7" not in open(os.path.join(V, "loot.age"), "rb").read(),
          "no store")
    rc, out, err = rv("loot", "add", "svc", "--where", "10.0.0.9", "--type", "cleartext",
                      "--stdin", input="S3cr3t!Pass")
    check("  add via --stdin", rc == 0 and "stored svc" in out, (out, err))
    rc, out, err = rv("loot")
    check("loot list: values hidden, header shown", "admin" in out and "svc" in out and
          "••••" in out and "8846f7" not in out and "S3cr3t" not in out, out)
    check("  the value is not in the activity log", "8846f7" not in open(log).read() and
          "loot added" in open(log).read(), open(log).read()[-300:])
    # the value really round-trips (decrypt with the made identity)
    idp = os.path.join(cfg, "cnotes", "age-identity.txt")
    dec = subprocess.run(["age", "-d", "-i", idp, os.path.join(V, "loot.age")],
                         capture_output=True, text=True)
    check("  the value survives the round trip",
          "aad3b435:8846f7eaee8fb117ad06bdd830b7586c" in dec.stdout and "S3cr3t!Pass" in dec.stdout,
          dec.stdout)
    rc, out, err = rv("loot", "add", "admin", "--value", "newhash")
    dec = subprocess.run(["age", "-d", "-i", idp, os.path.join(V, "loot.age")],
                         capture_output=True, text=True)
    check("  add again replaces, one header line", dec.stdout.count("# cnotes loot") == 1 and
          "newhash" in dec.stdout and "8846f7" not in dec.stdout, dec.stdout)
    rc, out, err = rv("loot", "rm", "admin")
    check("loot rm", rc == 0 and "removed admin" in out and "admin" not in rv("loot")[1], out)
    rc, out, err = rv("loot", "show", "nope")
    check("loot show missing: said", rc == 1 and "no loot" in err, err)
else:
    print("ok   (age not installed: loot store parts skipped)")

rc, out, err = run("loot")
check("loot with no engagement set: says how to set a store", rc == 2 and "credential store" in err, err)

san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:800] for f in san])
print("engage: " + ("all tests passed" if not fails else "%d test(s) failed" % fails))
sys.exit(1 if fails else 0)
