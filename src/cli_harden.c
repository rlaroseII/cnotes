/*
 * cnotes harden HOST...|here [--sudo] [--accept ID,ID] [--quiet] [--jobs N]
 *                            [--no-note] [--dry-run]
 * cnotes harden checks       what it checks
 * cnotes harden              how each host stood when last checked
 *
 * Is a machine set up as it should be? harden.c has the checks; this runs
 * its script (machine.c), says what is to be fixed and how, and keeps it as
 * a part of the host's note: a task for each, ticked by the run that finds
 * it fixed. What a host may stay as it is goes in its note's harden_accept
 * property (--accept adds to it), and is said each time.
 */
#define _XOPEN_SOURCE 700
#include "cli.h"
#include "evidence.h"
#include "harden.h"
#include "machine.h"
#include "ops.h"
#include "props.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static void usage(void)
{
    fputs("usage: cnotes harden HOST...|here [--sudo] [--accept ID,ID] [--quiet] [--jobs N]\n"
          "                              [--no-note] [--dry-run]\n"
          "       cnotes harden checks    what it checks\n"
          "       cnotes harden           how each host stood when last checked\n"
          "  HOST: a host's note, a folder/, a #tag, all, or an address (a note is made)\n"
          "  exit status: 0 nothing to fix, 1 something, 2 a host could not be checked\n", stderr);
}

/* This computer's own host note, if it has one: hosts/NAME, by its name with
 * or without the domain. -1 if not. */
static long own_note(const Ctx *c, const Vault *v)
{
    char host[256] = "";
    if (gethostname(host, sizeof host - 1) != 0 || !host[0])
        return -1;
    long n = hosts_find(v, c->set->ssh_folder, host);
    if (n < 0) {
        host[strcspn(host, ".")] = '\0';
        n = host[0] ? hosts_find(v, c->set->ssh_folder, host) : -1;
    }
    return n;
}

/* The checks a note accepts as they are, each once; a word that is none is
 * said, since it would look like it did something. */
static void accepted_by(const Vault *v, long note, StrVec *out)
{
    const Property *p = note >= 0 ? props_get(&v->notes[note].props, HD_ACCEPT) : NULL;
    for (size_t i = 0; p && i < p->values.len; i++)
        for (const char *s = p->values.items[i]; *s;) {
            s += strspn(s, ", ");
            size_t l = strcspn(s, ", ");
            if (!l)
                break;
            if (hd_check(s, l) < 0) {
                fprintf(stderr, "cnotes: %s: %s names '%.*s', which is not a check (cnotes harden checks)\n",
                        v->notes[note].title, HD_ACCEPT, (int)(l > 60 ? 60 : l), s);
            } else {
                char *one = xstrndup(s, l);
                if (sv_has_i(out, one))
                    free(one);
                else
                    sv_push(out, one);
            }
            s += l;
        }
}

/* The state each host was left in, from its note. */
static int overview(const Ctx *c, const Vault *v)
{
    int n = 0;
    for (size_t i = 0; i < v->count; i++) {
        const Note *x = &v->notes[i];
        char *part = hosts_get_part(x->text, HD_PART);
        const char *at = part ? strstr(part, "\nChecked ") : NULL;
        if (at) {
            const char *s = at + 9, *e = strstr(s, ". `cnotes");
            size_t l = strcspn(s, "\n");
            if (e && (size_t)(e - s) < l)
                l = (size_t)(e - s);
            printf("%-24s %.*s\n", x->title, (int)l, s);
            n++;
        }
        free(part);
    }
    if (!n)
        printf("no host checked yet: cnotes harden HOST --sudo (or here --sudo)\n");
    (void)c;
    return 0;
}

static void checks(void)
{
    for (int k = 0; HD_CHECKS[k].id; k++)
        printf("%-20s %-7s %s%s\n", HD_CHECKS[k].id, hd_level(HD_CHECKS[k].level), HD_CHECKS[k].todo,
               HD_CHECKS[k].root ? "" : " (needs no root)");
}

