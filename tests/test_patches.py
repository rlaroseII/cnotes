#!/usr/bin/env python3
"""cnotes patches. A stand-in ssh runs the real script here, with stand-ins
for dnf 4, dnf 5 and apt that say what those say (recorded from Rocky Linux
10.3, Fedora 45 and Ubuntu 24.04): severity, CVEs and versions by source
package, a package that is locked, repositories that are down, off or
without advisories, none only when it is known, the note's part and its
tasks, what is new, --quiet, several with one down, a restart, the table of
all hosts, --note, a CVE looked for, --refresh, exit statuses, :patches.
From the project root, after `make debug`:
python3 tests/test_patches.py   Needs: pip install pyte"""
import fcntl, os, pty, re, select, shutil, struct, subprocess, sys, tempfile, termios, time
import pyte

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
log = os.path.join(tmp, "ssh.log")
ssh = os.path.join(tmp, "fakessh")
# answers/HOST/kind: dnf4, dnf5 or apt, whose stand-ins are first on the PATH,
# with that host's folder for what they say; dpkg's own file is there for apt
# and not for dnf, whatever this machine is. Or answers/HOST/say: as it is.
open(ssh, "w").write(r"""#!/bin/sh
echo "$*" >> '%s'
host= ; for a; do case "$a" in *@*) host=${a#*@} ;; esac; done
d='%s'/answers/$host
if [ -e "$d/say" ]; then
  tok=$(sed -n "s/^  printf '.n\([0-9a-f]*\) begin.*/\1/p" | head -n 1)
  for f in "$d"/say/*; do
    n=${f##*/}
    printf '\n%%s begin %%s\n' "$tok" "$n"; cat "$f"; printf '\n%%s end %%s\n' "$tok" "$n"
  done
  exit 0
fi
[ -e "$d/kind" ] || { echo "Permission denied (publickey)." >&2; exit 255; }
kind=$(cat "$d/kind")
FAKE=$d; HOME=$d/home; export FAKE HOME
case $kind in apt) s=$d/dpkg-status ;; *) s=/nowhere ;; esac
sed "s#^PATH=/usr/sbin#PATH='%s'/$kind:'%s'/both:/usr/sbin#; s#/var/lib/dpkg/status#$s#g; s#/var/lib/apt#$d/apt#g; s#/run/reboot-required#$d/reboot-required#g; s#/lib/modules/#$d/modules/#g; s#/etc/yum.repos.d/#$d/yum/#g; s#/proc/version#/nowhere#g" | sh -s
""" % (log, tmp, tmp, tmp))
os.chmod(ssh, 0o755)
def tool(kind, name, text):
    d = os.path.join(tmp, kind)
    os.makedirs(d, exist_ok=True)
    p = os.path.join(d, name)
    open(p, "w").write("#!/bin/sh\n" + text)
    os.chmod(p, 0o755)
# dnf: what is locked is only in the lists when asked for with it
DNF = r"""echo "$*" >> "$FAKE/dnf.log"
q=; for a; do [ "$a" = -q ] && q=1; done
case "$*" in
  --version) echo '%(version)s'; exit 0 ;;
  *makecache*) [ -e "$FAKE/down" ] && { %(down)s; exit 1; }; touch "$FAKE/fresh"; exit 0 ;;
esac
[ -e "$FAKE/empty" ] && exit 0
hide='^$'; [ -e "$FAKE/locked" ] && case "$*" in *%(all)s*) ;; *) hide=tlsdemo ;; esac
case "$*" in
  *'list --updates') cat "$FAKE/any" ;;
  *repolist*) echo 'repo id repo name'; cat "$FAKE/repos" ;;
  *'updateinfo info'*) cat "$FAKE/info" ;;
  *updateinfo*)
    if [ -e "$FAKE/down" ]; then
      [ -n "$q" ] || { %(skip)s; }
    fi
    grep -v "$hide" "$FAKE/list" ;;
  *repoquery*) case "$*" in *evr*) grep -v "$hide" "$FAKE/to" ;; *) grep -v "$hide" "$FAKE/to" | cut -d' ' -f1 ;; esac ;;
esac
exit 0
"""
tool("dnf4", "dnf", DNF % {
    "version": "4.20.0", "all": "disableexcludes=all*disableplugin=versionlock",
    "down": "echo \"Error: Failed to download metadata for repo 'broken': Cannot download repomd.xml\" >&2",
    "skip": "echo \"Error: Failed to download metadata for repo 'broken': Cannot download repomd.xml: All mirrors were tried\" >&2; "
            "case \"$*\" in *skip_if_unavailable=1*) echo 'Ignoring repositories: broken' >&2 ;; *) exit 1 ;; esac"})
