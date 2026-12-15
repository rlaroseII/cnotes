#!/usr/bin/env python3
"""cnotes print: a note laid out for paper, sent to lp (else lpr, else
Windows' Out-Printer under WSL), with stand-in printing programs on a PATH
of their own: the layout, --lines, --printer, --copies, --list, no printer
named and none by default, nothing installed, --browser (written, and
opened), and :print in the UI (the note, and the lines selected). From the
project root, after `make debug`: python3 tests/test_print.py (the UI part
needs tmux)"""
import os, shutil, stat, subprocess, sys, tempfile, time

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
vault = os.path.join(tmp, "vault")
os.makedirs(os.path.join(vault, "files"))
conf = os.path.join(tmp, "conf")
open(conf, "w").write("vault = %s\n" % vault)
bindir = os.path.join(tmp, "bin")
os.makedirs(bindir)
log = os.path.join(tmp, "log")
for need in ("sh", "cat", "printf", "tr", "touch", "rm", "basename"):
    os.symlink(shutil.which(need), os.path.join(bindir, need))
env = dict(os.environ, CNOTES_CONFIG=conf, HOME=tmp, LANG="C.UTF-8", LC_ALL="C.UTF-8",
           PATH=bindir, XDG_STATE_HOME=os.path.join(tmp, "state"),
           XDG_RUNTIME_DIR=os.path.join(tmp, "run"), TMPDIR=tmp,
           ASAN_OPTIONS="log_path=%s/asan" % tmp, UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
for k in ("CNOTES_VAULT", "DISPLAY", "WAYLAND_DISPLAY", "WSL_DISTRO_NAME"):
    env.pop(k, None)
os.makedirs(env["XDG_RUNTIME_DIR"])
fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[-900:]))
    fails += 0 if cond else 1
def run(*args, e=None):
    p = subprocess.run([cnotes] + list(args), env=e or env, capture_output=True, text=True,
                       stdin=subprocess.DEVNULL)
    return p.returncode, p.stdout, p.stderr
def tool(name, body):
    p = os.path.join(bindir, name)
    open(p, "w").write("#!/bin/sh\n" + body)
    os.chmod(p, 0o755)
def untool(*names):
    for n in names:
        if os.path.exists(os.path.join(bindir, n)):
            os.remove(os.path.join(bindir, n))
def logged():
    return open(log).read() if os.path.exists(log) else ""
def clear():
    if os.path.exists(log):
        os.remove(log)

NOTE = """---
tags: [house]
status: active
---
# Kitchen remodel

Some **bold**, *em*, `code` and ==marked== words, a [[Paint#Colours|colour list]],
[[Marta]], [[Paint#Colours]] and [the shop](https://example.com/shop "Shop"). ^b1

## Tasks

- [ ] Call Marta about the tiles and whether the grout colour matches the paint on the north wall
- [x] Measure
  - nested
1. First

> [!warning]- Watch out
> The **floor** is uneven.

| Item | Cost |
|:-----|-----:|
| Tile | 400 |
| Paint \\| primer | 90 |

```sh
echo hi
```

Ünïcødé ok\x07 and a bell above.
![[photo.png]]
"""
open(os.path.join(vault, "Kitchen.md"), "w").write(NOTE)
open(os.path.join(vault, "files", "photo.png"), "wb").write(b"\x89PNG\r\n\x1a\n")

# --- the layout -----------------------------------------------------------
rc, out, err = run("print", "Kitchen", "--dry-run")
check("--dry-run: the text, no printer needed", rc == 0 and out.startswith("Kitchen\n=======\n"),
      (out, err))
for want in ("Kitchen remodel\n===============", "Tasks\n-----",
             "Some bold, em, code and marked words, a colour list,",
             "Marta, Paint > Colours and the shop (https://example.com/shop).",
             "  [ ] Call Marta about the tiles", "\n      paint on the north wall",
             "  [x] Measure", "    - nested", "  1. First",
             "| WARNING: Watch out\n| The floor is uneven.",
             "Item           | Cost\n---------------+-----\nTile           |  400\nPaint | primer |   90",
             "    echo hi", "Ünïcødé ok and a bell above.", "[photo.png]"):
    check("  " + want.split("\n")[0][:50], want in out, out)
