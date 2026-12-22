/*
 * What a baseline holds, and what changed since (baseline.h says how).
 */
#define _XOPEN_SOURCE 700
#include "baseline.h"

#include <fnmatch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The kinds, in the order their changes are told. */
enum { K_USERS, K_PASSWORDS, K_GROUPS, K_SUDO, K_KEYS, K_LISTENING, K_SERVICES, K_SETUID,
       K_CAPS, K_SSHD, K_DEFENCES, K_FILES, K_PACKAGES, K_COUNT };

/* The lowest priority, so it does not slow the machine down; then a
 * question with a known answer for each tool the pieces need. If one answers
 * wrong (broken, or put there by someone), nothing is said to be read. */
const char BL_SETUP[] =
    "renice -n 19 $$ >/dev/null 2>&1\n"
    "BAD=\n"
    "t() { [ \"$2\" = \"$3\" ] || BAD=\"$BAD $1\"; }\n"
    "t awk \"$(echo 'a b' | awk '{print $2}' 2>/dev/null)\" b\n"
    "t sed \"$(echo ab | sed 's/a/c/' 2>/dev/null)\" cb\n"
    "t sort \"$(printf 'b\\na\\nb\\n' | sort -u 2>/dev/null | tr '\\n' ' ')\" 'a b '\n"
    "t cut \"$(echo a:b | cut -d: -f2 2>/dev/null)\" b\n"
    "t grep \"$(printf 'a\\nb\\n' | grep -v a 2>/dev/null)\" b\n"
    "t find \"$(find / -maxdepth 0 -type d 2>/dev/null)\" /\n"
    "t xargs \"$(printf 'a\\000b' | xargs -0 echo 2>/dev/null)\" 'a b'\n"
    "t sha256sum \"$(printf abc | sha256sum 2>/dev/null | cut -c1-64)\" "
    "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\n"
    "OK='=ok'; [ -z \"$BAD\" ] || OK=; export OK BAD\n";

/* Each prints KEY<tab>VALUE lines, then "=ok" if it could read what it
 * reads: no line "=ok" means not known, never "nothing there". What a tool
 * complains of is not one of them. */