tool("dnf5", "dnf", DNF % {
    "version": "dnf5 version 5.4.10.0", "all": "setopt=disable_excludes=",
    "down": "echo '>>> Usable URL not found' >&2",
    "skip": "echo ' broken                                 ???% |   0.0   B/s |  -1.0   B |  ?     '; "
            "echo '>>> Curl error (37): Could not read a file:// file'; echo '>>> Usable URL not found'"})
for k in ("dnf4", "dnf5"):
    tool(k, "rpm", r"""case "$*" in
  -qa*) cat "$FAKE/rpms" ;;
  -qf*) for f; do :; done; cat "$f" ;;
esac
exit 0
""")
tool("both", "systemd-detect-virt", 'cat "$FAKE/virt" 2>/dev/null || { echo none; exit 1; }\n')
tool("both", "uname", 'case "$1" in -r) echo 6.12.0-1.el10.x86_64 ;; *) echo Linux ;; esac\n')
tool("apt", "apt-get", r"""echo "$*" >> "$FAKE/apt.log"
case "$*" in
  *dist-upgrade*) cat "$FAKE/inst" ;;
  *changelog*)
    bad=; for a; do case "$a" in tzdata) [ -e "$FAKE/no-tzdata" ] && bad=tzdata ;; esac; done
    [ -e "$FAKE/no-changelogs" ] && bad='curl tzdata'
    for b in $bad; do echo "  Changelog unavailable for $b=1 (404  Not Found [IP: 192.0.2.1 80])"; done
    [ -z "$bad" ] || { echo "E: Failed to fetch http://changelogs.example/tzdata" >&2; exit 100; }
    for a; do [ -e "$FAKE/changelog-$a" ] && cat "$FAKE/changelog-$a"; done ;;
  *update*) [ -e "$FAKE/down" ] && { echo "W: Failed to fetch http://archive.example/dists  Could not resolve 'archive.example'"; exit 0; }; echo done ;;
esac
exit 0
""")
tool("apt", "apt-mark", 'cat "$FAKE/holds" 2>/dev/null; exit 0\n')
tool("apt", "apt-cache", 'case "$1" in policy) cat "$FAKE/policy" ;; madison) cat "$FAKE/madison" ;; esac\n')
tool("apt", "dpkg", '[ "$4" \\> "$2" ] && exit 1; [ "$2" = "$4" ] && exit 1; exit 0\n')
tool("apt", "dpkg-query", 'shift 3; for p; do grep " $p\\$" "$FAKE/sources"; done\n')
conf = os.path.join(tmp, "conf")
open(conf, "w").write("ssh_command = %s\n" % ssh)
env = dict(os.environ, HOME=tmp, CNOTES_CONFIG=conf, LANG="C.UTF-8", LC_ALL="C.UTF-8",
           XDG_STATE_HOME=os.path.join(tmp, "state"), TERM="xterm-256color",
           ASAN_OPTIONS="log_path=%s/asan:detect_leaks=1" % tmp,
           UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
for k in ("CNOTES_VAULT", "VISUAL", "EDITOR", "TMUX", "PAGER", "http_proxy", "https_proxy", "HTTP_PROXY", "HTTPS_PROXY"):
    env.pop(k, None)
fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[-1800:]))
    fails += 0 if cond else 1
V = os.path.join(tmp, "v")
os.makedirs(os.path.join(V, "hosts", "lab"))
open(os.path.join(V, "Home.md"), "w").write("# Home\n")
def rv(*args, **more):
    p = subprocess.run([cnotes, "--vault", V] + list(args), env=dict(env, **more), capture_output=True, text=True,
                       stdin=subprocess.DEVNULL)
    return p.returncode, p.stdout, p.stderr
