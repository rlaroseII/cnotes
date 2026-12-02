#!/bin/sh
# CLI tests: no terminal needed. From the project root: sh tests/test_core.sh
# Builds the sanitizer binary and exercises every command on copies of
# sample-vault. Your own config file is never read (CNOTES_CONFIG is set).
set -u
cd "$(dirname "$0")/.." || exit 1
# (CNOTES_NO_BUILD=1: test the cnotes already built, as make coverage does)
[ -n "${CNOTES_NO_BUILD:-}" ] || make debug >/dev/null 2>&1 || { echo "build failed"; exit 1; }
export ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=1}"
unset CNOTES_VAULT

T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
: > "$T/empty.conf"
export CNOTES_CONFIG="$T/empty.conf"
cp -r sample-vault "$T/v"
V="$T/v"
N="./cnotes --vault $V"
fail=0
ok()    { echo "ok   $1"; }
bad()   { echo "FAIL $1"; fail=$((fail + 1)); }
has()   { printf '%s' "$2" | grep -qF -- "$3" && ok "$1" || bad "$1 (missing: $3)"; }
hasnt() { printf '%s' "$2" | grep -qF -- "$3" && bad "$1 (unexpected: $3)" || ok "$1"; }
json()  { printf '%s' "$2" | python3 -c 'import json,sys; json.load(sys.stdin)' 2>/dev/null \
            && ok "$1" || bad "$1 (invalid JSON)"; }
# One clock for the whole run, so a run that crosses midnight still agrees
# with itself about what "today" is. cnotes reads CNOTES_NOW too.
: "${CNOTES_NOW:=$(date +%s)}"; export CNOTES_NOW
today=$(date -d "@$CNOTES_NOW" +%F)

# ---------------------------------------------------------------- parsing
D=$($N dump 2>&1)
has   "frontmatter tags"            "$D" "tags: #demo #work/project #inline"
has   "frontmatter aliases"         "$D" "aliases: FM Front Matter"
hasnt "no tag from code"            "$D" "#not-a-tag"
hasnt "no tag #2024"                "$D" "#2024"
hasnt "no tag from issue#42"        "$D" "#42"
has   "alias links resolve"         "$D" "links: FM Front Matter ideas archive/Ideas diagram.png(attachment) missing.png(missing)"
hasnt "link in code ignored"        "$D" "Code Link"
has   "twin titles by path"         "$D" "Ideas  ($V/archive/Ideas.md)"

# --------------------------------------------------------------- commands
L=$($N list)
has   "list shows folders"   "$L" "projects/C Notes"
hasnt "list skips .obsidian" "$L" ".obsidian"
json  "list --json"          "$($N list --json)"

S=$($N search Later)
has  "search line context"     "$S" "Home:3:Also [[ideas#Later]]"
json "search --json"           "$($N search later --json)"
S=$($N search '#demo')
has  "search #tag"             "$S" "Frontmatter"
has  "search #tag (inline)"    "$S" "Index"
S=$($N search '#work')
has  "search nested tag"       "$S" "Frontmatter"
S=$($N search FM)
has  "search matches alias"    "$S" "Frontmatter"

LK=$($N links Index)
has  "links resolved"     "$LK" "ideas	Ideas"
has  "links attachment"   "$LK" "diagram.png	(attachment)"
has  "links missing"      "$LK" "missing.png	(missing)"
json "links --json"       "$($N links Index --json)"
has  "NOTE by alias"      "$($N backlinks FM)" "Index"
$N links Nope >/dev/null 2>&1 && bad "missing note accepted" || ok "missing note refused"

B=$($N backlinks Ideas)
has  "backlinks"          "$B" "Home"
has  "backlinks 2"        "$B" "projects/C Notes"
hasnt "twin not counted"  "$B" "archive/Ideas"
json "backlinks --json"   "$($N backlinks Ideas --json)"

TG=$($N tags)
has  "tag counts"   "$TG" "demo	2"
json "tags --json"  "$($N tags --json)"

C=$($N check 2>&1); rc=$?
[ $rc -eq 1 ] && ok "check exits 1 on broken links" || bad "check exit code $rc"
has   "check broken with line"  "$C" "broken: Home:3: [[Missing Note]]"
has   "check missing attachment" "$C" "broken: Index:4: [[missing.png]]"
hasnt "check ignores code link" "$C" "Code Link"
hasnt "check skips templates"   "$C" "orphan: templates/"
has   "check orphans"           "$C" "orphan: Markdown"
json  "check --json"            "$($N check --json 2>/dev/null)"

CF=$($N config)
has  "config sees .obsidian"   "$CF" "obsidian           yes"
has  "config daily folder"     "$CF" "daily_folder       daily"
json "config --json"           "$($N config --json)"

# ------------------------------------------------- daily notes (.obsidian)
DL=$($N daily)
[ "$DL" = "$V/daily/$today.md" ] && ok "daily uses daily-notes.json" || bad "daily path ($DL)"
grep -q "^# $today" "$DL" && ok "daily template from json" || bad "daily template"
grep -q "{{" "$DL" && bad "unexpanded variables" || ok "no leftover variables"
before=$(cat "$DL")
J=$($N daily --json)
has  "daily second run not created" "$J" '"created":false'
[ "$before" = "$(cat "$DL")" ] && ok "daily idempotent" || bad "daily changed"

# --------------------------------------------------- new notes, templates
NP=$($N new Standup --template meeting)
[ "$NP" = "$V/Standup.md" ] && ok "new note path" || bad "new path ($NP)"
has  "template title"        "$(cat "$NP")" "# Standup"
has  "template {{date:dddd}}" "$(cat "$NP")" "($(LC_ALL=C date -d "@$CNOTES_NOW" +%A))"
J=$($N new Standup --json)
has  "new on existing finds it" "$J" '"created":false'
$N new X --template nope >/dev/null 2>&1 && bad "missing template accepted" || ok "missing template refused"
NP=$($N new "deep/er/Note")
[ -f "$V/deep/er/Note.md" ] && ok "new with folders" || bad "new with folders"
$N new "../escape" >/dev/null 2>&1 && bad "path escape allowed" || ok "path escape refused"
$N new ".hidden" >/dev/null 2>&1 && bad "hidden name allowed" || ok "hidden name refused"

