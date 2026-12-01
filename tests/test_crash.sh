#!/bin/sh
# Crash safety: a rename is stopped at every step (CNOTES_TEST_CRASH=N exits
# there, as a crash would), then the vault is opened again. Each time it
# must end up either untouched or fully renamed, never half way, with no
# journal or temp file left. From the project root: sh tests/test_crash.sh
set -u
cd "$(dirname "$0")/.." || exit 1
[ -n "${CNOTES_NO_BUILD:-}" ] || make debug >/dev/null 2>&1 || { echo "build failed"; exit 1; }
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
: > "$T/empty.conf"
export CNOTES_CONFIG="$T/empty.conf"
unset CNOTES_VAULT
fail=0
ok()  { echo "ok   $1"; }
bad() { echo "FAIL $1"; fail=$((fail + 1)); }

notes() { (cd "$1" && find . -name '*.md' -not -path './.trash/*' | sort | while read -r f; do
             printf '== %s\n' "$f"; cat "$f"; done); }

# crash_each WHAT ARGS...: run the change stopped at every step
crash_each() {
    what=$1; shift
    rm -rf "$T/orig" "$T/want"
    cp -r "$T/base" "$T/orig"
    cp -r "$T/base" "$T/want"
    ./cnotes --vault "$T/want" "$@" >/dev/null || { bad "$what: failed without a crash"; return; }
    notes "$T/orig" > "$T/orig.txt"
    notes "$T/want" > "$T/want.txt"
    cmp -s "$T/orig.txt" "$T/want.txt" && { bad "$what changed nothing"; return; }
    n=1
    while [ $n -lt 100 ]; do
        rm -rf "$T/v" && cp -r "$T/base" "$T/v"
        CNOTES_TEST_CRASH=$n ./cnotes --vault "$T/v" "$@" >/dev/null 2>&1
        rc=$?
        [ $rc -ne 99 ] && break             # no step left to stop at: it finished
        said=$(./cnotes --vault "$T/v" list 2>&1 >/dev/null)   # opening the vault recovers
        notes "$T/v" > "$T/got.txt"
        if cmp -s "$T/got.txt" "$T/want.txt"; then
            ok "$what, stopped at step $n: finished when opened again"
            case $said in *"finished a change that was interrupted"*) ;;
                *) [ $n -gt 1 ] && bad "$what, step $n: finished without saying so ($said)" ;; esac
        elif cmp -s "$T/got.txt" "$T/orig.txt"; then
            ok "$what, stopped at step $n: untouched"
        else
            bad "$what, stopped at step $n: half done"
            diff "$T/want.txt" "$T/got.txt" | head -10
        fi
        left=$(cd "$T/v" && ls -a | grep -c '^\.cnotes-journal')
        [ "$left" -eq 0 ] || bad "$what, stopped at step $n: a journal is left"
        n=$((n + 1))
    done
    [ $n -ge 4 ] && ok "$what has $((n - 1)) places to stop" || bad "$what: too few crash points ($((n - 1)))"
    [ $rc -eq 0 ] && ok "$what with no crash works" || bad "$what exited $rc"
}
cp -r sample-vault "$T/base"
for k in 1 2 3 4; do printf -- '---\nstatus: open\n---\n# Job %s\n' $k > "$T/base/Job $k.md"; done
crash_each "rename" rename Ideas "Big Ideas"
crash_each "rename-property" rename-property status state

# a journal cut short while being written: nothing had changed; it goes
rm -rf "$T/v" && cp -r sample-vault "$T/v"
printf 'cnotes-journal 1\nM\0Ideas\0Gone\0' > "$T/v/.cnotes-journal-1-0"
./cnotes --vault "$T/v" list >/dev/null 2>&1
[ -f "$T/v/Ideas.md" ] && [ ! -f "$T/v/Gone.md" ] && ok "a cut-short journal does nothing" \
    || bad "a cut-short journal acted"
[ ! -e "$T/v/.cnotes-journal-1-0" ] && ok "  and is removed" || bad "  and stays"

# a journal still in use (its cnotes alive and holding the lock) is left alone
printf 'cnotes-journal 1\nM\0Ideas\0Gone\0E\0\0' > "$T/v/.cnotes-journal-2-0"
python3 - "$T/v/.cnotes-journal-2-0" "./cnotes" "$T/v" <<'PY'
import fcntl, subprocess, sys
f = open(sys.argv[1], "r+")
fcntl.lockf(f, fcntl.LOCK_EX)
subprocess.run([sys.argv[2], "--vault", sys.argv[3], "list"], capture_output=True)
PY
[ -f "$T/v/Ideas.md" ] && [ -e "$T/v/.cnotes-journal-2-0" ] && ok "a journal in use is left alone" \
    || bad "a journal in use was replayed"
./cnotes --vault "$T/v" list >/dev/null 2>&1   # its owner gone: now it is finished
[ -f "$T/v/Gone.md" ] && [ ! -f "$T/v/Ideas.md" ] && ok "  and finished once its owner is gone" \
    || bad "  not finished after its owner left"

# a journal cannot reach outside the vault
mkdir -p "$T/outside" && echo secret > "$T/outside/keep.md"
printf 'cnotes-journal 1\nM\0../outside/keep\0Stolen\0M\0/etc/passwd\0x\0E\0\0' \
    > "$T/v/.cnotes-journal-3-0"
./cnotes --vault "$T/v" list >/dev/null 2>&1
[ -f "$T/outside/keep.md" ] && [ ! -f "$T/v/Stolen.md" ] && ok "a journal cannot touch files outside the vault" \
    || bad "a journal reached outside the vault"

# nor through a linked folder that leads out of it (a vault cloned from git
# can hold one; cnotes never reads notes there, so no real journal names it)
mkdir -p "$T/far" && echo far > "$T/far/x.md" && echo staged > "$T/far/y.md.cnotes-tmp" && echo y > "$T/far/y.md"
ln -s "$T/far" "$T/v/linked"
printf 'cnotes-journal 1\nM\0linked/x\0Taken\0C\0linked/y\0M\0Home\0linked/Home\0E\0\0' \
    > "$T/v/.cnotes-journal-4-0"
./cnotes --vault "$T/v" list >/dev/null 2>&1
[ -f "$T/far/x.md" ] && [ ! -f "$T/v/Taken.md" ] && [ "$(cat "$T/far/y.md")" = y ] \
    && [ -f "$T/v/Home.md" ] && [ ! -f "$T/far/Home.md" ] \
    && ok "a journal cannot reach through a linked folder" || bad "a journal went through a linked folder"
rm "$T/v/linked"

# temp files left by a write that never finished: swept once an hour old
echo old > "$T/v/Home.md.cnotes-tmp"; touch -d '2 hours ago' "$T/v/Home.md.cnotes-tmp"
echo new > "$T/v/Index.md.cnotes-tmp"
./cnotes --vault "$T/v" list >/dev/null 2>&1
[ ! -e "$T/v/Home.md.cnotes-tmp" ] && [ -e "$T/v/Index.md.cnotes-tmp" ] \
    && ok "old temp files are swept, fresh ones (another cnotes writing) kept" \
    || bad "temp file sweep"

echo; [ $fail -eq 0 ] && echo "crash: all tests passed" || echo "crash: $fail test(s) failed"
exit $fail