def read(rel):
    p = os.path.join(V, rel)
    return open(p).read() if os.path.exists(p) else ""
def host(name, addr):
    open(os.path.join(V, "hosts", name + ".md"), "w").write(
        "---\nhost: root@%s\ntags: [srv]\n---\n# %s\n\nMine.\n" % (addr, name))
def put(addr, name, text=""):
    p = os.path.join(tmp, "answers", addr, name)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    open(p, "w").write(text)
def gone(addr, name):
    p = os.path.join(tmp, "answers", addr, name)
    if os.path.exists(p):
        os.remove(p)
RPMS = ("is tlsdemo\t1:1.0-1.el10 tlsdemo-1.0-1.el10.src.rpm 100\nis tlsdemo-libs\t1:1.0-1.el10 tlsdemo-1.0-1.el10.src.rpm 100\n"
        "is webdemo\t2.0-1.el10 webdemo-2.0-1.el10.src.rpm 100\nis plaindemo\t2.0-1.el10 plaindemo-2.0-1.el10.src.rpm 100\n"
        "is lowdemo\t2.0-1.el10 lowdemo-2.0-1.el10.src.rpm 100\nis gpg-pubkey\t6fedfc85-682f0b8b (none) 90\n")
ADV = (("1004", "Low", "low", "3333", "lowdemo-2.1-1.el10.noarch"), ("1001", "Moderate", "", "1111", "tlsdemo-1:1.1-1.el10.noarch"),
       ("1002", "Critical", "", "2222 2223", "tlsdemo-1:1.2-1.el10.noarch"), ("1001", "Moderate", "", "1111", "tlsdemo-libs-1:1.1-1.el10.noarch"),
       ("1002", "Critical", "", "2222 2223", "tlsdemo-libs-1:1.2-1.el10.noarch"), ("1003", None, "", "", "webdemo-2.1-1.el10.noarch"))
def row(kind, first, sev, nevra):
    if kind == "dnf4":
        return "%s %-13s %s\n" % (first, (sev or "Unknown") + "/Sec.", nevra)
    return "%s security %-8s %28s 2026-12-01 10:00:00\n" % (first, sev or "None", nevra)
def dnf_waits(addr, kind, rows=ADV, info=(("demo", 1),)):
    head = "" if kind == "dnf4" else "Name           Type     Severity                          Package              Issued\n"
    put(addr, "list", head + "".join(row(kind, "RLSA-2026:" + a, s, n) for a, s, _, _, n in rows))
    # what they are about: Rocky's list their CVEs, Fedora's only in a bug's title
    text = ""
    for a, s, cs in sorted({(a, s, cs) for a, s, _, cs, _ in rows}, key=str):
        if kind == "dnf4":
            text += ("=" * 79 + "\n  %s: security update, not CVE-2026-0000\n" % s + "=" * 79 + "\n  Update ID: RLSA-2026:%s\n"
                     "       Type: security\n       Bugs: 999 - bz\n" % a +
                     "".join(("       CVEs: " if not i else "           : ") + "CVE-2026-%s\n" % c for i, c in enumerate(cs.split())) +
                     "Description: d\n   Severity: %s\n\n" % s)
        else:
            text += ("Name        : RLSA-2026:%s\nTitle       : x\nSeverity    : %s\nDescription : d\n" % (a, s) +
                     "".join("Reference   : \n  Title     : CVE-2026-%s x: a flaw [fedora-45]\n  Id        : 2345\n  Type      : bugzilla\n"
                             "  Url       : https://bugzilla.example/2345\n" % c for c in cs.split()) +
                     "Collection  : \n  Packages  : x\n\n")
    put(addr, "info", text)
def dnf_host(addr, kind):
    put(addr, "kind", kind)
    put(addr, "rpms", RPMS)
    put(addr, "repos", "demo demo\n")
    dnf_waits(addr, kind)
    put(addr, "to", ("\n" if kind == "dnf4" else "").join("%s demo\n" % x for x in (
        "lowdemo 2.1-1.el10", "plaindemo 2.1-1.el10", "tlsdemo 1:1.2-1.el10", "tlsdemo-libs 1:1.2-1.el10", "webdemo 2.1-1.el10")))
    put(addr, "any", {"dnf4": "RLBA-2026:1005 bugfix        plaindemo-2.1-1.el10.noarch\n",
                      "dnf5": "RLBA-2026:1005 bugfix   None  plaindemo-2.1-1.el10.noarch 2026-12-01 10:00:00\n"}[kind])
