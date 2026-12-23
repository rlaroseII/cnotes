/*
 * cnotes patches HOST...|here [--sudo] [--refresh] [--quiet] [--jobs N]
 *                             [--no-note] [--dry-run]
 * cnotes patches [--note NOTE]     every host as it was when last looked at
 * cnotes patches CVE-2026-1234     which of them wait for an update naming it
 *
 * Which security updates wait? patches.c has what is asked and what it
 * means; this runs its script (machine.c), says what waits, and keeps it
 * twice: as a part of the host's note, for people, and whole as
 * HOSTS/patches/HOST.txt, for the table of all of them and the next run,
 * which marks what is new. Nothing is installed anywhere.
 */
#define _XOPEN_SOURCE 700
#include "cli.h"
#include "evidence.h"
#include "machine.h"
#include "ops.h"
#include "patches.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define STALE (7 * 86400L)      /* looked at longer ago than this: said */

static void usage(void)
{
    fputs("usage: cnotes patches HOST...|here [--sudo] [--refresh] [--quiet] [--jobs N]\n"
          "                               [--no-note] [--dry-run]\n"
          "       cnotes patches [--note NOTE]   every host as it was when last looked at\n"
          "       cnotes patches CVE-2026-1234   which of them wait for an update naming it\n"
          "  HOST: a host's note, a folder/, a #tag, all, or an address (a note is made)\n"
          "  exit status: 0 no security update waits, 1 some do, 2 a host could not tell\n", stderr);
}

static void day_of(long long t, const char *fmt, char *out, size_t n)
{
    time_t at = (time_t)t;
    struct tm tmv;
    if (!localtime_r(&at, &tmv) || !strftime(out, n, fmt, &tmv))
        snprintf(out, n, "?");
}

/* --- what is kept -------------------------------------------------------- */

static void kept_rel(const Ctx *c, const char *key, char *out, size_t n)
{
    const char *f = c->set->ssh_folder;
    snprintf(out, n, "%s%spatches/%s.txt", f, f[0] ? "/" : "", key);
}

static int kept_read(const Ctx *c, const char *rel, Patches *p)
{
    char *path = machine_path(c->root, rel), *text = read_file(path);
    int ok = text && pt_read(text, p) == 0;
    if (!ok)
        memset(p, 0, sizeof *p);
    free(text);
    free(path);
    return ok ? 0 : -1;
}

typedef struct {
    Patches p;
    long note;              /* or -1: a computer without one */
} Kept;
typedef struct {
    Kept *items;
    size_t len, cap;
    StrVec never;           /* hosts with ssh that were never looked at */
} KeptAll;

static int kept_add(const Ctx *c, KeptAll *all, const char *key, long note, const char *name)
{
    char rel[1200];
    Patches p;
    kept_rel(c, key, rel, sizeof rel);
    if (kept_read(c, rel, &p) != 0)
        return -1;
    if (all->len == all->cap) {
        all->cap = all->cap ? all->cap * 2 : 16;
        all->items = xrealloc(all->items, all->cap * sizeof *all->items);
    }
    if (name)                               /* the note's title as it is now */
        snprintf(p.host, sizeof p.host, "%s", name);
    all->items[all->len].p = p;
    all->items[all->len++].note = note;
    return 0;
}

static int by_worst(const void *a, const void *b)
{
    return pt_cmp(&((const Kept *)a)->p, &((const Kept *)b)->p);
}

