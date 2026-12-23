/*
 * The security updates a machine waits for (patches.h says how).
 */
#define _XOPEN_SOURCE 700
#include "patches.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* KEY<tab>VALUE lines, then $OK if it could read what it reads. */
#define P "exec 2>/dev/null; p() { printf '%s\\t%s\\n' \"$1\" \"$2\"; }; "
/* dnf 4 says "ID Critical/Sec. NEVRA", dnf 5 "ID security Critical NEVRA DATE
 * TIME". (Not its --json: dnf 5.4 puts the type where the severity goes.) */
#define ROWS "$2 ~ /\\/Sec\\.$/ && NF >= 3 {s = $2; sub(/\\/Sec\\.$/, \"\", s); print \"adv \" $1 \" \" $3 \"\\t\" s} " \
             "$2 == \"security\" && NF >= 4 {print \"adv \" $1 \" \" $4 \"\\t\" $3}"
#define DPKG "[ -f /var/lib/dpkg/status ] && command -v apt-get >/dev/null"
static const IrPiece ALL[] = {
    { "refresh", "new package lists", 1,
      P "if " DPKG "; then if [ \"$(id -u)\" != 0 ]; then p refresh 'apt-get update needs root (--sudo)'; "
      "else o=$(apt-get -q update 2>&1); r=$?; e=$(printf '%s\\n' \"$o\" | grep -E '^(E:|W: Failed)' | head -n 1 | cut -c1-250); "
      "[ $r = 0 ] && [ -z \"$e\" ] || p refresh \"${e:-apt-get stopped with exit $r}\"; fi; "
      "else o=$(dnf makecache --refresh 2>&1); r=$?; "
      "[ $r = 0 ] || { e=$(printf '%s\\n' \"$o\" | grep -E '^Error|[Ff]ailed' | tail -n 1 | cut -c1-250); "
      "p refresh \"${e:-dnf stopped with exit $r}\"; }; fi; echo \"$OK\"" },
    { "system", "which system it is", 0,
      P "( . /etc/os-release; p name \"$PRETTY_NAME\" ); echo \"$OK\"" },
    { "dnf", "what dnf's advisories say", 0,
      P "if " DPKG " || ! command -v dnf >/dev/null; then p there no; echo \"$OK\"; exit 0; fi; p there yes; "
      /* a list of repositories only root may read: dnf 4 goes on without, and
       * does not say so */
      "for f in /etc/yum.repos.d/*.repo /etc/distro.repos.d/*.repo; do [ ! -e \"$f\" ] || [ -r \"$f\" ] || "
      "p \"skipped ${f##*/}\" ''; done; set -f; "
      /* what is locked or excluded is not in dnf's lists: a critical update
       * would be missing, without a word. So: with those too. */
      "case \"$(dnf --version | head -n 1)\" in dnf5*) x='--setopt=disable_excludes=*';; "
      "*) x='--disableexcludes=all --disableplugin=versionlock';; esac; s=; "
      "o=$(dnf $x updateinfo list --updates --security 2>&1); r=$?; "
      "if [ $r != 0 ]; then e=$(printf '%s\\n' \"$o\" | grep -E '^Error|[Ff]ailed' | tail -n 1 | cut -c1-300); "
      "[ -n \"$e\" ] || e=$(printf '%s\\n' \"$o\" | grep . | tail -n 1 | cut -c1-300); "
      "p problem \"${e:-dnf stopped with exit $r}\"; "
      /* one repository that is not there is not to hide what the others say */
      "s='--setopt=*.skip_if_unavailable=1'; o=$(dnf $x $s updateinfo list --updates --security 2>&1) || "
      "{ echo \"$OK\"; exit 0; }; fi; "
      /* (-q would not say which repositories it went on without) */
      "printf '%s\\n' \"$o\" | awk '/^Ignoring repositories: / {sub(/^Ignoring repositories: /, \"\"); "
      "print \"skipped \" $0 \"\\t\"} /^Warning: failed loading / {sub(/^[^\\047]*\\047/, \"\"); sub(/\\047.*/, \"\"); "
      "sub(/.*\\//, \"\"); print \"skipped \" $0 \"\\t\"} /^ *[^ ].*%.*\\|/ {l = $1} "
      "/^>>> Usable URL not found/ && l != \"\" {print \"skipped \" l \"\\t\"; l = \"\"}' | sort -u; "
      "printf '%s\\n' \"$o\" | awk '" ROWS "'; "
      "q=\"dnf -q -C $s\"; p repos \"$($q repolist --enabled | awk 'NR > 1 && NF' | wc -l)\"; "
      /* the CVEs an advisory names anywhere: Fedora's have them only in the
       * titles of its bugs, so --with-cve lists none there */
      "$q $x updateinfo info --updates --security | awk '/^=====/ {id = \"\"} /^Name +: / || /^ *Update ID: / {id = $NF} "
      "id != \"\" {while (match($0, /CVE-[0-9]+-[0-9]+/)) {c = id \"\\t\" substr($0, RSTART, RLENGTH); "
      "if (!s[c]++) print \"cve \" c; $0 = substr($0, RSTART + RLENGTH)}}'; "
      "t=$($q $x repoquery --upgrades --latest-limit=1 --qf '%{name} %{evr} %{repoid}\\n') && p looked yes; "
      "printf '%s\\n' \"$t\" | awk 'NF == 3 {print \"to \" $1 \"\\t\" $2 \" \" $3}'; "
      "$q repoquery --upgrades --latest-limit=1 --qf '%{name}\\n' | awk 'NF == 1 {print \"can \" $1 \"\\tyes\"}'; "
      /* what has an advisory of any kind: the rest may be for security too */
      "$q $x updateinfo list --updates | awk 'NF == 3 {print \"any \" $3 \"\\tyes\"} NF == 6 {print \"any \" $4 \"\\tyes\"}'; "
      "echo \"$OK\"" },
    { "rpm", "what is installed", 0,
      P "[ -f /var/lib/dpkg/status ] && exit 0; command -v rpm >/dev/null || exit 0; "
      "rpm -qa --qf 'is %{NAME}\\t%{EVR} %{SOURCERPM} %{INSTALLTIME}\\n'; echo \"$OK\"" },
    { "apt", "what apt would install, and what is from the security archive", 0,
      P "if ! { " DPKG "; }; then p there no; echo \"$OK\"; exit 0; fi; p there yes; "
      "set -- /var/lib/apt/lists/*_Packages*; [ -e \"$1\" ] || "
      "{ p problem 'it has no package lists (apt-get update gets them)'; echo \"$OK\"; exit 0; }; "
      "apt-cache policy | grep -q '[Ss]ecurity' || "
      "{ p problem 'no security archive is among its sources'; echo \"$OK\"; exit 0; }; "
      "t=$(stat -c %Y /var/lib/apt/lists /var/lib/apt/lists/partial /var/lib/apt/periodic/update-success-stamp | "
      "sort -n | tail -n 1); p age $(($(date +%s) - ${t:-0})); "
      "o=$(apt-get -s -q --ignore-hold -o Debug::NoLocking=1 dist-upgrade 2>&1) || "
      "{ p problem \"$(printf '%s\\n' \"$o\" | grep '^E:' | head -n 1 | cut -c1-300)\"; echo \"$OK\"; exit 0; }; "
      "u=$(printf '%s\\n' \"$o\" | awk '$1 == \"Inst\" && $3 ~ /^\\[/ {v = $3; gsub(/[][]/, \"\", v); n = $4; "
      "sub(/^\\(/, \"\", n); print $2, v, n, (index($0, \"ecurity\") ? 1 : 0)}'); "
      "[ -n \"$u\" ] || { echo \"$OK\"; exit 0; }; "
      "printf '%s\\n' \"$u\" | awk '{sub(/:.*/, \"\", $1); print \"to \" $1 \"\\t\" $3 \" \" $2}'; "
      "for h in $(apt-mark showhold); do p \"held ${h%%:*}\" yes; done; "
      /* a fix may wait in the security archive though what apt would install
       * is a later version from another one */
      "s=$({ printf '%s\\n' \"$u\" | awk '$4 == 1 {print $1}'; "
      "apt-cache madison $(printf '%s\\n' \"$u\" | awk '{print $1}') | awk -F ' *[|] *' '$3 ~ /security/ "
      "{sub(/^ */, \"\", $1); print $1, $2}' | sort -u | while read -r n v; do "
      "w=$(printf '%s\\n' \"$u\" | awk -v n=\"$n\" '$1 == n {print $2; exit}'); "
      "[ -n \"$w\" ] && dpkg --compare-versions \"$v\" gt \"$w\" && echo \"$n\"; done; } | sort -u); "
      "[ -n \"$s\" ] || { echo \"$OK\"; exit 0; }; "
      "q=$(dpkg-query -W -f '${source:Package} ${source:Version} ${Package}\\n' $s | sort -u); "
      "printf '%s\\n' \"$q\" | awk '{print \"sec \" $3 \"\\t\" $1}'; "
      /* the CVEs: what each changelog says above the version that is there.
       * All in one go; one it cannot get stops the rest, so again without */
      "q=$(printf '%s\\n' \"$q\" | sort -u -k1,1); for i in 1 2 3; do "
      "r=$({ printf '%s\\n' \"$q\"; echo =; timeout 180 apt-get -q -o Acquire::Retries=0 "
      "-o Acquire::http::Timeout=20 -o Acquire::https::Timeout=20 changelog $(printf '%s\\n' \"$q\" | awk '{print $3}') 2>&1; } | "
      "awk '!b {if ($0 == \"=\") b = 1; else v[$1] = $2; next} "
      "match($0, /Changelog unavailable for [^= ]+=/) {print \"drop \" substr($0, RSTART + 26, RLENGTH - 27); next} "
      "/^[a-z0-9][a-z0-9.+-]* \\(/ {n = $1; x = $2; gsub(/[()]/, \"\", x); "
      "if (n != s && (n in v) && !(n in d)) {s = n; d[n] = 1; k = 0; split(\"\", c)} "
      "if (s != \"\" && !k && x == v[s]) {k = 1; for (i in c) print \"cve \" s \"\\t\" i}} "
      "s != \"\" && !k {while (match($0, /CVE-[0-9]+-[0-9]+/)) {c[substr($0, RSTART, RLENGTH)] = 1; "
      "$0 = substr($0, RSTART + RLENGTH)}}'); "
      "case \"$r\" in *'drop '*) ;; *) printf '%s\\n' \"$r\"; break;; esac; "
      "q=$({ printf '%s\\n' \"$r\"; echo =; printf '%s\\n' \"$q\"; } | awk '$0 == \"=\" {b = 1; next} "
      "!b && $1 == \"drop\" {d[$2] = 1} b && !($1 in d)'); [ -n \"$q\" ] || break; done; echo \"$OK\"" },
    { "running", "what waits for a restart", 0,
      P "grep -qi microsoft /proc/version && { p guest wsl; echo \"$OK\"; exit 0; }; "
      "g=$(systemd-detect-virt -c) && [ \"$g\" != none ] && { p guest \"$g\"; echo \"$OK\"; exit 0; }; "
      "r=$(uname -r); p kernel \"$r\"; "
      "if " DPKG "; then "
      "[ -e /run/reboot-required ] && p asks \"$(sort -u /run/reboot-required.pkgs | head -n 5 | tr '\\n' ' ') \"; "
      "[ -e /boot/vmlinuz-$r ] && n=$(ls /boot/vmlinuz-* | sed 's/.*vmlinuz-//' | grep -v rescue | sort -V | tail -n 1) && "
      "[ \"$n\" != \"$r\" ] && p newer \"$n\"; "
      "else for f in /lib/modules/*/vmlinuz; do v=${f%/vmlinuz}; echo \"$(rpm -qf --qf '%{INSTALLTIME}\\n' \"$f\" | head -n 1)\" "
      "\"${v##*/}\"; done | sort -n | awk -v r=\"$r\" '{x = $2; y = r; sub(/^[^+]*/, \"\", x); sub(/^[^+]*/, \"\", y)} "
      "NF == 2 && $1 ~ /^[0-9]+$/ && x == y {v = $2; if (v == r) s = 1} END {if (s && v != r) print \"newer\\t\" v}'; "
      /* (as dnf needs-restarting -r does, which is not always there) */
      "b=$(awk '$1 == \"btime\" {print $2}' /proc/stat); [ -n \"$b\" ] && "
      "rpm -q glibc openssl-libs systemd dbus-broker linux-firmware --qf '%{INSTALLTIME} %{NAME}\\n' | "
      "awk -v b=\"$b\" '$1 ~ /^[0-9]+$/ && NF == 2 && $1 > b + 0 && !s[$2]++ {print \"since \" $2 \"\\tyes\"}'; fi; "
      "echo \"$OK\"" },
    { "id", "who asked", 0, IR_ID },
    { NULL, NULL, 0, NULL },
};
#undef P
#undef ROWS
#undef DPKG

