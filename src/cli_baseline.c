/*
 * cnotes baseline HOST...|here [--sudo] [--replace] [--jobs N] [--no-note]
 *                              [--dry-run]
 * cnotes baseline                      the baselines there are
 * cnotes drift [HOST...] [--last | --accept] [--quiet] [--jobs N]
 *              [--no-note] [--dry-run]
 *
 * A baseline is a machine's state while it is good (baseline.c says what),
 * kept as HOSTS/baselines/HOST/DATE.txt, the older ones too. drift takes the
 * same facts again and says what differs. What it saw is kept beside the
 * baseline as last.txt, so the next look knows which changes are new (only
 * those go into the note) and --accept makes exactly what was looked at
 * the new baseline, not what the machine has become since.
 */
#define _XOPEN_SOURCE 700
#include "baseline.h"
#include "cli.h"
#include "evidence.h"
#include "inventory.h"
#include "machine.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define NOTE_MAX 25         /* changes listed in a note, and on the screen */

typedef struct {
    Machine m;
    int sudo;
    char dir[1100];         /* its baselines' folder, vault-relative */
    char file[1300];        /* the newest baseline, or "" */
    Baseline base;
    Baseline now;
    int have_base, have_now;
    int among;              /* one of all, a folder's or a #tag's: not named itself */
} Target;

typedef struct {
    Target *items;
    size_t len, cap;
} Targets;

static Target *target_add(Targets *t)
{
    if (t->len == t->cap) {
        t->cap = t->cap ? t->cap * 2 : 8;
        t->items = xrealloc(t->items, t->cap * sizeof *t->items);
    }
    Target *n = &t->items[t->len++];
    memset(n, 0, sizeof *n);
    return n;
}

static void targets_free(Targets *t)
{
    for (size_t i = 0; i < t->len; i++) {
        bl_free(&t->items[i].base);
        bl_free(&t->items[i].now);
    }
    free(t->items);
}

/* Where its baselines go: as its backups do, by its note's place. This
 * computer by its name, since the vault may be on two of them. */
static void find_dir(const Ctx *c, const Vault *v, Target *t)
{
    const char *f = c->set->ssh_folder;
    char key[700];
    if (t->m.here) {
        char host[256] = "", safe[200];
        if (gethostname(host, sizeof host - 1) != 0 || !host[0])
            snprintf(host, sizeof host, "unknown");
        machine_file_name(host, safe, sizeof safe);
        snprintf(key, sizeof key, "here-%s", safe);
    } else if (t->m.note >= 0) {
        const char *rel = v->notes[t->m.note].rel;
        snprintf(key, sizeof key, "%s", f[0] ? rel + strlen(f) + 1 : rel);
    } else {
        snprintf(key, sizeof key, "%s%s%s", t->m.ns.folder, t->m.ns.folder[0] ? "/" : "",
                 t->m.ns.name);
    }
    snprintf(t->dir, sizeof t->dir, "%s%sbaselines/%s", f, f[0] ? "/" : "", key);
}

static char *read_rel(const char *root, const char *rel)
{
    char *p = machine_path(root, rel), *text = read_file(p);
    free(p);
    return text;
}

/* Its newest baseline into t->base. */
static void find_base(const char *root, Target *t)
{
    StrVec all = {0};
    inv_versions(root, t->dir, &all);
    if (all.len) {
        snprintf(t->file, sizeof t->file, "%s", all.items[all.len - 1]);
        char *text = read_rel(root, t->file);
        t->have_base = text && bl_read(text, &t->base) == 0;
        if (!t->have_base)
            fprintf(stderr, "cnotes: %s is not a baseline cnotes can read\n", t->file);
        free(text);
    }
    sv_free(&all);
}

static int is_ssh(const Vault *v, size_t i)
{
    HostSession hs;
    char err[400];
    return hosts_session(&v->notes[i], v->notes[i].title, &hs, err, sizeof err) == 0 &&
           hs.proto == PROTO_SSH;
}