check("  no frontmatter, no block id, no control bytes",
      "status" not in out and "^b1" not in out and "\x07" not in out, out)
check("  lines no wider than the page", max(len(l) for l in out.split("\n")) <= 78, out)

rc, out, err = run("print", "Kitchen", "--dry-run", "--lines", "17-18")
check("--lines: those lines alone, said in the title",
      rc == 0 and "Kitchen (lines 17-18)" in out and "WARNING" in out and "Tasks" not in out,
      (out, err))
rc, out, err = run("print", "Kitchen", "--dry-run", "--lines", "23-")
check("  to the end: a table's rows keep its header",
      "Item" in out and "Paint" in out and "Tile" not in out and "echo hi" in out, out)
for bad in ("0", "9-3", "x", "3-x", "-4"):
    rc, out, err = run("print", "Kitchen", "--dry-run", "--lines", bad)
    check("  --lines %s: refused" % bad, rc == 2 and "--lines" in err, (bad, err))
rc, out, err = run("print", "Kitchen", "--dry-run", "--lines", "900")
check("  past the end: how many lines it has", rc == 2 and "has 30 lines" in err, err)
rc, out, err = run("print", "Nope")
check("no such note", rc == 2 and "no note" in err, err)
rc, out, err = run("print")
check("no note: the usage", rc == 2 and "usage" in err, err)

# --- lp -----------------------------------------------------------------
tool("lp", 'printf "%s\\n" "$*" >> ' + log + '\ncat > ' + tmp + '/sent\n'
     'echo "request id is Office-12 (1 file(s))"\n')
tool("lpstat", 'echo "printer Office is idle."\necho "system default destination: Office"\n')
rc, out, err = run("print", "Kitchen")
check("lp: sent, and said", rc == 0 and "printed Kitchen" in out and "Office-12" in out,
      (out, err))
check("  lp's arguments: copies, title, prettyprint",
      logged().strip() == "-n 1 -t Kitchen -o prettyprint", logged())
check("  the text on its input", open(os.path.join(tmp, "sent")).read().startswith("Kitchen\n="))
clear()
rc, out, err = run("print", "Kitchen", "--printer", "Office", "--copies", "3")
check("--printer and --copies", rc == 0 and logged().strip() ==
      "-d Office -n 3 -t Kitchen -o prettyprint" and "(3 copies) on Office" in out,
      (logged(), out))
for bad, why in (("-x", "not a printer's name"), ("a\x01b", "not a printer's name")):
    rc, out, err = run("print", "Kitchen", "--printer", bad)
    check("  printer %r: refused" % bad, rc == 2 and why in err, err)
for bad in ("0", "100", "two"):
    rc, out, err = run("print", "Kitchen", "--copies", bad)
    check("  --copies %s: refused" % bad, rc == 2 and "--copies" in err, err)
clear()
rc, out, err = run("print", "Kitchen", "--lines", "5-8")
check("--lines to the printer", rc == 0 and "printed Kitchen, lines 5-8" in out and
      "(lines 5-8)" in open(os.path.join(tmp, "sent")).read(), out)
tool("lp", 'echo "lp: The printer or class does not exist." >&2\nexit 1\n')
rc, out, err = run("print", "Kitchen", "--printer", "Gone")
check("no such printer: said", rc == 1 and "no printer named 'Gone'" in err and
      "--list" in err, err)
tool("lp", 'echo "lp: Error - No default destination." >&2\nexit 1\n')
rc, out, err = run("print", "Kitchen")
check("no default printer: what to do", rc == 1 and "no default printer" in err and
      "lpoptions -d" in err, err)
