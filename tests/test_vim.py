#!/usr/bin/env python3
"""Types into a real Vim with the cnotes plugin (contrib/vim) and checks the
completion menu and the saved file. From the project root, after `make`:
    python3 tests/test_vim.py        (needs vim and pyte; skips without vim)"""
import fcntl, os, pty, select, shutil, struct, sys, tempfile, termios, time
import pyte
os.environ["XDG_STATE_HOME"] = __import__("tempfile").mkdtemp(prefix="cnotes-state-")
# (cnotes remembers your place there: not in the real ~/.local/state)

if not shutil.which("vim"):
    print("vim: not installed, skipped")
    sys.exit(0)

ROWS, COLS = 24, 90
tmp = tempfile.mkdtemp()
vault = os.path.join(tmp, "v")
os.makedirs(os.path.join(vault, ".obsidian"))
os.makedirs(os.path.join(vault, "archive"))
W = lambda name, text: open(os.path.join(vault, name + ".md"), "w").write(text)
W("Groceries", "---\naliases: [Shopping]\n---\n# Groceries\n## Monday\n- oat milk ^milk\n## Friday\n")
W("Ideas", "# Ideas\n")
W("archive/Ideas", "# Old ideas\n")
W("Week", "# Week\n#work\n## Plans\n")
W("../outside", "# not in the vault\n")
vimrc = os.path.join(tmp, "vimrc")
open(vimrc, "w").write("set nocompatible\nset rtp^=%s\nfiletype plugin on\nset noswapfile\n"
                       % os.path.abspath("contrib/vim"))

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + str(detail)[:400]))
    fails += 0 if cond else 1

def run_vim(path, keys_list, env_extra=None):
    """Opens path in vim, sends each (keys, wait) and returns screen snapshots."""
    pid, fd = pty.fork()
    if pid == 0:
        env = dict(os.environ, TERM="linux", CNOTES_CONFIG="/dev/null",
                   PATH=os.path.abspath(".") + ":" + os.environ["PATH"])
        env.pop("CNOTES_VAULT", None)
        env.pop("CNOTES_LINE_NUMBERS", None)
        env.update(env_extra or {})
        os.execvpe("vim", ["vim", "-Nu", vimrc, "-i", "NONE", path], env)
    fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))
    scr = pyte.Screen(COLS, ROWS)
    st = pyte.ByteStream(scr)
    def drain(t):
        end = time.time() + t
        while time.time() < end:
            if select.select([fd], [], [], 0.05)[0]:
                try:
                    st.feed(os.read(fd, 65536))
                except OSError:
                    return
    drain(0.8)
    shots = []
    for keys, wait in keys_list:
        if keys.startswith(ESC) or keys == "\r":
            os.write(fd, keys.encode())
        else:
            for ch in keys:             # typed, one key at a time
                os.write(fd, ch.encode())
                drain(0.04)
        drain(wait)
        shots.append("\n".join(scr.display))
    os.waitpid(pid, 0)
    return shots

ESC = "\x1b"
week = os.path.join(vault, "Week.md")
shots = run_vim(week, [
    ("Go", 0.3),
    ("see [[", 1.0),                    # 0: menu of notes
    ("gro", 0.5),                       # 1: narrowed
    ("\r", 0.5),                        # accept: [[Groceries]], cursor after ]]
    (" and [[sho", 1.0),                # 3: alias offered
    ("\r", 0.5),
    (" at [[Groceries#", 1.2),          # 5: headings
    ("fri\r", 0.5),
    (" or [[Groceries#^", 1.2),         # 7: block ids
    ("\r", 0.5),
    (" own [[#", 1.0),                  # 9: this note's headings
    ("\r", 0.5),
    (" tagged #", 1.0),                 # 11: tags
    ("wo\r", 0.5),
    (ESC, 1.2),                         # 14
    ("o", 0.3),                         # 15: a new line, so the menu fits on screen
    ("twins [[ide", 1.0),               # 16
    ("\x0e", 0.4),                     # CTRL-N: the second Ideas, in archive/
    ("\r", 0.5),
    (ESC + ":wq\r", 0.8),
])
check("[[ opens a menu of notes", "Groceries" in shots[1] and "Ideas" in shots[1] and "Week" in shots[1], shots[1])
check("typing narrows the menu", "Groceries" in shots[2] and "Week" not in shots[2].split("\n", 3)[-1], shots[2])
check("aliases offered with their note", "Shopping" in shots[4] and "-> Groceries" in shots[4], shots[4])
check("headings of the linked note", "Monday" in shots[6] and "Friday" in shots[6], shots[6])
check("block ids of the linked note", "milk" in shots[8], shots[8])
check("this note's headings after [[#", "Week" in shots[10] and "Plans" in shots[10], shots[10])
check("tags after #", "#work" in shots[12], shots[12])
check("twins both listed, with their folders", shots[16].count("Ideas") == 2 and "archive/" in shots[16], shots[16])
body = open(week).read()
want = ("see [[Groceries]] and [[Groceries|Shopping]] at [[Groceries#Friday]] or "
        "[[Groceries#^milk]] own [[#Week]] tagged #work\ntwins [[archive/Ideas]]\n")
