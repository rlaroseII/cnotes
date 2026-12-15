# Courses: lessons that check a real computer

`cnotes course PATH` runs a course pack: lessons kept in a folder of
Markdown files, outside cnotes, in the same box the tutorial uses. A pack's
steps are checked on real computers, its lab, over ssh: the step goes on
when the lab is in the state it asks for. A course about LVM is checked by
`lvs`, not by which keys were pressed.

```
cnotes course ~/Git/ex200-practice              # start, or carry on
cnotes course ~/Git/ex200-practice --lesson 7
cnotes course ~/Git/ex200-practice --restart    # progress forgotten, notes as new
cnotes course ~/Git/ex200-practice --verify     # each step's solution makes its check pass
cnotes course ~/Git/ex200-practice --verify --lesson 7
```

## A pack

```
ex200-practice/
  course.md              the course: settings, and its first note
  lessons/
    01-files.md          one lesson each, in the order of their names
    02-users.md
  lab/                   whatever brings the lab up (a Vagrantfile, say)
```

### course.md

```markdown
---
course: ex200                    # its name: a-z, 0-9 and -; where its progress is kept
title: EX200 practice
hosts: [server, infra]           # the lab's computers, as ssh_config names them
ssh_config: lab/ssh_config       # ssh -F this (inside the pack)
check_shell: sudo -n bash -s     # how a check runs there; the check is its input
reset: lab/reset                 # run here, with the lesson's lab: value, before it starts
---
# EX200 practice

The course's first note: what it is, how to bring the lab up.
```

Only `course` and `title` are needed. `check_shell` is `sh -s` unless set.
Without `ssh_config`, ssh reads your own settings.

### A course of devices: device:

A lab that is not computers to ssh to (simulated routers and switches,
say) names one script in the pack instead of `ssh_config`:

```markdown
---
course: ccna-practice
title: CCNA practice
hosts: [R1, SW1, PC1]            # the devices
device: lab/device               # how they are reached, run here in the pack's folder
reset: lab/reset
---
```

cnotes runs it, here, three ways:

- `lab/device console R1`: the device's console, in a terminal. `$`
  opens it beside the notes, and `s` in a quiz.
