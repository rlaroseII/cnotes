#!/usr/bin/env python3
"""cnotes publish: a folder of notes as a static site. A page per note in the
folder (publish: false keeps one out), its links to other pages working
(wikilinks, headings, relative Markdown links) and links elsewhere left as
text, a "Linked from" list, the images it embeds copied, an index with a
filter; everything from a note escaped (its HTML, javascript: links). A
second publish removes the pages gone since; a folder cnotes did not make
is not written into.
From the project root, after `make debug`: python3 tests/test_publish.py"""
import os, re, shutil, subprocess, sys, tempfile
from html.parser import HTMLParser

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
vault = os.path.join(tmp, "vault")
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

note("runbooks/Index.md", "---\ntags: [runbook]\nowner: Rick\nsecret: pass:x\n---\n# Runbooks\n\n"
     "Start with [[Reset a password]] or the [[VLAN change#Roll back|rollback]].\n"
     "Not here: [[Passwords]] and [[Nowhere]].\n\n![[diagram.png]]\n\n"
     "<script>alert(1)</script> [bad](javascript:alert(1)) [ok](https://example.com/?a=1&b=2)\n")
note("runbooks/Reset a password.md", "# Reset a password\n\n```sh\necho \"<b>x</b>\"\n```\n\n"
     "Back to [[Index]].\n")
note("runbooks/network/VLAN change.md", "## Plan\n\nVLAN 20.\n\n## Roll back\n\n"
     "See [the index](../Index.md).\n")
note("runbooks/Draft.md", "---\npublish: false\n---\nnot yet\n")
note("private/Passwords.md", "secret\n")
os.makedirs(os.path.join(vault, "attachments"))
open(os.path.join(vault, "attachments", "diagram.png"), "wb").write(b"\x89PNG\r\n\x1a\nxx")

site = os.path.join(tmp, "site")
rc, out, err = run("publish", "runbooks", "--to", site, "--title", "Help desk")
check("publish: 3 pages and their files", rc == 0 and "published 3 pages and their files" in out
      and "file://" in out, (out, err))
files = sorted(os.path.relpath(os.path.join(r, f), site) for r, _, fs in os.walk(site) for f in fs)
check("  the files", files == [".cnotes-site", "Index (note).html", "Reset a password.html",
                               "_files/attachments/diagram.png", "index.html",
                               "network/VLAN change.html"], files)
check("  publish: false and other folders left out",
      not any("Draft" in f or "Passwords" in f for f in files), files)

def page(rel):
    return open(os.path.join(site, rel), encoding="utf-8").read()

class Tags(HTMLParser):
    def __init__(self):
        super().__init__()
        self.stack, self.bad, self.hrefs, self.scripts = [], [], [], 0
    def handle_starttag(self, tag, attrs):
        a = dict(attrs)
        if tag == "script":
            self.scripts += 1
        if "href" in a:
            self.hrefs.append(a["href"])
        if tag not in ("br", "hr", "img", "input", "meta", "link"):
            self.stack.append(tag)
    def handle_endtag(self, tag):
        if self.stack and self.stack[-1] == tag:
            self.stack.pop()
        else:
            self.bad.append(tag)

ix = page("Index (note).html")
t = Tags()
t.feed(ix)
check("a page's HTML is well formed", not t.bad and not t.stack, (t.bad, t.stack))
check("  no script on a note's page", t.scripts == 0, ix)
check("  the note's <script> is text", "&lt;script&gt;alert(1)&lt;/script&gt;" in ix, ix)
check("  a javascript: link is not a link", "javascript" not in "".join(t.hrefs) and
      '<span class="unpublished">bad</span>' in ix, t.hrefs)
check("  an https link is", "https://example.com/?a=1&b=2" in t.hrefs, t.hrefs)
check("  a wikilink to a page", "Reset%20a%20password.html" in t.hrefs, t.hrefs)
check("  to a heading on another page", "network/VLAN%20change.html#roll-back" in t.hrefs, t.hrefs)
check("  links to notes not published: text", '<span class="unpublished">Passwords</span>' in ix
      and '<span class="unpublished">Nowhere</span>' in ix, ix)
check("  the image", '<img src="_files/attachments/diagram.png"' in ix, ix)
check("  the note's properties, but not its secret", "<td>owner</td><td>Rick</td>" in ix and
      "pass:x" not in ix, ix)
check("  linked from", "Linked from" in ix and 'href="Reset%20a%20password.html">Reset a password'
      in ix and "VLAN change</a>" in ix, ix)
v = page("network/VLAN change.html")
check("a page in a folder: links up a level", 'href="../Index%20(note).html"' in v or
      'href="../Index%20%28note%29.html"' in v, v)
check("  its headings have ids", '<h2 id="roll-back">Roll back</h2>' in v, v)
check("  no h1 in it: its title above", '<h1 class="title">VLAN change</h1>' in v, v)
r = page("Reset a password.html")
check("code is escaped", "echo &quot;&lt;b&gt;x&lt;/b&gt;&quot;" in r, r)
check("  a page that starts with its # heading: no second title", r.count("<h1") == 1, r)
idx = page("index.html")
check("the index: every page, the title, a filter", "Help desk" in idx and 'id="q"' in idx and
      idx.count("<li data-t=") == 3, idx)

os.remove(os.path.join(vault, "runbooks", "Reset a password.md"))
rc, out, err = run("publish", "runbooks", "--to", site)
check("again: the page gone since is removed", rc == 0 and "removed" in out and
      not os.path.exists(os.path.join(site, "Reset a password.html")), (out, err))
os.remove(os.path.join(vault, "runbooks", "network", "VLAN change.md"))
run("publish", "runbooks", "--to", site)
check("  and a folder left empty", not os.path.exists(os.path.join(site, "network")),
      os.listdir(site))

other = os.path.join(tmp, "mine")
os.makedirs(other)
open(os.path.join(other, "keep.txt"), "w").write("x")
rc, out, err = run("publish", "runbooks", "--to", other)
check("a folder cnotes did not make: refused", rc == 2 and "not a site cnotes made" in err and
      os.listdir(other) == ["keep.txt"], (err, os.listdir(other)))
rc, out, err = run("publish", "runbooks", "--dry-run")
check("--dry-run: where, nothing written", rc == 0 and "cnotes-site/runbooks" in out and
      not os.path.exists(os.path.join(tmp, "cnotes-site")), out)
rc, out, err = run("publish", "../etc")
check("a folder outside the vault: refused", rc == 2, err)
rc, out, err = run("publish", "nosuch")
check("an empty one: said", rc == 2 and "no notes" in err, err)
rc, out, err = run("publish", ".", "--to", os.path.join(tmp, "all"))
check("the whole vault (.)", rc == 0 and "published 2 pages" in out, (out, err))

san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:2000] for f in san])
shutil.rmtree(tmp, ignore_errors=True)
print("publish: %s" % ("all passed" if not fails else "%d FAILED" % fails))
sys.exit(1 if fails else 0)
