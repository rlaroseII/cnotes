#!/usr/bin/env python3
"""Pictures and files in notes: cnotes attach (files, --clipboard through
stand-in wl-paste, xclip and PowerShell, --print, --dry-run, --json), where
attachments go (the setting, Obsidian's, never out of the vault), and in
the UI Ctrl-V and P, a pasted file name and its question, :attach with Tab,
V through a stand-in chafa, and the preview's line for a picture.
From the project root, after `make debug`: python3 tests/test_attach.py
Needs: pip install pyte"""
import base64, fcntl, json, os, pty, select, shutil, struct, subprocess, sys, tempfile, termios
import time, zlib
import pyte

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
bindir = os.path.join(tmp, "bin")
os.makedirs(bindir)
for need in ("sh", "cat", "printf", "echo", "base64", "rm"):
    if shutil.which(need):
        os.symlink(shutil.which(need), os.path.join(bindir, need))
emptyconf = os.path.join(tmp, "empty.conf")
open(emptyconf, "w").close()
env = dict(os.environ, HOME=tmp, CNOTES_CONFIG=emptyconf, LANG="C.UTF-8", LC_ALL="C.UTF-8",
           PATH=bindir, XDG_STATE_HOME=os.path.join(tmp, "state"),
           ASAN_OPTIONS="log_path=%s/asan:detect_leaks=1" % tmp,
           UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
for k in ("CNOTES_VAULT", "DISPLAY", "WAYLAND_DISPLAY", "WSL_DISTRO_NAME", "WSL_INTEROP",
          "VISUAL", "EDITOR"):
    env.pop(k, None)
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
def png(w, h):
    raw = b"".join(b"\x00" + b"\x10\x80\xf0" * w for _ in range(h))
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))
def vault(name, obsidian=None):
    v = os.path.join(tmp, name)
    os.makedirs(os.path.join(v, "projects"))
    open(os.path.join(v, "Chores.md"), "w").write("# Chores\n- [ ] sweep\n")
    open(os.path.join(v, "projects", "Plan.md"), "w").write("# Plan\nThe plan.\n")
    if obsidian is not None:
        os.makedirs(os.path.join(v, ".obsidian"))
        open(os.path.join(v, ".obsidian", "app.json"), "w").write(json.dumps(obsidian))
    return v
def read(v, rel):
    return open(os.path.join(v, rel)).read()

shot = os.path.join(tmp, "shot.png")
open(shot, "wb").write(png(64, 48))
other = os.path.join(tmp, "elsewhere")
os.makedirs(other)
open(os.path.join(other, "shot.png"), "wb").write(png(8, 8))
open(os.path.join(tmp, "report.pdf"), "wb").write(b"%PDF-1.4\n")

# --- cnotes attach: files ---------------------------------------------------------------
v = vault("plain")
rc, out, err = run("--vault", v, "attach", "Chores", shot, os.path.join(tmp, "report.pdf"))
check("cnotes attach: files into attachments/, linked at the end of the note",
      rc == 0 and read(v, "Chores.md") == "# Chores\n- [ ] sweep\n\n![[shot.png]]\n![[report.pdf]]\n"
      and open(os.path.join(v, "attachments", "shot.png"), "rb").read() == png(64, 48)
      and "linked in Chores, lines 4-5" in out, (rc, out, err, read(v, "Chores.md")))
rc, out, err = run("--vault", v, "attach", "Chores", shot)
check("  the same file again: not copied twice", rc == 0 and "it was there already" in out and
      sorted(os.listdir(os.path.join(v, "attachments"))) == ["report.pdf", "shot.png"], out)
rc, out, err = run("--vault", v, "attach", "Chores", os.path.join(other, "shot.png"))
check("  another file of the same name: a number", rc == 0 and
      os.path.exists(os.path.join(v, "attachments", "shot 1.png")) and
      read(v, "Chores.md").endswith("![[shot 1.png]]\n"), out + err)
rc, out, err = run("--vault", v, "attach", "Chores", os.path.join(v, "attachments", "shot.png"))
check("  a file already in the vault: linked where it is", rc == 0 and
      "as attachments/shot.png" in out and len(os.listdir(os.path.join(v, "attachments"))) == 3, out)
before = read(v, "Chores.md")
rc, out, err = run("--vault", v, "attach", "Chores", shot, "--print")
check("--print: the link printed, the note left alone", rc == 0 and out == "![[shot.png]]\n" and
      read(v, "Chores.md") == before, (out, err))