static int have_target(const Targets *t, long note, int here)
{
    for (size_t i = 0; i < t->len; i++)
        if (here ? t->items[i].m.here : note >= 0 && t->items[i].m.note == note)
            return 1;
    return 0;
}

/* The words as machines: "here", a host, a folder, a #tag, all, or an
 * address. 0, or an exit status. */
static int targets(const Ctx *c, const Vault *v, const StrVec *words, const char *tool, Targets *t)
{
    for (size_t i = 0; i < words->len; i++) {
        char *w = words->items[i];
        int many = !strcmp(w, "all") || w[0] == '#' || w[strlen(w) - 1] == '/';
        IdxVec hit = {0};
        StrVec none = {0};
        if (many || (strcmp(w, "here") != 0 && hosts_find(v, c->set->ssh_folder, w) < 0)) {
            inv_select(v, c->set->ssh_folder, &w, 1, &hit, &none);
            if (many && !hit.len) {
                fprintf(stderr, "cnotes: '%s' picks no host in %s/\n", w, c->set->ssh_folder);
                iv_free(&hit);
                sv_free(&none);
                return 2;
            }
        }
        for (size_t k = 0; k < hit.len; k++)    /* (a switch's console is not one to check) */
            if (is_ssh(v, hit.items[k]) && !have_target(t, (long)hit.items[k], 0)) {
                Target *n = target_add(t);
                n->m.note = (long)hit.items[k];
                n->among = hit.len > 1 || many;
                snprintf(n->m.name, sizeof n->m.name, "%s", v->notes[hit.items[k]].title);
                char err[400];
                hosts_session(&v->notes[hit.items[k]], n->m.name, &n->m.hs, err, sizeof err);
                n->m.hs.x11 = 0;
            }
        size_t picked = hit.len;
        iv_free(&hit);
        sv_free(&none);
        if (picked)
            continue;
        Machine m;
        int rc = machine_find(c, v, w, tool, &m);
        if (rc)
            return rc;
        if (!have_target(t, m.note, m.here))
            target_add(t)->m = m;
    }
    for (size_t i = 0; i < t->len; i++) {
        find_dir(c, v, &t->items[i]);
        find_base(c->root, &t->items[i]);
    }
    return 0;
}

/* Every machine with a baseline. */
static void targets_known(const Ctx *c, const Vault *v, Targets *t)
{
    for (long i = -1; i < (long)v->count; i++) {
        if (i >= 0 && !hosts_is_session(&v->notes[i], c->set->ssh_folder))
            continue;
        Target one;
        memset(&one, 0, sizeof one);
        one.m.note = i;
        one.m.here = i < 0;
        find_dir(c, v, &one);
        StrVec all = {0};
        inv_versions(c->root, one.dir, &all);
        if (all.len) {
            snprintf(one.m.name, sizeof one.m.name, "%s",
                     i < 0 ? "this computer" : v->notes[i].title);
            if (i >= 0) {
                char err[400];
                hosts_session(&v->notes[i], one.m.name, &one.m.hs, err, sizeof err);
                one.m.hs.x11 = 0;
            }
            find_base(c->root, &one);
            *target_add(t) = one;
        }
        sv_free(&all);
    }
}

/* --- taking the facts ---------------------------------------------------- */

static void take_in(Target *t, const Buf *raw, const char *token, time_t when)
{
    IrParts parts = {0};
    ir_parse(raw->s ? raw->s : "", raw->len, token, &parts);
    if (parts.len) {
        bl_from_parts(&parts, &t->now);
        t->have_now = t->now.read != 0 || t->now.broken[0];
        t->now.sudo = t->sudo;
        snprintf(t->now.host, sizeof t->now.host, "%s", t->m.name);
        for (char *p = t->now.host; *p; p++)
            if ((unsigned char)*p < 32)
                *p = '?';
        machine_utc(when, "%Y-%m-%dT%H:%M:%SZ", t->now.taken, sizeof t->now.taken);
    }
    ir_parts_free(&parts);
}