static void kept_all(const Ctx *c, const Vault *v, KeptAll *all)
{
    memset(all, 0, sizeof *all);
    for (size_t i = 0; i < v->count; i++) {
        const Note *x = &v->notes[i];
        HostSession hs;
        char err[400], key[700];
        if (!hosts_is_session(x, c->set->ssh_folder) ||
            hosts_session(x, x->title, &hs, err, sizeof err) != 0 || hs.proto != PROTO_SSH)
            continue;
        Machine m;
        memset(&m, 0, sizeof m);
        m.note = (long)i;
        machine_key(c, v, &m, key, sizeof key);
        if (kept_add(c, all, key, (long)i, x->title) != 0)
            sv_push(&all->never, xstrdup(x->title));
    }
    /* the computers looked at as "here", which may have no note */
    char dir[1100];
    snprintf(dir, sizeof dir, "%s%spatches", c->set->ssh_folder, c->set->ssh_folder[0] ? "/" : "");
    char *path = machine_path(c->root, dir);
    DIR *d = opendir(path);
    for (struct dirent *e; d && (e = readdir(d));) {
        size_t l = strlen(e->d_name);
        if (strncmp(e->d_name, "here-", 5) != 0 || l < 10 || l > 255 || strcmp(e->d_name + l - 4, ".txt") != 0)
            continue;
        char key[260];
        snprintf(key, sizeof key, "%.*s", (int)(l - 4), e->d_name);
        kept_add(c, all, key, -1, NULL);
    }
    if (d)
        closedir(d);
    free(path);
    if (all->len)
        qsort(all->items, all->len, sizeof *all->items, by_worst);
}

static void kept_free(KeptAll *all)
{
    for (size_t i = 0; i < all->len; i++)
        pt_free(&all->items[i].p);
    free(all->items);
    sv_free(&all->never);
}

/* --- all of them --------------------------------------------------------- */

static void names(Buf *b, const char *before, const StrVec *v)
{
    char t[40];
    if (!v->len)
        return;
    buf_adds(b, before);
    for (size_t i = 0; i < v->len && i < 20; i++) {
        buf_adds(b, i ? ", " : "");
        buf_adds(b, v->items[i]);
    }
    if (v->len > 20) {
        snprintf(t, sizeof t, " and %zu more", v->len - 20);
        buf_adds(b, t);
    }
    buf_adds(b, "\n");
}

static void counts(const Patches *p, char cell[PT_LEVELS + 1][16])
{
    int n[PT_LEVELS] = { 0 };
    for (size_t i = 0; i < p->len; i++)
        n[p->items[i].level]++;
    for (int l = 0; l <= PT_LEVELS; l++) {
        int k = l < PT_LEVELS ? n[l] : p->others;
        if (!p->known && !p->len)
            snprintf(cell[l], 16, "?");
        else
            snprintf(cell[l], 16, k ? "%d" : "-", k);
    }
}

/* What a table cannot say: who could not tell, and what is old. */
static void remarks(const KeptAll *all, const char *each, Buf *b)
{
    StrVec old = {0};
    char w[900], day[20];
    for (size_t i = 0; i < all->len; i++) {
        const Patches *p = &all->items[i].p;
        if (!p->known) {
            pt_words(p, w, sizeof w);
            buf_adds(b, each);
            buf_adds(b, p->host);
            buf_adds(b, ": ");
            buf_adds(b, w);
            buf_adds(b, "\n");
        } else if (pt_unsure(p)) {
            buf_adds(b, each);
            buf_adds(b, p->host);
            buf_adds(b, ": there may be more: ");
            buf_adds(b, p->skipped[0] ? "a repository could not be read: " : p->silent_n ? "updates without an advisory from " :
                     "its package lists are old");
            buf_adds(b, p->skipped[0] ? p->skipped : p->silent_n ? p->silent : "");
            buf_adds(b, "\n");
        }
        if ((long long)cn_now() - p->at > STALE) {
            day_of(p->at, "%Y-%m-%d", day, sizeof day);
            snprintf(w, sizeof w, "%.200s (%s)", p->host, day);
            sv_push(&old, xstrdup(w));
        }
    }
    snprintf(w, sizeof w, "%slooked at more than a week ago: ", each);
    names(b, w, &old);
    snprintf(w, sizeof w, "%snot looked at yet: ", each);
    names(b, w, &all->never);
    sv_free(&old);
}

