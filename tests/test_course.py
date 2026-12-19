#!/usr/bin/env python3
"""cnotes course: a pack whose lab is a private sshd on this computer. Asking
before it runs anything (and again when what it runs changes); the lab's
reset before a lesson; steps going on by themselves when their check passes
on the lab (and saying "not yet", or that the host does not answer, until
then); a local check; records of what each check saw; `$` opening ssh to
the lesson's host beside the notes; the lesson menu; leaving and coming
back; --lesson, --restart; --verify, and what it says about a weak check
or a wrong solution. A private tmux, home and sshd.
From the project root, after `make` or `make debug`: python3 tests/test_course.py
(needs tmux, ssh and sshd)"""
import os, shutil, socket, subprocess, sys, tempfile, time

for prog in ("tmux", "ssh", "ssh-keygen"):
    if not shutil.which(prog):
        print("course: %s not installed, skipped" % prog)
        sys.exit(0)
sshd = shutil.which("sshd") or "/usr/sbin/sshd"
if not os.path.exists(sshd):
    print("course: sshd not installed, skipped")
    sys.exit(0)

cnotes = os.path.abspath("cnotes")
tmp = tempfile.mkdtemp()
home = os.path.join(tmp, "home")
os.makedirs(home)
state = os.path.join(tmp, "state")
labstate = os.path.join(tmp, "labstate")   # what the lab's "server" changes
env = dict(os.environ, TMUX_TMPDIR=os.path.join(tmp, "tmux"), HOME=home, LANG="C.UTF-8",
           LC_ALL="C.UTF-8", TERM="xterm-256color", EDITOR="true", XDG_STATE_HOME=state,
           CNOTES_SYSCONFDIR=os.path.join(tmp, "etc"),
           ASAN_OPTIONS="log_path=%s/asan" % tmp, UBSAN_OPTIONS="log_path=%s/ubsan" % tmp)
for k in ("CNOTES_CONFIG", "CNOTES_VAULT", "XDG_CONFIG_HOME", "TMUX", "TMUX_PANE", "VISUAL",
          "WAYLAND_DISPLAY", "DISPLAY", "CNOTES_TUTORIAL", "XDG_RUNTIME_DIR"):
    env.pop(k, None)
os.makedirs(env["TMUX_TMPDIR"])

fails = 0
def check(name, cond, detail=""):
    global fails
    print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  " + repr(detail)[-900:]))
    fails += 0 if cond else 1

# --- the lab: an sshd of our own, as the user running this -----------------
def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p

port = free_port()
lab = os.path.join(tmp, "lab")
os.makedirs(lab)
subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", lab + "/hostkey"], check=True)
subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", lab + "/userkey"], check=True)
shutil.copy(lab + "/userkey.pub", lab + "/authorized_keys")
os.chmod(lab + "/authorized_keys", 0o600)
user = os.environ.get("USER") or subprocess.run(["id", "-un"], capture_output=True,
                                                   text=True).stdout.strip()
open(lab + "/sshd_config", "w").write(
    "Port %d\nListenAddress 127.0.0.1\nHostKey %s/hostkey\nAuthorizedKeysFile %s/authorized_keys\n"
    "PasswordAuthentication no\nKbdInteractiveAuthentication no\nPidFile %s/sshd.pid\n"
    "StrictModes no\nUsePAM no\nPermitRootLogin prohibit-password\n" % (port, lab, lab, lab))
os.makedirs("/run/sshd", exist_ok=True) if os.geteuid() == 0 else None

def start_sshd():
    r = subprocess.run([sshd, "-f", lab + "/sshd_config", "-E", lab + "/sshd.log"])
    for _ in range(50):
        try:
            socket.create_connection(("127.0.0.1", port), 0.2).close()
            return r.returncode == 0
        except OSError:
            time.sleep(0.1)
    return False