const IrPiece *pt_pieces(int refresh)
{
    return refresh ? ALL : ALL + 1;
}

const char *pt_level(int level)
{
    static const char *const names[] = { "critical", "important", "moderate", "low", "not rated" };
    return level >= 0 && level < PT_LEVELS ? names[level] : "not rated";
}

/* --- putting it together ------------------------------------------------- */

/* A package's name, a version, an advisory: letters, digits and what those
 * are made of. The machine's words go in tables and files as they are, so
 * nothing else does. */
static int plain(const char *s)
{
    size_t n = strlen(s);
    return n && n <= 160 &&
           strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+._:~^%-") == n;
}

static int level_of(const char *s)
{
    static const struct { const char *word; int level; } words[] = {
        { "critical", PT_CRITICAL }, { "urgent", PT_CRITICAL }, { "important", PT_IMPORTANT },
        { "high", PT_IMPORTANT }, { "moderate", PT_MODERATE }, { "medium", PT_MODERATE }, { "low", PT_LOW },
    };
    char low[20];
    size_t n = 0;
    for (; s[n] && n + 1 < sizeof low; n++)
        low[n] = (char)(s[n] >= 'A' && s[n] <= 'Z' ? s[n] + 32 : s[n]);
    low[n] = '\0';
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++)
        if (!strcmp(low, words[i].word))
            return words[i].level;
    return PT_UNRATED;
}