const IrPiece BL_PIECES[] = {
    [K_USERS] = { "users", "users", 0,
      "exec 2>/dev/null; awk -F: '{print $1 \"\\tuid \" $3 \", gid \" $4 \", home \" $6 \", shell \" $7}' /etc/passwd "
      "&& echo \"$OK\"" },
    [K_PASSWORDS] = { "passwords", "password states (no hashes)", 1,
      "exec 2>/dev/null; [ -r /etc/shadow ] || exit 0; while IFS=: read -r u h d x; do case \"$h\" in "
      "'') s='no password' ;; '!'*|'*'*) s=locked ;; *) s='password set'; "
      "[ -n \"$d\" ] && s=\"$s, changed $(date -u -d \"@$((d*86400))\" +%F)\" ;; esac; "
      "printf '%s\\t%s\\n' \"$u\" \"$s\"; done < /etc/shadow; echo \"$OK\"" },
    [K_GROUPS] = { "groups", "groups", 0,
      "exec 2>/dev/null; awk -F: '{print $1 \"\\tgid \" $3 ($4 == \"\" ? \"\" : \", members \" $4)}' /etc/group "
      "&& echo \"$OK\"" },
    [K_SUDO] = { "sudo", "sudo rules", 1,
      "exec 2>/dev/null; [ -r /etc/sudoers ] || exit 0; "
      "grep -rHsvE '^[[:space:]]*(#($|[^i0-9])|$)' /etc/sudoers /etc/sudoers.d | "
      "sed 's/[[:space:]][[:space:]]*/ /g; s/:/: /'; echo \"$OK\"" },
    [K_KEYS] = { "ssh-keys", "keys that may log in", 1,
      "exec 2>/dev/null; [ \"$(id -u)\" = 0 ] && command -v ssh-keygen >/dev/null || exit 0; "
      "cut -d: -f6 /etc/passwd | sort -u | while read -r h; do "
      "for f in \"$h/.ssh/authorized_keys\" \"$h/.ssh/authorized_keys2\"; do [ -f \"$f\" ] || continue; "
      "while read -r l || [ -n \"$l\" ]; do case \"$l\" in ''|'#'*) continue ;; esac; "
      "k=$(printf '%s\\n' \"$l\" | ssh-keygen -lf - 2>/dev/null | cut -d' ' -f2); "
      "printf '%s %s\\t%s\\n' \"$f\" \"${k:-(not a key)}\" "
      "\"$(printf '%s' \"$l\" | sed -E 's/ ?AAAA[A-Za-z0-9+\\/=]{16,}//' | tr '\\t' ' ')\"; "
      "done < \"$f\"; done; done; echo \"$OK\"" },
    [K_LISTENING] = { "listening", "listening ports", 1,
      "exec 2>/dev/null; command -v ss >/dev/null || exit 0; "
      "r=$(cut -f1 /proc/sys/net/ipv4/ip_local_port_range); "
      "ss -tulpn 2>/dev/null | awk -v r=\"${r:-32768}\" 'NR > 1 { p = $5; sub(/.*:/, \"\", p); "
      "s = $0; w = \"\"; while (match(s, /\\(\"[^\"]*\"/)) { n = substr(s, RSTART + 2, RLENGTH - 3); "
      "s = substr(s, RSTART + RLENGTH); if (index(\" \" w \" \", \" \" n \" \") == 0) "
      "w = (w == \"\") ? n : (n < w) ? n \" \" w : w \" \" n }; "
      "if ($1 == \"udp\" && p + 0 >= r + 0) print \"udp, a changing port\" "
      "(w == \"\" ? \"\" : \", \" w) \"\\t\"; else print $1 \" \" $5 \"\\t\" w }' | sort -u; echo \"$OK\"" },
    [K_SERVICES] = { "services", "services that start at boot", 0,
      "exec 2>/dev/null; command -v systemctl >/dev/null || exit 0; o=$(systemctl list-unit-files --no-legend --no-pager "
      "--full --state=enabled,enabled-runtime,linked,masked 2>/dev/null) || exit 0; "
      "printf '%s\\n' \"$o\" | awk 'NF {print $1 \"\\t\" $2}'; echo \"$OK\"" },
    [K_SETUID] = { "setuid", "setuid and setgid programs", 1,
      "exec 2>/dev/null; { echo /; awk '$3 ~ /^(ext[234]|xfs|btrfs|f2fs|zfs|tmpfs|overlay)$/ && ($3 != \"overlay\" || $2 == \"/\") "
      "{print $2}' /proc/mounts; } | sort -u | while read -r m; do find \"$(printf \"$m\")\" -xdev "
      "\\( -path /proc -o -path /sys -o -path /var/lib/docker -o -path /var/lib/containers \\) -prune "
      "-o -type f -perm /6000 -printf '%m %u:%g %p\\0' 2>/dev/null; done | tr '\\n\\t\\000' '??\\n' | "
      "awk '{v = $1 \" \" $2; print substr($0, length(v) + 2) \"\\t\" v}' | sort -u; echo \"$OK\"" },
    [K_CAPS] = { "capabilities", "programs with capabilities", 1,
      "exec 2>/dev/null; command -v getcap >/dev/null || exit 0; "
      "getcap -r /usr /opt /home /root /srv /tmp /var/tmp 2>/dev/null | sed 's/ = / /' | tr '\\t' '?' | "
      "awk 'NF > 1 {print substr($0, 1, length($0) - length($NF) - 1) \"\\t\" $NF}'; echo \"$OK\"" },
    [K_SSHD] = { "sshd", "ssh server settings", 1,
      "exec 2>/dev/null; [ \"$(id -u)\" = 0 ] && command -v sshd >/dev/null || exit 0; o=$(sshd -T 2>/dev/null) || exit 0; "
      "printf '%s\\n' \"$o\" | awk 'NF {k = $1; sub(/^[^ ]+ ?/, \"\"); print k \"\\t\" $0}'; echo \"$OK\"" },
    [K_DEFENCES] = { "defences", "SELinux, firewall and audit settings", 1,
      "exec 2>/dev/null; p() { printf '%s\\t%s\\n' \"$1\" \"$2\"; }; "
      "command -v getenforce >/dev/null && p SELinux \"$(getenforce)\"; "
      "if command -v systemctl >/dev/null; then for u in firewalld nftables ufw auditd rsyslog; do "
      "s=$(systemctl is-active $u 2>/dev/null); [ \"$s\" = active ] && p \"$u\" running; done; fi; "
      "if command -v firewall-cmd >/dev/null && firewall-cmd --state >/dev/null 2>&1; then "
      "for z in $(firewall-cmd --get-active-zones | awk '/^[^ \\t]/ {print $1}'); do "
      "for s in $(firewall-cmd --zone=$z --list-services); do p \"firewall zone $z lets in $s\" ''; done; "
      "for s in $(firewall-cmd --zone=$z --list-ports); do p \"firewall zone $z lets in $s\" ''; done; "
      "firewall-cmd --zone=$z --list-rich-rules | while read -r l; do "
      "p \"firewall zone $z rule $l\" ''; done; done; fi; "
      "command -v ufw >/dev/null && [ \"$(id -u)\" = 0 ] && ufw status 2>/dev/null | "
      "sed 's/  */ /g' | awk '/ALLOW|DENY|REJECT|LIMIT/ {print \"ufw rule \" $0 \"\\t\"}'; echo \"$OK\"" },
    /* A system file's line: PATH<tab>SHA256 MODE OWNER STATE PACKAGE, and
     * for a link "link - - STATE PACKAGE TARGET". STATE is what the package
     * manager says of it: ok, differs, owned (it keeps no digest of it),
     * none (no package has it) or - (no package manager here). */
    [K_FILES] = { "files", "files in /etc and the system folders", 1,
      "exec 2>/dev/null; command -v sha256sum >/dev/null || exit 0; "
      "B=; for d in /usr/bin /usr/sbin /bin /sbin /usr/libexec /usr/local/bin /usr/local/sbin "
      "/usr/local/libexec /usr/lib/systemd /lib/systemd /usr/lib64/security /usr/lib/security "
      "/usr/lib/*-linux-gnu*/security /lib/*-linux-gnu*/security; do "
      "[ -d $d ] && [ \"$(readlink -f $d)\" = $d ] && B=\"$B $d\"; done; "
      "G=; for d in /usr/lib64 /usr/lib /usr/lib/*-linux-gnu* /lib64 /lib /lib/*-linux-gnu*; do "
      "[ -d $d ] && [ \"$(readlink -f $d)\" = $d ] && G=\"$G $d\"; done; "
      "R=; for f in /root/.bashrc /root/.bash_profile /root/.bash_login /root/.profile /root/.zshrc "
      "/root/.ssh/authorized_keys /root/.ssh/rc; do [ -f $f ] && R=\"$R $f\"; done; "
      "[ -d /var/spool/cron ] && R=\"$R /var/spool/cron\"; "
      "w() { find $B /etc $R -xdev \\( -type f -o -type l \\) ! -path '/var/spool/cron/at*' \"$@\"; "
      "find $G -maxdepth 1 \\( -type f -o -type l \\) -name '*.so*' \"$@\"; }; "
      "z() { tr '\\n\\t\\000' '??\\n'; }; "
      "u=0; [ -L /bin ] && u=1; b=0; [ -L /usr/sbin ] && b=1; "
      "{ w -printf 'M\\001%y\\001%m %u:%g\\001%l\\001%p\\0' | z; "
      "echo '=H'; w -type f -print0 | xargs -0 -r sha256sum -z | z; "
      "if [ -f /var/lib/dpkg/status ]; then "
      "echo '=5'; w -type f -print0 | xargs -0 -r md5sum -z | z; echo '=P'; "
      "awk '{f = FILENAME; sub(/.*\\//, \"\", f); sub(/\\.list$/, \"\", f); sub(/:.*/, \"\", f); "
      "print $0 \"\\t\\t\\t\" f}' /var/lib/dpkg/info/*.list; "
      "awk '{f = FILENAME; sub(/.*\\//, \"\", f); sub(/\\.md5sums$/, \"\", f); sub(/:.*/, \"\", f); "
      "print \"/\" substr($0, 35) \"\\t\" $1 \"\\t\\t\" f}' /var/lib/dpkg/info/*.md5sums; "
      "dpkg-query -W -f='${Package}\\n${Conffiles}\\n' | awk '/^ / {print $1 \"\\t\" $2 \"\\t\\t\" p; next} "
      "NF {p = $1}'; "
      "elif command -v rpm >/dev/null; then echo '=P'; "
      "rpm -qa --qf '[%{FILENAMES}\\t%{FILEDIGESTS}\\t%{FILELINKTOS}\\t%{=NAME}\\n]'; fi; } | "
      "awk -v u=$u -v b=$b -v ok=\"$OK\" 'BEGIN {m = \"M\"} "
      "/^=[H5P]$/ {m = substr($0, 2); if (m == \"P\") {pm = 1; FS = \"\\t\"} next} "
      "m == \"M\" {n = split($0, a, \"\\001\"); p = a[5]; for (i = 6; i <= n; i++) p = p \"?\" a[i]; "
      "if (a[1] != \"M\" || p == \"\") next; o[++c] = p; t[p] = a[2]; q[p] = a[3]; l[p] = a[4]; next} "
      "m == \"H\" {h[substr($0, 67)] = substr($0, 1, 64); next} "
      "m == \"5\" {d[substr($0, 35)] = substr($0, 1, 32); next} "
      "m == \"P\" {p = $1; if (u && p ~ /^\\/(bin|sbin|lib|lib64)\\//) p = \"/usr\" p; "
      "if (b) sub(/^\\/usr\\/sbin\\//, \"/usr/bin/\", p); if (!(p in t) || s[p] == \"ok\") next; "
      "g[p] = $4; if (t[p] == \"l\") s[p] = ($3 == \"\") ? \"owned\" : ($3 == l[p]) ? \"ok\" : \"differs\"; "
      "else if ($2 == \"\") {if (s[p] == \"\") s[p] = \"owned\"} "
      "else if (h[p] == \"\") s[p] = \"owned\"; else if ($2 == h[p] || $2 == d[p]) s[p] = \"ok\"; "
      "else s[p] = (length($2) == 64 || (p in d)) ? \"differs\" : \"owned\"; next} "
      "END {for (i = 1; i <= c; i++) {p = o[i]; e = s[p]; k = g[p]; "
      "if (e == \"\") {e = pm ? \"none\" : \"-\"; k = \"-\"} "
      "if (t[p] == \"l\") print p \"\\tlink - - \" e \" \" k \" \" l[p]; "
      "else print p \"\\t\" (h[p] == \"\" ? \"unreadable\" : h[p]) \" \" q[p] \" \" e \" \" k} "
      "if (c && ok != \"\") print ok}'" },
    [K_PACKAGES] = { "packages", "packages", 0,
      "exec 2>/dev/null; if [ -f /var/lib/dpkg/status ]; then dpkg-query -W -f='${db:Status-Abbrev}${Package}\\t"
      "${Version}\\n' | awk 'substr($0, 2, 1) == \"i\" {print substr($0, 4)}' && echo \"$OK\"; "
      "elif command -v rpm >/dev/null; then "
      "rpm -qa --qf '%{NAME}\\t%{VERSION}-%{RELEASE}\\n' 2>/dev/null | sort && echo \"$OK\"; fi" },
    [K_COUNT] = { "id", "who asked", 0, "id -u; echo \"$BAD\"" },
    [K_COUNT + 1] = { NULL, NULL, 0, NULL },
};

