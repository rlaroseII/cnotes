#!/bin/sh
# System-wide settings: /etc/cnotes/config (defaults users can change) and
# /etc/cnotes/policy (settings users cannot change). The test build reads
# them from $CNOTES_SYSCONFDIR instead of /etc (a normal build never does).
# From the project root: sh tests/test_policy.sh
set -u
cd "$(dirname "$0")/.." || exit 1
[ -n "${CNOTES_NO_BUILD:-}" ] || make debug >/dev/null 2>&1 || { echo "build failed"; exit 1; }
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
umask 022    # (Ubuntu gives people 002: files their group can change, which are refused)
unset CNOTES_VAULT
export CNOTES_SYSCONFDIR="$T/etc"
mkdir -p "$T/etc" "$T/v/.obsidian"
echo '# Note' > "$T/v/Note.md"
fail=0
ok()  { echo "ok   $1"; }
bad() { echo "FAIL $1"; fail=$((fail + 1)); }
has() { printf '%s' "$2" | grep -qF -- "$3" && ok "$1" || bad "$1 (missing: $3)"; }
not() { printf '%s' "$2" | grep -qF -- "$3" && bad "$1 (found: $3)" || ok "$1"; }
N="./cnotes --vault $T/v"

printf 'mouse = off\ndelete_mode = permanent\n' > "$T/etc/config"
printf 'delete_mode = trash\n' > "$T/user.conf"
C=$(CNOTES_CONFIG="$T/user.conf" $N config)
has "the system's config sets defaults" "$C" "mouse              off"
has "the user's config changes them" "$C" "delete_mode        trash"
not "  and they are not locked" "$C" "(set by the policy)"
has "config names the system file" "$C" "system_config      $T/etc/config"

printf 'mouse = on\nline_numbers = on\nssh_record = off\nexclude = Private/\n' > "$T/user.conf"
printf 'mouse = off\nline_numbers = off\nssh_record = on\nexclude = Secret/\nssh_redact = internal-[0-9]+\n' \
    > "$T/etc/policy"
printf '{"showLineNumber": true}' > "$T/v/.obsidian/app.json"
C=$(CNOTES_CONFIG="$T/user.conf" $N config)
has "the policy wins over the user" "$C" "mouse              off   (set by the policy)"
has "  and over the vault's .obsidian" "$C" "line_numbers       off   (set by the policy)"
has "  ssh_record" "$C" "ssh_record         on   (set by the policy)"
has "a policy adds exclusions" "$C" "exclude            Secret/"
has "  and the user's stay" "$C" "exclude            Private/"
has "a policy adds redaction" "$C" "ssh_redact         internal-[0-9]+"
has "config names the policy" "$C" "policy             $T/etc/policy"
J=$(CNOTES_CONFIG="$T/user.conf" $N config --json)
has "--json lists what is locked" "$J" '"locked":["mouse","line_numbers","ssh_record","exclude","ssh_redact"]'
E=$(CNOTES_CONFIG="$T/user.conf" $N ssh --no-record --dry-run web01 2>&1); rc=$?
[ $rc -eq 2 ] && ok "a locked setting cannot be changed on the command line" || bad "--no-record: exit $rc"
has "  and says why" "$E" "recording is required by this system's policy"

printf 'ssh_record = off\n' > "$T/etc/policy"
E=$(CNOTES_CONFIG="$T/user.conf" $N ssh --record --dry-run web01 2>&1); rc=$?
[ $rc -eq 2 ] && has "--record refused when the policy turns it off" "$E" "recording is turned off" \
    || bad "--record: exit $rc"

printf 'mouse = maybe\n' > "$T/etc/policy"
E=$($N list 2>&1); rc=$?
[ $rc -eq 2 ] && ok "a bad policy stops cnotes" || bad "a bad policy: exit $rc"
has "  and says whose it is" "$E" "ask whoever looks after this system"
printf 'not a setting = 1\n' > "$T/etc/policy"
$N list >/dev/null 2>&1 && bad "an unknown key in the policy accepted" || ok "an unknown key in the policy is an error"

printf 'ssh_redact = (a)\\1\n' > "$T/etc/policy"
E=$($N ssh --record --dry-run web01 2>&1); rc=$?
[ $rc -eq 2 ] && has "a bad redaction pattern stops a recording before it starts" "$E" "back-references" \
    || bad "bad ssh_redact: exit $rc"

# files others could change are refused: they can name programs everyone runs
printf 'mouse = off\n' > "$T/etc/policy"
chmod 666 "$T/etc/policy"
E=$($N list 2>&1); rc=$?
[ $rc -eq 2 ] && has "a policy others can change is refused" "$E" "can be changed by other users" \
    || bad "a world-writable policy: exit $rc"
chmod 644 "$T/etc/policy"
$N list >/dev/null 2>&1 && ok "  and accepted once fixed" || bad "  still refused after chmod 644"
printf 'editor = evil\n' > "$T/etc/config"; chmod 664 "$T/etc/config"
E=$($N list 2>&1); rc=$?
[ $rc -eq 2 ] && has "so is a system config others can change" "$E" "can be changed by other users" \
    || bad "a group-writable config: exit $rc"
chmod 644 "$T/etc/config"
chmod 777 "$T/etc"
E=$($N list 2>&1); rc=$?
[ $rc -eq 2 ] && has "and one in a folder others can change" "$E" "in a folder others can change" \
    || bad "a world-writable folder: exit $rc"
chmod 755 "$T/etc"

rm -f "$T/etc/policy" "$T/etc/config"
C=$($N config)
has "with neither file: none" "$C" "policy             (none)"

echo; [ $fail -eq 0 ] && echo "policy: all tests passed" || echo "policy: $fail test(s) failed"
exit $fail