check("what was typed is saved as links", want in body, repr(body))

# properties: in the --- block, names at the start of a line, then values
W("Shop", "---\ntype: place\nrating: 4\nopen: true\nvisited: 2026-11-01\npeople:\n  - \"[[Groceries]]\"\n---\n")
W("Cafe", "---\ntype: person\n---\n")
newp = os.path.join(vault, "New.md")
open(newp, "w").write("---\n---\nbody\n")
shots = run_vim(newp, [
    ("ggo", 0.3),                       # a new line inside the block
    ("ty", 1.0),                        # 1: property names
    ("\r", 1.0),                        # 2: type: and its values
    ("pl", 0.4),
    ("\r", 0.5),
    (ESC, 1.2), ("o", 0.3),
    ("op", 1.0),                        # 7
    ("\r", 1.0),                        # 8: checkbox values
    ("\r", 0.5),
    (ESC, 1.2), ("o", 0.3),
    ("people:", 0.3), ("\r", 0.3),
    ("  - ", 1.0),                      # 15: list values
    ("\r", 0.5),
    (ESC, 1.2), ("Go", 0.3),
    ("body tex", 0.8),                  # 19: below the block: no property menu
    (ESC + ":wq\r", 0.8),
])
check("property names offered", "type" in shots[1] and "text, 2 notes" in shots[1], shots[1])
check("picking one offers its values", "type: " in shots[2] and "place" in shots[2] and "person" in shots[2], shots[2])
check("a checkbox offers true and false", "true" in shots[8] and "false" in shots[8], shots[8])
check("list items offer the list's values", "[[Groceries]]" in shots[15], shots[15])
check("no property menu in the body", "text, " not in shots[19], shots[19])
body = open(newp).read()
check("properties written as YAML",
      body.startswith('---\ntype: place\nopen: true\npeople:\n  - "[[Groceries]]"\n---\n'), repr(body))

# a paste (keys arriving all at once) is left alone: no menu pops up
paste = os.path.join(vault, "Paste.md")
open(paste, "w").write("")
pid_shots = None
def burst(path, text):
    pid, fd = pty.fork()
    if pid == 0:
        env = dict(os.environ, TERM="linux", CNOTES_CONFIG="/dev/null",
                   PATH=os.path.abspath(".") + ":" + os.environ["PATH"])
        os.execvpe("vim", ["vim", "-Nu", vimrc, "-i", "NONE", path], env)
    fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))
    def drain(t):
        end = time.time() + t
        while time.time() < end:
            if select.select([fd], [], [], 0.05)[0]:
                try:
                    os.read(fd, 65536)
                except OSError:
                    return
    drain(0.8)
    os.write(fd, ("i" + text + ESC + ":wq\r").encode())
    drain(1.5)
    os.waitpid(pid, 0)
burst(paste, "see [[Groceries#Friday]] and [[Ideas]] #work")
check("a paste comes out exactly as pasted", open(paste).read() == "see [[Groceries#Friday]] and [[Ideas]] #work\n",
      repr(open(paste).read()))

# a Markdown file outside any vault: plain Vim, no menu
outside = os.path.join(tmp, "outside.md")
shots = run_vim(outside, [("Go[[x", 1.0), (ESC + ":wq\r", 0.8)])
check("files outside a vault are left alone", open(outside).read().endswith("\n[[x\n"),
      repr(open(outside).read()))

# opened by cnotes: CNOTES_VAULT is enough, no .obsidian needed
plain = os.path.join(tmp, "plain")
os.makedirs(plain)
open(os.path.join(plain, "Alpha.md"), "w").write("# Alpha\n")
beta = os.path.join(plain, "Beta.md")
open(beta, "w").write("# Beta\n")
shots = run_vim(beta, [("Go[[al", 1.0), ("\r", 0.5), (ESC + ":wq\r", 0.8)], {"CNOTES_VAULT": plain})
check("vault from CNOTES_VAULT", "[[Alpha]]" in open(beta).read(), repr(open(beta).read()))

# line numbers follow cnotes: CNOTES_LINE_NUMBERS when it opened the note,
# else its line_numbers setting; :set number! still works
def numbered(env_extra, keys=""):
    target = os.path.join(plain, "Num.md")
    open(target, "w").write("# Num\n")
    run_vim(target, [(keys + ":call writefile([&l:number], '%s.out')\r" % target, 0.6), (":q!\r", 0.6)],
            env_extra)
    return open(target + ".out").read().strip()