def stop_sshd():
    try:
        pid = int(open(lab + "/sshd.pid").read())
        os.kill(pid, 15)
        time.sleep(0.3)
    except (OSError, ValueError):
        pass

if not start_sshd():
    print("course: could not start sshd, skipped")
    sys.exit(0)

# --- the pack -----------------------------------------------------------------
pack = os.path.join(tmp, "pack")
os.makedirs(pack + "/lab")
os.makedirs(pack + "/lessons")
def put(rel, text):
    open(os.path.join(pack, rel), "w").write(text)

ssh_config = ("Host server infra\n  HostName 127.0.0.1\n  Port %d\n  User %s\n  IdentityFile %s/userkey\n"
              "  IdentitiesOnly yes\n  StrictHostKeyChecking no\n  UserKnownHostsFile /dev/null\n"
              "  LogLevel ERROR\n" % (port, user, lab))
put("lab/ssh_config", ssh_config)
put("lab/reset", 'rm -rf "%s" && mkdir -p "%s" && echo "reset to $1" >> "%s/resets"\n'
    % (labstate, labstate, tmp))
put("course.md", "---\ncourse: demo\ntitle: Demo course\nhosts: [server, infra]\n"
    "ssh_config: lab/ssh_config\nreset: sh lab/reset\n---\n# Demo course\n\nFor the tests.\n")
put("lessons/01-files.md", """---
title: Files and folders
section: Essentials
learn: mkdir, a file with words in it
lab: clean
---
# Files and folders

Files on server, checked by cnotes.

```setup
echo made-by-setup > %(s)s/from-setup
```

## Read first
The lesson's note has more. `Enter` goes on.

## A folder
On server, make the folder `%(s)s/web`.

```check
test -d %(s)s/web
```

```solution
mkdir -p %(s)s/web
```

## A file in it
Put the word `hello` in `%(s)s/web/index.html`.
> echo writes a line.

```check
# why: index.html does not say hello
grep -x hello %(s)s/web/index.html
```

```solution
echo hello > %(s)s/web/index.html
```
""" % {"s": labstate})
put("lessons/02-elsewhere.md", """---
title: Elsewhere
section: More
---
A check here, and one on infra.

## Here
Make `%(t)s/mark` on this computer.

```check local
test -e %(t)s/mark
```

```solution local
touch %(t)s/mark
```

## On infra
Make `%(s)s/infra` on infra.

```check host=infra
test -d %(s)s/infra
```

```solution host=infra
mkdir -p %(s)s/infra
```
""" % {"s": labstate, "t": tmp})

vault = os.path.join(state, "cnotes", "courses", "demo", "vault")
progress = os.path.join(state, "cnotes", "courses", "demo", "progress")

# --- tmux ---------------------------------------------------------------------
def tm(*a):
    return subprocess.run(["tmux"] + list(a), env=env, capture_output=True, text=True).stdout

def screen(target="s:0.0"):
    return tm("capture-pane", "-p", "-J", "-t", target)

def flat(target="s:0.0"):
    return " ".join(screen(target).split())

def wait_for(cond, secs=8):
    end = time.time() + secs
    while time.time() < end:
        if cond():
            return True
        time.sleep(0.2)
    return cond()

def keys(*k, target="s:0.0"):
    for x in k:
        tm("send-keys", "-t", target, "--", x)
        time.sleep(0.4)

def lab_run(cmd):
    subprocess.run(["ssh", "-F", pack + "/lab/ssh_config", "-o", "BatchMode=yes", "server", cmd],
                   env=env, capture_output=True)

def start(*args):
    tm("kill-server")
    time.sleep(0.2)
    tm("new-session", "-d", "-s", "s", "-x", "110", "-y", "34", cnotes, "course", pack, *args)
    tm("set-option", "-t", "s", "remain-on-exit", "on")
    time.sleep(0.6)

def boxed(target="s:0.0"):
    """The screen as one line, box edges gone (so wrapped text reads on)."""
    return " ".join(screen(target).replace("\u2502", " ").split())

