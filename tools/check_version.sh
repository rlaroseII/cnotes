#!/bin/sh
# Every place that names cnotes's version must agree with src/main.c.
# With a tag (tools/check_version.sh v1.0.0), it must match too.
# Run by make dist, CI and the release workflow.
cd "$(dirname "$0")/.." || exit 1
v=$(sed -n 's/^#define VERSION "\(.*\)"/\1/p' src/main.c)
fail=0
check() {   # what, the version found there
    if [ "$2" != "$v" ]; then
        echo "version: $1 says '$2', src/main.c says '$v'"
        fail=1
    fi
}
check "cnotes.1 (.TH)"               "$(sed -n 's/^\.TH CNOTES 1 "[^"]*" "cnotes \([^"]*\)".*/\1/p' cnotes.1)"
check "packaging/rpm/cnotes.spec"     "$(sed -n 's/^Version: *//p' packaging/rpm/cnotes.spec)"
check "packaging/debian/changelog"    "$(sed -n '1s/^cnotes (\([^)-]*\)).*/\1/p' packaging/debian/changelog)"
check "packaging/arch/PKGBUILD"       "$(sed -n 's/^pkgver=//p' packaging/arch/PKGBUILD)"
check "packaging/homebrew/cnotes.rb"  "$(sed -n 's|.*/tags/v\([^"]*\)\.tar\.gz".*|\1|p' packaging/homebrew/cnotes.rb)"
grep -q "^## \[$v\]" CHANGELOG.md || { echo "version: CHANGELOG.md has no '## [$v]' section"; fail=1; }
if [ -n "${1:-}" ] && [ "$1" != "v$v" ]; then
    echo "version: the tag is '$1', src/main.c says '$v'"
    fail=1
fi
[ $fail -eq 0 ] && echo "version $v: everywhere the same"
exit $fail
