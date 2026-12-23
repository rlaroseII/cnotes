/*
 * What cnotes ir collects, and the reading of it (ir.h says how).
 */
#define _XOPEN_SOURCE 700
#include "ir.h"
#include "hosts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* In order of how soon each is gone. They read, and change nothing. */
const IrPiece IR_PIECES[] = {
    { "clock", "its clock, uptime, name and system", 0,
      "date -u +%s; date -u +%Y-%m-%dT%H:%M:%SZ; date; uptime; uname -a; "
      "cat /etc/os-release; id" },
    { "users-now", "who is logged in", 0,
      "w 2>/dev/null || who -a; echo; loginctl list-sessions --no-pager 2>/dev/null" },
    { "processes", "every process, as a tree", 0,
      "ps -ww -eo pid,ppid,user,lstart,etime,stat,args --forest 2>/dev/null || ps -ef" },
    { "executables", "the file each process runs (pid, uid, file, command line)", 1,
      "for p in /proc/[0-9]*; do e=$(readlink \"$p/exe\" 2>/dev/null) || continue; "
      "[ -n \"$e\" ] || continue; "
      "printf '%s\\t%s\\t%s\\t%s\\n' \"${p#/proc/}\" \"$(stat -c %u \"$p\" 2>/dev/null)\" \"$e\" "
      "\"$(tr '\\000\\n\\t' '   ' < \"$p/cmdline\" 2>/dev/null | head -c 400)\"; done" },
    { "connections", "network connections and who holds them", 1,
      "ss -tunap 2>/dev/null || netstat -tunap" },
    { "listening", "listening ports and who holds them", 1,
      "ss -tulpn 2>/dev/null || netstat -tulpn" },
    { "network", "addresses, routes, neighbours, name servers, /etc/hosts", 0,
      "ip addr; echo; ip route; ip -6 route; echo; ip neigh; echo; cat /etc/resolv.conf; echo; "
      "cat /etc/hosts" },
    { "modules", "kernel modules, and whether the kernel is tainted", 0,
      "echo \"tainted: $(cat /proc/sys/kernel/tainted)\"; cat /proc/modules" },
    { "mounts", "mounted filesystems and their space", 0,
      "cat /proc/mounts; echo; df -h" },
    { "logins", "recent logins, and failed ones", 1,
      "last -Fwi -n 500 2>/dev/null || last -n 500; echo; echo '-- failed (lastb)'; "
      "lastb -Fwi -n 500" },
    { "auth", "ssh, sudo and su in the logs", 1,
      "if command -v journalctl >/dev/null; then "
      "journalctl -q --no-pager -o short-iso --since=\"-${D}d\" _COMM=sshd + _COMM=sshd-session + "
      "_COMM=sudo + _COMM=su; fi; "
      "for f in /var/log/secure /var/log/auth.log; do [ -e $f ] && { echo \"-- $f\"; "
      "tail -n 20000 $f; }; done; :" },
    { "accounts", "users, groups, sudo rules, password states (no hashes)", 1,
      "cat /etc/passwd; echo; echo '-- groups'; cat /etc/group; echo; echo '-- sudo'; "
      "grep -rv '^[[:space:]]*#' /etc/sudoers /etc/sudoers.d 2>&1 | grep -v ':[[:space:]]*$'; "
      "echo; echo '-- passwords'; cut -d: -f1 /etc/passwd | while read -r u; do "
      "passwd -S \"$u\" 2>&1; done" },
    { "ssh-keys", "the keys that may log in, and when those files changed", 1,
      "cut -d: -f6 /etc/passwd | sort -u | while read -r h; do "
      "for f in \"$h/.ssh/authorized_keys\" \"$h/.ssh/authorized_keys2\"; do [ -f \"$f\" ] || continue; "
      "find \"$f\" \\( -mtime -$D -o -ctime -$D \\) -printf 'recent\\t%TY-%Tm-%Td %TH:%TM\\t%p\\n'; "
      "ls -ln \"$f\"; cat \"$f\"; echo; done; done" },
    { "scheduled", "cron, at and systemd timers", 1,
      "for f in /etc/crontab /etc/anacrontab /etc/cron.d/* /var/spool/cron/* "
      "/var/spool/cron/crontabs/*; do [ -f \"$f\" ] && { echo \"-- $f\"; cat \"$f\"; echo; }; done; "
      "ls -la /etc/cron.hourly /etc/cron.daily /etc/cron.weekly /etc/cron.monthly 2>/dev/null; "
      "echo; echo '-- at'; ls -la /var/spool/at /var/spool/cron/atjobs 2>/dev/null; echo; "
      "echo '-- timers'; systemctl list-timers --all --no-pager" },
    { "services", "services, what starts at boot, unit files changed lately", 0,
      "systemctl list-units --type=service --all --no-pager; echo; "
      "systemctl list-unit-files --state=enabled --no-pager; echo; echo '-- changed lately'; "
      "find /etc/systemd /run/systemd/system /usr/lib/systemd /usr/local/lib/systemd "
      "/root/.config/systemd /home/*/.config/systemd -type f \\( -mtime -$D -o -ctime -$D \\) "
      "-printf '%T+ %u %p\\n' 2>/dev/null | sort -r" },
    { "startup", "shell and boot start-up files", 1,
      "for f in /etc/rc.local /etc/rc.d/rc.local /etc/profile /etc/bashrc /etc/bash.bashrc "
      "/etc/environment /root/.bashrc /root/.bash_profile /root/.profile; do "
      "[ -f \"$f\" ] && { echo \"-- $f\"; cat \"$f\"; echo; }; done; "
      "ls -la /etc/profile.d /etc/init.d 2>/dev/null; :" },
    { "preload", "/etc/ld.so.preload (normally not there)", 0,
      "[ -e /etc/ld.so.preload ] && cat /etc/ld.so.preload; :" },
    { "recent-files", "files changed lately in /etc, /tmp, homes and the like", 1,
      "find /etc /usr/local /opt /root /home /tmp /var/tmp /dev/shm /var/spool/cron /var/www "
      "-xdev -type f \\( -mtime -$D -o -ctime -$D \\) "
      "-printf '%T+ changed %C+ %u:%g %m %s %p\\n' 2>/dev/null | sort -r | "
      "awk 'NR<=20000 {print} END {if (NR>20000) print \"(the newest 20000 of \" NR \")\"}'" },
    { "setuid", "programs that run as their owner", 1,
      "find / -xdev -type f \\( -perm -4000 -o -perm -2000 \\) "
      "-printf '%m\\t%u:%g\\t%TY-%Tm-%Td\\t%p\\n' 2>/dev/null; "
      "find /tmp /var/tmp /dev/shm /home -xdev -type f -perm -4000 "
      "-printf '%m\\t%u:%g\\t%TY-%Tm-%Td\\t%p\\n' 2>/dev/null" },
    { "packages", "packages installed or updated last", 0,
      "if command -v rpm >/dev/null && [ -d /var/lib/rpm -o -d /usr/lib/sysimage/rpm ]; then "
      "rpm -qa --last | head -n 300; fi; "
      "[ -f /var/log/dpkg.log ] && grep -hE ' (install|upgrade|remove) ' /var/log/dpkg.log | "
      "tail -n 300; :" },
    { "defences", "SELinux, the firewall, auditing", 1,
      "echo \"SELinux: $(getenforce 2>/dev/null || echo none)\"; "
      "firewall-cmd --list-all 2>/dev/null; nft list ruleset 2>/dev/null; "
      "auditctl -s 2>/dev/null; for u in firewalld auditd rsyslog systemd-journald chronyd; do "
      "echo \"$u: $(systemctl is-active $u 2>/dev/null)\"; done" },
    { "logs", "the log files, their sizes and times", 1,
      "ls -laR --time-style=full-iso /var/log" },
    { IR_HISTORY, "shell histories (only with --history: they may hold passwords)", 1,
      "cut -d: -f6 /etc/passwd | sort -u | while read -r h; do "
      "for f in \"$h/.bash_history\" \"$h/.zsh_history\" \"$h/.ash_history\"; do "
      "[ -f \"$f\" ] && { echo \"-- $f\"; ls -ln \"$f\"; cat \"$f\"; echo; }; done; done; :" },
    { NULL, NULL, 0, NULL },
};