static int fleet_note(const Ctx *c, const Vault *v, const KeptAll *all, const char *name)
{
    Buf b = {0};
    char cell[PT_LEVELS + 1][16], t[700], day[40], rel[1024];
    day_of(cn_now(), "%Y-%m-%d %H:%M", day, sizeof day);
    snprintf(t, sizeof t, "%zu host%s, the worst first, as each was when last looked at (written %s by `cnotes "
             "patches --note`).\n\n", all->len, all->len == 1 ? "" : "s", day);
    buf_adds(&b, t);
    buf_adds(&b, "| Host | Critical | Important | Moderate | Low | Not rated | Others | Restart | Looked at |\n"
                 "|---|---|---|---|---|---|---|---|---|\n");
    for (size_t i = 0; i < all->len; i++) {
        const Kept *k = &all->items[i];
        counts(&k->p, cell);
        buf_adds(&b, "| ");
        if (k->note >= 0) {
            const Note *x = &v->notes[k->note];
            buf_adds(&b, "[[");
            if (vault_resolve(v, x->title) != k->note) {
                buf_adds(&b, x->rel);
                buf_adds(&b, "\\|");
            }
            buf_adds(&b, x->title);
            buf_adds(&b, "]]");
        } else {
            buf_adds(&b, k->p.host);
        }
        for (int l = 0; l <= PT_LEVELS; l++) {
            buf_adds(&b, " | ");
            buf_adds(&b, strcmp(cell[l], "-") ? cell[l] : "");
        }
        day_of(k->p.at, "%Y-%m-%d", day, sizeof day);
        snprintf(t, sizeof t, " | %s | %s |\n", k->p.reboot[0] ? "yes" : k->p.running ? "" : "?", day);
        buf_adds(&b, t);
    }
    Buf more = {0};
    remarks(all, "- ", &more);
    if (more.len) {
        buf_adds(&b, "\n");
        buf_adds(&b, more.s);
    }
    buf_free(&more);

    long at = vault_resolve(v, name);
    if (at >= 0)
        snprintf(rel, sizeof rel, "%s", v->notes[at].rel);
    else
        snprintf(rel, sizeof rel, "%s", name);
    size_t l = strlen(rel);
    if (l > 3 && !strcmp(rel + l - 3, ".md"))
        rel[l - 3] = '\0';
    int rc = 0;
    if (!rel[0] || rel[0] == '/' || strstr(rel, "..")) {
        fprintf(stderr, "cnotes: '%s' is not a note's name\n", name);
        buf_free(&b);
        return 2;
    }
    char *path = ops_note_path(c->root, rel), *text = read_file(path);
    char *done = hosts_put_part(text ? text : "", PT_FLEET, "Security updates", b.s);
    cn_mkdir_parents(path);
    if (write_file_atomic(path, done, strlen(done)) != 0) {
        fprintf(stderr, "cnotes: cannot write %s\n", path);
        rc = 2;
    } else {
        printf("in %s, under Security updates\n", rel);
    }
    free(done);
    free(text);
    free(path);
    buf_free(&b);
    return rc;
}

static int fleet(const Ctx *c, const Vault *v, const char *note)
{
    KeptAll all;
    kept_all(c, v, &all);
    int rc = 0;
    if (!all.len) {
        printf("no host looked at yet: cnotes patches HOST --sudo (or here --sudo, or all --sudo)\n");
        rc = note ? 2 : 0;
    } else if (note) {
        rc = fleet_note(c, v, &all, note);
    } else {
        printf("%-24s %8s %9s %8s %5s %9s %6s  %-7s  %s\n", "host", "critical", "important", "moderate", "low",
               "not rated", "others", "restart", "looked at");
        for (size_t i = 0; i < all.len; i++) {
            const Patches *p = &all.items[i].p;
            char cell[PT_LEVELS + 1][16], day[20];
            counts(p, cell);
            day_of(p->at, "%Y-%m-%d", day, sizeof day);
            printf("%-24s %8s %9s %8s %5s %9s %6s  %-7s  %s\n", p->host, cell[0], cell[1], cell[2], cell[3],
                   cell[4], cell[5], p->reboot[0] ? "yes" : p->running ? "-" : "?", day);
        }
        Buf more = {0};
        remarks(&all, "", &more);
        if (more.len)
            printf("\n%s", more.s);
        buf_free(&more);
    }
    kept_free(&all);
    return rc;
}