rc, out, err = run("--vault", v, "attach", "projects/Plan", os.path.join(tmp, "report.pdf"),
                   "--dry-run")
check("--dry-run: says, writes nothing", rc == 0 and "would attach" in out and
      read(v, "projects/Plan.md") == "# Plan\nThe plan.\n", out)
rc, out, err = run("--vault", v, "attach", "projects/Plan", shot, "--json")
j = json.loads(out) if rc == 0 else None
check("--json", j and j[0]["saved_as"] == "attachments/shot.png" and j[0]["copied"] is False and
      j[0]["link"] == "![[shot.png]]" and j[0]["note"] == "projects/Plan" and j[0]["line"] == 4, out)
rc, out, err = run("--vault", v, "attach", "Nope", shot)
check("no such note: status 1", rc == 1 and "no note named 'Nope'" in err, err)
rc, out, err = run("--vault", v, "attach", "Chores", os.path.join(tmp, "missing.png"))
check("a missing file: status 1, nothing linked", rc == 1 and "missing.png" in err and
      "missing" not in read(v, "Chores.md"), err)
rc, out, err = run("--vault", v, "attach", "Chores")
check("no file and no --clipboard: usage, status 2", rc == 2 and "usage" in err, err)

# --- where they go ----------------------------------------------------------------------
v = vault("obs-beside", {"attachmentFolderPath": "./"})
run("--vault", v, "attach", "projects/Plan", shot)
check("Obsidian's ./: beside the note", os.path.exists(os.path.join(v, "projects", "shot.png")) and
      "![[shot.png]]" in read(v, "projects/Plan.md"))
v = vault("obs-sub", {"attachmentFolderPath": "./img"})
run("--vault", v, "attach", "projects/Plan", shot)
check("Obsidian's ./img: in a folder beside the note",
      os.path.exists(os.path.join(v, "projects", "img", "shot.png")))
v = vault("obs-top", {})
run("--vault", v, "attach", "projects/Plan", shot)
check("an Obsidian vault that does not say: the top, as Obsidian",
      os.path.exists(os.path.join(v, "shot.png")))
v = vault("obs-escape", {"attachmentFolderPath": "../../escaped"})
run("--vault", v, "attach", "Chores", shot)
check("a vault's settings cannot send them out of the vault",
      os.path.exists(os.path.join(v, "attachments", "shot.png")) and
      not os.path.exists(os.path.join(tmp, "escaped")), os.listdir(v))
v = vault("setting")
conf = os.path.join(tmp, "folder.conf")
open(conf, "w").write("attachment_folder = files/pics\nlink_style = markdown\n")
e2 = dict(env, CNOTES_CONFIG=conf)
rc, out, err = run("--vault", v, "attach", "projects/Plan", shot, e=e2)
check("attachment_folder, and Markdown links from the note's folder",
      rc == 0 and os.path.exists(os.path.join(v, "files", "pics", "shot.png")) and
      read(v, "projects/Plan.md").endswith("![](../files/pics/shot.png)\n"), (out, err))
rc, out, err = run("--vault", v, "config", e=e2)
check("cnotes config shows it", "attachment_folder" in out and "files/pics" in out, out)
rc, out, err = run("--vault", vault("cfgdefault"), "config")
check("  and its default", any(l.startswith("attachment_folder") and "attachments" in l
                                for l in out.splitlines()), out)

# --- --clipboard -------------------------------------------------------------------------
v = vault("clip")
wl = dict(env, WAYLAND_DISPLAY="wayland-9")
tool("wl-paste", 'case "$*" in *--list-types*) printf "image/png\\ntext/plain\\n" ;;'
                 ' *image/png*) cat "%s" ;; esac\n' % shot)
rc, out, err = run("--vault", v, "attach", "Chores", "--clipboard", e=wl)
pasted = [f for f in os.listdir(os.path.join(v, "attachments"))] if rc == 0 else []
check("--clipboard (wl-paste): a picture saved as Obsidian names one, linked", rc == 0 and
      len(pasted) == 1 and pasted[0].startswith("Pasted image ") and pasted[0].endswith(".png") and
      len(pasted[0]) == len("Pasted image 20261217143012.png") and
      ("![[%s]]" % pasted[0]) in read(v, "Chores.md"), (out, err))