/* The facts of each target, into its `now`. One machine: in the open, so
 * ssh may ask for a password. Several: at once, and ssh asks nothing. */
static int collect(const Ctx *c, const Vault *v, Targets *t, int jobs, int quiet, int dry)
{
    char token[32];
    if (machine_token(token, sizeof token) != 0)
        return 1;
    int one = t->len == 1;
    Buf script = {0};
    ir_script_of(BL_PIECES, token, BL_SETUP, BL_PIECE_MAX, BL_PIECE_SECS, !one || quiet, &script);
    if (dry) {
        for (size_t i = 0; i < t->len; i++) {
            StrVec cmd = {0};
            machine_argv(c, &t->items[i].m, t->items[i].sudo, !one, &cmd);
            printf("would run:");
            for (size_t k = 0; k < cmd.len; k++)
                printf(" %s", cmd.items[k]);
            printf("\n");
            sv_free(&cmd);
        }
        printf("with this on its standard input:\n\n%s", script.s);
        buf_free(&script);
        return 0;
    }
    HostScript *hs = xmalloc((t->len ? t->len : 1) * sizeof *hs);
    size_t n = 0;
    for (size_t i = 0; i < t->len; i++) {
        Target *x = &t->items[i];
        if (!one && !x->m.here) {
            memset(&hs[n], 0, sizeof hs[n]);
            hs[n].note = (size_t)x->m.note;
            hs[n++].sudo = x->sudo;
            continue;
        }
        if (!quiet)
            fprintf(stderr, "-- reading %s, at the lowest priority; it changes nothing there\n",
                    x->m.name);
        Buf raw = {0};
        StrVec cmd = {0};
        time_t start = cn_now(), first = start;
        machine_argv(c, &x->m, x->sudo, 0, &cmd);
        int code = machine_run(&cmd, &script, &raw, &first);
        take_in(x, &raw, token, first);
        if (!x->have_now)
            machine_why(&x->m, code, x->sudo);
        sv_free(&cmd);
        buf_free(&raw);
    }
    if (n) {
        if (!quiet)
            fprintf(stderr, "-- reading %zu machines, %d at once, at the lowest priority\n", n, jobs);
        time_t start = cn_now();
        hosts_script(c, v, hs, n, &script, jobs, 3600);
        for (size_t i = 0, k = 0; i < t->len; i++) {
            Target *x = &t->items[i];
            if (x->m.here)
                continue;
            HostScript *h = &hs[k++];
            take_in(x, &h->out, token, start);
            if (!x->have_now) {
                const char *o = h->out.s ? h->out.s : "";
                o += strspn(o, " \r\n");
                fprintf(stderr, "failed   %s: %s", x->m.name, h->status == -2 ? "timed out; " : "");
                size_t l = strcspn(o, "\r\n");
                for (size_t p = 0; p < l && p < 300; p++)
                    fputc((unsigned char)o[p] < 32 ? '?' : o[p], stderr);
                fprintf(stderr, "%s\n", l ? "" : "nothing came back");
            }
            buf_free(&h->out);
        }
    }
    free(hs);
    buf_free(&script);
    return 0;
}

/* --- keeping them -------------------------------------------------------- */

/* `b` as a new baseline file; its path into `rel` and its SHA-256. */
static int keep_base(const char *root, const char *dir, const Baseline *b, char *rel, size_t n,
                     char *sha)
{
    char file[32];
    time_t t = cn_now();
    struct tm tmv;
    localtime_r(&t, &tmv);
    strftime(file, sizeof file, "%Y-%m-%d_%H%M%S", &tmv);
    struct stat st;
    snprintf(rel, n, "%s/%s.txt", dir, file);
    for (int k = 2; k < 100; k++) {         /* (two in one second) */
        char *p = machine_path(root, rel);
        int there = stat(p, &st) == 0;
        free(p);
        if (!there)
            break;
        snprintf(rel, n, "%s/%s_%02d.txt", dir, file, k);
    }
    Buf text = {0};
    bl_write(b, &text);
    ev_sha256_hex(text.s, text.len, sha);
    char *p = machine_path(root, rel);
    cn_mkdir_parents(p);
    int rc = write_file_atomic(p, text.s, text.len) == 0 ? 0 : -1;
    if (rc)
        fprintf(stderr, "cnotes: cannot write %s\n", p);
    free(p);
    buf_free(&text);
    return rc;
}