/* One machine's report, on the screen. `brief`: no fixes, as for several. */
static void show(const Machine *m, const HdReport *r, const StrVec *accept, const char *old, int brief)
{
    char counts[200];
    hd_counts(r, counts, sizeof counts);
    printf("%s: %s%s\n", m->name, counts, r->as_root ? "" : " (without root)");
    for (int k = 0; HD_CHECKS[k].id; k++) {
        const HdResult *x = &r->r[k];
        if (x->state != HD_FAIL || sv_has_i(accept, HD_CHECKS[k].id))
            continue;
        printf("  %-7s %s (%s)%s\n", hd_level(HD_CHECKS[k].level), HD_CHECKS[k].todo, HD_CHECKS[k].id,
               old && !hd_was_open(old, k) ? "  (new)" : "");
        if (!brief)
            printf("          Found: %s\n          Fix: %s\n", x->what.s ? x->what.s : "",
                   x->fix.s ? x->fix.s : "");
    }
    Buf left = {0};
    for (int k = 0; HD_CHECKS[k].id; k++)
        if (r->r[k].state == HD_UNKNOWN) {
            buf_adds(&left, left.len ? ", " : "");
            buf_adds(&left, HD_CHECKS[k].id);
        }
    if (left.len)
        printf("  not known%s: %s\n", r->as_root ? "" : " without root (--sudo)", left.s);
    buf_free(&left);
    if (r->accepted) {
        printf("  accepted there:");
        for (int k = 0; HD_CHECKS[k].id; k++)
            if (r->r[k].state == HD_FAIL && sv_has_i(accept, HD_CHECKS[k].id))
                printf(" %s", HD_CHECKS[k].id);
        printf("\n");
    }
    if (r->lynis == 2)
        printf("  Lynis (%s): %zu warning%s, %zu suggestion%s%s%s\n",
               r->lynis_when[0] ? r->lynis_when : "its last run", r->warnings.len,
               r->warnings.len == 1 ? "" : "s", r->suggestions.len, r->suggestions.len == 1 ? "" : "s",
               r->lynis_index[0] ? ", index " : "", r->lynis_index);
    else if (r->lynis == 1)
        printf("  Lynis is there, with no report to read: sudo lynis audit system makes one\n");
}

/* 0 nothing to fix, 1 something, 2 it could not be told. */
static int harden_one(const Ctx *c, const Vault *v, Machine *m, const StrVec *add, int quiet, int no_note,
                      int brief)
{
    if (!m->parts.len)
        return 2;                           /* (why was said) */
    StrVec accept = {0};
    long own = m->here ? own_note(c, v) : m->note;
    accepted_by(v, own, &accept);
    for (size_t i = 0; i < add->len; i++)
        if (!sv_has_i(&accept, add->items[i]))
            sv_push(&accept, xstrdup(add->items[i]));
    HdReport r;
    hd_judge(&m->parts, &accept, &r);
    int rc = r.fail ? 1 : 0;
    char *path = NULL, *text = NULL, *old = NULL, rel[1024] = "";
    if (r.broken[0]) {
        fprintf(stderr, "cnotes: %s: its own %s does not work as it should, so nothing it says can be judged: that "
                "alone is worth a look (cnotes ir)\n", m->name, r.broken);
        rc = 2;
        goto out;
    }
    if (own >= 0)
        snprintf(rel, sizeof rel, "%s", v->notes[own].rel);
    else if (!no_note && machine_note(c, v, m, rel, sizeof rel) != 0)
        rc = 2;
    if (rel[0]) {
        path = ops_note_path(c->root, rel);
        text = read_file(path);
        old = text ? hosts_get_part(text, HD_PART) : NULL;
    }
    int fresh = 0;
    for (int k = 0; HD_CHECKS[k].id; k++)
        fresh += r.r[k].state == HD_FAIL && !sv_has_i(&accept, HD_CHECKS[k].id) && !hd_was_open(old, k);
    if (!quiet || fresh)
        show(m, &r, &accept, old, brief);
    if (!no_note && path) {
        char when[40];
        time_t t = cn_now();
        struct tm tmv;
        localtime_r(&t, &tmv);
        strftime(when, sizeof when, "%Y-%m-%d %H:%M", &tmv);
        Buf body = {0};
        hd_part(&r, old, &accept, when, &body);
        char *with = NULL;
        if (add->len && own >= 0) {         /* what is accepted from here on, in the note */
            Buf list = {0};
            buf_adds(&list, "[");
            for (size_t i = 0; i < accept.len; i++) {
                buf_adds(&list, i ? ", " : "");
                buf_adds(&list, accept.items[i]);
            }
            buf_adds(&list, "]");
            with = hosts_set_prop(text ? text : "", HD_ACCEPT, list.s);
            buf_free(&list);
        }
        char *done = hosts_put_part(with ? with : text ? text : "", HD_PART, "Hardening", body.s);
        if (write_file_atomic(path, done, strlen(done)) != 0) {
            fprintf(stderr, "cnotes: cannot write %s\n", path);
            rc = 2;
        } else if (!quiet) {
            printf("  in %s, under Hardening\n", rel);
        }
        free(done);
        free(with);
        buf_free(&body);
    }
    char counts[200], logcmd[600];
    hd_counts(&r, counts, sizeof counts);
    snprintf(logcmd, sizeof logcmd, "harden %.200s%s: %s", m->here ? "here" : m->name, m->sudo ? " --sudo" : "",
             counts);
    ev_log(c->root, logcmd, rc, -1, "");
out:
    free(old);
    free(text);
    free(path);
    hd_free(&r);
    sv_free(&accept);
    return rc;
}