/* --- the facts ----------------------------------------------------------- */

static void item_add(Baseline *b, int kind, const char *key, size_t kl, const char *val, size_t vl)
{
    if (b->len == b->cap) {
        b->cap = b->cap ? b->cap * 2 : 1024;
        b->items = xrealloc(b->items, b->cap * sizeof *b->items);
    }
    BlItem *i = &b->items[b->len++];
    i->kind = kind;
    i->key = xstrndup(key, kl);
    i->val = xstrndup(val, vl);
}

static int by_key(const void *x, const void *y)
{
    const BlItem *a = x, *b = y;
    if (a->kind != b->kind)
        return a->kind < b->kind ? -1 : 1;
    int k = strcmp(a->key, b->key);
    return k ? k : strcmp(a->val, b->val);
}

/* Sorted, and a key given twice (two kernels, two host keys) once, with
 * its values together. */
static void settle(Baseline *b)
{
    if (!b->len)
        return;
    qsort(b->items, b->len, sizeof *b->items, by_key);
    size_t w = 0;
    for (size_t i = 0; i < b->len;) {
        size_t e = i + 1;
        while (e < b->len && b->items[e].kind == b->items[i].kind &&
               !strcmp(b->items[e].key, b->items[i].key))
            e++;
        BlItem one = b->items[i];
        if (e > i + 1) {
            Buf all = {0};
            buf_adds(&all, one.val);
            for (size_t k = i + 1; k < e; k++) {
                if (strcmp(b->items[k].val, b->items[k - 1].val) != 0) {
                    buf_adds(&all, ", ");
                    buf_adds(&all, b->items[k].val);
                }
            }
            for (size_t k = i + 1; k < e; k++) {
                free(b->items[k].key);
                free(b->items[k].val);
            }
            free(one.val);
            one.val = buf_take(&all);
        }
        b->items[w++] = one;
        i = e;
    }
    b->len = w;
}