def nothing(addr, kind):
    dnf_waits(addr, kind, ())
    put(addr, "to", "plaindemo 2.1-1.el10 demo\n")

# --- dnf 4 and dnf 5 ----------------------------------------------------------
check("patches alone, before any: says how", rv("patches")[0] == 0 and "no host looked at yet" in rv("patches")[1])
for kind, name, addr in (("dnf4", "web01", "10.0.0.1"), ("dnf5", "lab/fed01", "10.0.0.2")):
    host(name, addr)
    dnf_host(addr, kind)
    short, note = name.split("/")[-1], "hosts/" + name + ".md"
    rc, out, err = rv("patches", short)
    w = read(note)
    check(kind + ": what waits, by source package, the worst first: 1", rc == 1 and
          short + ": 3 security updates wait (1 critical, 1 low, 1 not rated), 1 other\n" in out and
          re.search(r"critical +tlsdemo \(2 packages\)  1:1.0-1.el10 -> 1:1.2-1.el10\n +RLSA-2026:1001 RLSA-2026:1002: "
                    r"CVE-2026-1111 CVE-2026-2222 CVE-2026-2223\n", out) and "CVE-2026-0000" not in out and
          out.index("tlsdemo") < out.index("lowdemo") < out.index("webdemo"), (rc, out, err))
    check("  how to install them, and nothing was", "sudo dnf upgrade --security" in out and
          not re.search(r"(^| )(upgrade|update|install)( |$)", open(os.path.join(tmp, "answers", addr, "dnf.log")).read(), re.M), out)
    check("  a part of the note: a task and a table, its own text kept", "Mine.\n\n<!-- cnotes:patches -->\n## Security updates\n\nChecked " in w and
          "\n- [ ] Install the security updates: `sudo dnf upgrade --security`\n" in w and
          "| critical | tlsdemo (2 packages) | 1:1.0-1.el10 | 1:1.2-1.el10 | CVE-2026-1111, CVE-2026-2222, CVE-2026-2223 | "
          "RLSA-2026:1001, RLSA-2026:1002 |\n" in w and "| not rated | webdemo |" in w, w)
    check("  kept whole for the table of all", read("hosts/patches/" + name + ".txt").startswith("# cnotes patches 1\n# host: " + short), "")
    put(addr, "locked")
    rc, out, err = rv("patches", short)
    check("  one that is locked: dnf hides it, cnotes does not", rc == 1 and "1 critical" in out and
          re.search(r"tlsdemo.*held back there", out) and "(not what is held back)" in out and
          "an upgrade leaves it as it is: tlsdemo." in read(note), (rc, out))
    gone(addr, "locked")
    put(addr, "down")
    rc, out, err = rv("patches", short)
    check("  one repository down: what the others say, and that there may be more", rc == 1 and "1 critical" in out and
          "there may be more: dnf could not read broken\n" in out and "went on without these repositories, so there may be more: broken." in read(note), (rc, out))
    nothing(addr, kind)
    rc, out, err = rv("patches", short)
    w = read(note)
    check("  the rest say nothing: not known, 2, with what waited before", rc == 2 and "not known: " in out and "broken" in out and
          "3 security updates waited" in out and "tlsdemo" in out, (rc, out))
    check("  the note keeps the task open, and the list", "- [ ] Install the security updates" in w and "| tlsdemo (2 packages) |" in w, w)
    gone(addr, "down")
    put(addr, "empty")
    put(addr, "repos")
    rc, out, err = rv("patches", short)
    check("  no repositories at all: not known, never none", rc == 2 and "no repositories turned on" in out, (rc, out))
    gone(addr, "empty")
    put(addr, "repos", "demo demo\nplain plain\n")
    put(addr, "to", "plaindemo 2.1-1.el10 demo\nother 3-1 plain\n")
    rc, out, err = rv("patches", short)
    check("  an update without an advisory: not known", rc == 2 and "1 update waits without an advisory, so nobody "
          "says whether for security (from plain)" in out, (rc, out))
    put(addr, "to", "plaindemo 2.1-2.el10 demo\n")
    rc, out, err = rv("patches", short)
    check("  nor one whose advisory is for an older version (it comes later)", rc == 2 and "(from demo)" in out, (rc, out))
    nothing(addr, kind)
    put(addr, "yum/secret.repo", "[x]\n")
    os.chmod(os.path.join(tmp, "answers", addr, "yum", "secret.repo"), 0)
    rc, out, err = rv("patches", short)
    check("  a list of repositories it may not read (dnf says nothing): not known", os.getuid() == 0 or
          rc == 2 and "could not read secret.repo" in out, (rc, out))
    gone(addr, "yum/secret.repo")
    nothing(addr, kind)
    rc, out, err = rv("patches", short)
    w = read(note)
    check("  none, and it is known: 0, the task ticked with the day", rc == 0 and "no security update waits, 1 other" in out and
          re.search(r"\n- \[x\] Install the security updates: done \d{4}-\d\d-\d\d\n<!-- /cnotes:patches -->\n$", w) and "| tlsdemo" not in w, (rc, out, w))
    dnf_host(addr, kind)
    dnf_waits(addr, kind, ADV[:1])
    rv("patches", short)
    dnf_waits(addr, kind)
    rc, out, err = rv("patches", short, "--quiet")
    check("  two new ones: --quiet speaks, and marks them", rc == 1 and re.search(r"tlsdemo.*\(new\)", out) and
          re.search(r"webdemo.*\(new\)", out) and not re.search(r"lowdemo.*\(new\)", out), out)
    check("  the task open again, once", read(note).count("Install the security updates") == 1 and
          "- [ ] Install the security updates" in read(note), read(note))
    check("  nothing new: --quiet, not a word, still 1", rv("patches", short, "--quiet")[:2] == (1, ""))