def has(text, secs=8):
    return wait_for(lambda: text in boxed(), secs)

# --- not agreed to: nothing runs ----------------------------------------------
r = subprocess.run([cnotes, "course", pack, "--verify"], env=env, capture_output=True, text=True)
check("--verify off a terminal, not agreed to: refused", r.returncode == 1 and
      "has not been agreed to" in r.stderr, r.stderr)
check("nothing ran", not os.path.exists(tmp + "/resets"))

start()
check("it asks first, showing the ssh_config and the reset",
      has("Run this course? [y/N]") and "127.0.0.1" in flat() and "lab/reset" in flat(),
      flat())
keys("n", "Enter")
check("n: nothing runs", wait_for(lambda: "Nothing was run" in flat()) and
      not os.path.exists(tmp + "/resets"), flat())

start()
has("Run this course?")
keys("y", "Enter")
check("y: the lesson's reset runs first, with the lab's name",
      has("Press Enter to go back to the lesson") and
      wait_for(lambda: os.path.exists(tmp + "/resets")) and
      "reset to clean" in open(tmp + "/resets").read(), flat())
check("then its setup, on server", "Setting server up" in boxed() and
      os.path.exists(labstate + "/from-setup"), boxed())
keys("Enter")
check("the first lesson's card", has("Files and folders") and "Lesson 1 of 2" in flat() and
      "Essentials" in flat(), flat())
check("its note is the one shown", "Files on server, checked by cnotes" in flat(), flat())
for rel in ("Start here.md", "Lessons/01 Files and folders.md", "hosts/server.md", "hosts/infra.md"):
    check("the vault has " + rel, os.path.exists(os.path.join(vault, rel)))
sols = os.path.join(vault, "Solutions/01 Files and folders.md")
check("no solutions in the list before they are asked for", not os.path.exists(sols))
note = open(os.path.join(vault, "Lessons/01 Files and folders.md")).read()
check("the lesson's note has no checks, solutions or setup", "test -d" not in note and
      "mkdir -p" not in note and "made-by-setup" not in note, note)
keys("Enter")
check("a step with no check waits for Enter", has("The lesson's note has more"), flat())
keys("Enter")
check("the box says how to get a shell there", has("opens a shell on server"), flat())
check("a checked step says where it is checked", has("Checked on server every few seconds"),
      flat())
check("and, before it is done, not yet", has("not yet", 10), flat())
check("with why: the command that did not pass", has("did not pass", 10) and
      "test -d" in boxed(), boxed())
check("the box's foot: h hint, and the host answering", has("h hint") and has("server up"),
      boxed())
tm("send-keys", "-t", "s:0.0", "-l", "--", "\x1b[200~curl http://lb/ should get the page\x1b[201~")
check("a paste in the list is not keys: nothing runs, and it says so",
      has("a paste is not keys here") and not os.path.exists(sols), boxed())
keys(":")
tm("send-keys", "-t", "s:0.0", "-l", "--", "\x1b[200~pasted words\x1b[201~")
check("a paste in a prompt is text", has(":pasted words"), boxed())
keys("Escape")
keys("h")
check("h, with no hint to give: the solution, in its note, opened",
      has("Its solution is in the Solutions note") and os.path.exists(sols) and
      "mkdir -p" in open(sols).read() and "Solutions: Files and folders" in flat(), boxed())
lab_run("mkdir -p %s/web" % labstate)
check("done on the lab: the step goes on by itself", has("Put the word hello", 10), flat())
check("a check's why, with the command that failed",
      has("index.html does not say hello (", 10) and "did not pass)" in boxed(), boxed())
keys("h")
check("h: its hint (its reading), the solution not yet",
      has("Hint: echo writes a line.") and has("`h` again: the solution") or
      has("h again: the solution"), boxed())
check("the hint is in the Solutions note too, the solution not",
      "Hint: echo writes a line." in open(sols).read() and
      "echo hello" not in open(sols).read(), open(sols).read())