tool("wl-paste", 'case "$*" in *--list-types*) printf "text/plain\\n" ;; *) echo hi ;; esac\n')
rc, out, err = run("--vault", v, "attach", "Chores", "--clipboard", e=wl)
check("  text on the clipboard: said, status 1", rc == 1 and "holds text" in err, err)
tool("wl-paste", 'case "$*" in *--list-types*) printf "text/uri-list\\nx-special/gnome-copied-files\\n" ;;'
                 ' *uri-list*) printf "file://%s\\r\\nfile://%s\\r\\n" ;; esac\n'
     % (os.path.join(tmp, "report.pdf"), os.path.join(other, "shot.png").replace(" ", "%20")))
rc, out, err = run("--vault", v, "attach", "Chores", "--clipboard", e=wl)
check("  files a file manager copied: attached", rc == 0 and "report.pdf" in read(v, "Chores.md") and
      os.path.exists(os.path.join(v, "attachments", "shot.png")), (out, err))
untool("wl-paste")
xe = dict(env, DISPLAY=":9")
tool("xclip", 'case "$*" in *TARGETS*) printf "TARGETS\\nimage/jpeg\\n" ;;'
              ' *image/jpeg*) printf "\\377\\330\\377\\340" ;; esac\n')
rc, out, err = run("--vault", v, "attach", "Chores", "--clipboard", "--print", e=xe)
check("--clipboard (xclip): a JPEG, .jpg", rc == 0 and out.startswith("![[Pasted image ") and
      out.strip().endswith(".jpg]]"), (out, err))
untool("xclip")
we = dict(env, WSL_DISTRO_NAME="Ubuntu")
tool("powershell.exe", 'echo "PNG:%s"\n' % base64.b64encode(png(4, 4)).decode())
rc, out, err = run("--vault", v, "attach", "projects/Plan", "--clipboard", e=we)
saved = [l for l in out.splitlines() if l.startswith("attached clipboard as ")]
check("--clipboard under WSL (PowerShell): the Windows clipboard's picture", rc == 0 and saved and
      open(os.path.join(v, saved[0].split(" as ")[1].split(":")[0]), "rb").read() == png(4, 4),
      (out, err))
tool("powershell.exe", 'printf "FILE:C:\\\\Users\\\\ann\\\\report.pdf\\r\\n"\n')
tool("wslpath", 'echo "%s"\n' % os.path.join(tmp, "report.pdf"))
rc, out, err = run("--vault", v, "attach", "projects/Plan", "--clipboard", "--print", e=we)
check("  a file copied in Explorer, through wslpath", rc == 0 and out == "![[report.pdf]]\n",
      (out, err))
untool("powershell.exe", "wslpath")
rc, out, err = run("--vault", v, "attach", "Chores", "--clipboard")
check("nothing to read the clipboard with: says what to install", rc == 1 and
      "wl-clipboard" in err and "xclip" in err, err)

# --- the UI -----------------------------------------------------------------------------
ROWS, COLS = 34, 112
uv = vault("ui")
os.makedirs(os.path.join(uv, "daily"))
uconf = os.path.join(tmp, "ui.conf")
open(uconf, "w").write("daily_folder = daily\n")
tool("wl-paste", 'case "$*" in *--list-types*) printf "image/png\\n" ;;'
                 ' *image/png*) cat "%s" ;; esac\n' % shot)
tool("chafa", 'echo "CHAFA $*"\n')
pid, fd = pty.fork()
if pid == 0:
    os.environ.clear()
    os.environ.update(env, TERM="xterm-256color", CNOTES_CONFIG=uconf, WAYLAND_DISPLAY="wayland-9",
                      EDITOR="true")
    os.chdir(tmp)
    os.execv(cnotes, [cnotes, uv])
fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))
scr = pyte.Screen(COLS, ROWS)
stream = pyte.ByteStream(scr)
raw = b""
def drain(t=0.25):
    global raw
    while select.select([fd], [], [], t)[0]:
        try:
            d = os.read(fd, 65536)
        except OSError:
            return
        if not d:
            return
        raw += d
        stream.feed(d)
def send(s, t=0.3):
    os.write(fd, s.encode() if isinstance(s, str) else s)
    drain(t)
def typ(s):
    for ch in s:
        send(ch, 0.04)
    drain(0.2)
def text():
    return "\n".join("".join(scr.buffer[y][x].data for x in range(COLS)).rstrip() for y in range(ROWS))
def bottom():
    return "".join(scr.buffer[ROWS - 1][x].data for x in range(COLS)).strip()
def goto(name):
    send("o")
    typ(name)
    send("\r", 0.4)