int ir_piece_ok(const char *name)
{
    for (size_t i = 0; IR_PIECES[i].name; i++)
        if (!strcmp(IR_PIECES[i].name, name))
            return 1;
    return 0;
}

static void script_head(const char *token, const char *setup, const char *promise, size_t max, int secs,
                        int quiet, Buf *out)
{
    char head[1400];
    snprintf(head, sizeof head,
             "# cnotes: reads. It %s.\n"
             "PATH=/usr/sbin:/usr/bin:/sbin:/bin; LC_ALL=C; export PATH LC_ALL\n"
             "%s"
             "unset HISTFILE\n"
             "L=; command -v timeout >/dev/null 2>&1 && L='timeout %d'\n"
             "piece() {\n"
             "%s"
             "  printf '\\n%s begin %%s\\n' \"$1\"\n"
             "  $L sh -c \"$2\" </dev/null 2>&1 | head -c %zu\n"
             "  printf '\\n%s end %%s\\n' \"$1\"\n"
             "}\n", promise, setup, secs, quiet ? "" : "  echo \"   $1\" >&2\n", token, max, token);
    buf_adds(out, head);
}

static void script_piece(const IrPiece *p, Buf *out)
{
    buf_adds(out, "piece ");
    buf_adds(out, p->name);
    buf_adds(out, " ");
    hosts_shell_quote(out, p->cmd);
    buf_adds(out, "\n");
}