static char *last_path(const char *root, const Target *t)
{
    Buf b = {0};
    buf_adds(&b, root);
    buf_adds(&b, "/");
    buf_adds(&b, t->dir);
    buf_adds(&b, "/last.txt");
    return buf_take(&b);
}

/* What the last look saw. 1 if there is one. */
static int read_last(const char *root, const Target *t, Baseline *b)
{
    char *p = last_path(root, t), *text = read_file(p);
    int ok = text && bl_read(text, b) == 0;
    free(p);
    free(text);
    return ok;
}

/* "2026-12-22T14:05:30Z" for people. */
static void when_words(const char *taken, char *out, size_t n)
{
    if (strlen(taken) == 20)
        snprintf(out, n, "%.10s %.5s UTC", taken, taken + 11);
    else
        snprintf(out, n, "an unknown time");
}

static void heading_now(const char *what, char *out, size_t n)
{
    char when[40];
    time_t t = cn_now();
    struct tm tmv;
    localtime_r(&t, &tmv);
    strftime(when, sizeof when, "%Y-%m-%d %H:%M", &tmv);
    snprintf(out, n, "%s %s", when, what);
}

static int read_jobs(const char *val)
{
    char *e;
    long j = val ? strtol(val, &e, 10) : 0;
    if (!val || *e || j < 1 || j > 32) {
        fprintf(stderr, "cnotes: --jobs is 1 to 32\n");
        return -1;
    }
    return (int)j;
}

/* --- cnotes baseline ----------------------------------------------------- */

static int baseline_list(const Ctx *c, const Vault *v)
{
    Targets t = {0};
    targets_known(c, v, &t);
    if (!t.len)
        printf("no baselines yet: cnotes baseline HOST --sudo takes one\n");
    for (size_t i = 0; i < t.len; i++) {
        Target *x = &t.items[i];
        char when[40];
        when_words(x->base.taken, when, sizeof when);
        printf("%-24s %s%s", x->m.name, when, x->base.as_root ? "" : ", without root");
        Baseline last;
        if (x->have_base && read_last(c->root, x, &last)) {
            BlDrift d;
            memset(&d, 0, sizeof d);
            bl_drift(&x->base, &last, c->set->drift_ignore, &d);
            char lw[40];
            when_words(last.taken, lw, sizeof lw);
            if (d.tasks)
                printf("; %d change%s to review, seen %s", d.tasks, d.tasks == 1 ? "" : "s", lw);
            bl_drift_free(&d);
            bl_free(&last);
        }
        printf("\n");
    }
    targets_free(&t);
    return 0;
}