def att(v):
    d = os.path.join(v, "attachments")
    return sorted(os.listdir(d)) if os.path.isdir(d) else []
drain(1)

goto("Chores")
send("\x16", 0.6)                                   # Ctrl-V
got = att(uv)
check("Ctrl-V: the clipboard's picture into the note on screen", len(got) == 1 and
      ("\n\n![[%s]]\n" % got[0]) in read(uv, "Chores.md") and "attached Pasted image" in bottom()
      and "to Chores (line 4)" in bottom(), (got, bottom()))
check("  the preview: a line saying what it is", "PNG 64\u00d748" in text() and "(V shows it)" in text(),
      text())
send("\x1b")
send("P", 0.6)
got2 = att(uv)
check("P does the same, the next link right under the first", len(got2) == 2 and
      read(uv, "Chores.md").endswith("![[%s]]\n![[%s]]\n" % (got2[0], got2[1])), read(uv, "Chores.md"))
send("\x1b")
open(os.path.join(uv, "Chores.md"), "a").write("changed elsewhere\n")
time.sleep(1.1)                                     # (a new second: a new name, if one were made)
send("\x16", 0.6)
check("a note changed on disk: nothing added, nothing copied", "changed on disk" in bottom() and
      len(att(uv)) == 2, bottom())
send("r", 0.4)
tool("wl-paste", 'case "$*" in *--list-types*) printf "text/plain\\n" ;; esac\n')
send("\x16", 0.6)
check("text on the clipboard: said", "holds text" in bottom(), bottom())
tool("wl-paste", 'case "$*" in *--list-types*) printf "image/png\\n" ;;'
                 ' *image/png*) cat "%s" ;; esac\n' % os.path.join(other, "shot.png"))
send("T", 0.4)
send("\x16", 0.6)
daily = os.listdir(os.path.join(uv, "daily"))
check("from the trash: into today's daily note", len(daily) == 1 and
      "![[Pasted image " in read(uv, os.path.join("daily", daily[0])), (daily, bottom()))
send("\x1b")

goto("projects/Plan")
send(b"\x1b[200~'" + os.path.join(tmp, "report.pdf").encode() + b"'\x1b[201~", 0.5)
check("a pasted file name: it asks", "Attach report.pdf to Plan? y attaches it" in bottom(), bottom())
send("n", 0.4)
check("  any other key: not attached", "not attached" in bottom() and
      "report" not in read(uv, "projects/Plan.md"), bottom())
uri = "file://" + os.path.join(tmp, "report.pdf")
send(b"\x1b[200~" + uri.encode() + b"\n" + shot.encode() + b"\x1b[201~", 0.5)
check("  a file:// URI and a path: it asks for both", "and 1 more" in bottom(), bottom())
send("y", 0.6)
body = read(uv, "projects/Plan.md")
check("  y: attached, linked one under the other", body.endswith("![[report.pdf]]\n![[shot 1.png]]\n")
      or body.endswith("![[report.pdf]]\n![[shot.png]]\n"), body)
send(b"\x1b[200~not a file at all\x1b[201~", 0.4)
check("  pasted words: not a question", "a paste is not keys here" in bottom(), bottom())

send(":")
typ("attach rep")
send("\t")
check(":attach: Tab completes the path (from where cnotes started)", "attach report.pdf" in bottom(),
      bottom())
send("\r", 0.6)
check("  Enter attaches it", "attached report.pdf to projects/Plan" in bottom(), bottom())

deep = os.path.join("d" * 120, "e" * 90)
os.makedirs(os.path.join(tmp, deep))
open(os.path.join(tmp, deep, "f" * 60 + ".pdf"), "w").write("x")
send(":")
typ("attach " + deep + "/f")
send("\t")
check("  a path too long for the line: said, not cut short", "too long for this line" in text() and
      ":attach ddd" in bottom(), text())
send("\x1b", 0.4)

goto("Chores")
send("V", 1.0)
check("V: the picture, through chafa, full screen", b"CHAFA --size=" in raw and
      (b"/attachments/" + got[0].encode()) in raw, raw[-400:])
send("\r", 0.6)
check("  Enter comes back", "showed " + got[0] in bottom(), bottom())
untool("chafa")
send("V", 0.6)
check("  no viewer installed: says what to install", "install chafa" in bottom(), bottom())

send("q", 0.5)
os.waitpid(pid, 0)
san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:600] for f in san])
print("attach: %s" % ("all tests passed" if not fails else "%d test(s) failed" % fails))
sys.exit(1 if fails else 0)