void ir_script_of(const IrPiece *pieces, const char *token, const char *setup, const char *promise,
                  size_t max, int secs, int quiet, Buf *out)
{
    script_head(token, setup, promise, max, secs, quiet, out);
    for (size_t i = 0; pieces[i].name; i++)
        script_piece(&pieces[i], out);
    buf_adds(out, "exit 0\n");
}

void ir_script(const char *token, int days, const StrVec *only, int history, Buf *out)
{
    char setup[60];
    snprintf(setup, sizeof setup, "D=%d; export D\n", days);
    script_head(token, setup, "changes nothing, and writes no file, there", IR_PIECE_MAX, 60, 0, out);
    for (size_t i = 0; IR_PIECES[i].name; i++) {
        const IrPiece *p = &IR_PIECES[i];
        int is_history = !strcmp(p->name, IR_HISTORY);
        int want = only->len ? sv_has_i(only, p->name) : !is_history;
        if (!want && !(is_history && history))
            continue;
        script_piece(p, out);
    }
    buf_adds(out, "exit 0\n");
}

/* --- a machine's tools, and who asks ------------------------------------- */

/* The lowest priority, so it does not slow the machine down; then a
 * question with a known answer for each tool the pieces need. If one answers
 * wrong (broken, or put there by someone), nothing is said to be read. */
const char IR_SETUP[] =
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

int ir_as_root(const IrParts *p)
{
    const IrPart *id = ir_part(p, "id");
    return id && !strncmp(id->data, "0\n", 2);
}

void ir_broken(const IrParts *p, char *out, size_t n)
{
    const IrPart *id = ir_part(p, "id");
    const char *bad = id ? strchr(id->data, '\n') : NULL;
    out[0] = '\0';
    if (!bad)
        return;
    bad += 1 + strspn(bad + 1, " ");
    snprintf(out, n, "%.*s", (int)strcspn(bad, "\n"), bad);
    for (char *c = out; *c; c++)
        if (!strchr("abcdefghijklmnopqrstuvwxyz0123456789 ", *c))
            *c = '?';
}

/* --- reading what came back --------------------------------------------- */

static void part_add(IrParts *out, const char *name, size_t nl, const char *data, size_t len,
                     int whole)
{
    if (out->len == out->cap) {
        out->cap = out->cap ? out->cap * 2 : 32;
        out->items = xrealloc(out->items, out->cap * sizeof *out->items);
    }
    IrPart *p = &out->items[out->len++];
    snprintf(p->name, sizeof p->name, "%.*s", (int)(nl > 39 ? 39 : nl), name);
    p->data = xmalloc(len + 1);
    if (len)
        memcpy(p->data, data, len);
    p->data[len] = '\0';
    p->len = len;
    p->whole = whole;
}

