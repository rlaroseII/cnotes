#!/bin/sh
# Builds the Ubuntu source packages for a Launchpad PPA, one per Ubuntu
# release, from a release tarball (make dist):
#
#   tools/ppa_source.sh cnotes-1.0.0.tar.gz OUTDIR noble resolute ...
#
# Each is version VERSION+ppaN~SERIES1 (N: $PPA_REVISION, default 1: raise
# it to upload the same version again): after VERSION itself, and before
# the next version. The changelog entry
# names $DEBFULLNAME <$DEBEMAIL>, which must be the Launchpad account that
# signs the upload. With $PPA_KEY (a GPG key id) the packages are signed,
# ready for `dput ppa:OWNER/cnotes OUTDIR/*_source.changes`; without it they
# are left unsigned, for a test build (dpkg-source -x, dpkg-buildpackage).
set -eu
tarball=$1
out=$2
shift 2
[ $# -gt 0 ] || { echo "usage: $0 TARBALL OUTDIR SERIES..." >&2; exit 2; }
: "${DEBFULLNAME:=Richard Joseph Larose Jr.}"
: "${DEBEMAIL:=rlaroseII@users.noreply.github.com}"
rev=${PPA_REVISION:-1}

mkdir -p "$out"
out=$(cd "$out" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
tar xzf "$tarball" -C "$work"
src=$(find "$work" -mindepth 1 -maxdepth 1 -type d -name 'cnotes-*' | head -n 1)
[ -n "$src" ] || { echo "no cnotes-* folder in $tarball" >&2; exit 1; }
version=${src##*/cnotes-}
stamp=$(date -R)

for series in "$@"; do
    v="$version+ppa$rev~${series}1"
    dir="$work/cnotes-$v"
    rm -rf "$dir"
    cp -a "$src" "$dir"
    cp -a "$dir/packaging/debian" "$dir/debian"
    {
        printf 'cnotes (%s) %s; urgency=medium\n\n' "$v" "$series"
        printf '  * cnotes %s for Ubuntu %s; see CHANGELOG.md.\n\n' "$version" "$series"
        printf ' -- %s <%s>  %s\n\n' "$DEBFULLNAME" "$DEBEMAIL" "$stamp"
        cat "$dir/packaging/debian/changelog"
    } > "$dir/debian/changelog"
    if [ -n "${PPA_KEY:-}" ]; then
        sign="-k$PPA_KEY"
    else
        sign="-us -uc"
    fi
    # -S: source only (Launchpad builds the binaries); -d: its build
    # dependencies need not be installed here
    # shellcheck disable=SC2086
    (cd "$dir" && dpkg-buildpackage -S -d $sign)
    for f in "$work"/cnotes_"$v"*; do
        mv "$f" "$out/"
    done
    echo "built: $out/cnotes_${v}_source.changes"
done