lab_run("echo hello > %s/web/index.html" % labstate)
check("the last step done: the lesson's end card", has("Lesson done", 10), flat())
rec = os.path.join(vault, "records/01 Files and folders.md")
text = open(rec).read() if os.path.exists(rec) else ""
check("records: each step, when, and what its check printed",
      "## " in text and "A folder" in text and "A file in it" in text and "hello" in text, text)
check("records say what help was taken", "A folder (from the solution)" in text and
      "A file in it (with a hint)" in text and "+ " not in text, text)
hist = os.path.join(state, "cnotes", "courses", "demo", "history")
h = open(hist).read() if os.path.exists(hist) else ""
check("the history: help shown, steps passed and how",
      "\thelp\tfiles.md\tA folder\tsolution" in h and
      "\tstep\tfiles.md\tA folder\tsolution" in h and
      "\tstep\tfiles.md\tA file in it\thint" in h, h)
check("the lesson done: all its solutions in the note",
      wait_for(lambda: "echo hello" in open(sols).read()) and "Try it first" in open(sols).read(),
      open(sols).read())
r = subprocess.run([cnotes, "course", pack, "--progress"], env=env, capture_output=True, text=True)
check("--progress: by section, help counted", r.returncode == 0 and
      "Essentials" in r.stdout and "lessons 1 of 1 done" in r.stdout and
      "0 on your own, 1 with a hint, 1 from the solution" in r.stdout, r.stdout + r.stderr)
p = open(progress).read() if os.path.exists(progress) else ""
check("progress kept", p.startswith("lesson 0 step 4 done 1"), p)

keys("Enter")
check("the next lesson: a new section, no reset (it has no lab:)",
      has("Elsewhere") and open(tmp + "/resets").read().count("reset") == 1, flat())
keys("Enter")
check("a local check", has("Checked on this computer"), flat())
open(tmp + "/mark", "w").close()
check("passes when the file is there", has("Checked on infra", 10), flat())

# the host goes away: the box says so
stop_sshd()
check("a host that does not answer is said to", has("infra does not answer: ssh", 15), boxed())
start_sshd()
lab_run("mkdir -p %s/infra" % labstate)
check("back, and done: the end of the course",
      has("All 2 lessons done", 20) or has("That is the course", 2), flat())
keys("Enter")
time.sleep(0.5)

# Ctrl-T, $, leaving and coming back
start("--lesson", "1")
keys("Enter")                              # (the reset's screen)
check("--lesson 1: the first lesson again", has("Files and folders"), flat())
keys("C-t")
check("the menu: Lessons, the sections, no playground",
      has("Lessons: Ctrl-T") and "Essentials" in flat() and "More" in flat() and
      "playground" not in flat(), flat())
keys("Escape")
keys("Enter", "Enter", "Enter")
keys("$")
check("$ in a course: ssh to the lesson's host, beside the notes",
      wait_for(lambda: len(tm("list-panes", "-t", "s:0").split("\n")) >= 3) and
      wait_for(lambda: "server, beside the lesson" in flat("s:0.0")), tm("list-panes", "-t", "s:0"))
tm("send-keys", "-t", "s:0.1", "-l", "--", "echo remote-$((6*7))")
tm("send-keys", "-t", "s:0.1", "Enter")
check("that pane is a shell on server", wait_for(lambda: "remote-42" in flat("s:0.1")),
      flat("s:0.1"))
tm("send-keys", "-t", "s:0.1", "-l", "--", "exit")
tm("send-keys", "-t", "s:0.1", "Enter")
time.sleep(0.5)
tm("send-keys", "-t", "s:0.1", "Enter")
time.sleep(0.5)
keys("q")
check("q asks before leaving", has("Leave the course?"), flat())
keys("y")
time.sleep(0.8)
check("and says where it stopped", "stopped at lesson 1 of 2" in flat() and
      "cnotes course" in flat(), flat())