void ir_parse(const char *text, size_t n, const char *token, IrParts *out)
{
    size_t tl = strlen(token);
    const char *end = text + n, *name = NULL, *start = NULL;
    size_t nl = 0;
    if (!tl)
        return;
    for (const char *p = text; p < end;) {
        const char *e = memchr(p, '\n', (size_t)(end - p));
        const char *le = e ? e : end;
        size_t len = (size_t)(le - p);
        if (len > tl + 7 && !memcmp(p, token, tl) && !memcmp(p + tl, " begin ", 7) && e) {
            if (name)                       /* (its end never came) */
                part_add(out, name, nl, start, (size_t)(p - start), 0);
            name = p + tl + 7;
            nl = len - tl - 7;
            start = e + 1;
            if (nl > 39 || strspn(name, "abcdefghijklmnopqrstuvwxyz-") < nl)
                name = NULL;
        } else if (name && len == tl + 5 + nl && !memcmp(p, token, tl) &&
                   !memcmp(p + tl, " end ", 5) && !memcmp(p + tl + 5, name, nl)) {
            size_t dl = (size_t)(p - start);
            if (dl && start[dl - 1] == '\n')
                dl--;                       /* the marker's own newline */
            part_add(out, name, nl, start, dl, 1);
            name = NULL;
        }
        p = e ? e + 1 : end;
    }
    if (name)
        part_add(out, name, nl, start, (size_t)(end - start), 0);
}

const IrPart *ir_part(const IrParts *p, const char *name)
{
    for (size_t i = 0; i < p->len; i++)
        if (!strcmp(p->items[i].name, name))
            return &p->items[i];
    return NULL;
}

void ir_parts_free(IrParts *p)
{
    for (size_t i = 0; i < p->len; i++)
        free(p->items[i].data);
    free(p->items);
    memset(p, 0, sizeof *p);
}

/* --- facts --------------------------------------------------------------- */

int ir_fact_next(IrFact *f)
{
    while (f->at && *f->at) {
        size_t n = strcspn(f->at, "\n");
        free(f->line);
        f->line = xstrndup(f->at, n);
        f->at += n + (f->at[n] == '\n');
        char *tab = strchr(f->line, '\t');
        if (tab && tab > f->line) {
            *tab = '\0';
            f->key = f->line;
            f->val = tab + 1;
            return 1;
        }
    }
    free(f->line);
    f->line = NULL;
    return 0;
}

const char *ir_text(const IrParts *p, const char *name)
{
    const IrPart *t = ir_part(p, name);
    if (!t || !t->whole)
        return NULL;
    size_t n = strlen(t->data);
    while (n && t->data[n - 1] == '\n')
        n--;
    if (n < 3 || memcmp(t->data + n - 3, "=ok", 3) != 0 || (n > 3 && t->data[n - 4] != '\n'))
        return NULL;
    return t->data;
}

void ir_fact(const char *text, const char *key, char *out, size_t n)
{
    IrFact f = { text, NULL, NULL, NULL };
    out[0] = '\0';
    while (ir_fact_next(&f))
        if (!strcmp(f.key, key)) {
            snprintf(out, n, "%s", f.val);
            free(f.line);
            return;
        }
}

int ir_has(const char *text, const char *key, const char *val)
{
    char v[200];
    ir_fact(text, key, v, sizeof v);
    return val ? !strcmp(v, val) : v[0] != '\0';
}

/* --- worth a look -------------------------------------------------------- */

#define EACH_MAX 8          /* lines of one kind; the evidence has the rest */