/* Which hosts wait for an update that names this CVE? Those that cannot
 * say so are named too: "nobody" is only as good as they are. */
static int who_waits(const Ctx *c, const Vault *v, const char *cve)
{
    KeptAll all;
    StrVec no = {0}, unsure = {0};
    int n = 0;
    char day[20], t[700];
    kept_all(c, v, &all);
    for (size_t i = 0; i < all.len; i++) {
        const Patches *p = &all.items[i].p;
        const PtUpdate *u = pt_find(p, cve);
        day_of(p->seen, "%Y-%m-%d", day, sizeof day);
        if (u) {
            printf("%-24s %s %s%s%s%s%s  (as of %s)\n", p->host, p->apt ? "" : pt_level(u->level), u->source,
                   u->from[0] ? "  " : "", u->from, u->to[0] ? " -> " : "", u->to, day);
            n++;
            continue;
        }
        snprintf(t, sizeof t, "%.300s (%s)", p->host, !p->known ? "not known what waits there" :
                 p->no_cves ? "some of what waits names no CVE" : pt_unsure(p) ? "there may be more than it says" : day);
        sv_push(!p->known || p->no_cves || pt_unsure(p) ? &unsure : &no, xstrdup(t));
    }
    if (!n)
        printf("no host is known to wait for an update that names %s\n", cve);
    Buf b = {0};
    names(&b, "\nno such update waits on: ", &no);
    names(&b, "\nnot known for: ", &unsure);
    names(&b, "\nnot looked at yet: ", &all.never);
    if (no.len)
        buf_adds(&b, "\nThat is: it is fixed there, it was never there, or there is no update for it yet.\n");
    if (b.len)
        printf("%s", b.s);
    buf_free(&b);
    int rc = n ? 1 : unsure.len || all.never.len || !all.len ? 2 : 0;
    sv_free(&no);
    sv_free(&unsure);
    kept_free(&all);
    return rc;
}

/* --- one of them --------------------------------------------------------- */

static void show(const Patches *p, const Patches *before, const char *name, int brief)
{
    char w[900];
    size_t most = brief ? 10 : 40;
    pt_words(p, w, sizeof w);
    printf("%s: %s\n", name, w);
    for (size_t i = 0; i < p->len && i < most; i++) {
        const PtUpdate *u = &p->items[i];
        printf("  %-9s %s", p->apt ? "security" : pt_level(u->level), u->source);
        if (u->packages > 1)
            printf(" (%d packages)", u->packages);
        printf("  %s%s%s%s%s\n", u->from, u->to[0] ? " -> " : "", u->to, u->held ? "  held back there" : "",
               before && p->known && pt_is_new(u, before) ? "  (new)" : "");
        if (!brief && (u->cves.len || u->advisories.len)) {
            printf("            ");
            for (size_t k = 0; k < u->advisories.len && k < 3; k++)
                printf("%s%s", k ? " " : "", u->advisories.items[k]);
            if (u->advisories.len > 3)
                printf(" and %zu more", u->advisories.len - 3);
            for (size_t k = 0; k < u->cves.len && k < 6; k++)
                printf("%s%s", k ? " " : u->advisories.len ? ": " : "", u->cves.items[k]);
            if (u->cves.len > 6)
                printf(" and %zu more", u->cves.len - 6);
            printf("\n");
        }
    }
    if (p->len > most)
        printf("  and %zu more\n", p->len - most);
    int more = p->known && p->len, held = 0;
    for (size_t i = 0; i < p->len; i++)
        held += p->items[i].held;
    if (more && p->skipped[0])
        printf("  there may be more: dnf could not read %s\n", p->skipped);
    if (more && p->silent_n)
        printf("  there may be more: %d of the others %s no advisory, so nobody says whether for security (from %s)\n",
               p->silent_n, p->silent_n == 1 ? "has" : "have", p->silent);
    if (more && p->apt && p->lists_age > PT_OLD_LISTS)
        printf("  there may be more: its package lists are %ld days old (--sudo --refresh gets new ones)\n",
               p->lists_age / 86400);
    if (p->refresh[0])
        printf("  no new package lists: %s\n", p->refresh);
    if (!p->known && !p->as_root)
        printf("  (without root; --sudo may get further)\n");
    if (more && held < (int)p->len)
        printf("  to install them there: %s%s\n", pt_install(p), held ? "   (not what is held back)" : "");
    else if (more)
        printf("  locked, excluded or on hold there, so an upgrade leaves them\n");
    if (p->reboot[0])
        printf("  it waits for a restart: %s\n", p->reboot);
}