tool("lp", 'echo "lp: Unable to connect to server: refused" >&2\nexit 1\n')
rc, out, err = run("print", "Kitchen")
check("anything else: lp's own words", rc == 1 and "cnotes: lp: lp: Unable to connect" in err,
      err)
rc, out, err = run("print", "--list")
check("--list: lpstat", rc == 0 and "printer Office is idle" in out and "default" in out, out)

# --- lpr ------------------------------------------------------------------
untool("lp")
clear()
tool("lpr", 'printf "%s\\n" "$*" >> ' + log + '\ncat > /dev/null\n')
rc, out, err = run("print", "Kitchen", "--printer", "Office", "--copies", "2")
check("lpr when there is no lp", rc == 0 and logged().strip() ==
      "-P Office -# 2 -T Kitchen -o prettyprint", (logged(), err))

# --- nothing installed ------------------------------------------------------
untool("lpr", "lpstat")
rc, out, err = run("print", "Kitchen")
check("nothing installed: what to install", rc == 1 and "sudo dnf install cups" in err and
      "--browser" in err, err)
rc, out, err = run("print", "--list")
check("  --list too", rc == 1 and "install CUPS" in err, err)

# --- WSL: Windows' Out-Printer ------------------------------------------------
tool("wslpath", 'printf "%s\\n" "C:\\\\Users\\\\me\\\\$(basename "$2")"\n')
tool("powershell.exe", 'for a; do printf "%s\\n" "$a" >> ' + log + '; done\n'
     'echo --- >> ' + log + '\n')
wsl = dict(env, WSL_DISTRO_NAME="Ubuntu")
clear()
rc, out, err = run("print", "Kitchen", "--printer", "Bob's printer", "--copies", "2", e=wsl)
calls = logged().split("---\n")[:-1]
check("WSL: Out-Printer, once per copy", rc == 0 and len(calls) == 2 and
      "| Out-Printer -Name 'Bob''s printer'" in calls[0] and
      "Get-Content -Raw -Encoding UTF8 -LiteralPath 'C:\\Users\\me\\cnotes-print-" in calls[0],
      (logged(), out, err))
check("  the file it read is gone after", not [f for f in os.listdir(tmp)
                                             if f.startswith("cnotes-print-")], os.listdir(tmp))
clear()
rc, out, err = run("print", "--list", e=wsl)
check("  --list: Get-Printer", rc == 0 and "Get-Printer" in logged(), logged())
tool("powershell.exe", 'echo "Out-Printer : Invalid printer name" >&2\nexit 1\n')
rc, out, err = run("print", "Kitchen", "--printer", "Gone", e=wsl)
check("  no such printer: said", rc == 1 and "no printer named 'Gone'" in err, err)
untool("powershell.exe", "wslpath")

# --- --browser --------------------------------------------------------------
rundir = env["XDG_RUNTIME_DIR"]
rc, out, err = run("print", "Kitchen", "--browser")
page = [f for f in os.listdir(rundir) if f.endswith(".html")]
check("--browser with no desktop: written, and where", rc == 0 and len(page) == 1 and
      "wrote " + rundir in out, (out, err))
html = open(os.path.join(rundir, page[0])).read() if page else ""
check("  a page that prints itself", 'onload="window.print()"' in html and
      "<h1 class=\"title\">Kitchen</h1>" in html and "@media print" in html, html[:300])
check("  the image as a file the page shows", 'src="file://' in html and "photo.png" in html,
      html[-600:])
check("  readable only by you", stat.S_IMODE(os.stat(os.path.join(rundir, page[0])).st_mode)
      == 0o600)
tool("xdg-open", 'printf "%s\\n" "$1" > ' + log + '\n')
clear()
rc, out, err = run("print", "Kitchen", "--browser", "--lines", "10-12", e=dict(env, DISPLAY=":0"))
for _ in range(20):
    if logged():
        break
    time.sleep(0.1)