void ir_quote(Buf *b, const char *s, size_t n)
{
    buf_adds(b, "`");
    size_t put = 0;
    for (size_t i = 0; i < n && s[i];) {
        unsigned cp;
        char ch[8];
        size_t k = 0;
        while (k < 4 && i + k < n && s[i + k]) {
            ch[k] = s[i + k];
            k++;
        }
        ch[k] = '\0';
        size_t u = utf8_decode(ch, &cp);
        if (!u)
            break;
        if (put + u > 160) {
            buf_adds(b, "...");
            break;
        }
        int bad = cp < 32 || (cp >= 127 && cp < 160) || cp == '`' || cp == 0xFFFD ||
                  cp > 0x10FFFF ||
                  (cp >= 0x200B && cp <= 0x200F) || (cp >= 0x2028 && cp <= 0x202E) ||
                  (cp >= 0x2066 && cp <= 0x2069);
        if (bad)
            buf_adds(b, "?");
        else
            buf_add(b, ch, u);
        put += bad ? 1 : u;
        i += u;
    }
    if (!put)
        buf_adds(b, "?");
    buf_adds(b, "`");
}

typedef struct {
    StrVec *out;
    int n;
    const char *more;       /* where the rest are */
} Kind;

static void found(Kind *k, Buf *line)
{
    k->n++;
    if (k->n <= EACH_MAX)
        sv_push(k->out, buf_take(line));
    else
        buf_free(line);
}

static void kind_end(Kind *k, const char *what)
{
    if (k->n > EACH_MAX) {
        char m[160];
        snprintf(m, sizeof m, "%d more like that: %s, in %s", k->n - EACH_MAX, what, k->more);
        sv_push(k->out, xstrdup(m));
    }
}

static int starts(const char *s, size_t n, const char *with)
{
    size_t l = strlen(with);
    return n >= l && !memcmp(s, with, l);
}

static int in_scratch(const char *s, size_t n)
{
    return starts(s, n, "/tmp/") || starts(s, n, "/var/tmp/") || starts(s, n, "/dev/shm/");
}

/* `word` in the n bytes at s? The place, or NULL. */
static const char *within(const char *s, size_t n, const char *word)
{
    size_t l = strlen(word);
    for (size_t i = 0; l && i + l <= n; i++)
        if (s[i] == word[0] && !memcmp(s + i, word, l))
            return s + i;
    return NULL;
}

static const char *last_within(const char *s, size_t n, const char *word)
{
    size_t l = strlen(word);
    for (size_t i = n >= l ? n - l + 1 : 0; i-- > 0;)
        if (!memcmp(s + i, word, l))
            return s + i;
    return NULL;
}

/* Tab-separated field k of a line of n bytes. */
static const char *tab_field(const char *s, size_t n, int k, size_t *len)
{
    const char *end = s + n;
    *len = 0;
    for (; k > 0; k--) {
        s = memchr(s, '\t', (size_t)(end - s));
        if (!s)
            return NULL;
        s++;
    }
    const char *t = memchr(s, '\t', (size_t)(end - s));
    *len = (size_t)((t ? t : end) - s);
    return s;
}

/* The next line of a piece: its start and length; 0 at the end. */
static int next_line(const IrPart *p, size_t *at, const char **s, size_t *n)
{
    if (!p || *at >= p->len)
        return 0;
    *s = p->data + *at;
    const char *e = memchr(*s, '\n', p->len - *at);
    *n = e ? (size_t)(e - *s) : p->len - *at;
    *at += *n + 1;
    return 1;
}

typedef struct {
    char ip[64];
    long failed;
    int told;               /* a login after those failures is in the list */
} Source;

static Source *source_of(Source **v, size_t *n, size_t *cap, const char *ip, size_t len)
{
    if (!len || len >= sizeof (*v)->ip)
        return NULL;
    for (size_t i = 0; i < *n; i++)
        if (strlen((*v)[i].ip) == len && !memcmp((*v)[i].ip, ip, len))
            return &(*v)[i];
    if (*n >= 4096)                         /* (a spray from everywhere: the first ones) */
        return NULL;
    if (*n == *cap) {
        *cap = *cap ? *cap * 2 : 64;
        *v = xrealloc(*v, *cap * sizeof **v);
    }
    Source *s = &(*v)[(*n)++];
    memset(s, 0, sizeof *s);
    memcpy(s->ip, ip, len);
    return s;
}