check("on when cnotes shows them", numbered({"CNOTES_VAULT": plain, "CNOTES_LINE_NUMBERS": "1"}) == "1")
check("off when cnotes hides them", numbered({"CNOTES_VAULT": plain, "CNOTES_LINE_NUMBERS": "0"}) == "0")
check(":set number! still toggles", numbered({"CNOTES_VAULT": plain, "CNOTES_LINE_NUMBERS": "1"},
                                            ":set number!\r") == "0")
conf = os.path.join(tmp, "numbers.conf")
open(conf, "w").write("line_numbers = on\n")
check("on from the setting when opened by Vim", numbered({"CNOTES_VAULT": plain, "CNOTES_CONFIG": conf}) == "1")
check("left to the vimrc otherwise", numbered({"CNOTES_VAULT": plain}) == "0")

# :CnotesPasteImage: the clipboard's picture into the vault (its top: an
# Obsidian vault), its link after the cursor; a stand-in wl-paste is the clipboard
bindir = os.path.join(tmp, "bin")
os.makedirs(bindir)
png = (b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR\x00\x00\x00\x20\x00\x00\x00\x10"
       b"\x08\x02\x00\x00\x00")
open(os.path.join(tmp, "shot.png"), "wb").write(png)
open(os.path.join(bindir, "wl-paste"), "w").write(
    "#!/bin/sh\ncase \"$*\" in *--list-types*) printf 'image/png\\n' ;; *image/png*) cat '%s' ;; esac\n"
    % os.path.join(tmp, "shot.png"))
os.chmod(os.path.join(bindir, "wl-paste"), 0o755)
fig = os.path.join(vault, "Fig.md")
open(fig, "w").write("# Fig\n")
paste_env = {"WAYLAND_DISPLAY": "wayland-9",
             "PATH": bindir + ":" + os.path.abspath(".") + ":" + os.environ["PATH"]}
run_vim(fig, [("Gofig: ", 0.3), (ESC, 0.5), (":CnotesPasteImage\r", 1.5), (":wq\r", 0.8)], paste_env)
pasted = [f for f in os.listdir(vault) if f.startswith("Pasted image ") and f.endswith(".png")]
check(":CnotesPasteImage saves the picture in the vault", len(pasted) == 1 and
      open(os.path.join(vault, pasted[0]), "rb").read() == png, os.listdir(vault))
check("  and its link goes in after the cursor", pasted and
      "fig: ![[%s]]" % pasted[0] in open(fig).read(), repr(open(fig).read()))
open(os.path.join(bindir, "wl-paste"), "w").write(
    "#!/bin/sh\ncase \"$*\" in *--list-types*) printf 'text/plain\\n' ;; esac\n")
shots = run_vim(fig, [(":CnotesPasteImage\r", 1.5), (":q!\r", 0.6)], paste_env)
check("  text on the clipboard: it says so, nothing added", "not a picture" in shots[0], shots[0])


# :CnotesAttach FILE: a file by name into the vault, its link after the cursor
report = os.path.join(tmp, "dl", "report.pdf")
os.makedirs(os.path.dirname(report))
open(report, "wb").write(b"%PDF-1.4 test\n")
doc = os.path.join(vault, "Doc.md")
open(doc, "w").write("# Doc\n")
run_vim(doc, [("Gosee: ", 0.3), (ESC, 0.5), (":CnotesAttach " + report + "\r", 1.5), (":wq\r", 0.8)],
        paste_env)
check(":CnotesAttach copies the file into the vault",
      os.path.exists(os.path.join(vault, "report.pdf")) and
      open(os.path.join(vault, "report.pdf"), "rb").read() == b"%PDF-1.4 test\n", os.listdir(vault))
check("  and its link goes in after the cursor", "see: ![[report.pdf]]" in open(doc).read(),
      repr(open(doc).read()))
before = sorted(os.listdir(vault))
shots = run_vim(doc, [(":CnotesAttach /nonexistent/x.pdf\r", 1.0), (":q!\r", 0.6)], paste_env)
check("  a missing file: it says so, nothing copied", "no file" in shots[0] and
      sorted(os.listdir(vault)) == before, shots[0])
fresh = os.path.join(vault, "Fresh.md")
shots = run_vim(fresh, [(":CnotesAttach " + report + "\r", 1.0), (":q!\r", 0.6)], paste_env)
check("  a note never written: it asks for :w first", "write the note first" in shots[0], shots[0])

print("vim: all tests passed" if not fails else "vim: %d test(s) failed" % fails)
sys.exit(1 if fails else 0)