/* 0 none waits, 1 some do, 2 it could not be told. */
static int patches_one(const Ctx *c, const Vault *v, Machine *m, int quiet, int no_note, int brief)
{
    if (!m->parts.len)
        return 2;                           /* (why was said) */
    long own = m->here ? machine_own_note(c, v) : m->note;
    Machine as = *m;                        /* this computer's own note, if it has one */
    if (m->here && own >= 0) {
        as.here = 0;
        as.note = own;
    }
    char key[700], kept[1200], rel[1024] = "", w[900];
    machine_key(c, v, &as, key, sizeof key);
    kept_rel(c, key, kept, sizeof kept);
    Patches now, before;
    int had = kept_read(c, kept, &before) == 0;
    pt_judge(&m->parts, &now);
    now.at = now.seen = (long long)m->when;
    snprintf(now.host, sizeof now.host, "%.290s", own >= 0 ? v->notes[own].title : m->here ? key + 5 : m->name);
    if (had)
        pt_keep(&now, &before);
    int rc = !now.known ? 2 : now.len ? 1 : 0, fresh = 0;
    for (size_t i = 0; i < now.len && now.known; i++)
        fresh += pt_is_new(&now.items[i], had ? &before : NULL);
    if (!quiet || fresh || (!now.known && (!had || before.known)))
        show(&now, had && (before.known || before.len) ? &before : NULL, m->name, brief);

    Buf file = {0};
    pt_write(&now, &file);
    char *path = machine_path(c->root, kept);
    cn_mkdir_parents(path);
    if (write_file_atomic(path, file.s, file.len) != 0) {
        fprintf(stderr, "cnotes: cannot write %s\n", path);
        rc = 2;
    }
    free(path);
    buf_free(&file);

    if (!no_note) {
        if (own >= 0)
            snprintf(rel, sizeof rel, "%s", v->notes[own].rel);
        else if (machine_note(c, v, m, rel, sizeof rel) != 0)
            rc = 2;
    }
    if (rel[0]) {
        char when[40];
        day_of(cn_now(), "%Y-%m-%d %H:%M", when, sizeof when);
        path = ops_note_path(c->root, rel);
        char *text = read_file(path), *old = text ? hosts_get_part(text, PT_PART) : NULL;
        Buf body = {0};
        pt_part(&now, old, when, &body);
        char *done = hosts_put_part(text ? text : "", PT_PART, "Security updates", body.s);
        if (write_file_atomic(path, done, strlen(done)) != 0) {
            fprintf(stderr, "cnotes: cannot write %s\n", path);
            rc = 2;
        } else if (!quiet) {
            printf("  in %s, under Security updates\n", rel);
        }
        free(done);
        free(old);
        free(text);
        free(path);
        buf_free(&body);
    }
    char logcmd[1200];
    pt_words(&now, w, sizeof w);
    snprintf(logcmd, sizeof logcmd, "patches %.200s%s: %.600s", m->here ? "here" : m->name, m->sudo ? " --sudo" : "", w);
    for (char *s = logcmd; *s; s++)         /* (the log's own separator) */
        if (*s == '|')
            *s = '/';
    ev_log(c->root, logcmd, rc, -1, "");
    pt_free(&now);
    pt_free(&before);
    return rc;
}