static int kind_of(const char *name, size_t n)
{
    for (int k = 0; k < K_COUNT; k++)
        if (strlen(BL_PIECES[k].name) == n && !memcmp(BL_PIECES[k].name, name, n))
            return k;
    return -1;
}

static int begins(const char *s, const char *with)
{
    return !strncmp(s, with, strlen(with));
}

int bl_kind_ok(const char *name, size_t n)
{
    return kind_of(name, n) >= 0;
}

void bl_from_parts(const IrParts *p, Baseline *b)
{
    for (size_t i = 0; i < p->len; i++) {
        IrPart *t = &p->items[i];
        int k = kind_of(t->name, strlen(t->name));
        if (k < 0 || !t->whole || (b->read & 1u << k))
            continue;
        for (size_t c = 0; c < t->len; c++)     /* (a name may hold anything) */
            if (!t->data[c] || t->data[c] == '\r')
                t->data[c] = '?';
        size_t from = b->len;
        int ok = 0;
        for (const char *s = t->data; *s;) {
            size_t n = strcspn(s, "\n");
            const char *tab = memchr(s, '\t', n);
            if (n == 3 && !memcmp(s, "=ok", 3))
                ok = 1;
            else if (tab && tab > s)
                item_add(b, k, s, (size_t)(tab - s), tab + 1, n - (size_t)(tab + 1 - s));
            else if (!tab && n)             /* (a rule: all key) */
                item_add(b, k, s, n, "", 0);
            s += n + (s[n] == '\n');
        }
        if (ok) {
            b->read |= 1u << k;
        } else {                            /* not known: keep none of it */
            while (b->len > from) {
                b->len--;
                free(b->items[b->len].key);
                free(b->items[b->len].val);
            }
        }
    }
    const IrPart *id = ir_part(p, "id");
    b->as_root = id && begins(id->data, "0\n");
    const char *bad = id ? strchr(id->data, '\n') : NULL;
    if (bad) {
        bad += 1 + strspn(bad + 1, " ");
        snprintf(b->broken, sizeof b->broken, "%.*s", (int)strcspn(bad, "\n"), bad);
        for (char *p = b->broken; *p; p++)
            if (!strchr("abcdefghijklmnopqrstuvwxyz0123456789 ", *p))
                *p = '?';
    }
    settle(b);
}

void bl_free(Baseline *b)
{
    for (size_t i = 0; i < b->len; i++) {
        free(b->items[i].key);
        free(b->items[i].val);
    }
    free(b->items);
    memset(b, 0, sizeof *b);
}

/* --- the file ------------------------------------------------------------ */

#define MAGIC "# cnotes baseline 1"

void bl_write(const Baseline *b, Buf *out)
{
    buf_adds(out, MAGIC "\n# host: ");
    buf_adds(out, b->host);
    buf_adds(out, "\n# taken: ");
    buf_adds(out, b->taken);
    buf_adds(out, b->as_root ? "\n# as root: yes" : "\n# as root: no");
    buf_adds(out, b->sudo ? "\n# sudo: yes" : "\n# sudo: no");
    if (b->broken[0]) {
        buf_adds(out, "\n# broken: ");
        buf_adds(out, b->broken);
    }
    buf_adds(out, "\n# read:");
    for (int k = 0; k < K_COUNT; k++)
        if (b->read & 1u << k) {
            buf_adds(out, " ");
            buf_adds(out, BL_PIECES[k].name);
        }
    buf_adds(out, "\n");
    for (size_t i = 0; i < b->len; i++) {
        buf_adds(out, BL_PIECES[b->items[i].kind].name);
        buf_adds(out, "\t");
        buf_adds(out, b->items[i].key);
        buf_adds(out, "\t");
        buf_adds(out, b->items[i].val);
        buf_adds(out, "\n");
    }
}

static int header(const char *s, size_t n, const char *name, char *out, size_t max)
{
    size_t l = strlen(name);
    if (n < l || memcmp(s, name, l) != 0)
        return 0;
    snprintf(out, max, "%.*s", (int)(n - l > 4000 ? 4000 : n - l), s + l);
    return 1;
}