# --- a restart ---------------------------------------------------------------
KERNEL = "10.0.0.1"
put(KERNEL, "modules/6.12.0-1.el10.x86_64/vmlinuz", "100\n")
rc, out, err = rv("patches", "web01")
check("one kernel, and it runs: no restart", "restart" not in out and "Restart it" not in read("hosts/web01.md"), out)
put(KERNEL, "modules/6.12.0-9.el10.x86_64/vmlinuz", "200\n")
put(KERNEL, "modules/6.12.0-9.el10.x86_64+rt/vmlinuz", "300\n")
rc, out, err = rv("patches", "web01")
check("a newer kernel is installed: a restart, as a task", "it waits for a restart: kernel 6.12.0-9.el10.x86_64 is installed, but "
      "6.12.0-1.el10.x86_64 still runs" in out and "\n- [ ] Restart it: kernel 6.12.0-9" in read("hosts/web01.md"), (out, read("hosts/web01.md")))
put(KERNEL, "virt", "docker\n")
rc, out, err = rv("patches", "web01")
check("in a container: the kernel is the host's", "restart" not in out and "- [x] Restart it: done 2" in read("hosts/web01.md"), out)

# --- apt ---------------------------------------------------------------------
APT = "10.0.0.3"
host("deb01", APT)
put(APT, "kind", "apt")
put(APT, "dpkg-status")
put(APT, "apt/lists/security.example_dists_noble-security_main_binary-amd64_Packages.lz4", "x")
put(APT, "policy", "Package files:\n 500 http://security.example/ubuntu noble-security/main amd64 Packages\n")
put(APT, "inst", "Reading package lists...\nThe following packages will be upgraded:\n"
    "Inst curl [8.5.0-2ubuntu10.16] (8.5.0-2ubuntu10.17 Ubuntu:24.04/noble-updates, Ubuntu:24.04/noble-security [amd64]) []\n"
    "Inst libcurl4t64 [8.5.0-2ubuntu10.16] (8.5.0-2ubuntu10.17 Ubuntu:24.04/noble-updates, Ubuntu:24.04/noble-security [amd64])\n"
    "Inst tzdata [2026e] (2026g Ubuntu:24.04/noble-updates [amd64])\n"
    "Inst nano [7.2-1] (7.2-2 Ubuntu:24.04/noble-updates [amd64])\n"
    "Inst linux-image-new (6.8.0-1 Ubuntu:24.04/noble-security [amd64])\nConf curl (8.5.0-2ubuntu10.17)\n")
