#!/usr/bin/env python3
"""Types into a real Vim with the cnotes plugin (contrib/vim) and checks the
completion menu and the saved file. From the project root, after `make`:
    python3 tests/test_vim.py        (needs vim and pyte; skips without vim)"""
import fcntl, os, pty, select, shutil, struct, sys, tempfile, termios, time
import pyte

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

print("vim: all tests passed" if not fails else "vim: %d test(s) failed" % fails)
sys.exit(1 if fails else 0)
