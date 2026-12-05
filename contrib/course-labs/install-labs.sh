#!/usr/bin/env bash
# install-labs.sh: sets up cnotes and its two hands-on courses on this
# computer, step by step: checks the computer, builds and installs cnotes,
# gets the courses (from GitHub, or from git bundles you downloaded), and
# builds their virtual machines with each course's own lab/up.
#
#   bash install-labs.sh                 asks at each step
#   bash install-labs.sh --yes           takes the defaults (both labs)
#   bash install-labs.sh --labs ex200    one lab: ex200, nginx, both or none
#
# Options:
#   --dir DIR        where the courses go (default ~/courses)
#   --bundles DIR    where to look for downloaded *.bundle files (~/Downloads)
#   --no-cnotes      do not build or install cnotes
#   --no-up          get the courses, but do not build the machines
#   --verify         afterwards, run each course's --verify (long: it resets
#                    and reboots machines, an hour or more for EX200)
#
# Safe to run again: what is done already is skipped, a course already
# there is updated (git pull, or a fetch from its bundle), and lab/up only
# starts machines that exist. Fedora or RHEL (and its rebuilds), x86_64.
set -euo pipefail

GITHUB=https://github.com/rlaroseII
DIR=$HOME/courses
BUNDLES=$HOME/Downloads
YES=0 LABS='' DO_CNOTES=1 DO_UP=1 DO_VERIFY=0
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)

usage() { sed -n '2,22p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit "${1:-0}"; }
while [ $# -gt 0 ]; do
    case "$1" in
        --yes|-y) YES=1 ;;
        --labs) LABS=${2:?--labs needs ex200, nginx, both or none}; shift ;;
        --dir) DIR=${2:?--dir needs a folder}; shift ;;
        --bundles) BUNDLES=${2:?--bundles needs a folder}; shift ;;
        --no-cnotes) DO_CNOTES=0 ;;
        --no-up) DO_UP=0 ;;
        --verify) DO_VERIFY=1 ;;
        -h|--help) usage 0 ;;
        *) printf 'install-labs.sh: unknown option %s\n\n' "$1" >&2; usage 2 ;;
    esac
    shift
done

newest() {  # the newest file matching a glob pattern, or nothing
    local f best=''
    for f in $1; do
        [ -f "$f" ] || continue
        if [ -z "$best" ] || [ "$f" -nt "$best" ]; then best=$f; fi
    done
    printf '%s' "$best"
}
say()  { printf '\n== %s\n' "$*"; }
note() { printf '   %s\n' "$*"; }
die()  { printf '\ninstall-labs.sh: %s\n' "$*" >&2; exit 1; }
ask() {     # question, default (y or n): 0 for yes
    local q=$1 d=$2 a
    if [ "$YES" = 1 ] || [ ! -t 0 ]; then
        [ "$d" = y ]
        return
    fi
    if [ "$d" = y ]; then read -r -p "   $q [Y/n] " a; else read -r -p "   $q [y/N] " a; fi
    case "${a:-$d}" in [Yy]*) return 0 ;; *) return 1 ;; esac
}

# --- the computer ---------------------------------------------------------------
say "Checking this computer"
[ "$(uname -s)" = Linux ] || die "the labs need Linux (Fedora or RHEL)."
[ "$(uname -m)" = x86_64 ] || die "the labs' images are x86_64; this is $(uname -m)."
os=unknown
# shellcheck disable=SC1091
[ -r /etc/os-release ] && os=$(. /etc/os-release && echo "${ID:-unknown}")
case "$os" in
    fedora|rhel|almalinux|rocky|centos) note "system: $os" ;;
    *) note "system: $os (made for Fedora and RHEL: dnf may be missing)" ;;
esac
command -v dnf >/dev/null || die "dnf not found: this script installs packages with dnf."
if [ -e /dev/kvm ] || grep -Eqw 'vmx|svm' /proc/cpuinfo; then
    note "virtualization: yes"
else
    die "no hardware virtualization: turn on VT-x or AMD-V in the firmware settings, then run this again."
fi
mem_total=$(awk '/^MemTotal:/ { print int($2 / 1024) }' /proc/meminfo)
mem_free=$(awk '/^MemAvailable:/ { print int($2 / 1024) }' /proc/meminfo)
note "memory: $mem_total MiB, $mem_free MiB free"
mkdir -p "$DIR"
disk_free=$(df -P -BG /var | awk 'NR == 2 { gsub("G", "", $4); print $4 }')
note "disk free for the machines (/var): ${disk_free} GiB"
sudo -v || die "sudo is needed (to install packages and run libvirt)."

# EX200: server 2 GiB + infra 1 GiB; NGINX: lb 1 GiB + app 768 MiB
NEED_EX200=3584 NEED_NGINX=2304

# --- which labs -----------------------------------------------------------------
if [ -z "$LABS" ]; then
    LABS=both
    if [ "$YES" = 0 ] && [ -t 0 ]; then
        say "Which courses?"
        note "1) both (EX200/RHCSA and NGINX)   2) EX200 only   3) NGINX only   4) neither (cnotes only)"
        read -r -p "   choice [1] " c
        case "${c:-1}" in 1) LABS=both ;; 2) LABS=ex200 ;; 3) LABS=nginx ;; 4) LABS=none ;;
            *) die "no such choice: $c" ;; esac
    fi
fi
COURSES=()
case "$LABS" in
    both) COURSES=(ex200-practice nginx-practice) ;;
    ex200) COURSES=(ex200-practice) ;;
    nginx) COURSES=(nginx-practice) ;;
    none) ;;
    *) die "--labs: ex200, nginx, both or none, not $LABS" ;;