int bl_read(const char *text, Baseline *b)
{
    size_t m = strlen(MAGIC);
    memset(b, 0, sizeof *b);
    if (strncmp(text, MAGIC, m) != 0 || text[m] != '\n')
        return -1;
    char v[600];
    for (const char *s = text; *s;) {
        size_t n = strcspn(s, "\n");
        if (*s == '#') {
            if (header(s, n, "# host: ", v, sizeof v))
                snprintf(b->host, sizeof b->host, "%.*s", (int)sizeof b->host - 1, v);
            else if (header(s, n, "# taken: ", v, sizeof v))
                snprintf(b->taken, sizeof b->taken, "%.*s", (int)sizeof b->taken - 1, v);
            else if (header(s, n, "# as root: ", v, sizeof v))
                b->as_root = !strcmp(v, "yes");
            else if (header(s, n, "# sudo: ", v, sizeof v))
                b->sudo = !strcmp(v, "yes");
            else if (header(s, n, "# broken: ", v, sizeof v))
                snprintf(b->broken, sizeof b->broken, "%.*s", (int)sizeof b->broken - 1, v);
            else if (header(s, n, "# read:", v, sizeof v))
                for (const char *p = v; *p;) {
                    p += strspn(p, " ");
                    size_t l = strcspn(p, " ");
                    int k = kind_of(p, l);
                    if (k >= 0)
                        b->read |= 1u << k;
                    p += l;
                }
        } else {
            const char *t1 = memchr(s, '\t', n);
            const char *t2 = t1 ? memchr(t1 + 1, '\t', n - (size_t)(t1 + 1 - s)) : NULL;
            int k = t1 ? kind_of(s, (size_t)(t1 - s)) : -1;
            if (k >= 0 && t2 && t2 > t1 + 1)
                item_add(b, k, t1 + 1, (size_t)(t2 - t1 - 1), t2 + 1, n - (size_t)(t2 + 1 - s));
        }
        s += n + (s[n] == '\n');
    }
    settle(b);
    return 0;
}

int bl_same(const Baseline *a, const Baseline *b)
{
    if (a->len != b->len || a->read != b->read)
        return 0;
    for (size_t i = 0; i < a->len; i++)
        if (a->items[i].kind != b->items[i].kind || strcmp(a->items[i].key, b->items[i].key) != 0 ||
            strcmp(a->items[i].val, b->items[i].val) != 0)
            return 0;
    return 1;
}

void bl_fill(Baseline *now, const Baseline *old)
{
    unsigned want = old->read & ~now->read;
    for (size_t i = 0; i < old->len; i++) {
        const BlItem *o = &old->items[i];
        if (want & 1u << o->kind)
            item_add(now, o->kind, o->key, strlen(o->key), o->val, strlen(o->val));
    }
    now->read |= want;
    settle(now);
}

/* --- what changed -------------------------------------------------------- */

static const BlItem *find(const Baseline *b, int kind, const char *key)
{
    size_t lo = 0, hi = b->len;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const BlItem *i = &b->items[mid];
        int c = i->kind != kind ? (i->kind < kind ? -1 : 1) : strcmp(i->key, key);
        if (!c)
            return i;
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return NULL;
}

/* A file fact's fields. */
typedef struct {
    int link;
    char sha[80], mode[12], owner[80], state[12], pkg[160];
    const char *target;     /* a link's */
} FileFact;

static void file_fact(const char *val, FileFact *f)
{
    int used = 0;
    memset(f, 0, sizeof *f);
    f->target = "";
    if (sscanf(val, "%79s %11s %79s %11s %159s%n", f->sha, f->mode, f->owner, f->state, f->pkg,
               &used) == 5 && used) {
        f->link = !strcmp(f->sha, "link");
        f->target = val[used] == ' ' ? val + used + 1 : val + used;
    }
}

/* Files that change by themselves, or that say again what another kind does. */
static int never_told(const char *path)
{
    static const char *const same[] = { "/etc/ld.so.cache", "/etc/.updated", "/etc/adjtime",
        "/etc/passwd-", "/etc/group-", "/etc/shadow-", "/etc/gshadow-", "/etc/subuid-",
        "/etc/subgid-", NULL };
    for (int i = 0; same[i]; i++)
        if (!strcmp(path, same[i]))
            return 1;
    return begins(path, "/etc/cups/subscriptions.conf") || begins(path, "/etc/lvm/archive/") ||
           begins(path, "/etc/lvm/backup/");
}

static int ignored(const char *patterns, int kind, const char *key)
{
    Buf full = {0};
    int hit = 0;
    buf_adds(&full, BL_PIECES[kind].name);
    buf_adds(&full, " ");
    buf_adds(&full, key);
    for (const char *p = patterns; *p && !hit;) {
        size_t n = strcspn(p, "\n");
        char *one = xstrndup(p, n);
        if (one[0] == '/')
            hit = kind == K_FILES && fnmatch(one, key, 0) == 0;
        else if (one[0])
            hit = fnmatch(one, full.s, 0) == 0;
        free(one);
        p += n + (p[n] == '\n');
    }
    buf_free(&full);
    return hit;
}

static void change(BlDrift *d, int task, int rank, Buf *text)
{
    if (d->len == d->cap) {
        d->cap = d->cap ? d->cap * 2 : 64;
        d->items = xrealloc(d->items, d->cap * sizeof *d->items);
    }
    BlChange *c = &d->items[d->len++];
    c->task = task;
    c->rank = rank;
    c->text = buf_take(text);
    d->tasks += task;
}