# app.json new-file location
cp -r sample-vault "$T/w"
printf '{"newFileLocation":"folder","newFileFolderPath":"inbox/"}' > "$T/w/.obsidian/app.json"
NP=$(./cnotes --vault "$T/w" new Captured)
[ "$NP" = "$T/w/inbox/Captured.md" ] && ok "app.json new-file folder" || bad "new-file folder ($NP)"

# ------------------------------------------- config file and its precedence
cp -r sample-vault "$T/plain"; rm -rf "$T/plain/.obsidian"
cat > "$T/c.conf" <<'CONF'
# comment
daily_folder = journal/
daily_format = "YYYY/MM/[Day] DD"
new_note_template = meeting
CONF
DL=$(CNOTES_CONFIG="$T/c.conf" ./cnotes --vault "$T/plain" daily)
want="$T/plain/journal/$(date -d "@$CNOTES_NOW" +%Y/%m)/Day $(date -d "@$CNOTES_NOW" +%d).md"
[ "$DL" = "$want" ] && ok "config daily folder + format" || bad "config daily ($DL)"
NP=$(CNOTES_CONFIG="$T/c.conf" ./cnotes --vault "$T/plain" new Weekly)
has "config new_note_template" "$(cat "$NP")" "Attendees:"
DL=$(CNOTES_CONFIG="$T/c.conf" $N daily)
[ "$DL" = "$V/daily/$today.md" ] && ok ".obsidian beats config" || bad ".obsidian precedence ($DL)"
cat > "$T/comments.conf" <<'CONF'
daily_folder      = journal          # trailing comment
daily_format      = "YYYY-MM-DD[#]"  # '#' inside quotes stays
new_note_location = folder           # root, folder or current
new_note_folder   = in#box
CONF
CF=$(CNOTES_CONFIG="$T/comments.conf" ./cnotes --vault "$T/plain" config)
has "inline comment stripped"   "$CF" "daily_folder       journal"
has "quoted # kept"             "$CF" "daily_format       YYYY-MM-DD[#]"
has "comment after keyword"     "$CF" "new_note_location  folder"
has "# without space is data"   "$CF" "new_note_folder    in#box"
printf 'daily_format = "unclosed\n' > "$T/q.conf"
E=$(CNOTES_CONFIG="$T/q.conf" $N list 2>&1)
has "unmatched quote reported"  "$E" "q.conf:1: unmatched quote"
printf 'colour = red\n' > "$T/bad.conf"
E=$(CNOTES_CONFIG="$T/bad.conf" $N list 2>&1); rc=$?
[ $rc -eq 2 ] && ok "bad config exits 2" || bad "bad config exit $rc"
has "bad config message" "$E" "bad.conf:1: unknown key 'colour'"
E=$(CNOTES_CONFIG="$T/none.conf" $N list 2>&1)
has "named missing config" "$E" "cannot read config file"
printf 'vault = %s\n' "$V" > "$T/vault.conf"
L=$(CNOTES_CONFIG="$T/vault.conf" ./cnotes list)
has "vault from config" "$L" "Frontmatter"
L=$(CNOTES_VAULT="$V" ./cnotes list)
has "vault from CNOTES_VAULT" "$L" "Frontmatter"

# ------------------------------------------------------------ argument errors
./cnotes serach x >/dev/null 2>&1; rc=$?
[ $rc -eq 2 ] && ok "unknown command" || bad "unknown command exit $rc"
$N search >/dev/null 2>&1; rc=$?
[ $rc -eq 2 ] && ok "missing argument" || bad "missing argument exit $rc"
./cnotes --bogus >/dev/null 2>&1; rc=$?
[ $rc -eq 2 ] && ok "unknown option" || bad "unknown option exit $rc"
./cnotes --help | grep -q "rename OLD NEW" && ok "help" || bad "help"
v=$(./cnotes --version | cut -d' ' -f2)
grep -q "\"cnotes $v\"" cnotes.1 && ok "man page version matches ($v)" || bad "man page version differs from $v"
grep -q "^## \[$v\]" CHANGELOG.md && ok "CHANGELOG has $v" || bad "CHANGELOG lacks $v"
E=$(./cnotes "$T/no such vault" 2>&1); rc=$?
[ $rc -eq 2 ] && ok "missing vault folder exit" || bad "missing vault folder exit $rc"
has "missing vault hint"  "$E" "mkdir -p '$T/no such vault' && cnotes '$T/no such vault'"
E=$(./cnotes --vault "$T/nope" list 2>&1); rc=$?
[ $rc -eq 1 ] && ok "missing --vault exit" || bad "missing --vault exit $rc"
has "missing --vault hint" "$E" "To start a new vault there:  mkdir -p $T/nope"
./cnotes --vault "$T/nope" config >/dev/null && ok "config works without a vault" || bad "config needs vault"

# ------------------------------------------------------------------ rename
R=$($N rename Ideas Thoughts --dry-run 2>&1)
has "dry-run report" "$R" "would rename: Ideas -> Thoughts (4 links in 3 notes)"
[ -f "$V/Ideas.md" ] && [ ! -f "$V/Thoughts.md" ] && ok "dry-run changes nothing" || bad "dry-run touched disk"
json "rename --json" "$($N rename Ideas Thoughts --dry-run --json)"

printf '```\n[[Ideas]]\n```\n`[[Ideas]]` [[Ideas]]\n| [[Ideas\\|table alias]] |\n' > "$V/Code.md"
has "escaped pipe resolves" "$($N backlinks Ideas)" "Code"
R=$($N rename Ideas Thoughts 2>&1)
has "rename report" "$R" "renamed: Ideas -> Thoughts (6 links in 4 notes)"
[ ! -f "$V/Ideas.md" ] && [ -f "$V/Thoughts.md" ] && ok "file renamed" || bad "file not renamed"
has   "plain link"           "$(cat "$V/Home.md")" "[[Thoughts]]"
has   "heading link"         "$(cat "$V/Home.md")" "[[Thoughts#Later]]"
has   "path link kept"       "$(cat "$V/Home.md")" "[[projects/C Notes|my project]]"
has   "C Notes link"         "$(cat "$V/projects/C Notes.md")" "[[Thoughts]]"
has   "twin untouched"       "$(cat "$V/Index.md")" "[[archive/Ideas]]"
has   "alias untouched"      "$(cat "$V/Index.md")" "[[FM]]"
has   "code fence untouched" "$(cat "$V/Code.md")" "$(printf '```\n[[Ideas]]\n```')"
has   "inline code untouched" "$(cat "$V/Code.md")" '`[[Ideas]]` [[Thoughts]]'
has   "escaped pipe kept"    "$(cat "$V/Code.md")" '| [[Thoughts\|table alias]] |'