start()
check("coming back: where it was (mid-lesson: no reset)",
      (has("Checked on server") or has("(On server")) and
      open(tmp + "/resets").read().count("reset") == 2, flat())
keys("q", "y")

# --restart: progress forgotten, notes written again, records kept
start("--restart")
keys("Enter")
check("--restart: lesson 1 from the top", has("Files and folders") and
      os.path.exists(rec), flat())
keys("q", "y")

# a changed ssh_config: asked again
put("lab/ssh_config", ssh_config + "# changed\n")
start()
check("what it runs changed: asked again", has("Run this course? [y/N]"), flat())
keys("y", "Enter")
time.sleep(0.5)
keys("Enter", "q", "y")
tm("kill-server")

# --- the quiz: questions, and tasks checked on the lab -------------------------
os.makedirs(pack + "/questions", exist_ok=True)
put("questions/01-questions.md", """---
exam: Questions
---
## Which port does HTTPS use by default?
- [ ] 80
- [x] 443
- [ ] 8443

> 443; 80 is plain HTTP.
""")
put("questions/02-tasks.md", """---
exam: Tasks
minutes: 30
pass: 100
lab: clean
---
Two tasks on server.

```setup
mkdir -p %(s)s
```

## Make the folder `%(s)s/q1` on server.

```check
# why: there is no folder q1
test -d %(s)s/q1
```

```solution
mkdir -p %(s)s/q1
```

## Make the folder `%(s)s/q2` on server.

```check
test -d %(s)s/q2
```

```solution
mkdir -p %(s)s/q2
```
""" % {"s": labstate})
# (the pack changed: agree again)
start()
has("Run this course?")
keys("y", "Enter")
time.sleep(1)
tm("kill-server")

def quiz(args, answers):
    return subprocess.run([cnotes, "course", pack, "--quiz"] + args, env=env, input=answers,
                          capture_output=True, text=True, timeout=120)

r = quiz([], "")
check("--quiz with two exams, no terminal: asks for --exam", r.returncode == 2 and
      "--exam NAME" in r.stderr and "Questions" in r.stderr and "Tasks" in r.stderr, r.stderr)
r = quiz(["--exam", "nothing"], "")
check("--exam that matches nothing", r.returncode == 2 and "no single exam" in r.stderr, r.stderr)
r = quiz(["--exam", "questions"], "\nb\n")
check("a question, answered right", r.returncode == 0 and "1 of 1 right (100%)" in r.stdout,
      r.stdout + r.stderr)
r = quiz(["--exam", "questions"], "\na\n")
check("answered wrong: the review says why", "0 of 1 right" in r.stdout and
      "443; 80 is plain HTTP." in r.stdout and "right: b" in r.stdout, r.stdout)
recs = os.path.join(vault, "records")
check("each quiz is kept in the course's notes",
      len([f for f in os.listdir(recs) if f.startswith("Quiz Questions ")]) >= 1, os.listdir(recs))

lab_run("rm -rf %s/q1 %s/q2" % (labstate, labstate))
before = open(tmp + "/resets").read().count("reset")
r = quiz(["--exam", "tasks"], "\n\n\n")
check("tasks: the lab reset first (lab: clean), then its setup",
      "Getting the lab ready" in r.stdout and
      open(tmp + "/resets").read().count("reset") == before + 1, r.stdout)
check("tasks not done: 0%, said so", "0 of 2 right (0%)" in r.stdout and "not yet" in r.stdout and
      "not done" in r.stdout, r.stdout)
check("  a task's check says why, in its own words", "not done: there is no folder q1" in r.stdout,
      r.stdout)