static PtUpdate *update_of(Patches *p, const char *source)
{
    for (size_t i = 0; i < p->len; i++)
        if (!strcmp(p->items[i].source, source))
            return &p->items[i];
    if (p->len == p->cap) {
        p->cap = p->cap ? p->cap * 2 : 16;
        p->items = xrealloc(p->items, p->cap * sizeof *p->items);
    }
    PtUpdate *u = &p->items[p->len++];
    memset(u, 0, sizeof *u);
    u->level = PT_UNRATED;
    u->source = xstrdup(source);
    u->from = xstrdup("");
    u->to = xstrdup("");
    return u;
}

static void put(char **where, const char *s)
{
    free(*where);
    *where = xstrdup(s);
}

static void once(StrVec *v, const char *s)
{
    for (size_t i = 0; i < v->len; i++)
        if (!strcmp(v->items[i], s))
            return;
    sv_push(v, xstrdup(s));
}

/* name-[epoch:]version-release.arch: the name, in place. */
static int name_of(char *nevra)
{
    char *dot = strrchr(nevra, '.');
    if (!dot)
        return -1;
    *dot = '\0';
    for (int k = 0; k < 2; k++) {
        char *d = strrchr(nevra, '-');
        if (!d || d == nevra)
            return -1;
        *d = '\0';
    }
    return 0;
}

/* What is installed: a name with its version and its source package. */
typedef struct {
    char *name, *evr, *source;
    long long when;         /* (of two kernels, the one put there last counts) */
} Rpm;
typedef struct {
    Rpm *items;
    size_t len, cap;
} Rpms;

static int by_name(const void *a, const void *b)
{
    const Rpm *x = a, *y = b;
    int d = strcmp(x->name, y->name);
    return d ? d : (x->when > y->when) - (x->when < y->when);
}

static void rpms_read(const char *text, Rpms *r)
{
    IrFact f = { text, NULL, NULL, NULL };
    while (ir_fact_next(&f)) {
        if (strncmp(f.key, "is ", 3) != 0 || !plain(f.key + 3))
            continue;
        char *val = xstrdup(f.val), *src = strchr(val, ' ');
        if (src)
            *src++ = '\0';
        char *when = src ? strchr(src, ' ') : NULL;
        if (when)
            *when++ = '\0';
        if (src && plain(val)) {
            if (r->len == r->cap) {
                r->cap = r->cap ? r->cap * 2 : 512;
                r->items = xrealloc(r->items, r->cap * sizeof *r->items);
            }
            /* openssl-3.2.2-6.el10.src.rpm: openssl */
            char *s = xstrdup(src);
            size_t n = strlen(s);
            if (n > 4 && !strcmp(s + n - 4, ".rpm"))
                s[n - 4] = '\0';
            if (name_of(s) != 0 || !plain(s))
                put(&s, f.key + 3);
            r->items[r->len].name = xstrdup(f.key + 3);
            r->items[r->len].evr = xstrdup(val);
            r->items[r->len].when = when ? strtoll(when, NULL, 10) : 0;
            r->items[r->len++].source = s;
        }
        free(val);
    }
    if (r->len)
        qsort(r->items, r->len, sizeof *r->items, by_name);
}