static int baseline_keep(const Ctx *c, const Vault *v, Target *x, int no_note)
{
    char rel[1300], sha[65], logcmd[1700];
    if (x->now.broken[0]) {
        fprintf(stderr, "cnotes: %s: its own %s does not work as it should, so no baseline was taken: "
                "that alone is worth a look (cnotes ir)\n", x->m.name, x->now.broken);
        return -1;
    }
    if (x->have_base) {
        BlDrift d;
        memset(&d, 0, sizeof d);
        bl_drift(&x->base, &x->now, c->set->drift_ignore, &d);
        printf("%s: the new baseline takes in %d change%s since the old one, which is kept\n",
               x->m.name, d.tasks, d.tasks == 1 ? "" : "s");
        bl_drift_free(&d);
    }
    if (keep_base(c->root, x->dir, &x->now, rel, sizeof rel, sha) != 0)
        return -1;
    char *lp = last_path(c->root, x);
    unlink(lp);
    free(lp);
    snprintf(logcmd, sizeof logcmd, "baseline %.200s%s -> %.1200s", x->m.here ? "here" : x->m.name,
             x->sudo ? " --sudo" : "", rel);
    ev_log(c->root, logcmd, 0, -1, sha);
    Buf counts = {0};
    bl_counts(&x->now, &counts);
    printf("%s: baseline kept in %s\n  %s\n", x->m.name, rel, counts.s ? counts.s : "");
    if (!x->now.as_root)
        printf("  taken without root: whose ports, passwords, keys and ssh settings are not in it "
               "(--sudo)\n");
    StrVec doubts = {0};
    bl_doubts(&x->now, &doubts);
    if (doubts.len)
        printf("  look at these before you trust it:\n");
    for (size_t i = 0; i < doubts.len; i++)
        printf("  - %s\n", doubts.items[i]);
    int rc = 0;
    char note[1024];
    if (!no_note) {
        rc = machine_note(c, v, &x->m, note, sizeof note);
        if (rc == 0) {
            Buf b = {0};
            char h[80];
            heading_now("baseline taken", h, sizeof h);
            buf_adds(&b, "- `");
            buf_adds(&b, rel);
            buf_adds(&b, "`\n- SHA-256: `");
            buf_adds(&b, sha);
            buf_adds(&b, "`\n");
            if (!x->now.as_root)
                buf_adds(&b, "- without root, so not all of it\n");
            if (doubts.len)
                buf_adds(&b, "\nTo look at before trusting it:\n\n");
            for (size_t i = 0; i < doubts.len; i++) {
                buf_adds(&b, "- [ ] ");
                buf_adds(&b, doubts.items[i]);
                buf_adds(&b, "\n");
            }
            rc = machine_add(c, note, h, b.s);
            buf_free(&b);
        }
    }
    sv_free(&doubts);
    buf_free(&counts);
    return rc;
}

int cmd_baseline(const Ctx *c, const Vault *v)
{
    static const char use[] =
        "usage: cnotes baseline HOST...|here [--sudo] [--replace] [--jobs N] [--no-note] "
        "[--dry-run]\n"
        "       cnotes baseline               the baselines there are\n"
        "  HOST: a host's note, a folder/, a #tag, all, or an address (a note is made)\n";
    int sudo = 0, replace = 0, no_note = 0, dry = c->dry, jobs = 8, bad = 0;
    StrVec words = {0};
    for (int i = 0; i < c->argc && !bad; i++) {
        const char *a = c->argv[i];
        if (!strcmp(a, "--sudo"))
            sudo = 1;
        else if (!strcmp(a, "--replace"))
            replace = 1;
        else if (!strcmp(a, "--no-note"))
            no_note = 1;
        else if (!strcmp(a, "--dry-run"))
            dry = 1;
        else if (!strcmp(a, "--jobs"))
            bad = (jobs = read_jobs(i + 1 < c->argc ? c->argv[++i] : NULL)) < 0;
        else if (a[0] == '-' || !a[0])
            bad = fputs(use, stderr) >= 0;
        else
            sv_push(&words, xstrdup(a));
    }
    if (bad) {
        sv_free(&words);
        return 2;
    }
    if (!words.len) {
        sv_free(&words);
        return baseline_list(c, v);
    }
    Targets t = {0};
    int rc = targets(c, v, &words, "baseline", &t);
    sv_free(&words);
    if (rc) {
        targets_free(&t);
        return rc;
    }
    int failed = 0;
    size_t w = 0;
    for (size_t i = 0; i < t.len; i++) {    /* one that is there is not lost by a slip */
        Target *x = &t.items[i];
        x->sudo = sudo;
        if (x->file[0] && !replace) {
            char when[40];
            when_words(x->base.taken, when, sizeof when);
            fprintf(stderr, "cnotes: %s has a baseline, of %s: cnotes drift compares with it, and "
                    "--replace takes a new one\n", x->m.name, when);
            failed = 1;
            bl_free(&x->base);
        } else {
            t.items[w++] = *x;
        }
    }
    t.len = w;
    if (t.len) {
        failed |= collect(c, v, &t, jobs, 0, dry);
        for (size_t i = 0; i < t.len && !dry; i++)
            if (!t.items[i].have_now || baseline_keep(c, v, &t.items[i], no_note) != 0)
                failed = 1;
    }
    targets_free(&t);
    return failed;
}