static void q(Buf *b, const char *s)
{
    ir_quote(b, s, strlen(s));
}

/* Names in a list, the first few in full. */
typedef struct {
    Buf names;
    int n;
} Names;
#define NAMES_MAX 12

static void name_add(Names *l, const char *name)
{
    if (l->n++ < NAMES_MAX) {
        if (l->names.len)
            buf_adds(&l->names, ", ");
        q(&l->names, name);
    }
}

static void names_change(BlDrift *d, Names *l, int task, int rank, const char *one,
                         const char *many, const char *after)
{
    if (l->n) {
        Buf t = {0};
        char num[160];
        snprintf(num, sizeof num, "%d %s", l->n, l->n == 1 ? one : many);
        buf_adds(&t, num);
        buf_adds(&t, after);
        buf_adds(&t, ": ");
        buf_adds(&t, l->names.s);
        if (l->n > NAMES_MAX) {
            snprintf(num, sizeof num, " and %d more", l->n - NAMES_MAX);
            buf_adds(&t, num);
        }
        change(d, task, rank, &t);
    }
    buf_free(&l->names);
    l->n = 0;
}

/* The words for each kind: new, gone, changed; %s is the key. */
static const struct {
    const char *fresh, *gone, *was;
} WORDS[] = {
    [K_USERS] = { "new user %s", "user %s is gone", "user %s changed" },
    [K_PASSWORDS] = { "password of new user %s", "user %s has no password entry now",
                      "password of %s" },
    [K_GROUPS] = { "new group %s", "group %s is gone", "group %s changed" },
    [K_SUDO] = { "new sudo rule %s", "sudo rule gone: %s", "sudo rule %s" },
    [K_KEYS] = { "new key that may log in: %s", "key that could log in is gone: %s",
                 "key that may log in changed: %s" },
    [K_LISTENING] = { "new listening port %s", "no longer listening: %s", "listening port %s" },
    [K_SERVICES] = { "service set to start at boot: %s", "service no longer set to start at boot: %s",
                     "service %s" },
    [K_SETUID] = { "new setuid or setgid program %s", "setuid or setgid program gone: %s",
                   "setuid or setgid program %s" },
    [K_CAPS] = { "new program with capabilities %s", "program no longer has capabilities: %s",
                 "capabilities of %s" },
    [K_SSHD] = { "ssh server setting new: %s", "ssh server setting gone: %s",
                 "ssh server setting %s" },
    [K_DEFENCES] = { "new: %s", "gone: %s", "%s" },
};

static void worded(Buf *b, const char *words, const char *key)
{
    const char *at = strstr(words, "%s");
    buf_add(b, words, (size_t)(at - words));
    q(b, key);
    buf_adds(b, at + 2);
}

static int is_system(const char *path)      /* not a place for local settings */
{
    return !begins(path, "/etc/") && !begins(path, "/root/") && !begins(path, "/var/") &&
           !begins(path, "/usr/local/");
}

/* What another kind already said, when `kinds` had changes. */
static int said_already(const char *path, unsigned kinds)
{
#define HAD(k) (kinds & 1u << (k))
    if (!strcmp(path, "/etc/passwd"))
        return HAD(K_USERS);
    if (!strcmp(path, "/etc/shadow"))
        return HAD(K_PASSWORDS);
    if (!strcmp(path, "/etc/group") || !strcmp(path, "/etc/gshadow"))
        return HAD(K_GROUPS);
    if (!strcmp(path, "/etc/subuid") || !strcmp(path, "/etc/subgid"))
        return HAD(K_USERS);
    if (!strcmp(path, "/etc/sudoers") || begins(path, "/etc/sudoers.d/"))
        return HAD(K_SUDO);
    if (begins(path, "/etc/ssh/sshd_config"))
        return HAD(K_SSHD);
    if (!strcmp(path, "/root/.ssh/authorized_keys"))
        return HAD(K_KEYS);
    if (begins(path, "/etc/systemd/system/") && (strstr(path, ".wants/") || strstr(path, ".requires/")))
        return HAD(K_SERVICES);
    return 0;
#undef HAD
}

typedef struct {
    BlDrift *d;
    const Baseline *old, *now;
    unsigned kinds;         /* those with changes told so far */
    int updated;            /* files an update accounts for */
    Names undigested;       /* and those it may, with no digest to say so */
    Names said;
} Files;

/* Was `pkg` installed, removed or updated between the two? */
static int pkg_moved(const Files *f, const char *pkg)
{
    unsigned both = f->old->read & f->now->read;
    if (!(both & 1u << K_PACKAGES) || !strcmp(pkg, "-"))
        return 0;
    const BlItem *o = find(f->old, K_PACKAGES, pkg), *n = find(f->now, K_PACKAGES, pkg);
    return !o || !n || strcmp(o->val, n->val) != 0;
}

static void in_package(Buf *b, const char *before, const char *pkg)
{
    buf_adds(b, before);
    q(b, pkg);
}