lab_run("mkdir -p %s/q1" % labstate)
# (the quiz resets the lab first: do q1 between Enter and the grading, as a learner would)
r = subprocess.Popen([cnotes, "course", pack, "--quiz", "--exam", "tasks"], env=env,
                     stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
r.stdin.write("\n")
r.stdin.flush()
time.sleep(3)
lab_run("mkdir -p %s/q1" % labstate)
out, err = r.communicate("\n\n", timeout=120)
check("one of two done on the lab: 50%, below the pass mark", "1 of 2 right (50%)" in out and
      "Pass mark 100%: not yet" in out, out + err)

# practice, in a real terminal: s opens a shell on server, Enter checks
start("--practice", "--exam", "tasks")
check("practice: the box-free quiz starts", has("Press Enter to start", 30), boxed())
keys("Enter")
check("a task: where, and what the keys do", has("On server. s: a shell there", 10), boxed())
keys("Enter")
check("Enter checks it: not yet", has("Not yet", 15), boxed())
keys("s", "Enter")
check("s: a shell on server", has("a shell on server", 10), boxed())
time.sleep(2)
tm("send-keys", "-t", "s:0.0", "-l", "--", "mkdir -p %s/q1 %s/q2; exit" % (labstate, labstate))
tm("send-keys", "-t", "s:0.0", "Enter")
check("exit: back in the quiz", has("back in the quiz", 15), boxed())
keys("Enter")
check("checked again: done", has("Done.", 15), boxed())
keys("Enter")
check("the second, already done there: done too", wait_for(lambda: boxed().count("Done.") >= 2, 15),
      boxed())
check("practice score", has("2 of 2 right (100%)", 30), boxed())
tm("kill-server")

r = subprocess.run([cnotes, "course", pack, "--verify", "--exam", "tasks"], env=env,
                   capture_output=True, text=True, timeout=300)
check("--verify --exam: each task's solution makes its check pass", r.returncode == 0 and
      r.stdout.count("ok   questions/02-tasks.md") == 2, r.stdout + r.stderr)
r = subprocess.run([cnotes, "list", "--quiz"], env=env, capture_output=True, text=True)
check("--quiz is the course's", r.returncode == 2 and "for cnotes course" in r.stderr, r.stderr)

# --verify
r = subprocess.run([cnotes, "course", pack, "--verify"], env=env, capture_output=True, text=True)
check("--verify: every check passes after its solution", r.returncode == 0 and
      "6 checks, 0 failed" in r.stdout, r.stdout + r.stderr)
check("and warns of a check that passed before its solution (the mark is still there)",
      "warn Here" in r.stdout, r.stdout)
put("lessons/03-broken.md", "## Wrong\nA solution that does not do it.\n\n```check\n"
    "test -e %s/never\n```\n\n```solution\ntrue\n```\n\n## Bare\nNo solution.\n\n```check\n"
    "true\n```\n" % labstate)
r = subprocess.run([cnotes, "course", pack, "--verify", "--lesson", "3"], env=env,
                   capture_output=True, text=True)
check("--verify --lesson: a solution that does not pass its check fails",
      r.returncode == 1 and "FAIL Wrong: its check exited 1" in r.stdout and
      "FAIL Bare: a check with no solution" in r.stdout and "Files and folders" not in r.stdout,
      r.stdout + r.stderr)
r = subprocess.run([cnotes, "course", pack, "--lesson", "9"], env=env, capture_output=True,
                   text=True)
check("--lesson past the course's end", r.returncode == 2 and "1 to 3" in r.stderr, r.stderr)
r = subprocess.run([cnotes, "course", pack, "--lesson", "99"], env=env, capture_output=True,
                   text=True)
check("--lesson past 64: the course's count, not the tutorial's", r.returncode == 2 and
      "1 to 3" in r.stderr and "39" not in r.stderr, r.stderr)
r = subprocess.run([cnotes, "course", pack, "--lesson", "x"], env=env, capture_output=True,
                   text=True)
check("--lesson x", r.returncode == 2 and "1 to 3" in r.stderr, r.stderr)
put("lessons/04-bad.md", "## A\n```check host=nowhere\ntrue\n```\n")
r = subprocess.run([cnotes, "course", pack, "--verify"], env=env, capture_output=True, text=True)
check("a pack with a mistake says where", r.returncode == 2 and
      "lessons/04-bad.md:2" in r.stderr, r.stderr)
r = subprocess.run([cnotes, "tutorial", "--verify"], env=env, capture_output=True, text=True)
check("--verify is the course's", r.returncode == 2 and "for cnotes course" in r.stderr, r.stderr)

# --- a course of devices (device:): its script, not ssh ---------------------------
dev = os.path.join(tmp, "devpack")
devstate = os.path.join(tmp, "devstate")
os.makedirs(dev + "/lab")
os.makedirs(dev + "/lessons")
os.makedirs(devstate)
def dput(rel, text):
    open(os.path.join(dev, rel), "w").write(text)
dput("lab/device", """#!/bin/sh
# a device that keeps what it is told in a file
echo "$1 $2" >> "%(s)s/calls"
case "$1" in
console) echo "console of $2, pretended"; sleep 30 ;;
check) { echo 'ios() { cat "%(s)s/$CNOTES_HOST" 2>/dev/null; }'; echo "CNOTES_HOST=$2"; cat; } | sh -s ;;
run) cat >> "%(s)s/$2" ;;
esac
""" % {"s": devstate})
os.chmod(dev + "/lab/device", 0o755)
dput("lab/diagram", """#!/bin/sh
# the lab's drawing: one link up (green), one down (red), and a counter
n=$(cat "%(s)s/drawn" 2>/dev/null || echo 0); n=$((n + 1)); echo $n > "%(s)s/drawn"
printf 'R1 \\033[32m----\\033[39m SW1   drawn %%s\\n' "$n"
printf 'R1 \\033[31m----\\033[39m SW2\\n'
""" % {"s": devstate})
os.chmod(dev + "/lab/diagram", 0o755)
dput("course.md", "---\ncourse: devdemo\ntitle: Devices\nhosts: [R1, SW1]\ndevice: lab/device\n"
     "diagram: lab/diagram\n---\n# Devices\n\nFor the tests.\n")
dput("lessons/01-names.md", """---
title: Names
host: R1
---
Name things.

## R1's name
Name it R1.

```check
# why: R1 has no name
ios | grep -qx 'hostname R1'
```

```solution
hostname R1
```

## SW1's name
Name SW1.

```check host=SW1
ios | grep -qx 'hostname SW1'
```

```solution host=SW1
hostname SW1
```
""")
r = subprocess.run([cnotes, "course", dev, "--verify"], env=env, capture_output=True, text=True)
check("a course of devices: not agreed to, refused", r.returncode == 1 and
      "has not been agreed to" in r.stderr, r.stderr)
tm("kill-server")
time.sleep(0.2)
tm("new-session", "-d", "-s", "s", "-x", "110", "-y", "34", cnotes, "course", dev)
tm("set-option", "-t", "s", "remain-on-exit", "on")
time.sleep(0.6)
check("it shows the drawing's script too", "the lab's drawing (M)" in flat() and
      "lab/diagram" in flat(), flat())
check("it shows the device script, and no remote shell", has("Run this course? [y/N]") and
      "reached through" in flat() and "lab/device console|check|run DEVICE" in flat() and
      "checks there run" not in flat(), flat())
keys("y", "Enter")
keys("Enter")
check("the box: the console, not a shell", has("opens the console of R1") and
      "Checked on R1" in boxed(), boxed())
check("a check runs through the script's check", wait_for(
      lambda: "check R1" in open(devstate + "/calls").read() if os.path.exists(devstate + "/calls") else False),
      "")
check("and says why", has("R1 has no name", 10), boxed())
check("the box's foot offers the lab's drawing", "M the lab" in flat(), flat())
keys("M")
check("M: the lab's drawing over the screen", has("The lab, now", 5) and
      has("R1 ---- SW1", 5) and "R1 ---- SW2" in flat(), flat())
check("  its colours: the down link in red, the up one in green",
      "31m" in tm("capture-pane", "-p", "-e", "-t", "s") and
      "32m" in tm("capture-pane", "-p", "-e", "-t", "s"), tm("capture-pane", "-p", "-e", "-t", "s"))
first = open(devstate + "/drawn").read().strip()
check("  drawn again while it is up", wait_for(
      lambda: open(devstate + "/drawn").read().strip() != first, 8), first)
keys("q")
check("  q closes it, and the lesson is back", wait_for(lambda: "The lab, now" not in flat(), 3)
      and "R1 has no name" in boxed(), flat())
n = open(devstate + "/drawn").read()
time.sleep(3)
check("  and it is not drawn any more", open(devstate + "/drawn").read() == n, n)
devvault = os.path.join(state, "cnotes", "courses", "devdemo", "vault")
note = open(os.path.join(devvault, "Lessons/01 Names.md")).read()
check("the note: its console, not ssh", "`lab/device console R1` in the course's folder" in note and
      "ssh" not in note, note)
start_note = open(os.path.join(devvault, "Start here.md")).read()
check("Start here: the lab's devices", "## The lab's devices" in start_note and
      "`lab/device console SW1`" in start_note, start_note)
keys("$")
check("$: the device's console in a pane beside, through the script",
      wait_for(lambda: "console of R1, pretended" in screen("s:0.1")) and
      "the console of R1, beside the lesson" in flat("s:0.0"), screen("s:0.1") + flat())
tm("kill-server")
# outside tmux, $ moves cnotes into a tmux of its own: the pane beside is still the console
import pty
pid, fd = pty.fork()
if pid == 0:
    os.environ.clear()
    os.environ.update({k: v for k, v in env.items() if k not in ("TMUX", "TMUX_PANE")})
    os.execv(cnotes, [cnotes, "course", dev])
def pty_keys(s, wait=1.5):
    os.write(fd, s.encode())
    end = time.time() + wait
    while time.time() < end:
        try:
            import select
            if select.select([fd], [], [], 0.2)[0]:
                os.read(fd, 65536)
        except OSError:
            break
pty_keys("", 2)
pty_keys("\r", 1.5)
pty_keys("\r", 1.5)
pty_keys("$", 3)
check("$ outside tmux: cnotes moves into tmux, the pane beside is the device's console",
      wait_for(lambda: "console of R1, pretended" in screen("cnotes:notes.1")),
      tm("list-panes", "-a", "-F", "#{pane_id} #{pane_current_command}") + screen("cnotes:notes.1"))
tm("kill-server")
try:
    os.waitpid(pid, 0)
except ChildProcessError:
    pass
r = subprocess.run([cnotes, "course", dev, "--verify"], env=env, capture_output=True, text=True)
check("--verify: solutions go in through the script's run", r.returncode == 0 and
      "2 checks, 0 failed" in r.stdout and "run R1" in open(devstate + "/calls").read() and
      "run SW1" in open(devstate + "/calls").read(), r.stdout + r.stderr)
dput("course.md", "---\ncourse: devdemo\ntitle: Devices\nhosts: [R1]\ndevice: lab/device\n"
     "ssh_config: lab/ssh_config\n---\n# Devices\n")
r = subprocess.run([cnotes, "course", dev, "--verify"], env=env, capture_output=True, text=True)
check("device: and ssh_config: together are refused", r.returncode == 2 and
      "device: or ssh_config:, not both" in r.stderr, r.stderr)

stop_sshd()
san = [f for f in os.listdir(tmp) if f.startswith(("asan", "ubsan"))]
check("no sanitizer reports", not san, san)
shutil.rmtree(tmp, ignore_errors=True)
print("\ncourse: %s" % ("all tests passed" if not fails else "%d FAILED" % fails))
sys.exit(1 if fails else 0)
