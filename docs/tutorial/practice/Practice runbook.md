# Practice runbook

A runbook is a note with the commands for a job, one code block per step.
These are safe to run: they only print.

```sh
echo "Step one: check who and where"
whoami
pwd
```

```sh
echo "Step two: a long wait (Ctrl-C stops it)"
sleep 30
echo "this line is not reached if you stop it"
```

```sh
echo "Step three: the date"
date
```