esac
need_disk=$(( ${#COURSES[@]} * 10 ))
[ "${#COURSES[@]}" = 0 ] || [ "$disk_free" -ge "$need_disk" ] ||
    note "warning: the labs want about $need_disk GiB under /var; $disk_free GiB is free."

# --- cnotes -----------------------------------------------------------------------
cnotes_ok() { command -v cnotes >/dev/null && cnotes --help 2>&1 | grep -q -- '--quiz'; }
if [ "$DO_CNOTES" = 1 ]; then
    say "cnotes"
    if cnotes_ok && ! ask "cnotes is installed ($(command -v cnotes)). Build and install it again?" n; then
        note "kept the installed cnotes"
    else
        src=
        if [ -f "$HERE/../../Makefile" ] && [ -f "$HERE/../../src/course.c" ]; then
            src=$(cd "$HERE/../.." && pwd)
        else
            src=$DIR/cnotes
            b=$(newest "$BUNDLES/cnotes*.bundle")
            if [ -d "$src/.git" ]; then
                git -C "$src" pull -q --ff-only || note "(could not update $src: building it as it is)"
            elif [ -n "$b" ]; then
                git clone -q "$b" "$src"
            else
                git clone -q "$GITHUB/cnotes" "$src"
            fi
        fi
        note "source: $src"
        missing=()
        for p in gcc make ncurses-devel git; do rpm -q "$p" >/dev/null 2>&1 || missing+=("$p"); done
        if [ "${#missing[@]}" -gt 0 ]; then
            note "installing ${missing[*]}"
            sudo dnf -y -q install "${missing[@]}" >/dev/null
        fi
        make -s -C "$src" >/dev/null
        sudo make -s -C "$src" install >/dev/null
        hash -r
        cnotes_ok || die "the cnotes now installed ($(command -v cnotes || echo none)) has no course support: is $src older than the course packs?"
        note "installed: $(command -v cnotes)"
    fi
else
    cnotes_ok || note "warning: no cnotes with course support found (--no-cnotes)."
fi

# --- the courses -------------------------------------------------------------------
for c in "${COURSES[@]}"; do
    say "The course $c"
    d=$DIR/$c
    b=$(newest "$BUNDLES/$c*.bundle")
    if [ -d "$d/.git" ]; then
        if [ -n "$b" ] && ! git -C "$d" remote get-url origin 2>/dev/null | grep -q '^http'; then
            if git -C "$d" pull -q --ff-only "$b" HEAD 2>/dev/null; then note "updated from $b"
            else note "(could not update from $b: kept as it is)"; fi
        else
            if git -C "$d" pull -q --ff-only 2>/dev/null; then note "updated"
            else note "(could not update: kept as it is)"; fi
        fi
    elif [ -n "$b" ]; then
        git clone -q "$b" "$d"
        note "from $b"
    else
        git clone -q "$GITHUB/$c" "$d" || die "could not clone $GITHUB/$c (or find $BUNDLES/$c.bundle)."
        note "from $GITHUB/$c"
    fi
    note "in $d"
done

# --- the machines ----------------------------------------------------------------
domains() {
    case "$1" in ex200-practice) echo "server infra" ;; nginx-practice) echo "nginx-lb nginx-app" ;; esac
}
need() { case "$1" in ex200-practice) echo $NEED_EX200 ;; nginx-practice) echo $NEED_NGINX ;; esac; }
virsh_() { virsh -q -c qemu:///system "$@" 2>/dev/null || sudo virsh -q -c qemu:///system "$@"; }

if [ "$DO_UP" = 1 ] && [ "${#COURSES[@]}" -gt 0 ]; then
    built=()
    for c in "${COURSES[@]}"; do
        say "The lab for $c"
        if ! ask "Build (or start) its machines now? The first time takes 10 to 15 minutes." y; then
            note "skipped: later, run lab/up in $DIR/$c"
            continue
        fi
        # not enough memory for this lab beside one built before: shut that one down
        free=$(awk '/^MemAvailable:/ { print int($2 / 1024) }' /proc/meminfo)
        if [ "${#built[@]}" -gt 0 ] && [ "$free" -lt "$(need "$c")" ]; then
            for p in "${built[@]}"; do
                note "$free MiB free: shutting down $p's machines to make room (lab/up there starts them again)"
                for m in $(domains "$p"); do virsh_ shutdown "$m" >/dev/null || true; done
            done
            sleep 20
        fi
        (cd "$DIR/$c" && bash lab/up) || die "lab/up failed for $c: its message above says why. Fix that and run this again."
        built+=("$c")
    done
fi

# --- check them ------------------------------------------------------------------
if [ "$DO_VERIFY" = 1 ]; then
    for c in "${COURSES[@]}"; do
        say "Verifying $c (every lesson's checks against its solutions)"
        if [ ! -t 0 ]; then
            note "skipped: --verify asks you to agree to the course first, so it needs a terminal"
            continue
        fi
        cnotes course "$DIR/$c" --verify || note "some checks failed: the list above says which."
    done
fi

say "Done"
for c in "${COURSES[@]}"; do
    note "cnotes course $DIR/$c          the lessons (it asks you to agree once)"
    note "cnotes course $DIR/$c --quiz   a practice exam"
done
[ "${#COURSES[@]}" -gt 0 ] || note "cnotes is ready: cnotes --help"
note "The machines keep running after you leave cnotes; each course's lab/up starts them again after a restart."