- `lab/device check R1`: a check on R1, as the script's input. The
  script decides how (ccna-practice runs it here, with `ios 'show ...'`
  for R1's show commands).
- `lab/device run R1`: a solution or a setup on R1, as the script's input
  (ccna-practice types it into R1's CLI). Exit 0 when it went in.

A course has `device:` or `ssh_config:`, not both. Notes say
`lab/device console R1` where they would say `ssh R1`.

### The lab's drawing: diagram:

`diagram: lab/diagram` names a script in the pack that prints a drawing of
the lab as it is now. `M` shows it over the screen during a lesson, and
runs it again every two seconds while it is up, so a link going down
shows at once; `j` and `k` scroll it, `q` (or `M`, or `Esc`) closes it.
Its colours are kept: SGR 32 (green) for what is up, 31 (red) for what is
down, 33 (yellow) and bold; other escape sequences are dropped. Without
colours (`NO_COLOR`) red is drawn reversed. ccna-practice's runs `netsim
diagram --color`. Like `device:`, the script is shown when cnotes asks
whether to run the course, and a change to it asks again.

### A lesson

```markdown
---
title: Logical volumes
section: Local storage           # a section starts here (a heading in Ctrl-T's menu)
learn: pvcreate, vgcreate, lvcreate
host: server                     # where its checks run (else the first host)
lab: storage                     # `reset storage` runs before it starts
needs: virsh                     # a program it needs on this computer
---
What the lesson is about: its first card.

## Make the physical volume
Turn `/dev/vdb` into an LVM physical volume.

```check
pvs /dev/vdb
```

```solution
pvcreate /dev/vdb
```

## Reboot, and it is all still there
Reboot server: `systemctl reboot`.

```check rebooted
```
```

- Each `## ` heading is a step. Its prose is what the box says, joined into
  one paragraph (700 bytes at most); backticks mark what to type, as in the
  tutorial. A step with no `check` waits for `Enter`.
- `check` runs on the lesson's host: ssh, then `check_shell`, with the block
  as its input. Exit 0 and the step is done. cnotes asks again every few
  seconds while the step is up (one ssh connection is kept open for it).
  - `check host=infra`: on another of the lab's hosts.
  - `check local`: on this computer, by `sh -s`, in the pack's folder.
  - `check rebooted`: the host has started again since the step began
    (its boot id changed). The block may add a check for after it.
- `setup` (before the first step, at most one): run on the lesson's host
  (or `setup host=NAME`) after the reset, before the lesson starts. It
  puts the machine in the lesson's starting state: a volume to grow, a
  service broken on purpose. It is not shown in the lesson's note.
- `solution` is how the step is done. It is not shown in the lesson, and
  `--verify` runs it.
- `hint` (a block of plain text, no options): a nudge short of the answer.
  A step without one uses its `> ` lines as its hint.
- Quoted lines (`> ...`) and other code blocks stay in the lesson's note,
  for reading, and are not said in the box: the background, the man pages
  to look at, what the exam expects.

### Stuck: `h`, and why a check does not pass

While a step is checked, the box says why it is not done yet. A check
can say it in plain words, with a comment line anywhere in it:

```check
# why: nginx is not both running and enabled at boot
systemctl is-active -q nginx && systemctl is-enabled -q nginx
```

The box then shows "not yet: nginx is not both running and enabled at boot
(`systemctl is-enabled -q nginx` did not pass)": the words, and the
command in it that failed (cnotes runs checks with `set -x` to see which).
Without a `# why:` line it shows the last line the check printed, if it
printed one, else the command alone. Quiz tasks take a `# why:` line too.

`h` shows the step's hint, and `h` again its solution, in the lesson's
`Solutions/` note, which opens beside. Both are kept in the course's
history, the step's record says "(with a hint)" or "(from the solution)",
and `--progress` counts them. A lesson's whole `Solutions/` note appears
once the lesson is done.

The box's foot says `h hint` while a step is checked, and whether the
lesson's host answered the last check. `Ctrl-T`, then `r`, resets the lab
and starts the lesson again.

## Progress and review

`cnotes course PATH --progress` reads the course's history: by section
(the lessons' `section:`), the weakest first, how many lessons are done
and how their steps were done (on your own, with a hint, from the
solution, skipped), and the timed scores of the exam named like the
section, if there is one; then the other exams, and what to do next.

`cnotes course PATH --review [--exam NAME]` asks again the questions you
missed, as practice, until each has been right twice in a row. Missed
tasks are named, to practise with `--practice --exam`.

The history is `$XDG_STATE_HOME/cnotes/courses/NAME/history`, a line per
step passed, help shown, quiz and question. Lessons are kept by their file
name without its number, steps and questions by their heading: renumbering
a course keeps it; renaming a heading starts that step's history again.

## Quizzes: questions/

`cnotes course PATH --quiz` asks one of the course's exams on the terminal:
questions answered with letters, and tasks done on the lab and checked
there. `--practice` says right or wrong as you go and checks tasks when you
press Enter, with no clock.

```
cnotes course ~/Git/nginx-practice --quiz                        # pick an exam
cnotes course ~/Git/nginx-practice --quiz --exam management
cnotes course ~/Git/ex200-practice --quiz --exam "mock exam 1"
cnotes course ~/Git/nginx-practice --practice --exam troubleshooting --count 10
cnotes course ~/Git/ex200-practice --verify --exam "mock exam 1"  # its tasks' solutions
```

`--count N`, `--minutes N` (0: no clock) and `--seed N` (the same order
again) change the exam's own settings for one run.

Each file in `questions/` is an exam:

```markdown
---
exam: Configuration: Knowledge   # its name (--exam matches part of it)
count: 30                        # items per quiz, drawn at random (else all)
minutes: 30                      # the clock (else none)
pass: 70                         # percent shown as passed / not yet (else none)
lab: clean                       # reset before it (only with tasks)
host: lb                         # where tasks are checked unless they say
reboot: server                   # reboot this host before grading (EX200 style)
---
What it is about, shown first.

```setup
dnf -y install httpd             # the starting point for the tasks, as in a lesson
```

## Which method sends a client to the same server every time?
- [ ] least_conn
- [x] ip_hash
- [ ] random

> ip_hash uses the client's address (the first three octets for IPv4).

## Which two are true of `zone`? (Choose two.)
- [x] Workers share the upstream's state through it.
- [ ] It caches responses.
- [x] Its size is given in bytes (64k).

## Balance lb's traffic across app1 and app2, with app1 getting twice as much.

```check host=app
...
```

```solution
...
```
```

- Each `## ` heading is an item. An item with options (`- [ ]`, `- [x]`;
  two to eight, any number right) is a question; an item with a `check`
  block is a task. The heading and anything under it (code blocks too)
  is what the quiz shows.
- `> ` lines explain the answer: shown in the review, and at once in
  practice.
- A task's `check` and `solution` blocks are a lesson step's (local, or
  host=NAME; no `rebooted`). Tasks are graded at the end, on the state the
  machines are in then, after the exam's `reboot:` if it has one. Items
  are drawn at random, so tasks must not depend on each other.
- In a task `s` opens ssh to its host on this terminal; `exit` comes back.
- A timed exam shows the time left at every prompt, and says so when 30
  and 10 minutes are left.
- The score and what was missed (with the explanations and the tasks'
  solutions) go in the course's vault: `records/Quiz NAME DATE.md`.

## What it makes

The course's vault is `$XDG_STATE_HOME/cnotes/courses/NAME/vault`:

- `Start here.md`: course.md's text.
- `Lessons/NN Title.md`: each lesson, without its check and solution blocks.
- `Solutions/NN Title.md`: the hints and solutions you asked for (`h`),
  then all of the lesson's once it is done.
- `hosts/NAME.md`: a session note per host, so `S` and `C` connect to it.
- `records/NN Title.md`: written as you go: each step done, when, and what
  its check printed. Your own notes of the course.

Your own notes in it are kept. A note cnotes wrote follows the course when
it changes, unless you have edited it; `--restart` writes them all again
and forgets the progress (records and history are kept).

## Trust

A pack runs commands: `reset` and `check local` here, and checks on its
hosts, which its `ssh_config` names (or, for a course of devices, its
`device` script, here). The first time, and whenever any of
those change, cnotes shows them and asks before running anything. What was
agreed to is kept in the course's state folder. Settings still apply:
`local_run = off` stops the commands here, and ssh turned off in
`protocols` stops the checks there.

## --verify (and --verify --exam)

For each lesson (or the one named): its `reset` and its `setup`, then for each step with a
check: the check (which should fail: the lab is not done yet), the step's
solution, the check again (which must pass). A `check rebooted` step's
solution reboots; cnotes waits up to 5 minutes for the host to come back.
Exit 0 when every check passed after its solution. A check that passed
before its solution is a warning: it may not be checking anything. Without
`--lesson`, the exams' tasks are verified too (their reset and setup
first); `--exam NAME` verifies one exam's tasks only. An exam with
`reboot:` is verified the way it is graded: every task's check and
solution, then the reboot, then every check again.

## Installing the courses

`contrib/course-labs/install-labs.sh` (it also works on its own, outside
this repository) checks the computer, builds and installs cnotes, gets
ex200-practice, nginx-practice and ccna-practice, from GitHub or from
`*.bundle` files in ~/Downloads, and runs each course's `lab/up`. Run
again, it updates the courses and starts the machines. `--labs` picks
some (`ex200`, `nginx`, `ccna`, a comma list, or `all`); a computer that
cannot run virtual machines (no VT-x or AMD-V, or not x86_64) is offered
the CCNA alone, whose lab is netsim. `--help` lists its options.