$N rename Home Thoughts >/dev/null 2>&1 && bad "collision allowed" || ok "collision refused"
$N rename Home "a/b" >/dev/null 2>&1 && bad "slash allowed" || ok "slash refused"
$N rename "archive/Ideas" Retired >/dev/null 2>&1
[ -f "$V/archive/Retired.md" ] && ok "rename inside folder" || bad "folder rename"
has "folder link rewritten" "$(cat "$V/Index.md")" "[[archive/Retired]]"

# --------------------------------------------------------------- Unicode case
mkdir -p "$T/u"
printf '# Caf\303\251\n#\303\211t\303\251\n## Menu\n' > "$T/u/$(printf 'Caf\303\251').md"
printf 'Voir [[caf\303\251]] et [[CAF\303\211#Menu]].\n\303\211T\303\211 2026. #\303\251t\303\251\n[[\316\225\316\233\316\233\316\206\316\224\316\221]] [[\320\277\321\200\320\270\320\262\320\265\321\202]]\n' > "$T/u/Notes.md"
printf '# Greek\n' > "$T/u/$(printf '\316\225\316\273\316\273\316\254\316\264\316\261').md"
printf '# Russian\n' > "$T/u/$(printf '\320\237\321\200\320\270\320\262\320\265\321\202').md"
UV="./cnotes --vault $T/u"
LK=$($UV links Notes)
has "[[café]] finds Café.md"      "$LK" "$(printf 'caf\303\251\tCaf\303\251')"
hasnt "[[CAFÉ#Menu]] same link"   "$LK" "$(printf 'CAF\303\211')"
has "Greek link ignores case"    "$LK" "$(printf '\316\225\316\233\316\233\316\206\316\224\316\221\t\316\225\316\273')"
has "Cyrillic link ignores case" "$LK" "$(printf '\320\277\321\200\320\270\320\262\320\265\321\202\t\320\237')"
hasnt "nothing missing"          "$LK" "(missing)"
S=$($UV search "$(printf '\303\251t\303\251')")
has "search été finds ÉTÉ"       "$S" "$(printf 'Notes:2:\303\211T\303\211 2026.')"
has "search été finds #Été"      "$S" "$(printf 'Caf\303\251:2:#\303\211t\303\251')"
has "#Été and #été are one tag"  "$($UV tags)" "$(printf '\303\251t\303\251\t2')"
$UV check >/dev/null 2>&1 && ok "check: no broken links" || bad "check reports broken links"
R=$($UV rename "$(printf 'Caf\303\251')" Bistro)
has "rename finds both spellings" "$R" "(2 links in 1 note)"
has "lowercase link rewritten"    "$(cat "$T/u/Notes.md")" "[[Bistro]]"
has "uppercase link rewritten"    "$(cat "$T/u/Notes.md")" "[[Bistro#Menu]]"