/* The last of that name. */
static const Rpm *rpm_of(const Rpms *r, const char *name)
{
    size_t lo = 0, hi = r->len;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (strcmp(r->items[mid].name, name) <= 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo && !strcmp(r->items[lo - 1].name, name) ? &r->items[lo - 1] : NULL;
}

static int by_level(const void *x, const void *y)
{
    const PtUpdate *a = x, *b = y;
    return a->level != b->level ? (a->level < b->level ? -1 : 1) : strcmp(a->source, b->source);
}

static int by_text(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* `one` after what is in `list`, if it is not there: only what a
 * repository's name is made of. */
static void name_it(char *list, size_t n, const char *one)
{
    char t[120];
    size_t l = strlen(list);
    snprintf(t, sizeof t, "%.110s", one);
    for (char *c = t; *c; c++)
        if (!strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._:, -", *c))
            *c = '?';
    if (!strstr(list, t))
        snprintf(list + l, n - l, "%s%s", l ? ", " : "", t);
}

static void judge_dnf(Patches *p, const IrParts *parts, const char *s)
{
    const char *have = ir_text(parts, "rpm");
    Rpms rpms = {0};
    if (have)
        rpms_read(have, &rpms);
    StrVec others = {0}, counted = {0}, silent = {0}, any = {0}, said = {0};
    IrFact f = { s, NULL, NULL, NULL };
    while (ir_fact_next(&f)) {
        if (!strncmp(f.key, "skipped ", 8))
            name_it(p->skipped, sizeof p->skipped, f.key + 8);
        if (!strncmp(f.key, "any ", 4)) {   /* (without its architecture) */
            char *one = xstrdup(f.key + 4), *dot = strrchr(one, '.');
            if (dot)
                *dot = '\0';
            sv_push(&any, one);
        }
        if (!strncmp(f.key, "cve ", 4)) {   /* (after the advisories) */
            char up[24];
            for (size_t i = 0; i < p->len && pt_cve(f.val, up, sizeof up); i++)
                if (sv_has_i(&p->items[i].advisories, f.key + 4))
                    once(&p->items[i].cves, up);
        }
        if (strncmp(f.key, "adv ", 4) != 0)
            continue;
        char *id = xstrdup(f.key + 4), *nevra = strchr(id, ' ');
        if (nevra)
            *nevra++ = '\0';
        if (nevra && plain(id) && plain(nevra) && name_of(nevra) == 0) {
            const Rpm *r = rpm_of(&rpms, nevra);
            PtUpdate *u = update_of(p, r ? r->source : nevra);
            int level = level_of(f.val);
            char key[340];
            if (level < u->level)
                u->level = level;
            once(&u->advisories, id);
            snprintf(key, sizeof key, "%.160s %.160s", u->source, nevra);
            size_t before = counted.len;
            once(&counted, key);
            if (counted.len > before) {
                u->packages++;
                if (!u->from[0] || !strcmp(nevra, u->source))
                    put(&u->from, r ? r->evr : "");
            }
        }
        free(id);
    }
    if (any.len)
        qsort(any.items, any.len, sizeof *any.items, by_text);
    /* the version each would get, and what else waits */
    f.at = s;
    while (ir_fact_next(&f)) {
        if (strncmp(f.key, "to ", 3) != 0 || !plain(f.key + 3))
            continue;
        char *evr = xstrdup(f.val), *repo = strchr(evr, ' '), can[200], key[340];
        if (repo)
            *repo++ = '\0';
        const char *name = f.key + 3;
        const Rpm *r = rpm_of(&rpms, name);
        const char *source = r ? r->source : name;
        PtUpdate *u = NULL;
        snprintf(key, sizeof key, "%.160s %.160s", source, name);
        for (size_t i = 0; i < p->len; i++)
            if (!strcmp(p->items[i].source, source))
                u = &p->items[i];
        if (!u) {
            once(&others, source);
            snprintf(key, sizeof key, "%.160s-%.160s", name, evr);
            if (any.len && bsearch(&(char *){ key }, any.items, any.len, sizeof *any.items, by_text))
                once(&said, source);
            else if (repo) {                /* "source repo", until all are seen */
                snprintf(key, sizeof key, "%.160s %.100s", source, repo);
                once(&silent, key);
            }
        } else if (plain(evr)) {
            if (!u->to[0] || !strcmp(name, source))
                put(&u->to, evr);
            snprintf(can, sizeof can, "can %.160s", name);
            u->held |= sv_has_i(&counted, key) && !ir_has(s, can, "yes");
        }
        free(evr);
    }
    p->others = (int)others.len;
    StrVec mute = {0};
    for (size_t i = 0; i < silent.len; i++) {
        char *repo = strchr(silent.items[i], ' ');
        *repo++ = '\0';
        if (sv_has_i(&said, silent.items[i]))
            continue;
        once(&mute, silent.items[i]);
        name_it(p->silent, sizeof p->silent, repo);
    }
    p->silent_n = (int)mute.len;
    sv_free(&mute);
    sv_free(&any);
    sv_free(&said);
    sv_free(&others);
    sv_free(&counted);
    sv_free(&silent);
    for (size_t i = 0; i < rpms.len; i++) {
        free(rpms.items[i].name);
        free(rpms.items[i].evr);
        free(rpms.items[i].source);
    }
    free(rpms.items);

    for (size_t i = 0; i < p->len; i++)
        p->no_cves |= !p->items[i].cves.len;

    /* None? Only if it could know. */
    p->known = 1;
    if (p->len)
        return;
    if (ir_has(s, "problem", NULL))
        ir_fact(s, "problem", p->problem, sizeof p->problem);
    else if (p->skipped[0])
        snprintf(p->problem, sizeof p->problem, "nothing in what dnf could read, but it could not read %.250s", p->skipped);
    else if (!ir_has(s, "repos", NULL) || ir_has(s, "repos", "0"))
        snprintf(p->problem, sizeof p->problem, "it has no repositories turned on, so dnf has nothing to compare with "
                 "(on RHEL: is it registered?)");
    else if (!ir_has(s, "looked", "yes"))
        snprintf(p->problem, sizeof p->problem, "dnf repoquery did not work there");
    else if (p->silent_n)
        snprintf(p->problem, sizeof p->problem, "%d update%s wait%s without an advisory, so nobody says whether for "
                 "security (from %.250s)", p->silent_n, p->silent_n == 1 ? "" : "s", p->silent_n == 1 ? "s" : "", p->silent);
    p->known = !p->problem[0];
}

static void judge_apt(Patches *p, const char *s)
{
    char v[60];
    StrVec others = {0};
    p->apt = 1;
    ir_fact(s, "age", v, sizeof v);
    p->lists_age = v[0] ? strtol(v, NULL, 10) : -1;
    IrFact f = { s, NULL, NULL, NULL };
    while (ir_fact_next(&f)) {
        if (!strncmp(f.key, "sec ", 4) && plain(f.key + 4) && plain(f.val))
            update_of(p, f.val)->packages++;
    }
    f.at = s;
    while (ir_fact_next(&f)) {
        char up[24];
        if (!strncmp(f.key, "cve ", 4) && pt_cve(f.val, up, sizeof up)) {
            for (size_t i = 0; i < p->len; i++)
                if (!strcmp(p->items[i].source, f.key + 4))
                    once(&p->items[i].cves, up);
        } else if (!strncmp(f.key, "to ", 3) && plain(f.key + 3)) {
            char src[200], bin[200], held[220];
            const char *name = f.key + 3;
            PtUpdate *u = NULL;
            snprintf(bin, sizeof bin, "sec %s", name);
            ir_fact(s, bin, src, sizeof src);
            for (size_t i = 0; i < p->len && src[0]; i++)
                if (!strcmp(p->items[i].source, src))
                    u = &p->items[i];
            if (!u) {
                once(&others, name);
                continue;
            }
            char *to = xstrdup(f.val), *from = strchr(to, ' ');
            if (from)
                *from++ = '\0';
            if (from && plain(to) && plain(from) && (!u->to[0] || !strcmp(name, src))) {
                put(&u->to, to);
                put(&u->from, from);
            }
            free(to);
            snprintf(held, sizeof held, "held %s", name);
            u->held |= ir_has(s, held, "yes");
        }
    }
    for (size_t i = 0; i < p->len; i++)
        p->no_cves |= !p->items[i].cves.len;
    p->others = (int)others.len;
    sv_free(&others);
    if (ir_has(s, "problem", NULL))
        ir_fact(s, "problem", p->problem, sizeof p->problem);
    else if (!p->len && p->lists_age > PT_OLD_LISTS)
        snprintf(p->problem, sizeof p->problem, "nothing in its package lists, but they are %ld days old (--sudo "
                 "--refresh gets new ones)", p->lists_age / 86400);
    p->known = !p->problem[0];
}

static void judge_reboot(Patches *p, const char *s)
{
    char run[120], newer[120], asks[200];
    p->running = s != NULL;
    if (!s || ir_has(s, "guest", NULL))
        return;
    ir_fact(s, "kernel", run, sizeof run);
    ir_fact(s, "newer", newer, sizeof newer);
    ir_fact(s, "asks", asks, sizeof asks);
    if (newer[0] && plain(newer) && plain(run)) {
        snprintf(p->reboot, sizeof p->reboot, "kernel %.100s is installed, but %.100s still runs", newer, run);
        return;
    }
    Buf b = {0};                            /* the packages, by name */
    IrFact f = { s, NULL, NULL, NULL };
    while (ir_fact_next(&f))
        if (!strncmp(f.key, "since ", 6) && plain(f.key + 6)) {
            buf_adds(&b, b.len ? ", " : "");
            buf_adds(&b, f.key + 6);
        }
    for (const char *w = asks; *w;) {       /* Debian's own list */
        w += strspn(w, " ");
        size_t n = strcspn(w, " ");
        char *one = xstrndup(w, n);
        if (plain(one)) {
            buf_adds(&b, b.len ? ", " : "");
            buf_adds(&b, one);
        }
        free(one);
        w += n;
    }
    if (b.len)
        snprintf(p->reboot, sizeof p->reboot, "%.200s changed since it started, and what runs still uses the old one", b.s);
    else if (ir_has(s, "asks", NULL))
        snprintf(p->reboot, sizeof p->reboot, "it asks for one (/run/reboot-required)");
    buf_free(&b);
}

void pt_judge(const IrParts *parts, Patches *p)
{
    memset(p, 0, sizeof *p);
    p->lists_age = -1;
    p->as_root = ir_as_root(parts);
    char broken[80];
    ir_broken(parts, broken, sizeof broken);
    if (broken[0]) {
        snprintf(p->problem, sizeof p->problem, "its own %s does not work as it should: that alone is worth a look "
                 "(cnotes ir)", broken);
        return;
    }
    const char *sys = ir_text(parts, "system"), *dnf = ir_text(parts, "dnf"), *apt = ir_text(parts, "apt"),
               *fresh = ir_text(parts, "refresh");
    if (sys)
        ir_fact(sys, "name", p->system, sizeof p->system);
    if (fresh)
        ir_fact(fresh, "refresh", p->refresh, sizeof p->refresh);
    if (dnf && ir_has(dnf, "there", "yes"))
        judge_dnf(p, parts, dnf);
    else if (apt && ir_has(apt, "there", "yes"))
        judge_apt(p, apt);
    else if (dnf && apt)
        snprintf(p->problem, sizeof p->problem, "it has neither dnf nor apt");
    else
        snprintf(p->problem, sizeof p->problem, "what it said was cut short: it took too long, or the connection went");
    judge_reboot(p, ir_text(parts, "running"));
    char *own[] = { p->problem, p->refresh, p->system };
    for (size_t i = 0; i < 3; i++) {        /* its own words: one line, no markup */
        char *to = own[i];
        for (const char *s = own[i]; *s; s++) {
            char ch = (unsigned char)*s < 32 || *s == 127 || strchr("|`<>[]", *s) ? ' ' : *s;
            if (ch != ' ' || (to > own[i] && to[-1] != ' '))
                *to++ = ch;
        }
        while (to > own[i] && to[-1] == ' ')
            to--;
        *to = '\0';
    }
    if (p->len)
        qsort(p->items, p->len, sizeof *p->items, by_level);
    for (size_t i = 0; i < p->len; i++) {
        PtUpdate *u = &p->items[i];
        if (u->cves.len)
            qsort(u->cves.items, u->cves.len, sizeof *u->cves.items, by_text);
        if (u->advisories.len)
            qsort(u->advisories.items, u->advisories.len, sizeof *u->advisories.items, by_text);
    }
}

void pt_free(Patches *p)
{
    for (size_t i = 0; i < p->len; i++) {
        PtUpdate *u = &p->items[i];
        free(u->source);
        free(u->from);
        free(u->to);
        sv_free(&u->advisories);
        sv_free(&u->cves);
    }
    free(p->items);
    memset(p, 0, sizeof *p);
}

/* --- the file ------------------------------------------------------------ */

#define MAGIC "# cnotes patches 1"

static void line(Buf *b, const char *key, const char *val)
{
    if (!val[0])
        return;
    buf_adds(b, "# ");
    buf_adds(b, key);
    buf_adds(b, ": ");
    for (; *val; val++)
        buf_add(b, (unsigned char)*val < 32 ? "?" : val, 1);
    buf_adds(b, "\n");
}

static void joined(Buf *b, const StrVec *v)
{
    for (size_t i = 0; i < v->len; i++) {
        buf_adds(b, i ? " " : "");
        buf_adds(b, v->items[i]);
    }
}

void pt_write(const Patches *p, Buf *out)
{
    char n[60];
    buf_adds(out, MAGIC "\n");
    line(out, "host", p->host);
    snprintf(n, sizeof n, "%lld", p->at);
    line(out, "at", n);
    snprintf(n, sizeof n, "%lld", p->seen);
    line(out, "list from", p->seen != p->at ? n : "");
    line(out, "system", p->system);
    line(out, "known", p->known ? "yes" : "no");
    line(out, "problem", p->problem);
    line(out, "skipped", p->skipped);
    line(out, "silent", p->silent);
    snprintf(n, sizeof n, "%d", p->silent_n);
    line(out, "silent updates", p->silent_n ? n : "");
    line(out, "restart", p->reboot);
    line(out, "restart known", p->running ? "yes" : "no");
    snprintf(n, sizeof n, "%d", p->others);
    line(out, "others", n);
    line(out, "apt", p->apt ? "yes" : "");
    line(out, "no cves", p->no_cves ? "yes" : "");
    line(out, "as root", p->as_root ? "yes" : "no");
    if (p->lists_age >= 0) {
        snprintf(n, sizeof n, "%ld", p->lists_age);
        line(out, "lists age", n);
    }
    for (size_t i = 0; i < p->len; i++) {
        const PtUpdate *u = &p->items[i];
        snprintf(n, sizeof n, "\t%d%s\t", u->packages, u->held ? " held" : "");
        buf_adds(out, pt_level(u->level));
        buf_adds(out, "\t");
        buf_adds(out, u->source);
        buf_adds(out, n);
        buf_adds(out, u->from);
        buf_adds(out, "\t");
        buf_adds(out, u->to);
        buf_adds(out, "\t");
        joined(out, &u->advisories);
        buf_adds(out, "\t");
        joined(out, &u->cves);
        buf_adds(out, "\n");
    }
}

static void words_of(const char *s, StrVec *v)
{
    while (*s) {
        s += strspn(s, " ");
        size_t n = strcspn(s, " ");
        char *one = xstrndup(s, n);
        if (plain(one))
            sv_push(v, one);
        else
            free(one);
        s += n;
    }
}

int pt_read(const char *text, Patches *p)
{
    size_t m = strlen(MAGIC);
    long long seen = 0;
    memset(p, 0, sizeof *p);
    p->lists_age = -1;
    if (strncmp(text, MAGIC, m) != 0 || text[m] != '\n')
        return -1;
    for (const char *s = text + m + 1; *s;) {
        size_t n = strcspn(s, "\n");
        char *l = xstrndup(s, n);
        s += n + (s[n] == '\n');
        for (char *c = l; *c; c++)          /* (a vault may come from someone else) */
            if ((unsigned char)*c < 32 && *c != '\t')
                *c = '?';
        if (l[0] == '#') {
            char *v = strstr(l, ": ");
            if (v && l[1] == ' ' && !strchr(v, '\t')) {
                *v = '\0';
                v += 2;
                const char *k = l + 2;
                if (!strcmp(k, "host"))
                    snprintf(p->host, sizeof p->host, "%s", v);
                else if (!strcmp(k, "at"))
                    p->at = strtoll(v, NULL, 10);
                else if (!strcmp(k, "list from"))
                    seen = strtoll(v, NULL, 10);
                else if (!strcmp(k, "system"))
                    snprintf(p->system, sizeof p->system, "%s", v);
                else if (!strcmp(k, "known"))
                    p->known = !strcmp(v, "yes");
                else if (!strcmp(k, "problem"))
                    snprintf(p->problem, sizeof p->problem, "%s", v);
                else if (!strcmp(k, "skipped"))
                    snprintf(p->skipped, sizeof p->skipped, "%s", v);
                else if (!strcmp(k, "silent"))
                    snprintf(p->silent, sizeof p->silent, "%s", v);
                else if (!strcmp(k, "silent updates"))
                    p->silent_n = atoi(v);
                else if (!strcmp(k, "restart"))
                    snprintf(p->reboot, sizeof p->reboot, "%s", v);
                else if (!strcmp(k, "restart known"))
                    p->running = !strcmp(v, "yes");
                else if (!strcmp(k, "others"))
                    p->others = atoi(v);
                else if (!strcmp(k, "apt"))
                    p->apt = 1;
                else if (!strcmp(k, "no cves"))
                    p->no_cves = 1;
                else if (!strcmp(k, "as root"))
                    p->as_root = !strcmp(v, "yes");
                else if (!strcmp(k, "lists age"))
                    p->lists_age = strtol(v, NULL, 10);
            }
        } else {
            char *part[7];
            int k = 0;
            for (char *c = l; c && k < 7; k++) {
                part[k] = c;
                c = strchr(c, '\t');
                if (c)
                    *c++ = '\0';
            }
            if (k == 7 && plain(part[1])) {
                PtUpdate *u = update_of(p, part[1]);
                u->level = level_of(part[0]);
                u->packages = atoi(part[2]);
                u->held = strstr(part[2], "held") != NULL;
                put(&u->from, plain(part[3]) ? part[3] : "");
                put(&u->to, plain(part[4]) ? part[4] : "");
                sv_free(&u->advisories);
                sv_free(&u->cves);
                words_of(part[5], &u->advisories);
                words_of(part[6], &u->cves);
            }
        }
        free(l);
    }
    p->seen = seen ? seen : p->at;
    return 0;
}

void pt_keep(Patches *now, Patches *before)
{
    if (!now->known && !now->len && before->len) {
        now->items = before->items;
        now->len = before->len;
        now->cap = before->cap;
        now->seen = before->seen;
        now->apt = before->apt;
        now->no_cves = before->no_cves;
        before->items = NULL;
        before->len = before->cap = 0;
        return;
    }
    if (!now->apt)
        return;
    now->no_cves = 0;
    for (size_t i = 0; i < now->len; i++) {
        PtUpdate *u = &now->items[i];
        for (size_t k = 0; k < before->len && !u->cves.len; k++) {
            const PtUpdate *o = &before->items[k];
            if (!strcmp(o->source, u->source) && !strcmp(o->to, u->to))
                for (size_t c = 0; c < o->cves.len; c++)
                    sv_push(&u->cves, xstrdup(o->cves.items[c]));
        }
        now->no_cves |= !u->cves.len;
    }
}

/* --- in words ------------------------------------------------------------ */

int pt_unsure(const Patches *p)
{
    return !p->known || p->skipped[0] != '\0' || p->silent_n || (p->apt && p->lists_age > PT_OLD_LISTS);
}

void pt_words(const Patches *p, char *out, size_t n)
{
    int c[PT_LEVELS] = { 0 };
    if (!p->known) {
        char day[20] = "";
        struct tm tmv;
        time_t at = (time_t)p->seen;
        if (p->len && localtime_r(&at, &tmv) && strftime(day, sizeof day, "%Y-%m-%d", &tmv))
            snprintf(out, n, "not known: %s; on %s %zu security update%s waited", p->problem, day, p->len,
                     p->len == 1 ? "" : "s");
        else
            snprintf(out, n, "not known: %s", p->problem);
        return;
    }
    for (size_t i = 0; i < p->len; i++)
        c[p->items[i].level]++;
    Buf b = {0};
    char t[100];
    if (p->len) {
        snprintf(t, sizeof t, "%zu security update%s wait%s", p->len, p->len == 1 ? "" : "s", p->len == 1 ? "s" : "");
        buf_adds(&b, t);
        if (c[PT_UNRATED] != (int)p->len) {
            int k = 0;
            for (int l = 0; l < PT_LEVELS; l++)
                if (c[l]) {
                    snprintf(t, sizeof t, "%s%d %s", k++ ? ", " : " (", c[l], pt_level(l));
                    buf_adds(&b, t);
                }
            buf_adds(&b, ")");
        }
    } else {
        buf_adds(&b, "no security update waits");
    }
    if (p->others) {
        snprintf(t, sizeof t, ", %d other%s", p->others, p->others == 1 ? "" : "s");
        buf_adds(&b, t);
    }
    snprintf(out, n, "%s", b.s);
    buf_free(&b);
}

int pt_is_new(const PtUpdate *u, const Patches *before)
{
    for (size_t i = 0; before && i < before->len; i++) {
        const PtUpdate *o = &before->items[i];
        if (strcmp(o->source, u->source) != 0)
            continue;
        for (size_t k = 0; k < u->advisories.len; k++)
            if (!sv_has_i(&o->advisories, u->advisories.items[k]))
                return 1;
        return !u->advisories.len && strcmp(o->to, u->to) != 0;
    }
    return 1;
}

const char *pt_install(const Patches *p)
{
    return p->apt ? "sudo apt update && sudo apt upgrade" : "sudo dnf upgrade --security";
}

int pt_cve(const char *word, char *out, size_t n)
{
    size_t l = strlen(word), k = 0;
    if (l < 13 || l > 20 || l >= n)
        return 0;
    for (; k < l; k++)
        out[k] = (char)(word[k] >= 'a' && word[k] <= 'z' ? word[k] - 32 : word[k]);
    out[l] = '\0';
    return !strncmp(out, "CVE-", 4) && strspn(out + 4, "0123456789") == 4 && out[8] == '-' &&
           strspn(out + 9, "0123456789") == l - 9;
}

const PtUpdate *pt_find(const Patches *p, const char *cve)
{
    for (size_t i = 0; i < p->len; i++)
        if (sv_has_i(&p->items[i].cves, cve))
            return &p->items[i];
    return NULL;
}

int pt_cmp(const Patches *a, const Patches *b)
{
    int c[2][PT_LEVELS] = {{ 0 }};
    for (size_t i = 0; i < a->len; i++)
        c[0][a->items[i].level]++;
    for (size_t i = 0; i < b->len; i++)
        c[1][b->items[i].level]++;
    for (int l = 0; l < PT_LEVELS; l++)
        if (c[0][l] != c[1][l])
            return c[0][l] > c[1][l] ? -1 : 1;
    if (a->known != b->known)               /* (not known before nothing waits) */
        return a->known ? 1 : -1;
    return strcmp(a->host, b->host);
}

/* --- the note's part ----------------------------------------------------- */

#define ROWS_MAX 40
#define CVES_MAX 6

/* A task by how it begins: 1 open, 2 ticked, 0 not there; its line. */
static int old_task(const char *part, const char *what, char *whole, size_t n)
{
    size_t l = strlen(what);
    whole[0] = '\0';
    for (const char *s = part ? part : ""; *s;) {
        size_t e = strcspn(s, "\n");
        if (e > 6 + l && !strncmp(s, "- [", 3) && s[4] == ']' && !strncmp(s + 6, what, l)) {
            snprintf(whole, n, "%.*s", (int)e, s);
            return s[3] == 'x' || s[3] == 'X' ? 2 : 1;
        }
        s += e + (s[e] == '\n');
    }
    return 0;
}

/* The task open, with why; or, now that it is done, ticked with the day. */
static void task(Buf *b, const char *old, const char *what, const char *why, const char *when, int sure)
{
    char whole[700];
    int was = old_task(old, what, whole, sizeof whole);
    if (why) {
        buf_adds(b, "- [ ] ");
        buf_adds(b, what);
        buf_adds(b, why);
        buf_adds(b, "\n");
    } else if (was == 1 && !sure) {         /* nobody knows whether it is done */
        buf_adds(b, whole);
        buf_adds(b, "\n");
    } else if (was == 2 && strstr(whole, ": done 2")) {
        buf_adds(b, whole);
        buf_adds(b, "\n");
    } else if (was) {
        char done[40];
        snprintf(done, sizeof done, ": done %.10s\n", when);
        buf_adds(b, "- [x] ");
        buf_adds(b, what);
        buf_adds(b, done);
    }
}

static void some(Buf *b, const StrVec *v, size_t most)
{
    char t[40];
    for (size_t i = 0; i < v->len && i < most; i++) {
        buf_adds(b, i ? ", " : "");
        buf_adds(b, v->items[i]);
    }
    if (v->len > most) {
        snprintf(t, sizeof t, " and %zu more", v->len - most);
        buf_adds(b, t);
    }
}

void pt_part(const Patches *p, const char *old, const char *when, Buf *out)
{
    char w[600], t[500];
    pt_words(p, w, sizeof w);
    buf_adds(out, "Checked ");
    buf_adds(out, when);
    buf_adds(out, ": ");
    buf_adds(out, w);
    buf_adds(out, ". `cnotes patches` writes this part again each time, so your own words go outside it.\n");
    Buf tasks = {0};
    int sure = p->known && !pt_unsure(p);
    snprintf(t, sizeof t, ": `%s`", pt_install(p));
    task(&tasks, old, "Install the security updates", p->known && p->len ? t : NULL, when, sure);
    snprintf(t, sizeof t, ": %s", p->reboot);
    task(&tasks, old, "Restart it", p->reboot[0] ? t : NULL, when, p->running);
    if (tasks.len) {
        buf_adds(out, "\n");
        buf_adds(out, tasks.s);
    }
    buf_free(&tasks);
    if (p->known && p->skipped[0]) {
        buf_adds(out, "\ndnf went on without these repositories, so there may be more: ");
        buf_adds(out, p->skipped);
        buf_adds(out, ".\n");
    }
    if (p->known && p->silent_n) {
        snprintf(t, sizeof t, "\n%d of the others %s no advisory, so nobody says whether for security (from ",
                 p->silent_n, p->silent_n == 1 ? "has" : "have");
        buf_adds(out, t);
        buf_adds(out, p->silent);
        buf_adds(out, ").\n");
    }
    Buf held = {0};
    for (size_t i = 0; i < p->len; i++)
        if (p->items[i].held) {
            buf_adds(&held, held.len ? ", " : "");
            buf_adds(&held, p->items[i].source);
        }
    if (held.len) {
        buf_adds(out, "\nHeld back there (locked, excluded or on hold), so an upgrade leaves it as it is: ");
        buf_adds(out, held.s);
        buf_adds(out, ".\n");
    }
    buf_free(&held);
    if (p->known && p->apt && p->lists_age > PT_OLD_LISTS) {
        snprintf(t, sizeof t, "\nIts package lists are %ld days old, so there may be more: `sudo apt update` there, or "
                 "`cnotes patches HOST --sudo --refresh`.\n", p->lists_age / 86400);
        buf_adds(out, t);
    }
    if (p->refresh[0]) {
        buf_adds(out, "\nNew package lists could not be had: ");
        buf_adds(out, p->refresh);
        buf_adds(out, "\n");
    }
    if (!p->len)
        return;
    buf_adds(out, p->apt ? "\n| What | Installed | Update | CVEs |\n|---|---|---|---|\n"
                         : "\n| Severity | What | Installed | Update | CVEs | Advisory |\n|---|---|---|---|---|---|\n");
    for (size_t i = 0; i < p->len && i < ROWS_MAX; i++) {
        const PtUpdate *u = &p->items[i];
        buf_adds(out, "| ");
        if (!p->apt) {
            buf_adds(out, pt_level(u->level));
            buf_adds(out, " | ");
        }
        buf_adds(out, u->source);
        if (u->packages > 1) {
            snprintf(t, sizeof t, " (%d packages)", u->packages);
            buf_adds(out, t);
        }
        buf_adds(out, u->held ? ", held back" : "");
        buf_adds(out, " | ");
        buf_adds(out, u->from);
        buf_adds(out, " | ");
        buf_adds(out, u->to);
        buf_adds(out, " | ");
        some(out, &u->cves, CVES_MAX);
        if (!p->apt) {
            buf_adds(out, " | ");
            some(out, &u->advisories, 3);
        }
        buf_adds(out, " |\n");
    }
    if (p->len > ROWS_MAX) {
        snprintf(t, sizeof t, "\nAnd %zu more.\n", p->len - ROWS_MAX);
        buf_adds(out, t);
    }
    if (p->apt)
        buf_adds(out, p->no_cves ? "\nWhat has no CVE here: its changelog could not be read, or names none. apt has no "
                                   "severities.\n"
                                 : "\nThe CVEs are those its changelogs name. apt has no severities.\n");
}