check("  with a desktop: opened", rc == 0 and "opened Kitchen in the browser" in out and
      logged().strip().endswith(".html"), (out, logged()))
html = open(logged().strip()).read() if logged() else ""
check("  --lines: those lines alone", "Call Marta" in html and "Watch out" not in html, html)
os.remove(logged().strip()) if logged() else None
os.symlink("/tmp/elsewhere", os.path.join(rundir, page[0])) if page and not \
    os.path.exists(os.path.join(rundir, page[0])) else None
if page and os.path.islink(os.path.join(rundir, page[0])):
    rc, out, err = run("print", "Kitchen", "--browser")
    check("  a link put where the page goes is not followed", rc == 1 and
          not os.path.exists("/tmp/elsewhere"), err)

# --- worst cases --------------------------------------------------------------
open(os.path.join(vault, "Worst.md"), "w").write(
    "*" * 20000 + "\n" + "[" * 20000 + "\n" + "[a](" * 3000 + ")" * 3000 + "\n" +
    "`" * 70 + "x\n" + "[[" * 5000 + "\n" + "%%" + "x" * 1000 + "\n" + "| a |\n|---|\n|" +
    "x|" * 200 + "\n")
t0 = time.time()
rc, out, err = run("print", "Worst", "--dry-run")
check("worst cases: done, and quickly", rc == 0 and time.time() - t0 < 10, (rc, err[-300:]))

# --- :print in the UI ---------------------------------------------------------
if shutil.which("tmux"):
    tool("lp", 'printf "%s\\n" "$*" >> ' + log + '\ncat > ' + tmp + '/sent\n'
         'echo "request id is Office-13 (1 file(s))"\n')
    for need in ("tmux",):
        if not os.path.exists(os.path.join(bindir, need)):
            os.symlink(shutil.which(need), os.path.join(bindir, need))
    tenv = dict(env, TMUX_TMPDIR=os.path.join(tmp, "tmux"), TERM="xterm-256color",
                EDITOR="true")
    os.makedirs(tenv["TMUX_TMPDIR"])
    def tm(*a):
        return subprocess.run(["tmux"] + list(a), env=tenv, capture_output=True,
                              text=True).stdout
    def screen():
        return tm("capture-pane", "-p", "-J", "-t", "s:0.0")
    def wait_for(cond, secs=10):
        end = time.time() + secs
        while time.time() < end:
            if cond():
                return True
            time.sleep(0.2)
        return cond()
    def keys(*k):
        for x in k:
            tm("send-keys", "-t", "s:0.0", "--", x)
            time.sleep(0.4)
    def type_in(text):
        tm("send-keys", "-t", "s:0.0", "-l", "--", text)
        time.sleep(0.3)
    tm("new-session", "-d", "-s", "s", "-x", "120", "-y", "34", "-c", tmp, cnotes, vault)
    check("the UI opens", wait_for(lambda: "Kitchen" in screen(), 15), screen())
    clear()
    keys(":")
    type_in("print")
    keys("Enter")
    check(":print: the note on screen, said on the status line",
          wait_for(lambda: "printed Kitchen" in screen()) and
          logged().strip() == "-n 1 -t Kitchen -o prettyprint", (screen(), logged()))
    keys("Tab")                             # to the text
    keys(":")
    type_in("12-13")
    keys("Enter")
    clear()
    keys(":")
    type_in("print --copies 2")
    keys("Enter")
    check(":print after :12-13: those lines, with the options",
          wait_for(lambda: "printed Kitchen, lines 12-13 (2 copies)" in screen()) and
          "(lines 12-13)" in open(os.path.join(tmp, "sent")).read(), (screen(), logged()))
    tm("kill-server")

for f in os.listdir(tmp):
    if f.startswith(("asan", "ubsan")):
        check("sanitizer report " + f, False, open(os.path.join(tmp, f)).read()[-2000:])
print("print: %s" % ("all passed" if not fails else "%d FAILED" % fails))
sys.exit(1 if fails else 0)