int cmd_harden(const Ctx *c, const Vault *v)
{
    int sudo = 0, quiet = 0, no_note = 0, dry = c->dry, jobs = 8, bad = 0;
    StrVec words = {0}, add = {0};
    for (int i = 0; i < c->argc && !bad; i++) {
        const char *a = c->argv[i];
        if (!strcmp(a, "--sudo")) {
            sudo = 1;
        } else if (!strcmp(a, "--quiet")) {
            quiet = 1;
        } else if (!strcmp(a, "--no-note")) {
            no_note = 1;
        } else if (!strcmp(a, "--dry-run")) {
            dry = 1;
        } else if (!strcmp(a, "--jobs")) {
            bad = (jobs = machines_jobs(i + 1 < c->argc ? c->argv[++i] : NULL)) < 0;
        } else if (!strcmp(a, "--accept")) {
            const char *s = i + 1 < c->argc ? c->argv[++i] : "";
            while (*s && !bad) {
                size_t l = strcspn(s, ",");
                if (hd_check(s, l) < 0) {
                    fprintf(stderr, "cnotes: no check '%.*s' (cnotes harden checks lists them)\n",
                            (int)(l > 60 ? 60 : l), s);
                    bad = 1;
                } else {
                    sv_push(&add, xstrndup(s, l));
                }
                s += l + (s[l] == ',');
            }
            if (!bad && !add.len) {
                fprintf(stderr, "cnotes: --accept needs a check's name (cnotes harden checks lists them)\n");
                bad = 1;
            }
        } else if (a[0] == '-' || !a[0]) {
            usage();
            bad = 1;
        } else {
            sv_push(&words, xstrdup(a));
        }
    }
    if (!bad && add.len && (!words.len || no_note)) {
        fprintf(stderr, no_note ? "cnotes: --accept writes in the host's note, so not with --no-note\n"
                                : "cnotes: --accept needs the host it is for\n");
        bad = 1;
    }
    int rc = bad ? 2 : 0;
    if (!bad && !words.len) {
        rc = overview(c, v);
    } else if (!bad && words.len == 1 && !strcmp(words.items[0], "checks")) {
        checks();
    } else if (!bad) {
        Machines ms = {0};
        rc = machines_pick(c, v, &words, "harden", &ms) ? 2 : 0;
        for (size_t i = 0; i < ms.len && !rc; i++) {
            ms.items[i].sudo = sudo;
            if (add.len && ms.items[i].here && own_note(c, v) < 0) {
                fprintf(stderr, "cnotes: --accept needs a note to be kept in: make this computer one, %s/NAME.md with "
                        "its name and a line host: in its properties\n", c->set->ssh_folder);
                rc = 2;
            }
        }
        if (!rc && !ms.len) {
            fprintf(stderr, "cnotes: none of those is a host with ssh\n");
            rc = 2;
        }
        if (!rc) {
            Machine **all = xmalloc(ms.len * sizeof *all);
            for (size_t i = 0; i < ms.len; i++)
                all[i] = &ms.items[i];
            if (machines_read(c, v, all, ms.len, HD_PIECES, HD_PIECE_MAX, HD_PIECE_SECS, jobs, quiet, dry) != 0)
                rc = 2;
            free(all);
            for (size_t i = 0; i < ms.len && !dry; i++) {
                int one = harden_one(c, v, &ms.items[i], &add, quiet, no_note, ms.len > 1);
                rc = one > rc ? one : rc;
            }
        }
        for (size_t i = 0; i < ms.len; i++)
            ir_parts_free(&ms.items[i].parts);
        free(ms.items);
    }
    sv_free(&words);
    sv_free(&add);
    return rc;
}