put(APT, "madison", "    tzdata | 2026f | http://security.example/ubuntu noble-security/main amd64 Packages\n"
    "    tzdata | 2026g | http://archive.example/ubuntu noble-updates/main amd64 Packages\n"
    "      nano | 7.2-1 | http://security.example/ubuntu noble-security/main amd64 Packages\n")
put(APT, "sources", "curl 8.5.0-2ubuntu10.16 curl\ncurl 8.5.0-2ubuntu10.16 libcurl4t64\ntzdata 2026e tzdata\nnano 7.2-1 nano\n")
put(APT, "holds", "tzdata\n")
CHLOG = "%s (%s) noble-security; urgency=medium\n\n  * SECURITY UPDATE: one\n    - debian/patches/%s.patch: check it\n    - %s\n\n -- A <a@b>  Mon\n\n"
put(APT, "changelog-curl", "Get:1 http://changelogs.example curl\n" + CHLOG % ("curl", "8.5.0-2ubuntu10.17", "CVE-2026-1438", "CVE-2026-1439") +
    CHLOG % ("curl", "8.5.0-2ubuntu10.16", "CVE-2020-9999", "CVE-2020-9999"))
put(APT, "changelog-tzdata", CHLOG % ("tzdata", "2026g", "x", "none") + CHLOG % ("tzdata", "2026e", "x", "none"))
rc, out, err = rv("patches", "deb01")
w = read("hosts/deb01.md")
check("apt: the security archive's, by source, with the CVEs since", rc == 1 and "deb01: 2 security updates wait, 1 other\n" in out and
      re.search(r"curl \(2 packages\)  8.5.0-2ubuntu10.16 -> 8.5.0-2ubuntu10.17\n +CVE-2026-1438 CVE-2026-1439\n", out) and "9999" not in out + w, (rc, out, err))
check("  a fix that is only older in the archive counts; one on hold is said", re.search(r"tzdata .*held back there", out) and "nano" not in out, out)
check("  no severities are made up", "| What | Installed | Update | CVEs |" in w and "apt has no severities" in w and "sudo apt upgrade" in w, w)
put(APT, "no-tzdata")
os.remove(os.path.join(V, "hosts", "patches", "deb01.txt"))    # (nothing known from before)
rc, out, err = rv("patches", "deb01")
check("  one changelog it cannot get does not hide the others", "CVE-2026-1438" in out, out)
gone(APT, "no-tzdata")
put(APT, "no-changelogs")
rc, out, err = rv("patches", "deb01")
check("  none to be had now: the same update's CVEs from before", "CVE-2026-1438" in out, out)
inst = open(os.path.join(tmp, "answers", APT, "inst")).read()
put(APT, "inst", "Reading package lists...\n")
rc, out, err = rv("patches", "deb01")
check("  nothing waits: 0", rc == 0 and "no security update waits\n" in out, (rc, out))
old = time.time() - 30 * 86400
for d in ("apt/lists",):
    os.utime(os.path.join(tmp, "answers", APT, d), (old, old))
rc, out, err = rv("patches", "deb01")
check("  nothing, but in lists from a month ago: not known", rc == 2 and "30 days old" in out, (rc, out))
put(APT, "inst", inst)
rc, out, err = rv("patches", "deb01")
check("  something, in those: 1, and there may be more", rc == 1 and "there may be more: its package lists are 30 days old" in out and
      "Its package lists are 30 days old" in read("hosts/deb01.md"), (rc, out))
put(APT, "policy", "Package files:\n 500 http://archive.example/ubuntu noble/main amd64 Packages\n")
check("  no security archive among its sources: not known", rv("patches", "deb01")[0] == 2 and "no security archive" in rv("patches", "deb01")[1])
put(APT, "policy", "Package files:\n 500 http://security.example/ubuntu noble-security/main\n")
put(APT, "reboot-required")
put(APT, "reboot-required.pkgs", "libc6\nlinux-base\nlibc6\n")
rc, out, err = rv("patches", "deb01")
check("  Debian's own list of what asks for a restart", "it waits for a restart: libc6, linux-base changed since it started" in out, out)
gone(APT, "reboot-required.pkgs")
check("  or only that it does", "it waits for a restart: it asks for one" in rv("patches", "deb01")[1])