int cmd_patches(const Ctx *c, const Vault *v)
{
    int sudo = 0, quiet = 0, no_note = 0, refresh = 0, dry = c->dry, jobs = 8, bad = 0;
    const char *note = NULL;
    char cve[24] = "";
    StrVec words = {0};
    for (int i = 0; i < c->argc && !bad; i++) {
        const char *a = c->argv[i];
        if (!strcmp(a, "--sudo")) {
            sudo = 1;
        } else if (!strcmp(a, "--refresh")) {
            refresh = 1;
        } else if (!strcmp(a, "--quiet")) {
            quiet = 1;
        } else if (!strcmp(a, "--no-note")) {
            no_note = 1;
        } else if (!strcmp(a, "--dry-run")) {
            dry = 1;
        } else if (!strcmp(a, "--jobs")) {
            bad = (jobs = machines_jobs(i + 1 < c->argc ? c->argv[++i] : NULL)) < 0;
        } else if (!strcmp(a, "--note")) {
            note = i + 1 < c->argc ? c->argv[++i] : "";
            if (!note[0] || note[0] == '-') {
                fprintf(stderr, "cnotes: --note needs the note the table goes in\n");
                bad = 1;
            }
        } else if (a[0] == '-' || !a[0]) {
            usage();
            bad = 1;
        } else {
            sv_push(&words, xstrdup(a));
        }
    }
    if (!bad && note && words.len) {
        fprintf(stderr, "cnotes: --note is for the table of all hosts (cnotes patches --note NOTE); a host's own go "
                "in its note\n");
        bad = 1;
    }
    int rc = bad ? 2 : 0;
    if (!bad && !words.len) {
        rc = fleet(c, v, note);
    } else if (!bad && words.len == 1 && pt_cve(words.items[0], cve, sizeof cve)) {
        rc = who_waits(c, v, cve);
    } else if (!bad) {
        Machines ms = {0};
        rc = machines_pick(c, v, &words, "patches", &ms) ? 2 : 0;
        for (size_t i = 0; i < ms.len && !rc; i++)
            ms.items[i].sudo = sudo;
        if (!rc && !ms.len) {
            fprintf(stderr, "cnotes: none of those is a host with ssh\n");
            rc = 2;
        }
        if (!rc) {
            Machine **all = xmalloc(ms.len * sizeof *all);
            for (size_t i = 0; i < ms.len; i++)
                all[i] = &ms.items[i];
            const MachineScript run = { pt_pieces(refresh), PT_PIECE_MAX, PT_PIECE_SECS,
                                        refresh ? "installs nothing there, but gets new package lists"
                                                : "installs nothing there; dnf or apt there may ask its repositories" };
            if (machines_read(c, v, all, ms.len, &run, jobs, quiet, dry) != 0)
                rc = 2;
            free(all);
            for (size_t i = 0; i < ms.len && !dry; i++) {
                int one = patches_one(c, v, &ms.items[i], quiet, no_note, ms.len > 1);
                rc = one > rc ? one : rc;
            }
        }
        for (size_t i = 0; i < ms.len; i++)
            ir_parts_free(&ms.items[i].parts);
        free(ms.items);
    }
    sv_free(&words);
    return rc;
}