/* --- cnotes drift -------------------------------------------------------- */

/* The changes, `most` of the tasks at most, new ones marked. */
static void show(const BlDrift *d, const BlDrift *before, int most, const char *name)
{
    int shown = 0, left = 0;
    for (size_t i = 0; i < d->len; i++) {
        const BlChange *x = &d->items[i];
        int fresh = before && x->task && !bl_drift_has(before, x->text);
        if (x->task && most && shown == most) {
            left++;
            continue;
        }
        shown += x->task;
        printf("  %s %s%s\n", x->task ? "-" : " ", x->text,
               fresh && before && before->len ? "  (new)" : "");
    }
    if (left)
        printf("  ... and %d more: cnotes drift %s --last lists them all\n", left, name);
}

static void also(const BlDrift *d)
{
    if (d->left_out)
        printf("  left out: %d change%s that drift_ignore covers\n", d->left_out,
               d->left_out == 1 ? "" : "s");
    if (d->unread.len)
        printf("  not in the baseline, so not compared (--accept takes it in): %s\n", d->unread.s);
}

/* What is new, at the end of its note. */
static int drift_note(const Ctx *c, const Vault *v, const Target *x, const BlDrift *d,
                      const BlDrift *before, int fresh, const char *when)
{
    char note[1024], h[80], t[300];
    if (machine_note(c, v, &x->m, note, sizeof note) != 0)
        return -1;
    Buf b = {0};
    heading_now("drift", h, sizeof h);
    snprintf(t, sizeof t, "Changed since the baseline of %s", when);
    buf_adds(&b, t);
    if (d->tasks > fresh) {
        snprintf(t, sizeof t, " (new ones; %d told before still stand)", d->tasks - fresh);
        buf_adds(&b, t);
    }
    buf_adds(&b, ":\n\n");
    int listed = 0;
    for (size_t i = 0; i < d->len; i++) {
        const BlChange *y = &d->items[i];
        if (y->task && !bl_drift_has(before, y->text) && listed < NOTE_MAX) {
            buf_adds(&b, "- [ ] ");
            buf_adds(&b, y->text);
            buf_adds(&b, "\n");
            listed++;
        }
    }
    if (fresh > listed) {
        snprintf(t, sizeof t, "- [ ] %d more: `cnotes drift %.200s --last` lists them all\n",
                 fresh - listed, x->m.here ? "here" : x->m.name);
        buf_adds(&b, t);
    }
    int first = 1;
    for (size_t i = 0; i < d->len; i++)
        if (!d->items[i].task && !bl_drift_has(before, d->items[i].text)) {
            buf_adds(&b, first ? "\n- " : "- ");
            buf_adds(&b, d->items[i].text);
            buf_adds(&b, "\n");
            first = 0;
        }
    int rc = machine_add(c, note, h, b.s);
    buf_free(&b);
    return rc;
}