# --- --refresh ---------------------------------------------------------------
put("10.0.0.2", "down")
rc, out, err = rv("patches", "fed01", "--refresh")
check("--refresh that fails: said", "no new package lists: dnf stopped with exit 1\n" in out, out)
put("10.0.0.1", "down")
rc, out, err = rv("patches", "web01", "--refresh")
check("  with its reason, if it gives one", "no new package lists: Error: Failed to download metadata for repo 'broken'" in out, out)
gone("10.0.0.1", "down")
gone("10.0.0.2", "down")
rc, out, err = rv("patches", "fed01", "--refresh")
check("--refresh: new lists first", os.path.exists(os.path.join(tmp, "answers", "10.0.0.2", "fresh")) and
      "gets new package lists" in err and "no new package lists" not in out, (out, err))
if os.getuid() == 0:
    put(APT, "down")
    rc, out, err = rv("patches", "deb01", "--refresh")
    check("  apt's that fail: with its reason", "no new package lists: W: Failed to fetch" in out, out)
    gone(APT, "down")
else:
    check("  apt's need root: said", "apt-get update needs root" in rv("patches", "deb01", "--refresh")[1])
rv("patches", "web01", "--sudo", "--no-note")
check("--sudo: through sudo, which must not ask", "root@10.0.0.1 sudo -n sh -s" in open(log).read(), open(log).read()[-300:])

# --- all of them -------------------------------------------------------------
host("gone", "10.0.0.9")
rc, out, err = rv("patches", "all")
check("several: each in short, the one that is down said, 2", rc == 2 and "web01: 3 security" in out and "RLSA" not in out and
      "failed   gone: Permission denied" in err, (rc, out, err))
rc, out, err = rv("patches")
rows = out.split("\n")
check("patches alone: a table, the worst first", rc == 0 and rows[0].split()[:3] == ["host", "critical", "important"] and
      {rows[1].split()[0], rows[2].split()[0]} == {"fed01", "web01"} and rows[3].startswith("deb01 ") and rows[3].split()[1:7] == ["-", "-", "-", "-", "2", "1"], out)
check("  who was never looked at", "not looked at yet: gone\n" in out, out)
rc, out, err = rv("patches", "--note", "Updates")
w = read("Updates.md")
check("--note: the table in a note, its hosts linked", rc == 0 and "| [[fed01]] | 1 |" in w and "| [[deb01]] |" in w and
      "- not looked at yet: gone" in w, w)
open(os.path.join(V, "Updates.md"), "a").write("\nAfter.\n")
rv("patches", "--note", "Updates")
check("  written again in its place", read("Updates.md").count("## Security updates") == 1 and read("Updates.md").endswith("\nAfter.\n"), read("Updates.md"))
check("  no broken links", "broken" not in rv("check")[1], rv("check")[1])
check("--note with a host, or outside the vault: refused", rv("patches", "web01", "--note", "x")[0] == 2 and
      rv("patches", "--note", "../x")[0] == 2 and rv("patches", "--note")[0] == 2)
rc, out, err = rv("patches", "cve-2026-2222")
check("a CVE, in any case: which hosts wait for it: 1", rc == 1 and re.search(r"^fed01 +critical tlsdemo", out, re.M) and
      re.search(r"^web01 +critical tlsdemo", out, re.M) and "not looked at yet: gone" in out, (rc, out))
check("  a host whose updates do not all name theirs: not known", re.search(r"not known for: deb01 \(", out), out)
rc, out, err = rv("patches", "CVE-2026-9999")
check("  one nobody waits for: not 0 while some are not known", rc == 2 and "no host is known to wait" in out, (rc, out))

# --- what a machine says is not trusted --------------------------------------
host("evil", "10.0.0.6")
put("10.0.0.6", "say/id", "0\n\n")
put("10.0.0.6", "say/dnf", "there\tyes\nrepos\t1\nadv RLSA-1 a\x1b[31m-1-1.noarch\tCritical\nadv RLSA-2|x b-1-1.noarch\tCritical\n"
    "adv RLSA-3 ok-1-1.noarch\tCritical\ncve <script> ok-1-1.noarch\tCritical\nskipped \x1b[2J|x\t\n=ok\n")