static int more_failed(const void *a, const void *b)
{
    long x = ((const Source *)a)->failed, y = ((const Source *)b)->failed;
    return x < y ? 1 : x > y ? -1 : 0;
}

/* sshd's "Failed password for [invalid user] U from IP port N" and
 * "Accepted METHOD for U from IP port N". U may hold anything, so the
 * address is after the last " from ". */
static void triage_auth(const IrPart *p, StrVec *out)
{
    Source *v = NULL;
    size_t n = 0, cap = 0, at = 0, len;
    const char *s;
    Kind k = { out, 0, "auth.txt" };
    while (next_line(p, &at, &s, &len)) {
        const char *tag = within(s, len, "sshd");
        if (!tag)
            continue;
        size_t left = len - (size_t)(tag - s);
        const char *msg = within(tag, left, "]: ");
        if (!msg)
            continue;
        msg += 3;
        size_t ml = len - (size_t)(msg - s);
        int failed = starts(msg, ml, "Failed "), ok = starts(msg, ml, "Accepted ");
        if (!failed && !ok)
            continue;
        const char *from = last_within(msg, ml, " from ");
        const char *who = within(msg, ml, " for ");
        if (!from || !who || who >= from)
            continue;
        const char *ip = from + 6;
        size_t il = 0, room = ml - (size_t)(ip - msg);
        while (il < room && ip[il] != ' ')
            il++;
        Source *src = source_of(&v, &n, &cap, ip, il);
        if (!src)
            continue;
        if (failed) {
            src->failed++;
        } else if (src->failed >= 5 && !src->told) {
            src->told = 1;
            Buf b = {0};
            buf_adds(&b, "ssh login accepted for ");
            ir_quote(&b, who + 5, (size_t)(from - who - 5));
            buf_adds(&b, " from ");
            ir_quote(&b, ip, il);
            char t[80];
            snprintf(t, sizeof t, " after %ld failed from there: is that login expected?",
                     src->failed);
            buf_adds(&b, t);
            found(&k, &b);
        }
    }
    kind_end(&k, "logins after failures");
    if (n)
        qsort(v, n, sizeof *v, more_failed);
    long total = 0;
    size_t many = 0;
    for (size_t i = 0; i < n; i++) {
        total += v[i].failed;
        many += v[i].failed >= 10;
    }
    if (many) {
        Buf b = {0};
        char t[120];
        snprintf(t, sizeof t, "%ld failed ssh logins, from %zu address%s with 10 or more; most from ",
                 total, many, many == 1 ? "" : "es");
        buf_adds(&b, t);
        ir_quote(&b, v[0].ip, strlen(v[0].ip));
        snprintf(t, sizeof t, " (%ld)", v[0].failed);
        buf_adds(&b, t);
        sv_push(out, buf_take(&b));
    }
    free(v);
}

