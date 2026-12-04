#!/usr/bin/env python3
"""cnotes spell: a note's words the checker does not know (hunspell, then
aspell), with suggestions, by line and column; what is not prose left out
(frontmatter, code, links' targets, addresses, tags, numbers); --add puts a
word in the vault's .spelling; --json; and without a checker, what to
install. From the project root, after `make debug`: python3 tests/test_spell.py
(needs hunspell or aspell with an English dictionary)"""
import json, os, shutil, subprocess, sys, tempfile

checkers = [c for c in ("hunspell", "aspell") if shutil.which(c)]
if not checkers:
    print("spell: neither hunspell nor aspell installed, skipped")
    sys.exit(0)
cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
vault = os.path.join(tmp, "vault")
os.makedirs(vault)
conf = os.path.join(tmp, "conf")
open(conf, "w").write("vault = %s\nspell_lang = en_US\n" % vault)
env = dict(os.environ, CNOTES_CONFIG=conf, HOME=tmp, LANG="C.UTF-8", LC_ALL="C.UTF-8",
           XDG_STATE_HOME=os.path.join(tmp, "state"), ASAN_OPTIONS="log_path=%s/asan" % tmp,
           UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
env.pop("CNOTES_VAULT", None)
fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[-700:]))
    fails += 0 if cond else 1
def run(*args, e=None):
    p = subprocess.run([cnotes] + list(args), env=e or env, capture_output=True, text=True,
                       stdin=subprocess.DEVNULL)
    return p.returncode, p.stdout, p.stderr

open(os.path.join(vault, "Note.md"), "w").write(
    "---\nowner: Rickk\n---\n# Teh plan\n\n"
    "Ask Zorbetta to chekc the [[Other|kitchn]] tiles at 10.0.0.5 and\n"
    "https://exmaple.com/pth, `sudo systmctl restart` and #taggg. It doesn't matter.\n\n"
    "```sh\nmispeled command\n```\n")
open(os.path.join(vault, "Other.md"), "w").write("All words here are fine.\n")

rc, out, err = run("spell", "Note")
check("the words it does not know, by line and column",
      rc == 0 and "   4:3   Teh" in out and ":14  chekc" not in out and "chekc" in out and
      "kitchn" in out and "Zorbetta" in out, (out, err))
check("  with suggestions", "check" in out.split("chekc")[1].split("\n")[0], out)
for w in ("Rickk", "exmaple", "systmctl", "taggg", "mispeled", "doesn"):
    check("  not checked: " + w, w not in out, out)
rc, out, err = run("spell", "Other")
check("a note with none: says so", rc == 0 and "no words" in out, out)
rc, out, err = run("spell", "--add", "Zorbetta")
check("--add: into .spelling", rc == 0 and "1 word added" in out and
      open(os.path.join(vault, ".spelling")).read() == "Zorbetta\n", (out, err))
rc, out, err = run("spell", "--add", "zorbetta")
check("  the same word again: not twice", "0 words added" in out and
      open(os.path.join(vault, ".spelling")).read() == "Zorbetta\n", out)
rc, out, err = run("spell", "Note")
check("  and left alone after", "Zorbetta" not in out, out)
rc, out, err = run("spell", "Note", "--json")
d = json.loads(out) if rc == 0 else []
check("--json", d and d[0]["word"] == "Teh" and d[0]["line"] == 4 and d[0]["col"] == 3, out)
rc, out, err = run("spell", "Nope")
check("no such note", rc == 2 and "no note" in err, err)
rc, out, err = run("spell")
check("no note named: the usage", rc == 2 and "usage" in err, err)
open(conf, "a").write("spell_lang = en;rm\n")
rc, out, err = run("spell", "Note")
check("a language that is not a name: refused", rc == 2 and "not a language" in err, err)
open(conf, "w").write("vault = %s\nspell_lang = xx_XX\n" % vault)
rc, out, err = run("spell", "Note")
check("a language with no dictionary: said", rc == 1 and "no xx_XX dictionary" in err, err)
open(conf, "w").write("vault = %s\nspell_lang = en_US\n" % vault)
if True:
    bindir = os.path.join(tmp, "bin")
    os.makedirs(bindir)
    for need in ("sh",):
        os.symlink(shutil.which(need), os.path.join(bindir, need))
    rc, out, err = run("spell", "Note", e=dict(env, PATH=bindir))
    check("neither installed: what to install", rc == 1 and "needs hunspell or aspell" in err,
          err)
if "aspell" in checkers and "hunspell" in checkers:
    adir = os.path.join(tmp, "abin")
    os.makedirs(adir)
    os.symlink(shutil.which("aspell"), os.path.join(adir, "aspell"))
    rc, out, err = run("spell", "Note", e=dict(env, PATH=adir))
    check("with aspell alone", rc == 0 and "aspell does not know" in out and "chekc" in out,
          (out, err))

san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, [open(os.path.join(tmp, f)).read()[:2000] for f in san])
shutil.rmtree(tmp, ignore_errors=True)
print("spell: %s" % ("all passed" if not fails else "%d FAILED" % fails))
sys.exit(1 if fails else 0)
