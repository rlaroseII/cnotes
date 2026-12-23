#!/bin/sh
# Every test there is, one after the other; one that fails does not stop the
# rest. CI runs this, and so should you before a patch goes out:
#
#     make check                     all of them (about 25 minutes)
#     sh tests/all.sh help patches   only these: tests/test_help.py, ...
#
# A suite is found by its file's name (tests/test_*.py, tests/drive_tui.py),
# so a new one cannot be forgotten here. It is ok, failed or skipped (what it
# needs is not installed: it says what). Whole outputs: in $CNOTES_TEST_LOGS,
# or a folder named at the end. The exit status is 1 if anything failed.
cd "$(dirname "$0")/.." || exit 1
logs=${CNOTES_TEST_LOGS:-}
[ -n "$logs" ] || logs=$(mktemp -d "${TMPDIR:-/tmp}/cnotes-tests.XXXXXX") || exit 1
mkdir -p "$logs" || exit 1
limit=
command -v timeout >/dev/null 2>&1 && limit='timeout 2400'
failed='' skipped='' n=0

run() { # NAME COMMAND...
    name=$1; shift
    start=$(date +%s)
    log=$logs/$name.log
    $limit "$@" >"$log" 2>&1 </dev/null
    rc=$?
    took=$(($(date +%s) - start))
    last=$(grep . "$log" | tail -n 1 | cut -c1-90)
    n=$((n + 1))
    state=ok
    if [ $rc -ne 0 ]; then
        state=FAIL
        failed="$failed $name"
    elif printf '%s\n' "$last" | grep -q 'skipped$'; then
        state=skip
        skipped="$skipped $name"
    fi
    printf '%-4s  %-12s %4ss  %s\n' "$state" "$name" "$took" "$last"
    # part of a suite that could not run is said too: green is not all of it
    [ $state = skip ] || grep -E '^[ (]|^ok +\(' "$log" | grep 'skipped)' | cut -c1-120 | sed 's/^/                          /'
    if [ $rc -ne 0 ]; then
        [ $rc -ne 124 ] || echo "      stopped: it took more than 40 minutes"
        grep -E '^FAIL|: error:|^Traceback|Error:|ERROR: ' "$log" | cut -c1-600 | head -n 12 | sed 's/^/      /'
    fi
    if [ -n "${GITHUB_ACTIONS:-}" ]; then   # the whole output, folded; what failed, on the run's page
        echo "::group::$name: the whole output"
        cat "$log"
        echo "::endgroup::"
        [ $rc -eq 0 ] || echo "::error title=$name::$(grep -E '^FAIL|: error:|Error:' "$log" | head -n 1 | cut -c1-300)"
    fi
}

names=$*
if [ -z "$names" ]; then
    names="core drive_tui"
    for f in tests/test_*.py; do
        f=${f#tests/test_}
        [ "$f" = guide.py ] || names="$names ${f%.py}"
    done
    names="$names cards lesson_vault versions guide"    # the guide's steps build cnotes again, without the test hooks: last
fi
echo "building cnotes with the sanitizers; outputs are kept in $logs"
if ! make debug >"$logs/build.log" 2>&1; then
    grep -E 'error|Error' "$logs/build.log" | head -n 20
    echo "it does not build"
    exit 1
fi
for name in $names; do
    case $name in
        core)         run core make test ;;
        drive_tui)    run drive_tui python3 tests/drive_tui.py ;;
        cards)        run cards python3 tools/help_cards.py --check ;;
        lesson_vault) run lesson_vault python3 tools/tutorial_vault.py --check ;;
        versions)     run versions sh tools/check_version.sh ;;
        *)  if [ -f "tests/test_$name.py" ]; then
                run "$name" python3 "tests/test_$name.py"
            else
                echo "FAIL  $name: there is no tests/test_$name.py"
                failed="$failed $name"
            fi ;;
    esac
done
echo
[ -z "$skipped" ] || echo "skipped, for want of what they need:$skipped"
if [ -n "$failed" ]; then
    echo "failed:$failed (outputs in $logs)"
    exit 1
fi
echo "all $n passed$([ -z "$skipped" ] || echo ' or were skipped')"