void ir_triage(const IrParts *p, long long now, StrVec *out)
{
    const char *s, *f;
    size_t at, n, fl;

    /* its clock against ours: every time in the evidence is by its clock */
    const IrPart *c = ir_part(p, "clock");
    if (c && c->len && c->data[0] >= '0' && c->data[0] <= '9') {
        long long off = strtoll(c->data, NULL, 10) - now;
        if (off > 10 || off < -10) {
            char t[200];
            snprintf(t, sizeof t, "its clock is %lld seconds %s this computer's: allow for that in "
                     "every time below and in the evidence", off > 0 ? off : -off,
                     off > 0 ? "ahead of" : "behind");
            sv_push(out, xstrdup(t));
        }
    }

    Kind gone = { out, 0, "executables.txt" }, odd = { out, 0, "executables.txt" };
    at = 0;
    while (next_line(ir_part(p, "executables"), &at, &s, &n)) {
        size_t pl, el = 0, al = 0;
        const char *pid = tab_field(s, n, 0, &pl), *exe = tab_field(s, n, 2, &el),
                   *args = tab_field(s, n, 3, &al);
        if (!pid || !exe)
            continue;
        int memory = starts(exe, el, "/memfd:");
        int deleted = el > 10 && !memcmp(exe + el - 10, " (deleted)", 10);
        int scratch = in_scratch(exe, el);
        if (!memory && !deleted && !scratch)
            continue;
        Buf b = {0};
        buf_adds(&b, "process ");
        buf_add(&b, pid, strspn(pid, "0123456789") < pl ? strspn(pid, "0123456789") : pl);
        buf_adds(&b, memory ? " runs from memory, with no file: "
                     : scratch && deleted ? " runs a deleted file from a scratch folder: "
                     : scratch ? " runs from a scratch folder: "
                               : " runs a file since deleted: ");
        ir_quote(&b, exe, el);
        while (args && al && args[al - 1] == ' ')
            al--;
        if (args && al) {
            buf_adds(&b, ", as ");
            ir_quote(&b, args, al);
        }
        if (deleted && !scratch && !memory)
            buf_adds(&b, " (usual after an update, until it restarts)");
        found(memory || scratch ? &odd : &gone, &b);
    }
    kind_end(&odd, "processes from odd places");
    kind_end(&gone, "processes whose file is gone");

    const IrPart *pre = ir_part(p, "preload");
    if (pre && pre->len && strspn(pre->data, " \t\r\n") < pre->len) {
        Buf b = {0};
        buf_adds(&b, "/etc/ld.so.preload loads a library into every program: ");
        size_t sp = strspn(pre->data, " \t\r\n");
        ir_quote(&b, pre->data + sp, strcspn(pre->data + sp, "\n"));
        sv_push(out, buf_take(&b));
    }

    Kind zero = { out, 0, "accounts.txt" };
    at = 0;
    while (next_line(ir_part(p, "accounts"), &at, &s, &n)) {
        if (starts(s, n, "-- groups"))
            break;
        const char *c1 = memchr(s, ':', n);
        const char *c2 = c1 ? memchr(c1 + 1, ':', n - (size_t)(c1 + 1 - s)) : NULL;
        if (!c2 || !starts(c2, n - (size_t)(c2 - s), ":0:") || starts(s, n, "root:"))
            continue;
        Buf b = {0};
        buf_adds(&b, "account ");
        ir_quote(&b, s, (size_t)(c1 - s));
        buf_adds(&b, " has user ID 0: it is root by another name");
        found(&zero, &b);
    }
    kind_end(&zero, "accounts with user ID 0");

    Kind keys = { out, 0, "ssh-keys.txt" };
    at = 0;
    while (next_line(ir_part(p, "ssh-keys"), &at, &s, &n)) {
        size_t dl;
        const char *when = tab_field(s, n, 1, &dl);
        if (!starts(s, n, "recent\t") || !when || !(f = tab_field(s, n, 2, &fl)))
            continue;
        Buf b = {0};
        buf_adds(&b, "the keys that may log in changed lately: ");
        ir_quote(&b, f, fl);
        buf_adds(&b, ", ");
        ir_quote(&b, when, dl);
        found(&keys, &b);
    }
    kind_end(&keys, "changed key files");

    Kind cron = { out, 0, "scheduled.txt" };
    char file[300] = "";
    at = 0;
    while (next_line(ir_part(p, "scheduled"), &at, &s, &n)) {
        if (starts(s, n, "-- at") || starts(s, n, "-- timers"))
            break;
        if (starts(s, n, "-- /")) {
            snprintf(file, sizeof file, "%.*s", (int)(n - 3 > 290 ? 290 : n - 3), s + 3);
            continue;
        }
        size_t lead = 0;
        while (lead < n && (s[lead] == ' ' || s[lead] == '\t'))
            lead++;
        if (lead == n || s[lead] == '#' || !file[0])
            continue;
        if (!within(s, n, "/tmp/") && !within(s, n, "/dev/shm/") && !within(s, n, "curl ") &&
            !within(s, n, "wget ") && !within(s, n, "base64"))
            continue;
        Buf b = {0};
        buf_adds(&b, "cron, ");
        ir_quote(&b, file, strlen(file));
        buf_adds(&b, ", downloads, decodes or runs from a scratch folder: ");
        ir_quote(&b, s + lead, n - lead);
        found(&cron, &b);
    }
    kind_end(&cron, "cron lines");

    Kind suid = { out, 0, "setuid.txt" };
    StrVec seen = {0};                      /* (/tmp may be on / and be found twice) */
    at = 0;
    while (next_line(ir_part(p, "setuid"), &at, &s, &n)) {
        f = tab_field(s, n, 3, &fl);
        if (!f || (!in_scratch(f, fl) && !starts(f, fl, "/home/") && !starts(f, fl, "/root/")))
            continue;
        char *path = xstrndup(f, fl);
        int again = 0;
        for (size_t i = 0; i < seen.len && !again; i++)
            again = !strcmp(seen.items[i], path);
        if (again || seen.len >= 1000) {
            free(path);
            continue;
        }
        sv_push(&seen, path);
        Buf b = {0};
        buf_adds(&b, "a setuid or setgid program where none belongs: ");
        ir_quote(&b, f, fl);
        found(&suid, &b);
    }
    sv_free(&seen);
    kind_end(&suid, "setuid programs");

    triage_auth(ir_part(p, "auth"), out);
}

