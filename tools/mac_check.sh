#!/bin/sh
# Does every source file still compile for macOS? Asked on Linux, with zig's
# C compiler (it has macOS's own headers): pip install ziglang. GitHub's Macs
# are often not to be had, and cnotes did not compile there for five days
# without anybody seeing it. Compiling only: the tests still need a Mac.
cd "$(dirname "$0")/.." || exit 1
if command -v zig >/dev/null 2>&1; then
    zig=zig
elif python3 -m ziglang version >/dev/null 2>&1; then
    zig='python3 -m ziglang'
else
    echo "mac: zig not installed (pip install ziglang)"
    exit 2
fi
T=$(mktemp -d) || exit 1
trap 'rm -rf "$T"' EXIT
mkdir "$T/include"      # ncurses's headers from here (Homebrew's are the same); none of Linux's others
for d in /usr/include /usr/include/ncursesw; do
    for h in curses.h ncurses.h ncurses_dll.h unctrl.h; do
        [ -f "$d/$h" ] && cp -L "$d/$h" "$T/include/"
    done
done
bad=0
for f in src/*.c tests/unit.c tests/fuzz.c; do
    if ! $zig cc -target aarch64-macos -std=c11 -Wall -Wextra -Wpedantic -Werror -O2 \
            -D_POSIX_C_SOURCE=200809L -D_DARWIN_C_SOURCE -DCNOTES_SYSCONFDIR='"/etc"' \
            -Isrc -I"$T/include" -c "$f" -o "$T/o.o" >"$T/said" 2>&1; then
        echo "FAIL $f does not compile for macOS"
        grep -E 'error:' "$T/said" | head -n 5 | sed 's/^/      /'
        bad=$((bad + 1))
    fi
done
[ $bad -eq 0 ] && echo "mac: every file compiles for macOS" || echo "mac: $bad file(s) do not compile"
[ $bad -eq 0 ]