/* One machine: 0 as the baseline, 1 changed, 2 could not be told. */
static int drift_one(const Ctx *c, const Vault *v, Target *x, int quiet, int no_note)
{
    const char *word = x->m.here ? "here" : x->m.name;
    if (!x->have_now)
        return 2;
    if (!x->now.broken[0] && x->now.as_root != x->base.as_root) {
        fprintf(stderr, "cnotes: %s: the baseline was taken %s root and this look %s, so they "
                "cannot be compared: %s\n", x->m.name, x->base.as_root ? "as" : "without",
                x->now.as_root ? "was as root" : "was not",
                x->base.as_root ? "log in as root, or let sudo ask no password there"
                                : "cnotes baseline HOST --sudo --replace takes one as root");
        return 2;
    }
    BlDrift d, before;
    memset(&d, 0, sizeof d);
    memset(&before, 0, sizeof before);
    Baseline last;
    int had = read_last(c->root, x, &last);
    bl_drift(&x->base, &x->now, c->set->drift_ignore, &d);
    if (had)
        bl_drift(&x->base, &last, c->set->drift_ignore, &before);
    int fresh = 0, back = 0;
    for (size_t i = 0; i < d.len; i++)
        fresh += d.items[i].task && !bl_drift_has(&before, d.items[i].text);
    for (size_t i = 0; i < before.len && !d.lost; i++)
        back += before.items[i].task && !bl_drift_has(&d, before.items[i].text);

    char when[40], logcmd[1700], sha[65] = "";
    when_words(x->base.taken, when, sizeof when);
    if (!quiet || fresh) {
        if (!d.tasks)
            printf("%s: no drift since the baseline of %s\n", x->m.name, when);
        else
            printf("%s: %d change%s since the baseline of %s%s\n", x->m.name, d.tasks,
                   d.tasks == 1 ? "" : "s", when,
                   fresh ? "" : ", all told before");
        show(&d, &before, NOTE_MAX, word);
        if (back)
            printf("  %d change%s told before %s gone\n", back, back == 1 ? "" : "s",
                   back == 1 ? "is" : "are");
        also(&d);
    }
    int rc = d.lost ? 2 : d.tasks ? 1 : 0;
    char *lp = last_path(c->root, x);
    if (!d.len && !d.unread.len) {
        unlink(lp);
    } else if (!had || !bl_same(&x->now, &last)) {
        Buf text = {0};
        bl_write(&x->now, &text);
        cn_mkdir_parents(lp);
        if (write_file_atomic(lp, text.s, text.len) != 0) {
            fprintf(stderr, "cnotes: cannot write %s\n", lp);
            rc = 2;
        }
        buf_free(&text);
    }
    free(lp);
    if (fresh && !no_note) {
        if (drift_note(c, v, x, &d, &before, fresh, when) != 0)
            rc = 2;
        else if (!quiet)
            printf("  %d new in its note, as tasks\n", fresh);
    }
    if (!quiet && d.tasks && !d.lost)
        printf("  all as it should be? cnotes drift %s --accept makes this the baseline\n", word);
    char *bp = machine_path(c->root, x->file);
    ev_sha256_file(bp, sha);
    free(bp);
    snprintf(logcmd, sizeof logcmd, "drift %.200s: %d changes, %d new, against %.1200s", word,
             d.tasks, fresh, x->file);
    ev_log(c->root, logcmd, rc, -1, sha);
    bl_drift_free(&d);
    bl_drift_free(&before);
    if (had)
        bl_free(&last);
    return rc;
}

/* --last: what the last look saw, all of it. --accept: that is the baseline. */
static int drift_last(const Ctx *c, Target *x, int accept)
{
    const char *word = x->m.here ? "here" : x->m.name;
    char when[40], seen[40];
    Baseline last;
    when_words(x->base.taken, when, sizeof when);
    if (!read_last(c->root, x, &last)) {
        printf("%s: %s since the baseline of %s (cnotes drift %s looks)\n", x->m.name,
               accept ? "nothing to accept: no change seen" : "no change seen", when, word);
        return 0;
    }
    BlDrift d;
    memset(&d, 0, sizeof d);
    bl_drift(&x->base, &last, c->set->drift_ignore, &d);
    when_words(last.taken, seen, sizeof seen);
    printf("%s: %d change%s since the baseline of %s, as seen %s\n", x->m.name, d.tasks,
           d.tasks == 1 ? "" : "s", when, seen);
    show(&d, NULL, 0, word);
    also(&d);
    int rc = d.tasks ? 1 : 0;
    if (accept && last.broken[0]) {
        fprintf(stderr, "cnotes: %s: a look that could not be trusted is not accepted\n", x->m.name);
        rc = 2;
    } else if (accept) {
        char rel[1300], sha[65], logcmd[1700];
        bl_fill(&last, &x->base);
        if (keep_base(c->root, x->dir, &last, rel, sizeof rel, sha) != 0) {
            rc = 2;
        } else {
            char *lp = last_path(c->root, x);
            unlink(lp);
            free(lp);
            snprintf(logcmd, sizeof logcmd, "drift %.200s --accept: %d changes -> %.1200s", word,
                     d.tasks, rel);
            ev_log(c->root, logcmd, 0, -1, sha);
            printf("accepted: %s is the baseline now, and the old one is kept\n", rel);
            rc = 0;
        }
    }
    bl_drift_free(&d);
    bl_free(&last);
    return rc;
}