/* --- a case's timeline --------------------------------------------------- */

static int is_stamp(const char *s)          /* 2026-12-22T14:05:30Z */
{
    static const char shape[] = "dddd-dd-ddTdd:dd:ddZ";
    for (size_t i = 0; shape[i]; i++)
        if (shape[i] == 'd' ? s[i] < '0' || s[i] > '9' : s[i] != shape[i])
            return 0;
    return 1;
}

int ir_stamp(const char *in, char *out, size_t n)
{
    int y, mo, d, h, mi, se = 0, used = 0;
    static const int days[] = { 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (strlen(in) > 20 || strspn(in, "0123456789-:T Z") != strlen(in) ||
        sscanf(in, "%4d-%2d-%2d%*1[T ]%2d:%2d%n", &y, &mo, &d, &h, &mi, &used) != 5 || !used)
        return -1;
    const char *rest = in + used;
    if (*rest == ':') {
        int u = 0;
        if (sscanf(rest, ":%2d%n", &se, &u) != 1)
            return -1;
        rest += u;
    }
    if (*rest == 'Z')
        rest++;
    if (*rest || y < 1970 || y > 9999 || mo < 1 || mo > 12 || d < 1 || d > days[mo - 1] || h < 0 ||
        h > 23 || mi < 0 || mi > 59 || se < 0 || se > 59)
        return -1;
    if (mo == 2 && d == 29 && (y % 4 || (y % 100 == 0 && y % 400)))
        return -1;
    snprintf(out, n, "%04d-%02d-%02dT%02d:%02d:%02dZ", y, mo, d, h, mi, se);
    return 0;
}

char *ir_timeline_add(const char *text, const char *stamp, const char *what)
{
    Buf line = {0}, b = {0};
    buf_adds(&line, "- ");
    buf_adds(&line, stamp);
    buf_adds(&line, " ");
    for (const char *p = what; *p; p++)     /* one line */
        buf_add(&line, (unsigned char)*p < 32 ? " " : p, 1);
    buf_adds(&line, "\n");
    size_t put = strlen(text);
    int any = 0;
    for (const char *p = text; *p;) {
        const char *e = strchr(p, '\n');
        const char *next = e ? e + 1 : p + strlen(p);
        if (!strncmp(p, "- ", 2) && is_stamp(p + 2)) {
            if (strncmp(p + 2, stamp, 20) > 0) {
                put = (size_t)(p - text);
                break;
            }
            put = (size_t)(next - text);
            any = 1;
        } else if (any && (p[0] == ' ' || p[0] == '\t')) {
            put = (size_t)(next - text);    /* (what is indented under that line) */
        }
        p = next;
    }
    buf_add(&b, text, put);
    if (put && text[put - 1] != '\n')
        buf_adds(&b, "\n");
    buf_add(&b, line.s, line.len);
    buf_adds(&b, text + put);
    buf_free(&line);
    return buf_take(&b);
}