rc, out, err = rv("patches", "evil")
check("control characters and markup from a machine go nowhere", "1 security update waits" in out and
      not re.search(r"[\x1b]|<script|RLSA-2", out + read("hosts/evil.md") + read("hosts/patches/evil.txt")), (out, read("hosts/evil.md")))
put("10.0.0.6", "say/id", "0\nawk\n")
rc, out, err = rv("patches", "evil")
check("a broken tool there: not known, and worth a look", rc == 2 and "its own awk does not work" in out, (rc, out))
put("10.0.0.6", "say/id", "0\n\n")
put("10.0.0.6", "say/dnf", "there\tyes\nrepos\t1\n")
check("cut short: not known", rv("patches", "evil")[0] == 2 and "cut short" in read("hosts/evil.md"), read("hosts/evil.md"))
open(os.path.join(V, "hosts", "patches", "evil.txt"), "w").write("# cnotes patches 1\n# host: e\x1b[2Jx\n# known: yes\n# at: 5\ncritical\tx\t1\t\x1b[31m\t2\tA\tB\n")
check("  nor from a file someone else wrote in the vault", "\x1b" not in rv("patches")[1])

# --- an address, here, the script --------------------------------------------
dnf_host("10.0.0.7", "dnf4")
rc, out, err = rv("patches", "root@10.0.0.7")
check("an address: a note made for it", rc == 1 and "made hosts/10.0.0.7" in out and "tlsdemo" in read("hosts/10.0.0.7.md"), (rc, out, err))
offline = os.path.join(tmp, "apt.conf")           # (no changelogs from the network)
open(offline, "w").write('Acquire::http::Proxy "http://127.0.0.1:9/";\nAcquire::https::Proxy "http://127.0.0.1:9/";\n')
rc, out, err = rv("patches", "here", "--no-note", APT_CONFIG=offline)
check("here: the real tools of this machine, no ssh, --no-note", rc in (0, 1, 2) and "this computer: " in out and
      "under Security updates" not in out and any(f.startswith("here-") for f in os.listdir(os.path.join(V, "hosts", "patches"))), (rc, out, err))
rc, out, err = rv("patches", "web01", "--dry-run")
script = out[out.index("# cnotes: reads"):]
check("--dry-run: the script, good sh, nothing run", rc == 0 and "would run: " in out and "installs nothing there" in script and
      subprocess.run(["sh", "-n"], input=script, text=True).returncode == 0)
check("  and each piece of it", all(subprocess.run(["sh", "-n"], input=m.replace("'\\''", "'"), text=True).returncode == 0
      for m in re.findall(r"^piece \w+ '(.*)'$", script, re.M)) and len(re.findall(r"^piece ", script, re.M)) == 6, "")
for bad in (["web01", "--nope"], ["--jobs", "0"], ["-oProxyCommand=x"], ["#nope"]):
    check("refused: " + " ".join(bad), rv("patches", *bad)[0] == 2)
check("the log: what waited, by host", re.search(r"\| patches web01: 3 security updates wait .*\| exit 1", read("log.md")), read("log.md"))

# --- in the UI ---------------------------------------------------------------
host("ui01", "10.0.0.4")
dnf_host("10.0.0.4", "dnf5")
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
for ch in "patches":
    send(ch, 0.03)
send("\r", 3)
screen = "\n".join(scr.display)
send("\r", 1)
check("what waits is an answer, not a failure", "Done. Press Enter" in screen and "did not work" not in screen, screen)
check(":patches on a host's note: into it, and said", "- [ ] Install the security updates" in read("hosts/ui01.md") and
      "under Security updates" in bottom(), bottom())
send("q", 0.5)
send("q", 0.5)
os.waitpid(pid, 0)

san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:800] for f in san])
shutil.rmtree(tmp, ignore_errors=True)
print("patches: " + ("all tests passed" if not fails else "%d test(s) failed" % fails))
sys.exit(1 if fails else 0)