int cmd_drift(const Ctx *c, const Vault *v)
{
    static const char use[] =
        "usage: cnotes drift [HOST...|here] [--quiet] [--jobs N] [--no-note] [--dry-run]\n"
        "       cnotes drift [HOST...|here] --last     what the last look saw, all of it\n"
        "       cnotes drift HOST...|here --accept     what it saw is the new baseline\n"
        "  no HOST: every machine with a baseline\n"
        "  exit status: 0 no change, 1 changes, 2 something could not be compared\n";
    int quiet = 0, last = 0, accept = 0, no_note = 0, dry = c->dry, jobs = 8, bad = 0;
    StrVec words = {0};
    for (int i = 0; i < c->argc && !bad; i++) {
        const char *a = c->argv[i];
        if (!strcmp(a, "--quiet"))
            quiet = 1;
        else if (!strcmp(a, "--last"))
            last = 1;
        else if (!strcmp(a, "--accept"))
            accept = 1;
        else if (!strcmp(a, "--no-note"))
            no_note = 1;
        else if (!strcmp(a, "--dry-run"))
            dry = 1;
        else if (!strcmp(a, "--jobs"))
            bad = (jobs = read_jobs(i + 1 < c->argc ? c->argv[++i] : NULL)) < 0;
        else if (a[0] == '-' || !a[0])
            bad = fputs(use, stderr) >= 0;
        else
            sv_push(&words, xstrdup(a));
    }
    if (!bad && accept && !words.len) {
        fprintf(stderr, "cnotes: --accept needs the host it is for (or all)\n");
        bad = 1;
    }
    if (bad) {
        sv_free(&words);
        return 2;
    }
    Targets t = {0};
    int rc = 0;
    if (words.len)
        rc = targets(c, v, &words, "drift", &t) ? 2 : 0;
    else
        targets_known(c, v, &t);
    sv_free(&words);
    if (rc) {
        targets_free(&t);
        return rc;
    }
    if (!t.len) {
        printf("no baselines to compare with: cnotes baseline HOST --sudo takes one\n");
        targets_free(&t);
        return 2;
    }
    size_t w = 0;
    int without = 0;
    for (size_t i = 0; i < t.len; i++) {
        Target *x = &t.items[i];
        x->sudo = x->base.sudo;             /* as the baseline was taken */
        if (!x->have_base && !x->file[0] && x->among) {
            without++;
        } else if (!x->have_base) {
            if (!x->file[0])
                fprintf(stderr, "cnotes: %s has no baseline: cnotes baseline %s --sudo takes one\n",
                        x->m.name, x->m.here ? "here" : x->m.name);
            rc = 2;
            bl_free(&x->base);
        } else {
            t.items[w++] = *x;
        }
    }
    t.len = w;
    if (without && !quiet)
        printf("%d host%s without a baseline left out\n", without, without == 1 ? "" : "s");
    if (last || accept) {
        for (size_t i = 0; i < t.len; i++) {
            int one = drift_last(c, &t.items[i], accept);
            rc = one > rc ? one : rc;
        }
    } else if (t.len) {
        if (collect(c, v, &t, jobs, quiet, dry) != 0)
            rc = 2;
        for (size_t i = 0; i < t.len && !dry; i++) {
            int one = drift_one(c, v, &t.items[i], quiet, no_note);
            rc = one > rc ? one : rc;
        }
    }
    targets_free(&t);
    return rc;
}