static void file_change(Files *f, const char *path, const char *was, const char *is)
{
    FileFact o, n;
    file_fact(was ? was : "", &o);
    file_fact(is ? is : "", &n);
    int content = !was || !is || o.link != n.link || strcmp(o.sha, n.sha) != 0 ||
                  (n.link && strcmp(o.target, n.target) != 0);
    int rights = was && is && !o.link && !n.link &&
                 (strcmp(o.mode, n.mode) != 0 || strcmp(o.owner, n.owner) != 0);
    if (!content && !rights)
        return;                             /* (only what the package manager says of it) */
    if (said_already(path, f->kinds)) {
        name_add(&f->said, path);
        return;
    }
    /* an update's doing? Only if the package manager's digest agrees */
    if (is && !strcmp(n.state, "ok") && pkg_moved(f, n.pkg)) {
        f->updated++;
        return;
    }
    if (is && !strcmp(n.state, "owned") && pkg_moved(f, n.pkg)) {
        name_add(&f->undigested, path);
        return;
    }
    if (!is && o.pkg[0] && pkg_moved(f, o.pkg)) {
        f->updated++;
        return;
    }
    int sys = is_system(path), rank = 60;
    Buf b = {0};
    if (!is) {
        q(&b, path);
        buf_adds(&b, " is gone");
        if (o.pkg[0] && strcmp(o.pkg, "-") != 0)
            in_package(&b, ", from package ", o.pkg);
    } else if (sys && !strcmp(n.state, "differs") && content) {
        rank = 0;
        buf_adds(&b, was ? "system file " : "new system file ");
        q(&b, path);
        in_package(&b, was ? " changed, and does not match its package " : " does not match its package ",
                   n.pkg);
    } else if (!was) {
        rank = sys ? 50 : 60;
        buf_adds(&b, n.link ? "new link " : "new file ");
        q(&b, path);
        if (n.link) {
            buf_adds(&b, " to ");
            q(&b, n.target);
        }
        if (sys && !strcmp(n.state, "none"))
            buf_adds(&b, ", from no package");
        else if (!strcmp(n.state, "ok"))
            in_package(&b, ", as in its package ", n.pkg);
        if (!n.link) {
            buf_adds(&b, ", ");
            Buf r = {0};
            buf_adds(&r, n.mode);
            buf_adds(&r, " ");
            buf_adds(&r, n.owner);
            q(&b, r.s);
            buf_free(&r);
        }
    } else if (n.link && o.link) {
        rank = sys ? 50 : 60;
        q(&b, path);
        buf_adds(&b, " points to ");
        q(&b, n.target);
        buf_adds(&b, " (it was ");
        q(&b, o.target);
        buf_adds(&b, ")");
    } else if (content) {
        rank = sys ? 50 : 60;
        q(&b, path);
        buf_adds(&b, " changed");
        if (o.link != n.link)
            buf_adds(&b, n.link ? " from a file to a link" : " from a link to a file");
        if (sys && !strcmp(n.state, "none"))
            buf_adds(&b, " (no package has it)");
        else if (!strcmp(n.state, "ok"))
            in_package(&b, ": it is now as in its package ", n.pkg);
    } else {
        rank = 55;
        q(&b, path);
        buf_adds(&b, " is now ");
        Buf r = {0};
        buf_adds(&r, n.mode);
        buf_adds(&r, " ");
        buf_adds(&r, n.owner);
        q(&b, r.s);
        r.len = 0;
        buf_adds(&r, o.mode);
        buf_adds(&r, " ");
        buf_adds(&r, o.owner);
        buf_adds(&b, " (it was ");
        q(&b, r.s);
        buf_adds(&b, ")");
        buf_free(&r);
    }
    change(f->d, 1, rank, &b);
}

static int by_rank(const void *x, const void *y)
{
    const BlChange *a = x, *b = y;
    if (a->task != b->task)
        return a->task ? -1 : 1;
    if (a->rank != b->rank)
        return a->rank < b->rank ? -1 : 1;
    return strcmp(a->text, b->text);
}

