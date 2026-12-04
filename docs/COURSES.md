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
- `solution` is how the step is done. It is not shown in the lesson; it is
  kept in the vault's `Solutions/` folder, and `--verify` runs it.
- Quoted lines (`> ...`) and other code blocks stay in the lesson's note,
  for reading, and are not said in the box: the background, the man pages
  to look at, what the exam expects.

## What it makes

The course's vault is `$XDG_STATE_HOME/cnotes/courses/NAME/vault`:

- `Start here.md`: course.md's text.
- `Lessons/NN Title.md`: each lesson, without its check and solution blocks.
- `Solutions/NN Title.md`: each step's solution, for when you are stuck.
- `hosts/NAME.md`: a session note per host, so `S` and `C` connect to it.
- `records/NN Title.md`: written as you go: each step done, when, and what
  its check printed. Your own notes of the course.

Your own notes in it are kept; `--restart` writes the course's notes again
and forgets the progress (records are kept).

## Trust

A pack runs commands: `reset` and `check local` here, and checks on its
hosts, which its `ssh_config` names. The first time, and whenever any of
those change, cnotes shows them and asks before running anything. What was
agreed to is kept in the course's state folder. Settings still apply:
`local_run = off` stops the commands here, and ssh turned off in
`protocols` stops the checks there.

## --verify

For each lesson (or the one named): its `reset` and its `setup`, then for each step with a
check: the check (which should fail: the lab is not done yet), the step's
solution, the check again (which must pass). A `check rebooted` step's
solution reboots; cnotes waits up to 5 minutes for the host to come back.
Exit 0 when every check passed after its solution. A check that passed
before its solution is a warning: it may not be checking anything.