# ------------------------------------------------------------------- tasks
mkdir -p "$T/k/templates"
Y=$(date -d "$today 12:00 1 day ago" +%F); N=$(date -d "$today 12:00 3 days" +%F)
cat > "$T/k/To-do.md" <<EOF2
---
tags: [todo]
---
# To-do
- [ ] Call the plumber 📅 $today
- [ ] Renew registration [due:: $Y]
* [ ] Pay rent 📅️ $N
1. [ ] Buy milk
- [x] Paint the shed 📅 $Y
- [-] Cancelled [due:: $today]
- [ ]no space: not a task
- [ ] Bad date 📅 2026-02-30
\`\`\`
- [ ] In a code block 📅 $today
\`\`\`
EOF2
printf -- '- [ ] Template task 📅 %s\n' "$today" > "$T/k/templates/daily.md"
KV="./cnotes --vault $T/k"
K=$($KV tasks)
has   "task overdue"            "$K" "overdue   $Y        To-do:6  Renew registration"
has   "task today (📅)"         "$K" "today     $today        To-do:5  Call the plumber"
has   "task upcoming (📅️ VS16)" "$K" "upcoming  $N        To-do:7  Pay rent"
has   "task without a date"     "$K" "To-do:8  Buy milk"
has   "invalid date kept as text" "$K" "Bad date 📅 2026-02-30"
hasnt "done tasks hidden"       "$K" "Paint the shed"
hasnt "cancelled hidden"        "$K" "Cancelled"
hasnt "code block ignored"      "$K" "In a code block"
hasnt "template ignored"        "$K" "Template task"
hasnt "[ ]no space ignored"     "$K" "no space"
[ "$(printf '%s\n' "$K" | head -1 | cut -c1-7)" = "overdue" ] && ok "sorted by date" || bad "sort order"
has   "--all shows done"        "$($KV tasks --all)" "done      $Y        To-do:9  Paint the shed"
json  "tasks --json"            "$($KV tasks --json)"

mkdir -p "$T/bin"
printf '#!/bin/sh\nprintf "%%s\\n" "$@" > "%s/notify.args"\n' "$T" > "$T/bin/notify-send"
chmod +x "$T/bin/notify-send"
R=$(PATH="$T/bin:$PATH" $KV remind); rc=$?
[ $rc -eq 0 ] && ok "remind exit 0" || bad "remind exit $rc"
has "remind title"              "$R" "cnotes: 1 task due today, 1 overdue"
has "remind lists overdue"      "$R" "Renew registration  (overdue, $Y)"
has "notification sent"         "$(cat "$T/notify.args")" "cnotes: 1 task due today, 1 overdue"
has "notification icon"         "$(cat "$T/notify.args")" "--icon=cnotes"
rm -f "$T/notify.args"
R=$(PATH="$T/bin:$PATH" ./cnotes --vault "$T/plain" remind); rc=$?
[ $rc -eq 0 ] && [ -z "$R" ] && [ ! -f "$T/notify.args" ] && ok "nothing due: silent" || bad "remind not silent"
E=$(PATH=/nonexistent ./cnotes --vault "$T/k" remind 2>&1 >/dev/null); rc=$?
[ $rc -eq 1 ] && ok "no notify-send exits 1" || bad "no notify-send exit $rc"
has "no notify-send hint"       "$E" "sudo dnf install libnotify"

# reminder times: [remind:: HH:MM], checked every minute by --scheduled
mkdir -p "$T/r"
cat > "$T/r/Jobs.md" <<EOF2
- [ ] Call the plumber [due:: $today] [remind:: 14:30]
- [ ] Early one [due:: $today] [remind:: 9:00]
- [ ] Yesterday's call [due:: $Y] [remind:: 15:00]
- [x] Done one [due:: $today] [remind:: 14:30]
- [ ] Bad time [due:: $today] [remind:: 25:00]
EOF2
RV="./cnotes --vault $T/r"
K=$($RV tasks)
has   "time shown with date"    "$K" "today     $today 09:00  Jobs:2  Early one"
has   "same day sorted by time" "$(printf '%s\n' "$K" | sed -n 3p)" "Call the plumber"
has   "bad time left as text"   "$K" "Bad time [remind:: 25:00]"
has   "remind in --json"        "$($RV tasks --json)" '"remind":"14:30"'
printf '#!/bin/sh\nprintf "%%s\\n" "$4" >> "%s/sent"\n' "$T" > "$T/bin/notify-send"   # records titles (after --app-name, --icon, --)
at() {      # seconds for a time; "today"/"yesterday"/"N days ago" mean the pinned day
    case "$1" in
    today\ *)       date -d "$today ${1#today }" +%s ;;
    yesterday\ *)   date -d "$Y ${1#yesterday }" +%s ;;
    *" days ago "*) date -d "$today ${1#* days ago } ${1%% ago *} ago" +%s ;;
    *)              date -d "$1" +%s ;;
    esac
}
sched() {   # sched TIME [args]: one scheduled run at TIME; prints the titles sent
    : > "$T/sent"
    CNOTES_NOW=$(at "$1") PATH="$T/bin:$PATH" XDG_STATE_HOME="$T/state" \
        $RV remind --scheduled ${2:-} >"$T/out" 2>&1
    cat "$T/sent"
}
statef() { ls "$T"/state/cnotes/remind-*; }
S=$(sched "today 14:30:20")
[ "$S" = "cnotes reminder: 14:30" ] && ok "timed reminder fires" || bad "timed reminder: '$S'"
[ ! -s "$T/out" ] && ok "scheduled run prints nothing" || bad "scheduled run printed: $(cat "$T/out")"
S=$(sched "today 14:31:20")
[ -z "$S" ] && ok "fires only once" || bad "fired again: '$S'"
rm -rf "$T/state"
S=$(sched "today 08:00:30")
[ "$S" = "cnotes: 3 tasks due today, 1 overdue" ] && ok "morning summary at 08:00" || bad "summary: '$S'"
S=$(sched "today 08:01:30")
[ -z "$S" ] && ok "summary only once" || bad "summary again: '$S'"
at "yesterday 20:00" > "$(statef)"
S=$(sched "today 10:00")
printf '%s\n' "$S" | grep -qx "cnotes reminder: 09:00" && printf '%s\n' "$S" | grep -q "due today" \
    && ok "missed reminder and summary come on waking" || bad "catch-up: '$S'"
printf '%s\n' "$S" | grep -q "15:00" && bad "yesterday's reminder replayed" || ok "yesterday's reminder not replayed"
at "3 days ago 12:00" > "$(statef)"
S=$(sched "today 07:00")
[ "$S" = "cnotes: 3 tasks due today, 1 overdue" ] && ok "missed summary after days off" || bad "days off: '$S'"
at "today 06:14:30" > "$(statef)"
S=$(sched "today 06:15:30" "--at 06:15")
[ "$S" = "cnotes: 3 tasks due today, 1 overdue" ] && ok "--at sets the summary time" || bad "--at: '$S'"
printf 'remind_at = 06:45\n' > "$T/ra.conf"
at "today 06:44:30" > "$(statef)"
: > "$T/sent"; CNOTES_CONFIG="$T/ra.conf" CNOTES_NOW=$(at "today 06:45:30") PATH="$T/bin:$PATH" \
    XDG_STATE_HOME="$T/state" $RV remind --scheduled >/dev/null 2>&1
has "remind_at from config"     "$(cat "$T/sent")" "due today"
printf 'remind_at = 8am\n' > "$T/ra.conf"
has "bad remind_at reported"    "$(CNOTES_CONFIG="$T/ra.conf" $RV list 2>&1)" "remind_at must be a time like 08:00"
E=$(CNOTES_NOW=$(at "today 14:30:20") PATH=/nonexistent XDG_STATE_HOME="$T/s2" \
    $RV remind --scheduled 2>&1); rc=$?
[ $rc -eq 1 ] && ok "scheduled: failure exits 1" || bad "scheduled failure exit $rc"
has "scheduled: error at journal error level" "$E" "<3>cnotes: notify-send not found"
./cnotes remind --at 25:00 >/dev/null 2>&1; [ $? -eq 2 ] && ok "--at checked" || bad "--at not checked"

# heading and block links
mkdir -p "$T/hl"
printf '# Plan\n## Budget\nless ^b1\n' > "$T/hl/Plan.md"
printf 'ok [[Plan#Budget]] [[plan#budget]] [[Plan#^b1]] [[#Mine]]\n## Mine\nbad [[Plan#Nope]] [[Plan#^zz]] [[#Gone]]\n![[Plan#Budget]]\n' > "$T/hl/Home.md"
E=$(./cnotes --vault "$T/hl" check 2>&1); rc=$?
[ $rc -eq 1 ] && ok "check fails on a missing heading" || bad "check exit $rc"
has   "missing heading reported" "$E" "broken: Home:3: [[Plan#Nope]] (no such heading)"
has   "missing block reported"   "$E" "broken: Home:3: [[Plan#^zz]] (no such block)"
has   "missing own heading"      "$E" "broken: Home:3: [[#Gone]] (no such heading)"
has   "only those three"         "$E" "3 broken links"
has   "reason in --json"         "$(./cnotes --vault "$T/hl" check --json 2>/dev/null)" '"target":"Plan#Nope","reason":"no such heading"'

# headings and block ids, as editor plugins ask for them
H=$(./cnotes --vault "$T/hl" headings Plan)
[ "$H" = "$(printf '# Plan\n## Budget\n^b1')" ] && ok "headings lists headings and blocks" || bad "headings: '$H'"
has  "headings --json"          "$(./cnotes --vault "$T/hl" headings Plan --json)" '{"line":2,"level":2,"heading":"Budget"},{"line":3,"block":"b1"}'
./cnotes --vault "$T/hl" headings Nope >/dev/null 2>&1; [ $? -eq 1 ] && ok "headings: unknown note exits 1" || bad "headings exit"
U="$T/vimdir"
make -s install-vim VIMDIR="$U" FORCE_ROOT=1 >/dev/null 2>&1
[ -f "$U/pack/cnotes/start/cnotes/autoload/cnotes.vim" ] && [ -f "$U/pack/cnotes/start/cnotes/plugin/cnotes.vim" ] \
    && ok "install-vim copies the plugin" || bad "install-vim"
make -s uninstall-vim VIMDIR="$U" >/dev/null 2>&1; [ ! -d "$U/pack/cnotes" ] && ok "uninstall-vim removes it" || bad "uninstall-vim"

# shell completion: every command in --help is offered by both scripts
HC=$(./cnotes --help | sed -n '/^commands:/,/^options:/p' | sed -n 's/^  \([a-z][a-z-]*\) .*/\1/p' | sort -u)
BC=$(sed -n 's/^_cnotes_commands="\(.*\)"/\1/p' contrib/completion/cnotes.bash | tr ' ' '\n' | sort -u)
ZC=$(sed -n "s/^    ['\"]\([a-z-]*\):.*/\1/p" contrib/completion/_cnotes | sort -u)
[ -n "$HC" ] && [ "$HC" = "$BC" ] && ok "bash completion knows every command" || bad "bash commands differ: $(echo $HC) / $(echo $BC)"
[ "$HC" = "$ZC" ] && ok "zsh completion knows every command" || bad "zsh commands differ: $(echo $HC) / $(echo $ZC)"
bash -n contrib/completion/cnotes.bash && ok "bash completion parses" || bad "bash completion syntax"

# properties
mkdir -p "$T/pr/.obsidian" "$T/pr/daily"
printf '{"types":{"year":"text"}}' > "$T/pr/.obsidian/types.json"
printf '{"folder":"daily","format":"YYYY-MM-DD"}' > "$T/pr/.obsidian/daily-notes.json"
printf -- '---\ntype: place\ncategory: store\nyear: 1977\nopen: true\nrating: 4.5\ndue: 2026-12-01\ncast:\n  - a\n  - "b c"\nlink: "[[Home]]"\nempty:\ntag: old\n---\nbody\n' > "$T/pr/Shop.md"
printf '# Home\n' > "$T/pr/Home.md"
printf 'day\n' > "$T/pr/daily/2026-12-01.md"
PR="./cnotes --vault $T/pr"
P=$($PR properties Shop)
has   "text property"           "$P" "$(printf 'type\ttext\tplace')"
has   "declared type wins"      "$P" "$(printf 'year\ttext\t1977')"
has   "checkbox property"       "$P" "$(printf 'open\tcheckbox\ttrue')"
has   "number property"         "$P" "$(printf 'rating\tnumber\t4.5')"
has   "list property"           "$P" "$(printf 'cast\tlist\ta, b c')"
has   "empty property"          "$P" "$(printf 'empty\tempty\t')"
has   "properties --json"       "$($PR properties Shop --json)" '"year":1977,"open":true,"rating":4.5,"due":"2026-12-01","cast":["a","b c"],"link":"[[Home]]","empty":null'
json  "properties --json valid" "$($PR properties Shop --json)"
has   "vault-wide properties"   "$($PR properties)" "$(printf 'category\ttext\t1')"
json  "vault-wide --json"       "$($PR properties --json)"
has   "link in a property"      "$($PR backlinks Home)" "Shop"
has   "date property -> daily note" "$($PR backlinks daily/2026-12-01)" "Shop"
E=$($PR check 2>&1)
has   "old property name flagged" "$E" "old property: Shop:13: 'tag:' is no longer read by Obsidian; rename it 'tags:'"
hasnt "daily note not an orphan" "$E" "orphan: daily/2026-12-01"
printf -- '---\ntype: person\nlast: ""\n---\nnot a place\n' > "$T/pr/Sarah.md"
[ "$($PR search '[type:place]')" = "Shop" ] && ok "search [type:place]" || bad "[type:place]: $($PR search '[type:place]')"
[ "$($PR search '[type]' | sort | tr '\n' ' ')" = "Sarah Shop " ] && ok "search [type]" || bad "[type]"
[ "$($PR search '[type:place OR person]' | wc -l)" = 2 ] && ok "search [prop:a OR b]" || bad "[prop:a OR b]"
[ "$($PR search '[empty:null]')" = "Shop" ] && ok "search [prop:null]" || bad "[prop:null]"
[ -z "$($PR search '[last:null]')" ] && ok "quotes are not null" || bad "[last:null] matched \"\""
R=$($PR rename-property type kind --dry-run)
[ "$R" = "would rename type -> kind in 2 notes" ] && ok "rename-property --dry-run" || bad "dry-run: $R"
grep -q '^type: place' "$T/pr/Shop.md" && ok "dry run changes nothing" || bad "dry run wrote"
R=$($PR rename-property year "made in")
has   "rename-property reports" "$R" "renamed year -> made in in 1 note"
grep -q '^made in: 1977' "$T/pr/Shop.md" && ok "property renamed in the file" || bad "not renamed"
has   "its type follows"        "$(cat "$T/pr/.obsidian/types.json")" '"made in": "text"'
printf -- '---\ncolour: red\ncolor: blue\n---\n' > "$T/pr/Both.md"
R=$($PR rename-property colour color); rc=$?
[ $rc -eq 1 ] && ok "a clash is refused" || bad "clash exit $rc"
has   "and explained"           "$R" "left 1 that already have color"
printf 'properties = hidden\n' > "$T/props.conf"
has   "properties setting"      "$(CNOTES_CONFIG="$T/props.conf" $PR config)" "properties         hidden"
printf 'properties = shown\n' > "$T/props.conf"
has   "bad properties value"    "$(CNOTES_CONFIG="$T/props.conf" $PR list 2>&1)" "properties must be visible, hidden or source"

# unlinked mentions
mkdir -p "$T/mn"
printf '# Plan\n' > "$T/mn/Plan.md"
printf 'about the plan\n[[Plan]] and `Plan`\nPlans, #plan\n' > "$T/mn/Week.md"
M=$(./cnotes --vault "$T/mn" mentions Plan)
[ "$M" = "Week:1: about the plan" ] && ok "mentions lists plain-text mentions only" || bad "mentions: '$M'"
has  "mentions --json"          "$(./cnotes --vault "$T/mn" mentions Plan --json)" '"line":1,"text":"plan","context":"about the plan"'
json "mentions --json valid"    "$(./cnotes --vault "$T/mn" mentions Plan --json)"

# search operators
mkdir -p "$T/sq/projects"
printf 'The budget review is Friday.\n- [ ] email Sam about budget\n- [x] call bank\n' > "$T/sq/projects/Budget.md"
printf 'review of the draft\nbudget comes later\n' > "$T/sq/Review.md"
SQ="./cnotes --vault $T/sq search"
has   "words in any order, one line each" "$($SQ 'review budget')" "Review:2:budget comes later"
hasnt "exact phrase"            "$($SQ '"budget review"')" "Review"
has   "operators combine"       "$($SQ 'task-todo:email path:projects')" "projects/Budget:2:- [ ] email Sam about budget"
[ -z "$($SQ -- '-path:projects budget friday')" ] && ok "negation" || bad "negation"
E=$($SQ '-draft' 2>&1); has "dash hint" "$E" "cnotes search -- '-draft'"
json  "search --json with operators" "$($SQ 'line:(budget later) OR friday' --json)"

# the trash: list, restore, restore elsewhere
mkdir -p "$T/tr/projects"
printf '# Ideas\n' > "$T/tr/projects/Ideas.md"; printf 'see [[Ideas]]\n' > "$T/tr/Home.md"; printf 'x\n' > "$T/tr/Old.md"
TR="./cnotes --vault $T/tr"
$TR delete Ideas >/dev/null; printf '# Ideas again\n' > "$T/tr/projects/Ideas.md"; $TR delete projects/Ideas >/dev/null
$TR delete Old >/dev/null
L=$($TR trash)
[ "$(printf '%s\n' "$L" | wc -l)" = 3 ] && ok "trash lists deleted notes" || bad "trash: $L"
has   "trash shows where it was" "$L" "$(printf '\tprojects/Ideas\t.trash/projects/Ideas 2.md')"
json  "trash --json"            "$($TR trash --json)"
E=$($TR restore Ideas 2>&1); rc=$?
[ $rc -eq 1 ] && ok "two of the same name: asks which" || bad "ambiguous exit $rc"
has   "and lists them"          "$E" "cnotes restore 'projects/Ideas 2'"
has   "restore by place"        "$($TR restore 'projects/Ideas 2')" "restored .trash/projects/Ideas 2.md -> projects/Ideas.md"
grep -q 'again' "$T/tr/projects/Ideas.md" && ok "the right one came back" || bad "wrong note restored"
hasnt "its links work again"    "$($TR check 2>&1)" "broken:"
E=$($TR restore projects/Ideas 2>&1); has "a clash is refused" "$E" "already there"
has   "restore elsewhere"       "$($TR restore projects/Ideas 'archive/Ideas 2025')" "-> archive/Ideas 2025.md"
[ -f "$T/tr/archive/Ideas 2025.md" ] && ok "folder made for it" || bad "not restored to archive"
[ ! -d "$T/tr/.trash/projects" ] && ok "empty trash folders removed" || bad "projects left in .trash"
has   "restore by title, any case" "$($TR restore old)" "-> Old.md"
E=$($TR trash 2>&1); has "empty trash says so" "$E" "the trash is empty"
E=$($TR restore nope 2>&1); has "unknown name" "$E" "'nope' is not in the trash"
E=$($TR restore ../../etc/passwd 2>&1); has "no escaping the vault" "$E" "not in the trash"

# repeating tasks and routines
mkdir -p "$T/rp"
cat > "$T/rp/Life.md" <<'EOF2'
# Life
- [ ] Bedtime [remind:: 22:30] [repeat:: every day]
- [ ] Gym 🔁 mon, wed, fri [remind:: 17:30]
- [ ] Pay rent [due:: 2026-12-01] [repeat:: every month on the 1st]
- [ ] Plants 📅 2026-11-20 🔁 every 3 days ✅ 2026-11-17
- [ ] Haircut [due:: 2026-11-20] [repeat:: every 4 weeks when done]
- [ ] Fuzzy [due:: 2026-11-20] [repeat:: whenever]
EOF2
PV="./cnotes --vault $T/rp"
nowat() { CNOTES_NOW=$(date -d "$1" +%s) $PV done Life "$2"; }
K=$($PV tasks)
has   "routine listed"          "$K" "repeats   22:30             Life:2  Bedtime  (every day)"
has   "emoji rule parsed"       "$K" "Life:3  Gym  (mon, wed, fri)"
has   "unknown rule left alone" "$K" "Fuzzy [repeat:: whenever]"
[ "$(printf '%s\n' "$K" | tail -1 | cut -c1-7)" = "repeats" ] && ok "routines listed last" || bad "routine order"
has   "kind in --json"          "$($PV tasks --json)" '"repeat":"every day","kind":"routine"'
R=$(nowat "2026-11-29 12:00" 4)
has   "done reports next"       "$R" "done: Pay rent (next: 2027-01-01)"
has   "next occurrence added"   "$(sed -n 4p "$T/rp/Life.md")" "- [ ] Pay rent [due:: 2027-01-01] [repeat:: every month on the 1st]"
has   "original ticked, dated"  "$(sed -n 5p "$T/rp/Life.md")" "- [x] Pay rent [due:: 2026-12-01] [repeat:: every month on the 1st] ✅ 2026-11-29"
R=$(nowat "2026-11-29 12:00" 6)
has   "missed dates skipped"    "$R" "next: 2026-12-02"
has   "old done date dropped"   "$(sed -n 6p "$T/rp/Life.md")" "- [ ] Plants 📅 2026-12-02 🔁 every 3 days"
[ "$(sed -n 6p "$T/rp/Life.md")" = "- [ ] Plants 📅 2026-12-02 🔁 every 3 days" ] && ok "copy is clean" || bad "copy: $(sed -n 6p "$T/rp/Life.md")"
R=$(nowat "2026-11-29 12:00" 8)
has   "when done counts from today" "$R" "next: 2026-12-27"
E=$(nowat "2026-11-29 12:00" 2 2>&1); rc=$?
[ $rc -eq 1 ] && ok "routine not ticked off" || bad "routine done exit $rc"
has   "routine refusal says why" "$E" "is never ticked off"
R=$(nowat "2026-11-29 12:00" 10)
has   "unknown rule: plain done" "$R" "done: Fuzzy"
E=$($PV done Life 1 2>&1); has "no task on line" "$E" "no open task on line 1"
printf -- '- [ ] Windows 📅 2026-11-29 🔁 every week\r\n' > "$T/rp/Crlf.md"
CNOTES_NOW=$(date -d "2026-11-29 12:00" +%s) $PV done Crlf 1 >/dev/null
[ "$(tr -cd '\r' < "$T/rp/Crlf.md" | wc -c)" = 2 ] && ok "CRLF kept" || bad "CRLF: $(cat -A "$T/rp/Crlf.md")"
has   "weekly from due's weekday" "$(head -1 "$T/rp/Crlf.md")" "2026-12-06"
RV="./cnotes --vault $T/rp"
rm -rf "$T/state"
S=$(sched "2026-11-30 17:30:20")         # a Monday
[ "$S" = "cnotes reminder: 17:30" ] && ok "routine fires on its day" || bad "routine Monday: '$S'"
rm -rf "$T/state"
S=$(sched "2026-12-01 17:30:20")         # a Tuesday
[ -z "$S" ] && ok "routine silent on other days" || bad "routine Tuesday: '$S'"
S=$(sched "2026-12-01 22:30:20")
[ "$S" = "cnotes reminder: 22:30" ] && ok "daily routine fires" || bad "bedtime: '$S'"
rm -rf "$T/state"
S=$(sched "2026-11-30 08:00:30")
printf '%s\n' "$S" | grep -q "repeat\|Bedtime" && bad "routine in summary: '$S'" || ok "routines kept out of summary"

# reminder installer (writes unit files only; no systemd here)
U="$T/units"
E=$(PATH="$T/bin:$PATH" NO_SYSTEMCTL=1 UNIT_DIR="$U" BIN="$PWD/cnotes" VAULT="$T/k" \
    REMIND_AT=07:30 sh tools/reminder.sh install)
has "installer reports"         "$E" "every morning at 07:30"
has "timer every minute"        "$(cat "$U/cnotes-remind.timer")" "OnCalendar=*-*-* *:*:00"
has "service runs remind"       "$(cat "$U/cnotes-remind.service")" "ExecStart=\"$PWD/cnotes\" --vault \"$T/k\" remind --scheduled --at 07:30"
has "journal kept quiet"        "$(cat "$U/cnotes-remind.service")" "LogLevelMax=notice"
E=$(PATH="$T/bin:$PATH" NO_SYSTEMCTL=1 UNIT_DIR="$U" BIN="$PWD/cnotes" VAULT="$T/k" \
    sh tools/reminder.sh install)
has "default summary time"      "$E" "every morning at 08:00"
hasnt "no --at by default"      "$(cat "$U/cnotes-remind.service")" "--at"
E=$(PATH="$T/bin:$PATH" NO_SYSTEMCTL=1 UNIT_DIR="$U" BIN="$PWD/cnotes" VAULT="$T/k" \
    REMIND_AT=8am sh tools/reminder.sh install); rc=$?
[ $rc -ne 0 ] && ok "bad time refused" || bad "bad time accepted"
NO_SYSTEMCTL=1 UNIT_DIR="$U" sh tools/reminder.sh uninstall >/dev/null
[ ! -f "$U/cnotes-remind.timer" ] && ok "uninstall removes units" || bad "uninstall left units"

# ------------------------------------------------------------------ delete
cp -r sample-vault "$T/d"
DV="./cnotes --vault $T/d"
R=$($DV delete Ideas --dry-run)
has "delete dry-run report" "$R" "would move: Ideas -> .trash/Ideas.md (3 notes link to it)"
[ -f "$T/d/Ideas.md" ] && [ ! -d "$T/d/.trash" ] && ok "delete dry-run changes nothing" || bad "delete dry-run touched disk"
json "delete --json" "$($DV delete Ideas --dry-run --json)"
R=$($DV delete Ideas)
has "delete report" "$R" "moved: Ideas -> .trash/Ideas.md"
[ ! -f "$T/d/Ideas.md" ] && [ -f "$T/d/.trash/Ideas.md" ] && ok "note moved to .trash" || bad "note not in .trash"
hasnt "trash hidden from list" "$($DV list)" ".trash"
has "twin takes over [[Ideas]]" "$($DV backlinks archive/Ideas)" "Home"
printf '# Ideas again\n' > "$T/d/Ideas.md"
R=$($DV delete Ideas)
has "second delete gets a suffix" "$R" "-> .trash/Ideas 2.md"
[ -f "$T/d/.trash/Ideas 2.md" ] && [ -f "$T/d/.trash/Ideas.md" ] && ok "both deleted copies kept" || bad "trash copies"
$DV delete "projects/C Notes" >/dev/null
[ -f "$T/d/.trash/projects/C Notes.md" ] && ok "folder kept inside .trash" || bad "folder in .trash"
$DV delete Nope >/dev/null 2>&1; rc=$?
[ $rc -eq 1 ] && ok "delete missing note refused" || bad "delete missing note exit $rc"
printf 'delete_mode = permanent\n' > "$T/perm.conf"
R=$(CNOTES_CONFIG="$T/perm.conf" $DV delete Markdown)
has "permanent delete report" "$R" "deleted: Markdown"
[ ! -f "$T/d/Markdown.md" ] && [ ! -f "$T/d/.trash/Markdown.md" ] && ok "permanent delete removes file" || bad "permanent delete"
printf '{"trashOption": "none"}' > "$T/d/.obsidian/app.json"
has "Obsidian trashOption none" "$($DV config)" "delete_mode        permanent"
printf '{"trashOption": "local"}' > "$T/d/.obsidian/app.json"
has "Obsidian trashOption local" "$($DV config)" "delete_mode        trash"
printf 'delete_mode = shred\n' > "$T/badd.conf"
E=$(CNOTES_CONFIG="$T/badd.conf" $DV list 2>&1)
has "bad delete_mode reported" "$E" "delete_mode must be trash or permanent"
has "line numbers off by default" "$($DV config)" "line_numbers       off"
printf 'line_numbers = on\n' > "$T/ln.conf"
has "line_numbers = on" "$(CNOTES_CONFIG="$T/ln.conf" $DV config)" "line_numbers       on"
printf '{"showLineNumber": true}' > "$T/d/.obsidian/app.json"
has "Obsidian showLineNumber" "$($DV config)" "line_numbers       on"
printf '{}' > "$T/d/.obsidian/app.json"
printf 'line_numbers = maybe\n' > "$T/badln.conf"
has "bad line_numbers reported" "$(CNOTES_CONFIG="$T/badln.conf" $DV list 2>&1)" "line_numbers must be on or off"
# Markdown links: [shown](path.md) as links, backlinks, check and rename see them
ML="$T/ml"; mkdir -p "$ML/people" "$ML/projects"
printf '# Ann Lee\n## Contact\n' > "$ML/people/Ann Lee.md"
printf 'Ask [Ann](../people/Ann%%20Lee.md#Contact), [web](https://x.org) and [gone](Gone.md).\n' \
    > "$ML/projects/Plan.md"
MV="./cnotes --vault $ML"
has   "md: links"           "$($MV links projects/Plan)" "people/Ann Lee	people/Ann Lee"
hasnt "md: web addresses are not links" "$($MV links projects/Plan)" "x.org"
has   "md: backlinks"       "$($MV backlinks "Ann Lee")" "projects/Plan"
has   "md: check, as written" "$($MV check 2>&1)" "broken: projects/Plan:1: [gone](Gone.md)"
hasnt "md: a good one is not broken" "$($MV check 2>&1)" "Ann%20Lee"
has   "md: rename"          "$($MV rename "people/Ann Lee" "Ann Smith")" "(1 link in 1 note)"
has   "md: the address follows" "$(cat "$ML/projects/Plan.md")" "[Ann](../people/Ann%20Smith.md#Contact)"
printf '{"userIgnoreFilters": ["Archive/"]}' > "$T/d/.obsidian/app.json"
has "Obsidian's excluded files" "$($DV config)" "exclude            Archive/"
printf '{}' > "$T/d/.obsidian/app.json"
printf 'exclude = Old/\nexclude = /x$/\n' > "$T/ex.conf"
has "exclude given twice" "$(CNOTES_CONFIG="$T/ex.conf" $DV config)" "exclude            /x\$/"
has "auto_reload on by default" "$($DV config)" "auto_reload        on"
has "links are wikilinks by default" "$($DV config)" "link_style         wiki"
printf '{"useMarkdownLinks": true}' > "$T/d/.obsidian/app.json"
has "Obsidian's Markdown links setting" "$($DV config)" "link_style         markdown"
printf '{}' > "$T/d/.obsidian/app.json"
printf 'link_style = html\n' > "$T/badlink.conf"
has "bad link_style reported" "$(CNOTES_CONFIG="$T/badlink.conf" $DV list 2>&1)" "link_style must be wiki or markdown"
has "ssh settings shown" "$($DV config)" "ssh_folder         hosts"
printf 'ssh_record = sometimes\n' > "$T/badssh.conf"
has "bad ssh_record reported" "$(CNOTES_CONFIG="$T/badssh.conf" $DV list 2>&1)" "ssh_record must be on or off"

# the --json output keeps the shape docs/STABILITY.md promises
R=$(python3 tools/json_shape.py ./cnotes --check 2>&1) && ok "${R#json: }" || bad "$R"

# restore and done --json
J=$($DV new "Json restore" >/dev/null; $DV delete "Json restore" >/dev/null; $DV restore "Json restore" --json)
has "restore --json" "$J" 'Json restore.md","note":"'
has "restore --json: where it went" "$J" 'Json restore","dry_run":false}'
printf -- '- [ ] Pay rent [due:: 2026-12-01] [repeat:: every month on the 1st]\n' > "$T/d/Rent.md"
J=$($DV done Rent 1 --json)
has "done --json, with the next date" "$J" '"note":"Rent","line":1,"text":"Pay rent"'
has "done --json next" "$J" '"next":"2027-01-01"'

# _visit-end: the session's wrapper finishes the visit's heading as it ends
mkdir -p "$T/ve/hosts"
VE="./cnotes --vault $T/ve"
visit_end() {   # STATUS SECONDS-AGO PROTO: the host note's headings after it
    printf -- '---\nhost: web01\n---\n# web01\n\n## 2026-12-01 10:00\n\n## 2026-12-01 11:00\nnotes\n' \
        > "$T/ve/hosts/web01.md"
    CNOTES_VISIT_NOTE=hosts/web01 CNOTES_VISIT_HEADING="2026-12-01 11:00" \
        CNOTES_VISIT_T0=$((CNOTES_NOW - $2)) CNOTES_VISIT_PROTO=$3 $VE _visit-end "$1"
    grep '^## ' "$T/ve/hosts/web01.md" | tr '\n' '|'
}
end=$(date -d "@$CNOTES_NOW" +%H:%M)
R=$(visit_end 0 720 0)
has "_visit-end: the end time and length" "$R" "## 2026-12-01 11:00 – $end (12 min)|"
has "  only that visit's heading" "$R" "## 2026-12-01 10:00|## 2026-12-01 11:00 –"
has "  its notes stay" "$(cat "$T/ve/hosts/web01.md")" "notes"
has "_visit-end: Ctrl-C" "$(visit_end 130 4000 0)" "(1 h 6 min, stopped)"
has "_visit-end: ssh could not connect" "$(visit_end 255 20 0)" "## 2026-12-01 11:00 (could not connect)"
has "_visit-end: ssh lost the connection" "$(visit_end 255 600 0)" "(10 min, connection lost)"
has "_visit-end: telnet's own status" "$(visit_end 255 20 1)" "(under a minute, ended with status 255)"
has "_visit-end: any other status" "$(visit_end 137 90 0)" "(1 min, ended with status 137)"
printf -- '# web01\n\n## my own heading\n' > "$T/ve/hosts/web01.md"
CNOTES_VISIT_NOTE=hosts/web01 CNOTES_VISIT_HEADING="2026-12-01 11:00" CNOTES_VISIT_T0=0 \
    $VE _visit-end 0; rc=$?
has "_visit-end: a heading changed meanwhile is left alone" "$(cat "$T/ve/hosts/web01.md")" "## my own heading"
[ $rc -ne 0 ] && ok "  and says so in its status" || bad "  and says so in its status"
CNOTES_VISIT_NOTE=../outside CNOTES_VISIT_HEADING=x CNOTES_VISIT_T0=0 $VE _visit-end 0; rc=$?
[ $rc -ne 0 ] && ok "_visit-end: only notes in the vault" || bad "_visit-end: only notes in the vault"

echo; [ $fail -eq 0 ] && echo "cli: all tests passed" || echo "cli: $fail test(s) failed"
exit $fail