void bl_drift(const Baseline *old, const Baseline *now, const char *ignore, BlDrift *d)
{
    unsigned both = old->read & now->read;
    Buf lost = {0};
    for (int k = 0; k < K_COUNT; k++)
        if ((old->read ^ now->read) & 1u << k) {
            Buf *to = old->read & 1u << k ? &lost : &d->unread;
            if (to->len)
                buf_adds(to, ", ");
            buf_adds(to, BL_PIECES[k].what);
        }
    if (lost.len || now->broken[0]) {
        Buf b = {0};
        if (now->broken[0]) {
            buf_adds(&b, "its own ");
            q(&b, now->broken);
            buf_adds(&b, " does not work as it should: that alone is worth a look. ");
        }
        if (lost.len) {
            buf_adds(&b, now->broken[0] ? "So this" : "this");
            buf_adds(&b, " could not be read, though the baseline has it: ");
            buf_adds(&b, lost.s);
        }
        change(d, 1, 0, &b);
        d->lost = 1;
        buf_free(&lost);
    }
    Files f;
    memset(&f, 0, sizeof f);
    f.d = d;
    f.old = old;
    f.now = now;
    Names in = {{0}, 0}, out = {{0}, 0}, up = {{0}, 0};
    for (size_t i = 0, j = 0; i < old->len || j < now->len;) {
        int c = i == old->len ? 1 : j == now->len ? -1 : 0;
        if (!c) {
            const BlItem *o = &old->items[i], *n = &now->items[j];
            c = o->kind != n->kind ? (o->kind < n->kind ? -1 : 1) : strcmp(o->key, n->key);
        }
        const BlItem *o = c <= 0 ? &old->items[i++] : NULL;
        const BlItem *n = c >= 0 ? &now->items[j++] : NULL;
        const BlItem *one = o ? o : n;      /* (one of them there always is) */
        if (!one)
            break;
        int kind = one->kind;
        const char *key = one->key;
        if (!(both & 1u << kind) || (o && n && !strcmp(o->val, n->val)))
            continue;
        if (kind == K_FILES && never_told(key))
            continue;
        if (ignored(ignore, kind, key)) {
            d->left_out++;
            continue;
        }
        if (kind == K_FILES) {
            file_change(&f, key, o ? o->val : NULL, n ? n->val : NULL);
            continue;
        }
        if (kind == K_PACKAGES) {
            name_add(!o ? &in : !n ? &out : &up, key);
            continue;
        }
        f.kinds |= 1u << kind;
        Buf b = {0};
        int rank = 10 + kind;
        if (kind == K_USERS && n && begins(n->val, "uid 0,") && strcmp(key, "root") != 0) {
            rank = 1;
            buf_adds(&b, "root by another name: ");
        }
        worded(&b, !o ? WORDS[kind].fresh : !n ? WORDS[kind].gone : WORDS[kind].was, key);
        if (o && n) {
            buf_adds(&b, ": ");
            q(&b, n->val);
            buf_adds(&b, " (it was ");
            q(&b, o->val);
            buf_adds(&b, ")");
        } else if (n && n->val[0]) {
            buf_adds(&b, ": ");
            q(&b, n->val);
        } else if (o && o->val[0]) {
            buf_adds(&b, " (it was ");
            q(&b, o->val);
            buf_adds(&b, ")");
        }
        change(d, 1, rank, &b);
    }
    names_change(d, &in, 1, 70, "package installed", "packages installed", "");
    names_change(d, &out, 1, 71, "package removed", "packages removed", "");
    names_change(d, &up, 0, 80, "package updated", "packages updated", "");
    char t[200];
    Buf b = {0};
    if (f.updated) {
        snprintf(t, sizeof t, "%d file%s changed with those packages, each as its package has it",
                 f.updated, f.updated == 1 ? "" : "s");
        buf_adds(&b, t);
        change(d, 0, 81, &b);
    }
    names_change(d, &f.undigested, 0, 82, "file", "files",
                 " of those packages changed too, with no digest there to check");
    names_change(d, &f.said, 0, 83, "file changed as told above", "files changed as told above", "");
    if (d->len)
        qsort(d->items, d->len, sizeof *d->items, by_rank);
}

void bl_drift_free(BlDrift *d)
{
    for (size_t i = 0; i < d->len; i++)
        free(d->items[i].text);
    free(d->items);
    buf_free(&d->unread);
    memset(d, 0, sizeof *d);
}

int bl_drift_has(const BlDrift *d, const char *text)
{
    for (size_t i = 0; i < d->len; i++)
        if (!strcmp(d->items[i].text, text))
            return 1;
    return 0;
}

/* --- a first baseline ---------------------------------------------------- */

void bl_doubts(const Baseline *b, StrVec *out)
{
    BlDrift d;
    memset(&d, 0, sizeof d);
    Names differ = {{0}, 0}, none = {{0}, 0}, open = {{0}, 0};
    for (size_t i = 0; i < b->len; i++) {
        const BlItem *t = &b->items[i];
        if (t->kind == K_USERS && begins(t->val, "uid 0,") && strcmp(t->key, "root") != 0) {
            Buf x = {0};
            buf_adds(&x, "account ");
            q(&x, t->key);
            buf_adds(&x, " has user ID 0: it is root by another name");
            change(&d, 1, 0, &x);
        } else if (t->kind == K_PASSWORDS && !strcmp(t->val, "no password")) {
            name_add(&open, t->key);
        } else if (t->kind == K_FILES && is_system(t->key)) {
            FileFact f;
            file_fact(t->val, &f);
            if (!strcmp(f.state, "differs"))
                name_add(&differ, t->key);
            else if (!strcmp(f.state, "none") && !f.link)
                name_add(&none, t->key);
        }
    }
    names_change(&d, &open, 1, 1, "account needs no password", "accounts need no password", "");
    names_change(&d, &differ, 1, 2, "system file does not match its package",
                 "system files do not match their package", "");
    names_change(&d, &none, 1, 3, "file in the system folders is from no package",
                 "files in the system folders are from no package", "");
    if (d.len)
        qsort(d.items, d.len, sizeof *d.items, by_rank);
    for (size_t i = 0; i < d.len; i++)
        sv_push(out, xstrdup(d.items[i].text));
    bl_drift_free(&d);
}

void bl_counts(const Baseline *b, Buf *out)
{
    int n[K_COUNT] = { 0 };
    for (size_t i = 0; i < b->len; i++)
        n[b->items[i].kind]++;
    static const int say[] = { K_FILES, K_PACKAGES, K_USERS, K_LISTENING, K_SERVICES, K_SETUID };
    for (size_t i = 0; i < sizeof say / sizeof say[0]; i++)
        if (b->read & 1u << say[i]) {
            char t[120];
            snprintf(t, sizeof t, "%s%d %s", out->len ? ", " : "", n[say[i]], BL_PIECES[say[i]].what);
            buf_adds(out, t);
        }
    int missing = 0;
    for (int k = 0; k < K_COUNT; k++)
        if (!(b->read & 1u << k)) {
            buf_adds(out, missing++ ? ", " : "\n  could not be read there: ");
            buf_adds(out, BL_PIECES[k].what);
        }
}
