/*
 * Course packs (docs/COURSES.md): loading one, its notes in a vault of its
 * own, where you are in it, the commands its checks run (ssh to its lab, or
 * sh here), commands that run apart while the screen goes on, and --verify.
 */
#define _XOPEN_SOURCE 700
#include "course.h"
#include "props.h"
#include "setup.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

/* --- small helpers -------------------------------------------------------- */

static char *join2(const char *a, const char *b)
{
    Buf x = {0};
    buf_adds(&x, a);
    buf_adds(&x, "/");
    buf_adds(&x, b);
    return buf_take(&x);
}

static void fail(char *err, size_t n, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, n, fmt, ap);
    va_end(ap);
}

/* A name: letters, digits, . _ - (not starting with . or -), at most max. */
static int plain_name(const char *s, size_t max)
{
    size_t n = strlen(s);
    if (!n || n > max || s[0] == '.' || s[0] == '-')
        return 0;
    for (const char *p = s; *p; p++)
        if (!isalnum((unsigned char)*p) && *p != '.' && *p != '_' && *p != '-')
            return 0;
    return 1;
}

/* A path inside the pack: relative, no "..", no blanks (ssh_command's words
 * are split at them). */
static int inside_path(const char *s)
{
    if (!*s || s[0] == '/' || strpbrk(s, " \t\n\\"))
        return 0;
    for (const char *p = s; *p; ) {
        size_t n = strcspn(p, "/");
        if ((n == 2 && !strncmp(p, "..", 2)) || n == 0)
            return 0;
        p += n;
        if (*p)
            p++;
    }
    return 1;
}

static const char *prop_text(const PropVec *pv, const char *name)
{
    const Property *p = props_get(pv, name);
    return p && p->values.len == 1 && p->kind != PROP_LIST ? p->values.items[0] : NULL;
}

static char *dup_or_null(const char *s)
{
    return s && *s ? xstrdup(s) : NULL;
}

/* Splits a file into its frontmatter (props, its first line's number) and
 * where its body starts. */
static const char *split_front(const char *text, PropVec *pv, size_t *body_line)
{
    *body_line = 1;
    if (strncmp(text, "---\n", 4) != 0)
        return text;
    const char *lo = text + 4, *p = lo;
    size_t line = 2;
    while (*p) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n == 3 && !strncmp(p, "---", 3)) {
            props_parse(lo, p, 2, pv);
            *body_line = line + 1;
            return e ? e + 1 : p + n;
        }
        if (!e)
            break;
        p = e + 1;
        line++;
    }
    return text;                            /* (no closing ---: not frontmatter) */
}

/* A fence's opening: its character and length, and the info string after
 * it; 0 if the line is not one. */
static int fence_open(const char *line, size_t n, char *ch, size_t *len, const char **info,
                      size_t *infolen)
{
    size_t i = 0;
    while (i < n && i < 3 && line[i] == ' ')
        i++;
    if (i >= n || (line[i] != '`' && line[i] != '~'))
        return 0;
    char c = line[i];
    size_t k = i;
    while (k < n && line[k] == c)
        k++;
    if (k - i < 3)
        return 0;
    *ch = c;
    *len = k - i;
    while (k < n && line[k] == ' ')
        k++;
    *info = line + k;
    *infolen = n - k;
    while (*infolen && (line[k + *infolen - 1] == ' ' || line[k + *infolen - 1] == '\r'))
        (*infolen)--;
    return 1;
}

static int fence_close(const char *line, size_t n, char ch, size_t len)
{
    size_t i = 0;
    while (i < n && i < 3 && line[i] == ' ')
        i++;
    size_t k = i;
    while (k < n && line[k] == ch)
        k++;
    if (k - i < len)
        return 0;
    while (k < n && (line[k] == ' ' || line[k] == '\r'))
        k++;
    return k == n;
}

/* Adds a line of prose to a paragraph being joined: one space between. */
static void join_prose(Buf *b, const char *s, size_t n)
{
    while (n && (*s == ' ' || *s == '\t')) {
        s++;
        n--;
    }
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\r' || s[n - 1] == '\t'))
        n--;
    if (!n)
        return;
    if (b->len)
        buf_adds(b, " ");
    buf_add(b, s, n);
}

/* The words of a fence's info string: kind ("check", "solution"), then
 * "local", "rebooted", "host=NAME". -1 if a word is not one of those. */
typedef struct {
    int kind;               /* 0 another block, 1 check, 2 solution, 3 setup, 4 hint */
    int local, rebooted;
    char host[64];
} Info;

static int parse_info(const char *s, size_t n, Info *in)
{
    memset(in, 0, sizeof *in);
    char buf[200];
    if (n >= sizeof buf)
        n = sizeof buf - 1;
    memcpy(buf, s, n);
    buf[n] = '\0';
    char *save = NULL, *w = strtok_r(buf, " \t", &save);
    if (!w)
        return 0;
    if (!strcmp(w, "check"))
        in->kind = 1;
    else if (!strcmp(w, "solution"))
        in->kind = 2;
    else if (!strcmp(w, "setup"))
        in->kind = 3;
    else if (!strcmp(w, "hint"))
        in->kind = 4;
    else
        return 0;
    if (in->kind == 4)
        return strtok_r(NULL, " \t", &save) ? -1 : 0;     /* (a hint takes no words) */
    while ((w = strtok_r(NULL, " \t", &save)) != NULL) {
        if (!strcmp(w, "local"))
            in->local = 1;
        else if (!strcmp(w, "rebooted") && in->kind == 1)
            in->rebooted = 1;
        else if (!strncmp(w, "host=", 5) && plain_name(w + 5, sizeof in->host - 1))
            snprintf(in->host, sizeof in->host, "%s", w + 5);
        else
            return -1;
    }
    if (in->local && (in->rebooted || in->host[0] || in->kind == 3))
        return -1;
    return 0;
}

static int has_host(const Course *c, const char *h)
{
    for (size_t i = 0; i < c->hosts.len; i++)
        if (!strcmp(c->hosts.items[i], h))
            return 1;
    return 0;
}

/* --- a lesson ------------------------------------------------------------- */

static void step_free(CourseStep *s)
{
    free(s->heading);
    free(s->say);
    free(s->host);
    free(s->check);
    free(s->solution);
    free(s->sol_host);
    free(s->hint);
    free(s->reading);
}

static void lesson_free(CourseLesson *l)
{
    free(l->file);
    free(l->title);
    free(l->section);
    free(l->learn);
    free(l->host);
    free(l->lab);
    free(l->needs);
    free(l->intro);
    free(l->setup);
    free(l->setup_host);
    free(l->note);
    for (size_t i = 0; i < l->nsteps; i++)
        step_free(&l->steps[i]);
    free(l->steps);
}

/* The title from the file's name: "03-logical-volumes.md" is "logical volumes". */
static char *title_from_file(const char *name)
{
    const char *p = name;
    while (isdigit((unsigned char)*p))
        p++;
    while (*p == '-' || *p == '_' || *p == ' ')
        p++;
    if (!*p)
        p = name;
    char *t = xstrdup(p);
    char *dot = strrchr(t, '.');
    if (dot)
        *dot = '\0';
    for (char *q = t; *q; q++)
        if (*q == '-' || *q == '_')
            *q = ' ';
    return t;
}

static int parse_lesson(const Course *c, const char *rel, const char *text, CourseLesson *l,
                        char *err, size_t errlen)
{
    memset(l, 0, sizeof *l);
    l->file = xstrdup(rel);
    PropVec pv = {0};
    size_t line;
    const char *body = split_front(text, &pv, &line);
    const char *t = prop_text(&pv, "title");
    const char *base = strrchr(rel, '/');
    l->title = t && *t ? xstrdup(t) : title_from_file(base ? base + 1 : rel);
    l->section = dup_or_null(prop_text(&pv, "section"));
    const char *learn = prop_text(&pv, "learn");
    l->learn = xstrdup(learn && *learn ? learn : l->title);
    l->host = dup_or_null(prop_text(&pv, "host"));
    l->lab = dup_or_null(prop_text(&pv, "lab"));
    l->needs = dup_or_null(prop_text(&pv, "needs"));
    props_free(&pv);
    if (l->host && !has_host(c, l->host)) {
        fail(err, errlen, "%s: host: %s is not one of the course's hosts", rel, l->host);
        return -1;
    }
    if (!l->host && c->hosts.len)
        l->host = xstrdup(c->hosts.items[0]);
    if (l->lab && !plain_name(l->lab, 64)) {
        fail(err, errlen, "%s: lab: may hold letters, digits, . _ and - only", rel);
        return -1;
    }
    if (l->needs && !plain_name(l->needs, 64)) {
        fail(err, errlen, "%s: needs: is one program's name", rel);
        return -1;
    }
    if (strlen(l->title) > 120 || strpbrk(l->title, "\n\r")) {
        fail(err, errlen, "%s: the title is longer than 120 characters", rel);
        return -1;
    }

    Buf note = {0}, intro = {0}, say = {0}, block = {0};
    buf_add(&note, text, (size_t)(body - text));    /* (the frontmatter stays) */
    CourseStep *cur = NULL;
    size_t cap = 0;
    int in_fence = 0;
    char fch = 0;
    size_t flen = 0, fline = 0;
    Info fi = {0};
    int rc = 0;
    for (const char *p = body; *p && rc == 0; line++) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        const char *next = e ? e + 1 : p + n;
        if (in_fence) {
            if (fence_close(p, n, fch, flen)) {
                in_fence = 0;
                if (fi.kind) {
                    char *script = buf_take(&block);
                    if (!script)
                        script = xstrdup("");
                    if (strlen(script) > COURSE_MAX_SCRIPT) {
                        fail(err, errlen, "%s:%zu: the block is longer than %d bytes", rel,
                             fline, COURSE_MAX_SCRIPT);
                        free(script);
                        rc = -1;
                        break;
                    }
                    if (fi.kind == 3) {
                        if (l->setup) {
                            fail(err, errlen, "%s:%zu: a lesson has one setup", rel, fline);
                            free(script);
                            rc = -1;
                            break;
                        }
                        l->setup = script;
                        const char *on = fi.host[0] ? fi.host : l->host;
                        if (!on) {
                            fail(err, errlen, "%s:%zu: the setup has no host", rel, fline);
                            rc = -1;
                            break;
                        }
                        l->setup_host = xstrdup(on);
                    } else if (!cur) {              /* (refused at the fence's start) */
                        free(script);
                        rc = -1;
                        break;
                    } else if (fi.kind == 4) {
                        if (cur->hint) {
                            fail(err, errlen, "%s:%zu: a step has one hint", rel, fline);
                            free(script);
                            rc = -1;
                            break;
                        }
                        size_t hl = strlen(script);
                        while (hl && (script[hl - 1] == '\n' || script[hl - 1] == ' '))
                            script[--hl] = '\0';
                        cur->hint = script;
                    } else if (fi.kind == 1) {
                        if (cur->kind != CHECK_NONE) {
                            fail(err, errlen, "%s:%zu: a step has one check", rel, fline);
                            free(script);
                            rc = -1;
                            break;
                        }
                        cur->kind = fi.local ? CHECK_LOCAL : fi.rebooted ? CHECK_REBOOTED
                                  : CHECK_REMOTE;
                        cur->check = script;
                        if (!fi.local) {
                            const char *on = fi.host[0] ? fi.host : l->host;
                            if (!on) {
                                fail(err, errlen, "%s:%zu: the check has no host (the course "
                                     "lists none)", rel, fline);
                                rc = -1;
                                break;
                            }
                            cur->host = xstrdup(on);
                        }
                        if (cur->kind != CHECK_REBOOTED && !*script) {
                            fail(err, errlen, "%s:%zu: the check is empty", rel, fline);
                            rc = -1;
                            break;
                        }
                    } else {
                        if (cur->solution) {
                            fail(err, errlen, "%s:%zu: a step has one solution", rel, fline);
                            free(script);
                            rc = -1;
                            break;
                        }
                        cur->solution = script;
                        cur->sol_local = fi.local;
                        if (!fi.local) {
                            const char *on = fi.host[0] ? fi.host : l->host;
                            if (!on) {
                                fail(err, errlen, "%s:%zu: the solution has no host", rel,
                                     fline);
                                rc = -1;
                                break;
                            }
                            cur->sol_host = xstrdup(on);
                        }
                    }
                } else {
                    buf_add(&note, p, (size_t)(next - p));
                }
            } else if (fi.kind) {
                buf_add(&block, p, (size_t)(next - p));
                if (next == p + n)
                    buf_adds(&block, "\n");
            } else {
                buf_add(&note, p, (size_t)(next - p));
            }
            p = next;
            continue;
        }
        const char *info;
        size_t infolen;
        if (fence_open(p, n, &fch, &flen, &info, &infolen)) {
            int r = parse_info(info, infolen, &fi);
            if (r < 0) {
                fail(err, errlen, "%s:%zu: `%.*s`: a check takes local, rebooted or "
                     "host=NAME; a solution local or host=NAME; a setup host=NAME", rel, line,
                     (int)infolen, info);
                rc = -1;
                break;
            }
            if ((fi.kind == 1 || fi.kind == 2 || fi.kind == 4) && !cur) {
                fail(err, errlen, "%s:%zu: a %s before the first step (## heading)", rel,
                     line, fi.kind == 1 ? "check" : fi.kind == 2 ? "solution" : "hint");
                rc = -1;
                break;
            }
            if (fi.kind == 3 && cur) {
                fail(err, errlen, "%s:%zu: a setup goes before the first step", rel, line);
                rc = -1;
                break;
            }
            if (fi.host[0] && !has_host(c, fi.host)) {
                fail(err, errlen, "%s:%zu: host=%s is not one of the course's hosts", rel,
                     line, fi.host);
                rc = -1;
                break;
            }
            in_fence = 1;
            fline = line;
            buf_free(&block);
            if (!fi.kind)
                buf_add(&note, p, (size_t)(next - p));
            p = next;
            continue;
        }
        buf_add(&note, p, (size_t)(next - p));
        if (n >= 3 && !strncmp(p, "## ", 3)) {           /* a step */
            if (cur) {
                cur->say = buf_take(&say);
                if (!cur->say)
                    cur->say = xstrdup("");
            }
            if (l->nsteps >= COURSE_MAX_STEPS) {
                fail(err, errlen, "%s:%zu: more than %d steps", rel, line, COURSE_MAX_STEPS);
                rc = -1;
                break;
            }
            if (l->nsteps == cap) {
                cap = cap ? cap * 2 : 8;
                l->steps = xrealloc(l->steps, cap * sizeof *l->steps);
            }
            cur = &l->steps[l->nsteps++];
            memset(cur, 0, sizeof *cur);
            const char *hd = p + 3;
            size_t hn = n - 3;
            while (hn && (hd[hn - 1] == ' ' || hd[hn - 1] == '\r'))
                hn--;
            cur->heading = xstrndup(hd, hn);
            cur->line = line;
        } else if (n && p[0] == '#' && !cur) {
            /* (the lesson's own heading: not in its card) */
        } else if (n && p[0] == '>') {
            /* (a quote: more to read, in the lesson's note, not the box; a step's
             * is also its hint when it has no hint block) */
            if (cur) {
                Buf r = {0};
                if (cur->reading) {
                    buf_adds(&r, cur->reading);
                    free(cur->reading);
                }
                size_t k = 1;
                while (k < n && p[k] == ' ')
                    k++;
                join_prose(&r, p + k, n - k);
                cur->reading = buf_take(&r);
            }
        } else {
            join_prose(cur ? &say : &intro, p, n);
        }
        p = next;
    }
    if (rc == 0 && in_fence) {
        fail(err, errlen, "%s:%zu: this block is not closed", rel, fline);
        rc = -1;
    }
    if (rc == 0 && cur) {
        cur->say = buf_take(&say);
        if (!cur->say)
            cur->say = xstrdup("");
    }
    for (size_t i = 0; rc == 0 && i < l->nsteps; i++) {
        CourseStep *s = &l->steps[i];
        if (strlen(s->say) > COURSE_MAX_SAY) {
            fail(err, errlen, "%s:%zu: the step says more than %d bytes: the box shows one "
                 "paragraph (more can go in a code block, kept in the lesson's note)", rel,
                 s->line, COURSE_MAX_SAY);
            rc = -1;
        } else if (!*s->say) {
            fail(err, errlen, "%s:%zu: the step says nothing", rel, s->line);
            rc = -1;
        }
    }
    if (rc == 0 && l->nsteps == 0) {
        fail(err, errlen, "%s: no steps (## headings)", rel);
        rc = -1;
    }
    l->intro = buf_take(&intro);
    if (!l->intro)
        l->intro = xstrdup(l->title);
    if (rc == 0 && strlen(l->intro) > COURSE_MAX_SAY) {
        fail(err, errlen, "%s: the text before the first step is more than %d bytes", rel,
             COURSE_MAX_SAY);
        rc = -1;
    }
    l->note = buf_take(&note);
    if (!l->note)
        l->note = xstrdup("");
    buf_free(&say);
    buf_free(&block);
    return rc;
}

/* --- the pack ------------------------------------------------------------- */

static int cmp_str(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* --- a quiz's questions and tasks (questions/NN.md) ------------------------ */

static void item_free(CourseItem *it)
{
    free(it->text);
    sv_free(&it->options);
    free(it->explain);
    free(it->host);
    free(it->check);
    free(it->solution);
    free(it->sol_host);
}

static void exam_free(CourseExam *e)
{
    free(e->file);
    free(e->name);
    free(e->lab);
    free(e->host);
    free(e->reboot);
    free(e->intro);
    free(e->setup);
    free(e->setup_host);
    for (size_t i = 0; i < e->nitems; i++)
        item_free(&e->items[i]);
    free(e->items);
}

/* A whole number from the frontmatter, lo..hi; -1 if it is not one. */
static int prop_int(const PropVec *pv, const char *name, int lo, int hi, int dflt)
{
    const char *s = prop_text(pv, name);
    if (!s)
        return dflt;
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (!*s || !end || *end || v < lo || v > hi)
        return -1;
    return (int)v;
}

/* "- [ ] text" or "- [x] text" (or "*"): 1 with *right and the text's
 * start, else 0. */
static int option_line(const char *p, size_t n, int *right, const char **text, size_t *tn)
{
    if (n < 6 || (p[0] != '-' && p[0] != '*') || p[1] != ' ' || p[2] != '[' || p[4] != ']' ||
        p[5] != ' ' || (p[3] != ' ' && p[3] != 'x' && p[3] != 'X'))
        return 0;
    *right = p[3] != ' ';
    *text = p + 6;
    *tn = n - 6;
    while (*tn && ((*text)[*tn - 1] == ' ' || (*text)[*tn - 1] == '\r'))
        (*tn)--;
    return *tn > 0;
}

static void trim_end(Buf *b)
{
    while (b->len && (b->s[b->len - 1] == '\n' || b->s[b->len - 1] == ' '))
        b->s[--b->len] = '\0';
}

/* An item is complete: checks what it is. 0, or -1 with what is wrong. */
static int finish_item(const char *rel, CourseItem *it, Buf *text, Buf *why, char *err,
                       size_t errlen)
{
    trim_end(text);
    trim_end(why);
    it->text = buf_take(text);
    if (!it->text)
        it->text = xstrdup("");
    it->explain = why->len ? buf_take(why) : NULL;
    buf_free(why);
    if (strlen(it->text) > 6000) {
        fail(err, errlen, "%s:%zu: the item is longer than 6000 bytes", rel, it->line);
        return -1;
    }
    if (it->options.len && it->check) {
        fail(err, errlen, "%s:%zu: a question (options) or a task (a check), not both", rel,
             it->line);
        return -1;
    }
    if (it->check) {
        it->kind = ITEM_TASK;
        return 0;
    }
    if (it->solution) {
        fail(err, errlen, "%s:%zu: a solution, but no check", rel, it->line);
        return -1;
    }
    if (it->options.len < 2) {
        fail(err, errlen, "%s:%zu: a question needs two options or more (- [ ] and - [x]), "
             "or a task a check block", rel, it->line);
        return -1;
    }
    if (!it->correct) {
        fail(err, errlen, "%s:%zu: no option is marked right (- [x])", rel, it->line);
        return -1;
    }
    it->kind = ITEM_CHOICE;
    return 0;
}

static int parse_exam(const Course *c, const char *rel, const char *text, CourseExam *e,
                      char *err, size_t errlen)
{
    memset(e, 0, sizeof *e);
    e->file = xstrdup(rel);
    PropVec pv = {0};
    size_t line;
    const char *body = split_front(text, &pv, &line);
    const char *nm = prop_text(&pv, "exam");
    const char *base = strrchr(rel, '/');
    e->name = nm && *nm ? xstrdup(nm) : title_from_file(base ? base + 1 : rel);
    e->count = prop_int(&pv, "count", 0, COURSE_MAX_ITEMS, 0);
    e->minutes = prop_int(&pv, "minutes", 0, 24 * 60, 0);
    e->pass = prop_int(&pv, "pass", 0, 100, 0);
    e->lab = dup_or_null(prop_text(&pv, "lab"));
    e->host = dup_or_null(prop_text(&pv, "host"));
    e->reboot = dup_or_null(prop_text(&pv, "reboot"));
    props_free(&pv);
    if (e->count < 0 || e->minutes < 0 || e->pass < 0) {
        fail(err, errlen, "%s: count:, minutes: and pass: are whole numbers (pass: 0-100)", rel);
        return -1;
    }
    if (strlen(e->name) > 120 || strpbrk(e->name, "\n\r")) {
        fail(err, errlen, "%s: the exam's name is longer than 120 characters", rel);
        return -1;
    }
    if (e->lab && !plain_name(e->lab, 64)) {
        fail(err, errlen, "%s: lab: may hold letters, digits, . _ and - only", rel);
        return -1;
    }
    if (e->host && !has_host(c, e->host)) {
        fail(err, errlen, "%s: host: %s is not one of the course's hosts", rel, e->host);
        return -1;
    }
    if (e->reboot && !has_host(c, e->reboot)) {
        fail(err, errlen, "%s: reboot: %s is not one of the course's hosts", rel, e->reboot);
        return -1;
    }
    if (!e->host && c->hosts.len)
        e->host = xstrdup(c->hosts.items[0]);

    Buf intro = {0}, txt = {0}, why = {0}, block = {0};
    CourseItem *cur = NULL;
    size_t cap = 0;
    int in_fence = 0, rc = 0;
    char fch = 0;
    size_t flen = 0, fline = 0;
    Info fi = {0};
    for (const char *p = body; *p && rc == 0; line++) {
        const char *nl = strchr(p, '\n');
        size_t n = nl ? (size_t)(nl - p) : strlen(p);
        const char *next = nl ? nl + 1 : p + n;
        Buf *into = cur ? &txt : &intro;
        if (in_fence) {
            if (fence_close(p, n, fch, flen)) {
                in_fence = 0;
                if (fi.kind) {
                    char *script = buf_take(&block);
                    if (!script)
                        script = xstrdup("");
                    if (strlen(script) > COURSE_MAX_SCRIPT || (fi.kind != 2 && !*script)) {
                        fail(err, errlen, *script ? "%s:%zu: the block is longer than %d bytes"
                             : "%s:%zu: the block is empty", rel, fline, COURSE_MAX_SCRIPT);
                        free(script);
                        rc = -1;
                        break;
                    }
                    /* (a check or solution runs on the exam's host unless it names
                     * one: a solution does not follow its check's host=) */
                    const char *on = fi.host[0] ? fi.host : e->host;
                    if (fi.kind != 3 && !cur) {     /* (refused at the fence's opening) */
                        free(script);
                        rc = -1;
                        break;
                    }
                    if (fi.kind == 3) {
                        if (e->setup) {
                            fail(err, errlen, "%s:%zu: an exam has one setup", rel, fline);
                            free(script);
                            rc = -1;
                            break;
                        }
                        e->setup = script;
                        e->setup_host = on ? xstrdup(on) : NULL;
                    } else if (fi.kind == 1) {
                        if (cur->check) {
                            fail(err, errlen, "%s:%zu: a task has one check", rel, fline);
                            free(script);
                            rc = -1;
                            break;
                        }
                        cur->check = script;
                        cur->local = fi.local;
                        if (!fi.local)
                            cur->host = on ? xstrdup(on) : NULL;
                    } else {
                        if (cur->solution) {
                            fail(err, errlen, "%s:%zu: a task has one solution", rel, fline);
                            free(script);
                            rc = -1;
                            break;
                        }
                        cur->solution = script;
                        cur->sol_local = fi.local;
                        if (!fi.local)
                            cur->sol_host = on ? xstrdup(on) : NULL;
                    }
                    if ((fi.kind == 3 && !e->setup_host) ||
                        (fi.kind == 1 && !cur->local && !cur->host) ||
                        (fi.kind == 2 && !cur->sol_local && !cur->sol_host)) {
                        fail(err, errlen, "%s:%zu: the block has no host (the course lists "
                             "none)", rel, fline);
                        rc = -1;
                        break;
                    }
                } else {
                    buf_add(into, p, (size_t)(next - p));
                }
            } else if (fi.kind) {
                buf_add(&block, p, (size_t)(next - p));
                if (next == p + n)
                    buf_adds(&block, "\n");
            } else {
                buf_add(into, p, (size_t)(next - p));
            }
            p = next;
            continue;
        }
        const char *info;
        size_t infolen;
        if (fence_open(p, n, &fch, &flen, &info, &infolen)) {
            if (parse_info(info, infolen, &fi) < 0 || fi.rebooted || fi.kind == 4) {
                fail(err, errlen, "%s:%zu: `%.*s`: a check or a solution takes local or "
                     "host=NAME; a setup host=NAME", rel, line, (int)infolen, info);
                rc = -1;
                break;
            }
            if ((fi.kind == 1 || fi.kind == 2) && !cur) {
                fail(err, errlen, "%s:%zu: a %s before the first item (## heading)", rel, line,
                     fi.kind == 1 ? "check" : "solution");
                rc = -1;
                break;
            }
            if (fi.kind == 3 && cur) {
                fail(err, errlen, "%s:%zu: a setup goes before the first item", rel, line);
                rc = -1;
                break;
            }
            if (fi.host[0] && !has_host(c, fi.host)) {
                fail(err, errlen, "%s:%zu: host=%s is not one of the course's hosts", rel,
                     line, fi.host);
                rc = -1;
                break;
            }
            in_fence = 1;
            fline = line;
            buf_free(&block);
            if (!fi.kind)
                buf_add(into, p, (size_t)(next - p));
            p = next;
            continue;
        }
        int right;
        const char *ot;
        size_t on;
        if (n >= 3 && !strncmp(p, "## ", 3)) {           /* an item */
            if (cur && finish_item(rel, cur, &txt, &why, err, errlen) != 0) {
                rc = -1;
                break;
            }
            if (e->nitems >= COURSE_MAX_ITEMS) {
                fail(err, errlen, "%s:%zu: more than %d items", rel, line, COURSE_MAX_ITEMS);
                rc = -1;
                break;
            }
            if (e->nitems == cap) {
                cap = cap ? cap * 2 : 16;
                e->items = xrealloc(e->items, cap * sizeof *e->items);
            }
            cur = &e->items[e->nitems++];
            memset(cur, 0, sizeof *cur);
            cur->line = line;
            size_t hn = n - 3;
            while (hn && (p[3 + hn - 1] == ' ' || p[3 + hn - 1] == '\r'))
                hn--;
            buf_add(&txt, p + 3, hn);
            buf_adds(&txt, "\n");
        } else if (cur && option_line(p, n, &right, &ot, &on)) {
            if (cur->options.len >= COURSE_MAX_OPTIONS) {
                fail(err, errlen, "%s:%zu: more than %d options", rel, line, COURSE_MAX_OPTIONS);
                rc = -1;
                break;
            }
            if (right)
                cur->correct |= 1u << cur->options.len;
            sv_push(&cur->options, xstrndup(ot, on));
        } else if (cur && n && p[0] == '>') {
            const char *q = p + 1;
            size_t qn = n - 1;
            if (qn && *q == ' ') {
                q++;
                qn--;
            }
            if (!qn) {
                if (why.len)
                    buf_adds(&why, "\n\n");
            } else if (why.len && why.s[why.len - 1] == '\n') {
                buf_add(&why, q, qn);
            } else {
                join_prose(&why, q, qn);
            }
        } else {
            buf_add(into, p, (size_t)(next - p));
        }
        p = next;
    }
    if (rc == 0 && in_fence) {
        fail(err, errlen, "%s:%zu: this block is not closed", rel, fline);
        rc = -1;
    }
    if (rc == 0 && cur && finish_item(rel, cur, &txt, &why, err, errlen) != 0)
        rc = -1;
    if (rc == 0 && !e->nitems) {
        fail(err, errlen, "%s: no items (## headings)", rel);
        rc = -1;
    }
    for (size_t i = 0; i < e->nitems; i++)
        if (e->items[i].kind == ITEM_TASK)
            e->ntasks++;
    if (rc == 0 && e->reboot && !e->ntasks) {
        fail(err, errlen, "%s: reboot: is for exams with tasks", rel);
        rc = -1;
    }
    trim_end(&intro);
    e->intro = buf_take(&intro);
    buf_free(&txt);
    buf_free(&why);
    buf_free(&block);
    return rc;
}

static int load_exams(Course *c, char *err, size_t errlen)
{
    char *qd = join2(c->dir, "questions");
    DIR *d = opendir(qd);
    if (!d) {
        free(qd);
        return 0;                           /* (a course without a quiz) */
    }
    StrVec files = {0};
    for (struct dirent *de; (de = readdir(d)) != NULL; ) {
        size_t n = strlen(de->d_name);
        if (de->d_name[0] != '.' && n > 3 && !strcmp(de->d_name + n - 3, ".md"))
            sv_push(&files, xstrdup(de->d_name));
    }
    closedir(d);
    int rc = 0;
    if (files.len)
        qsort(files.items, files.len, sizeof *files.items, cmp_str);
    if (files.len > 32) {
        fail(err, errlen, "%s: more than 32 exams", qd);
        rc = -1;
    }
    if (rc == 0 && files.len)
        c->exams = xmalloc(files.len * sizeof *c->exams);
    for (size_t i = 0; rc == 0 && i < files.len; i++) {
        char *path = join2(qd, files.items[i]);
        char *rel = join2("questions", files.items[i]);
        char *t = read_file(path);
        if (!t) {
            fail(err, errlen, "%s: could not be read", rel);
            rc = -1;
        } else {
            rc = parse_exam(c, rel, t, &c->exams[i], err, errlen);
            c->nexams++;
        }
        free(t);
        free(rel);
        free(path);
    }
    sv_free(&files);
    free(qd);
    return rc;
}

/* Does s contain t, case ignored (ASCII)? */
static int has_ci(const char *s, const char *t)
{
    size_t n = strlen(t);
    for (; *s; s++) {
        size_t k = 0;
        while (k < n && s[k] && tolower((unsigned char)s[k]) == tolower((unsigned char)t[k]))
            k++;
        if (k == n)
            return 1;
    }
    return n == 0;
}

int course_find_exam(const Course *c, const char *name)
{
    int found = -1, n = 0;
    for (size_t i = 0; i < c->nexams; i++)
        if (strlen(c->exams[i].name) == strlen(name) && has_ci(c->exams[i].name, name))
            return (int)i;
    for (size_t i = 0; i < c->nexams; i++) {
        if (has_ci(c->exams[i].name, name) || has_ci(c->exams[i].file, name)) {
            found = (int)i;
            n++;
        }
    }
    return n == 1 ? found : -1;
}

void course_free(Course *c)
{
    free(c->dir);
    free(c->name);
    free(c->title);
    free(c->check_shell);
    free(c->ssh_config);
    free(c->reset);
    free(c->device);
    free(c->diagram);
    sv_free(&c->hosts);
    free(c->start);
    for (size_t i = 0; i < c->nlessons; i++)
        lesson_free(&c->lessons[i]);
    free(c->lessons);
    for (size_t i = 0; i < c->nexams; i++)
        exam_free(&c->exams[i]);
    free(c->exams);
    memset(c, 0, sizeof *c);
}

int course_load(const char *dir, Course *c, char *err, size_t errlen)
{
    memset(c, 0, sizeof *c);
    char real[PATH_MAX];
    if (!realpath(dir, real)) {
        fail(err, errlen, "%s: %s", dir, strerror(errno));
        return -1;
    }
    c->dir = xstrdup(real);
    char *cm = join2(real, "course.md");
    char *text = read_file(cm);
    free(cm);
    if (!text) {
        fail(err, errlen, "%s has no course.md: is it a course?", real);
        course_free(c);
        return -1;
    }
    PropVec pv = {0};
    size_t line;
    const char *body = split_front(text, &pv, &line);
    const char *name = prop_text(&pv, "course"), *title = prop_text(&pv, "title");
    const char *shell = prop_text(&pv, "check_shell"), *cfg = prop_text(&pv, "ssh_config");
    const char *reset = prop_text(&pv, "reset");
    const char *device = prop_text(&pv, "device");
    const char *diagram = prop_text(&pv, "diagram");
    const Property *hp = props_get(&pv, "hosts");
    int rc = 0;
    if (!name || !plain_name(name, 64) || strchr(name, '.')) {
        fail(err, errlen, "course.md: course: is its name (a-z, 0-9, - and _)");
        rc = -1;
    } else if (!title || !*title) {
        fail(err, errlen, "course.md: it needs a title:");
        rc = -1;
    } else if (cfg && !inside_path(cfg)) {
        fail(err, errlen, "course.md: ssh_config: is a file inside the course's folder");
        rc = -1;
    } else if (shell && (!*shell || strpbrk(shell, "\n\r"))) {
        fail(err, errlen, "course.md: check_shell: is one line");
        rc = -1;
    } else if (reset && (!*reset || strpbrk(reset, "\n\r"))) {
        fail(err, errlen, "course.md: reset: is one line");
        rc = -1;
    } else if (device && !inside_path(device)) {
        fail(err, errlen, "course.md: device: is a file inside the course's folder");
        rc = -1;
    } else if (diagram && !inside_path(diagram)) {
        fail(err, errlen, "course.md: diagram: is a file inside the course's folder");
        rc = -1;
    } else if (device && cfg) {
        fail(err, errlen, "course.md: a course has device: or ssh_config:, not both");
        rc = -1;
    }
    if (rc == 0) {
        c->name = xstrdup(name);
        c->title = xstrdup(title);
        c->check_shell = xstrdup(shell ? shell : "sh -s");
        c->ssh_config = cfg ? join2(real, cfg) : NULL;
        c->reset = dup_or_null(reset);
        c->device = device ? join2(real, device) : NULL;
        c->diagram = diagram ? join2(real, diagram) : NULL;
        for (size_t i = 0; hp && i < hp->values.len && rc == 0; i++) {
            if (!plain_name(hp->values.items[i], 63)) {
                fail(err, errlen, "course.md: hosts: \"%s\" is not a host's name",
                     hp->values.items[i]);
                rc = -1;
            } else if (!has_host(c, hp->values.items[i])) {
                sv_push(&c->hosts, xstrdup(hp->values.items[i]));
            }
        }
        c->start = xstrdup(body);
    }
    props_free(&pv);
    free(text);
    if (rc != 0) {
        course_free(c);
        return -1;
    }

    char *ld = join2(real, "lessons");
    DIR *d = opendir(ld);
    if (!d) {
        fail(err, errlen, "%s: no lessons folder", real);
        free(ld);
        course_free(c);
        return -1;
    }
    StrVec files = {0};
    for (struct dirent *e; (e = readdir(d)) != NULL; ) {
        size_t n = strlen(e->d_name);
        if (e->d_name[0] != '.' && n > 3 && !strcmp(e->d_name + n - 3, ".md"))
            sv_push(&files, xstrdup(e->d_name));
    }
    closedir(d);
    if (files.len)
        qsort(files.items, files.len, sizeof *files.items, cmp_str);
    if (!files.len) {
        fail(err, errlen, "%s: no lessons in it (lessons/*.md)", ld);
        rc = -1;
    } else if (files.len > COURSE_MAX_LESSONS) {
        fail(err, errlen, "%s: more than %d lessons", ld, COURSE_MAX_LESSONS);
        rc = -1;
    }
    if (rc == 0)
        c->lessons = xmalloc(files.len * sizeof *c->lessons);
    for (size_t i = 0; rc == 0 && i < files.len; i++) {
        char *path = join2(ld, files.items[i]);
        char *rel = join2("lessons", files.items[i]);
        char *lt = read_file(path);
        if (!lt) {
            fail(err, errlen, "%s: could not be read", rel);
            rc = -1;
        } else {
            rc = parse_lesson(c, rel, lt, &c->lessons[i], err, errlen);
            c->nlessons++;                  /* (freed by course_free either way) */
        }
        free(lt);
        free(rel);
        free(path);
    }
    sv_free(&files);
    free(ld);
    if (rc == 0)
        rc = load_exams(c, err, errlen);
    if (rc != 0)
        course_free(c);
    return rc;
}

/* --- trust ---------------------------------------------------------------- */

/* The words of the reset that are files inside the pack (its script, or
 * `sh lab/reset`'s lab/reset): their text too. */
static void add_file_text(Buf *b, const Course *c, const char *cmd)
{
    char *w = xstrdup(cmd), *save = NULL;
    for (char *t = strtok_r(w, " \t", &save); t; t = strtok_r(NULL, " \t", &save)) {
        if (!inside_path(t))
            continue;
        char *path = join2(c->dir, t);
        struct stat st;
        char *text = stat(path, &st) == 0 && S_ISREG(st.st_mode) ? read_file(path) : NULL;
        if (text) {
            buf_adds(b, "---- ");
            buf_adds(b, t);
            buf_adds(b, ":\n");
            buf_adds(b, text);
            if (*text && text[strlen(text) - 1] != '\n')
                buf_adds(b, "\n");
            buf_adds(b, "----\n");
        }
        free(text);
        free(path);
    }
    free(w);
}

char *course_trust_text(const Course *c)
{
    Buf b = {0};
    buf_adds(&b, "course ");
    buf_adds(&b, c->name);
    buf_adds(&b, " in ");
    buf_adds(&b, c->dir);
    buf_adds(&b, "\nits hosts:");
    for (size_t i = 0; i < c->hosts.len; i++) {
        buf_adds(&b, " ");
        buf_adds(&b, c->hosts.items[i]);
    }
    if (!c->hosts.len)
        buf_adds(&b, " (none)");
    if (!c->device) {
        buf_adds(&b, "\nchecks there run: ");
        buf_adds(&b, c->check_shell);
    }
    buf_adds(&b, "\n");
    if (c->ssh_config) {
        buf_adds(&b, "ssh -F ");
        buf_adds(&b, c->ssh_config);
        buf_adds(&b, ":\n");
        char *t = read_file(c->ssh_config);
        buf_adds(&b, t ? t : "(not there yet)\n");
        if (t && *t && t[strlen(t) - 1] != '\n')
            buf_adds(&b, "\n");
        free(t);
    }
    if (c->device) {
        buf_adds(&b, "its devices are reached through, on this computer: ");
        buf_adds(&b, c->device);
        buf_adds(&b, " console|check|run DEVICE\n");
        char *t = read_file(c->device);
        buf_adds(&b, t ? t : "(not there yet)\n");
        if (t && *t && t[strlen(t) - 1] != '\n')
            buf_adds(&b, "\n");
        free(t);
    }
    if (c->diagram) {
        buf_adds(&b, "the lab's drawing (M), on this computer: ");
        buf_adds(&b, c->diagram);
        buf_adds(&b, "\n");
        char *t = read_file(c->diagram);
        buf_adds(&b, t ? t : "(not there yet)\n");
        if (t && *t && t[strlen(t) - 1] != '\n')
            buf_adds(&b, "\n");
        free(t);
    }
    if (c->reset) {
        buf_adds(&b, "before a lesson, on this computer: ");
        buf_adds(&b, c->reset);
        buf_adds(&b, " LAB\n");
        add_file_text(&b, c, c->reset);
    }
    for (size_t i = 0; i < c->nlessons; i++) {
        const CourseLesson *l = &c->lessons[i];
        for (size_t k = 0; k < l->nsteps; k++) {
            const CourseStep *s = &l->steps[k];
            if (s->kind == CHECK_LOCAL || (s->solution && s->sol_local)) {
                char hd[300];
                snprintf(hd, sizeof hd, "on this computer, %s:%zu (%s):\n", l->file, s->line,
                         s->heading);
                buf_adds(&b, hd);
                if (s->kind == CHECK_LOCAL)
                    buf_adds(&b, s->check);
                if (s->solution && s->sol_local) {
                    buf_adds(&b, "(--verify) ");
                    buf_adds(&b, s->solution);
                }
            }
        }
    }
    for (size_t i = 0; i < c->nexams; i++) {
        const CourseExam *e = &c->exams[i];
        for (size_t k = 0; k < e->nitems; k++) {
            const CourseItem *it = &e->items[k];
            if (it->kind != ITEM_TASK || (!it->local && !(it->solution && it->sol_local)))
                continue;
            char hd[300];
            snprintf(hd, sizeof hd, "on this computer, %s:%zu:\n", e->file, it->line);
            buf_adds(&b, hd);
            if (it->local)
                buf_adds(&b, it->check);
            if (it->solution && it->sol_local) {
                buf_adds(&b, "(--verify) ");
                buf_adds(&b, it->solution);
            }
        }
    }
    return buf_take(&b);
}

char *course_state_file(const Course *c, const char *what)
{
    Buf b = {0};
    buf_adds(&b, "courses/");
    buf_adds(&b, c->name);
    buf_adds(&b, "/");
    buf_adds(&b, what);
    char *p = setup_state_file(b.s);
    buf_free(&b);
    return p;
}

int course_trusted(const Course *c)
{
    char *path = course_state_file(c, "trusted");
    char *had = path ? read_file(path) : NULL;
    char *now = course_trust_text(c);
    int ok = had && now && !strcmp(had, now);
    free(had);
    free(now);
    free(path);
    return ok;
}

void course_trust(const Course *c)
{
    char *path = course_state_file(c, "trusted");
    char *now = course_trust_text(c);
    if (path && now) {
        cn_mkdir_parents(path);
        write_file_atomic(path, now, strlen(now));
    }
    free(now);
    free(path);
}

/* --- progress ------------------------------------------------------------- */

void course_progress_load(const Course *c, CourseProgress *p)
{
    memset(p, 0, sizeof *p);
    char *path = course_state_file(c, "progress");
    char *text = path ? read_file(path) : NULL;
    int l = 0, s = 0;
    unsigned long long d = 0;
    if (text && sscanf(text, "lesson %d step %d done %llx", &l, &s, &d) == 3 && l >= 0 &&
        l <= (int)c->nlessons && s >= 0 && s <= COURSE_MAX_STEPS) {
        p->lesson = l;
        p->step = l < (int)c->nlessons && s > (int)c->lessons[l].nsteps
                  ? (int)c->lessons[l].nsteps : s;
        p->done = d & (c->nlessons >= 64 ? ~0ull : (1ull << c->nlessons) - 1);
        const char *b = strstr(text, "\nboot ");
        if (b) {
            char id[40] = "";
            if (sscanf(b + 6, "%39s", id) == 1 && course_is_boot_id(id))
                snprintf(p->boot, sizeof p->boot, "%s", id);
        }
    }
    free(text);
    free(path);
}

void course_progress_save(const Course *c, const CourseProgress *p)
{
    char *path = course_state_file(c, "progress");
    if (!path)
        return;
    char text[160];
    int n = snprintf(text, sizeof text, "lesson %d step %d done %llx\n%s%s%s", p->lesson,
                     p->step, p->done, p->boot[0] ? "boot " : "", p->boot,
                     p->boot[0] ? "\n" : "");
    cn_mkdir_parents(path);
    write_file_atomic(path, text, (size_t)n);
    free(path);
}

void course_progress_forget(const Course *c)
{
    char *path = course_state_file(c, "progress");
    if (path)
        unlink(path);
    free(path);
}

/* --- why a check failed ---------------------------------------------------- */

char *course_traced(const char *script)
{
    Buf b = {0};
    buf_adds(&b, "PS4='+ '\nset -x\n");
    buf_adds(&b, script ? script : "");
    return buf_take(&b);
}

static int trace_line(const char *p, size_t n)
{
    return n >= 1 && p[0] == '+' && (n == 1 || p[1] == ' ' || p[1] == '+');
}

char *course_untraced(const char *out)
{
    Buf b = {0};
    for (const char *p = out ? out : ""; *p;) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (!trace_line(p, n)) {
            buf_add(&b, p, n);
            if (e)
                buf_adds(&b, "\n");
        }
        p = e ? e + 1 : p + n;
    }
    char *r = buf_take(&b);
    return r ? r : xstrdup("");
}

/* The check's "# why: ..." line, or NULL: what it means when it fails. */
static const char *why_line(const char *check, size_t *len)
{
    for (const char *p = check ? check : ""; *p;) {
        const char *e = strchr(p, '\n');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        const char *q = p;
        while (q < p + l && (*q == ' ' || *q == '\t'))
            q++;
        if ((size_t)(p + l - q) > 7 && !strncmp(q, "# why:", 6)) {
            q += 6;
            while (q < p + l && *q == ' ')
                q++;
            *len = (size_t)(p + l - q);
            return *len ? q : NULL;
        }
        p = e ? e + 1 : p + l;
    }
    return NULL;
}

void course_check_reason(const char *out, const char *check, char *buf, size_t n)
{
    const char *own = NULL, *cmd = NULL;
    size_t ownlen = 0, cmdlen = 0;
    for (const char *p = out ? out : ""; *p;) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        while (len && (p[len - 1] == '\r' || p[len - 1] == ' '))
            len--;
        if (len >= 2 && p[0] == '+' && p[1] == ' ') {    /* (a command the check ran) */
            const char *c = p + 2;
            size_t cl = len - 2;
            if (!(cl >= 4 && !strncmp(c, "exit", 4)) && !(cl >= 6 && !strncmp(c, "return", 6)) &&
                !(cl == 5 && !strncmp(c, "false", 5)) && !(cl >= 3 && !strncmp(c, "set", 3))) {
                cmd = c;
                cmdlen = cl;
            }
        } else if (len && !trace_line(p, len)) {
            own = p;
            ownlen = len;
        }
        p = e ? e + 1 : p + strlen(p);
    }
    size_t wl = 0;
    const char *why = why_line(check, &wl);
    size_t most = why ? 60 : 110;           /* (the command, beside a why: shorter) */
    Buf b = {0};
    if (own && !why) {                      /* (a why says it better than stray output) */
        buf_add(&b, own, ownlen);
    } else if (cmd) {
        if (why) {
            buf_add(&b, why, wl);
            buf_adds(&b, " (");
        }
        buf_adds(&b, "`");
        size_t shown = 0;
        for (size_t i = 0; i < cmdlen && shown < most; shown++) {
            /* (bash quotes test's brackets in a trace: '[' x = y ']') */
            if (i + 3 <= cmdlen && (!strncmp(cmd + i, "'['", 3) || !strncmp(cmd + i, "']'", 3))) {
                buf_add(&b, cmd + i + 1, 1);
                i += 3;
            } else {
                buf_add(&b, cmd[i] == '`' ? "'" : cmd + i, 1);
                i++;
            }
            if (shown == most - 1 && i < cmdlen)
                buf_adds(&b, "...");
        }
        buf_adds(&b, why ? "` did not pass)" : "` did not pass");
    } else if (why) {
        buf_add(&b, why, wl);
    }
    char *r = buf_take(&b);
    snprintf(buf, n, "%s", r ? r : "");
    for (char *q = buf; *q; q++)
        if ((unsigned char)*q < 32)
            *q = ' ';
    free(r);
}

/* --- the vault ------------------------------------------------------------ */

char *course_note_rel(const Course *c, size_t i, const char *kind)
{
    char t[200];
    snprintf(t, sizeof t, "%s", c->lessons[i].title);
    for (char *p = t; *p; p++)              /* (not a path, nor a link's | # ^ [ ]) */
        if (strchr("/\\:|#^[]*?\"<>", *p) || (unsigned char)*p < 32)
            *p = '-';
    char *p = t;
    while (*p == '.' || *p == ' ')
        p++;
    Buf b = {0};
    char num[16];
    snprintf(num, sizeof num, "/%02zu ", i + 1);
    buf_adds(&b, kind);
    buf_adds(&b, num);
    buf_adds(&b, *p ? p : "lesson");
    buf_adds(&b, ".md");
    return buf_take(&b);
}

/* A note cnotes writes for the course. It is rewritten when the course
 * changes, unless you have edited it since cnotes last wrote it: what was
 * written is kept in the course's state folder (written/), and a note that
 * no longer matches that is yours. fresh: rewritten whatever it holds. */
static int put_note(const Course *c, const char *vault, const char *rel, const char *text,
                    int fresh)
{
    char *path = join2(vault, rel);
    Buf w = {0};
    buf_adds(&w, "written/");
    buf_adds(&w, rel);
    char *mark = c ? course_state_file(c, w.s) : NULL;
    buf_free(&w);
    int rc = 0, put = fresh;
    char *now = put ? NULL : read_file(path);
    if (!put && !now) {
        put = 1;                            /* (not there) */
    } else if (!put && strcmp(now, text)) {
        char *was = mark ? read_file(mark) : NULL;
        put = mark && (!was || !strcmp(was, now));  /* (not edited; or from before marks) */
        free(was);
    }
    if (put) {
        cn_mkdir_parents(path);
        rc = write_file_atomic(path, text, strlen(text));
    }
    if (mark && (put || (now && !strcmp(now, text)))) {
        cn_mkdir_parents(mark);
        write_file_atomic(mark, text, strlen(text));
    }
    free(now);
    free(mark);
    free(path);
    return rc;
}

/* A note cnotes wrote that should not be there (yet): removed, unless you
 * have edited it since cnotes wrote it. */
static void drop_note(const Course *c, const char *vault, const char *rel)
{
    char *path = join2(vault, rel);
    Buf w = {0};
    buf_adds(&w, "written/");
    buf_adds(&w, rel);
    char *mark = course_state_file(c, w.s);
    buf_free(&w);
    char *now = read_file(path);
    char *was = mark ? read_file(mark) : NULL;
    if (!now || !was || !strcmp(was, now)) {   /* (yours, edited: left, and its mark) */
        if (now)
            unlink(path);
        if (mark)
            unlink(mark);
    }
    free(now);
    free(was);
    free(mark);
    free(path);
}

/* `ssh -F CONFIG HOST`, the way to the host from a terminal of your own
 * (a course of devices: `DEVICE console HOST`, in the course's folder). */
static void add_ssh_line(Buf *b, const Course *c, const char *host)
{
    if (c->device) {
        const char *rel = c->device + strlen(c->dir);
        while (*rel == '/')
            rel++;
        buf_adds(b, "`");
        buf_adds(b, rel);
        buf_adds(b, " console ");
        buf_adds(b, host);
        buf_adds(b, "` in the course's folder");
        return;
    }
    buf_adds(b, "`ssh ");
    if (c->ssh_config) {
        int plain = !strpbrk(c->ssh_config, " \t'\"$`\\;&|<>()*?[]#~");
        buf_adds(b, plain ? "-F " : "-F '");
        buf_adds(b, c->ssh_config);
        buf_adds(b, plain ? " " : "' ");
    }
    buf_adds(b, host);
    buf_adds(b, "`");
}

/* The lesson's note with, after its frontmatter, where its work is done. */
static char *lesson_note(const Course *c, const CourseLesson *l)
{
    const char *host = l->host ? l->host : c->hosts.len ? c->hosts.items[0] : NULL;
    if (!host)
        return xstrdup(l->note);
    const char *body = l->note;
    if (!strncmp(body, "---\n", 4)) {
        const char *end = strstr(body + 4, "\n---\n");
        body = end ? end + 5 : body;
    }
    Buf b = {0};
    buf_add(&b, l->note, (size_t)(body - l->note));
    buf_adds(&b, "> Work on **");
    buf_adds(&b, host);
    buf_adds(&b, c->device ? "**: `$` opens its console beside these notes; "
                             "from a terminal of your own, "
                           : "**, not on this computer: `$` opens a shell there beside these notes; "
                             "from a terminal of your own, ");
    add_ssh_line(&b, c, host);
    buf_adds(&b, ".\n\n");
    buf_adds(&b, body);
    return buf_take(&b);
}

int course_write_vault(const Course *c, const char *vault, int fresh)
{
    int rc = 0;
    CourseHistory hist;
    course_history_load(c, &hist);
    CourseProgress prog;
    course_progress_load(c, &prog);
    Buf b = {0};
    buf_adds(&b, c->start);
    if (!strstr(c->start, "[[Lessons/")) {   /* (the lessons, linked, unless it does) */
        buf_adds(&b, "\n\n## Lessons\n\n");
        const char *sec = NULL;
        for (size_t i = 0; i < c->nlessons; i++) {
            if (c->lessons[i].section && (!sec || strcmp(sec, c->lessons[i].section))) {
                sec = c->lessons[i].section;
                buf_adds(&b, "\n**");
                buf_adds(&b, sec);
                buf_adds(&b, "**\n\n");
            }
            char *rel = course_note_rel(c, i, "Lessons");
            rel[strlen(rel) - 3] = '\0';
            buf_adds(&b, "- [[");
            buf_adds(&b, rel);
            buf_adds(&b, "]]\n");
            free(rel);
        }
    }
    if (c->hosts.len) {
        buf_adds(&b, c->device ? "\n\n## The lab's devices\n\nIn a lesson, `$` opens the console of "
                                 "its device beside the notes. From a terminal of your own:\n\n"
                               : "\n\n## The lab's machines\n\nIn a lesson, `$` opens a shell on its "
                                 "machine beside the notes. From a terminal of your own:\n\n");
        for (size_t i = 0; i < c->hosts.len; i++) {
            buf_adds(&b, "- ");
            buf_adds(&b, c->hosts.items[i]);
            buf_adds(&b, ": ");
            add_ssh_line(&b, c, c->hosts.items[i]);
            buf_adds(&b, "\n");
        }
    }
    rc |= put_note(c, vault, "Start here.md", b.s, fresh);
    buf_free(&b);
    for (size_t i = 0; i < c->nlessons; i++) {
        const CourseLesson *l = &c->lessons[i];
        char *rel = course_note_rel(c, i, "Lessons");
        char *note = lesson_note(c, l);
        rc |= put_note(c, vault, rel, note, fresh);
        free(note);
        free(rel);
        /* its solutions: all of them once the lesson is done, else only the
         * hints and solutions asked for (`h`) */
        char *srel = course_note_rel(c, i, "Solutions");
        char *sol = course_solutions_text(c, i, &hist, (int)((prog.done >> i) & 1));
        if (sol)
            rc |= put_note(c, vault, srel, sol, fresh);
        else
            drop_note(c, vault, srel);
        free(sol);
        free(srel);
    }
    for (size_t i = 0; i < c->hosts.len; i++) {
        Buf h = {0}, r = {0};
        buf_adds(&h, "---\nhost: ");
        buf_adds(&h, c->hosts.items[i]);
        buf_adds(&h, "\ntags: [lab]\n---\n# ");
        buf_adds(&h, c->hosts.items[i]);
        buf_adds(&h, "\n\nOne of the course's lab computers. `C` connects. From a terminal: ");
        add_ssh_line(&h, c, c->hosts.items[i]);
        buf_adds(&h, "\n");
        buf_adds(&r, "hosts/");
        buf_adds(&r, c->hosts.items[i]);
        buf_adds(&r, ".md");
        rc |= put_note(NULL, vault, r.s, h.s, 0);    /* (yours once made: notes go in it) */
        buf_free(&h);
        buf_free(&r);
    }
    course_history_free(&hist);
    return rc ? -1 : 0;
}

/* --- commands ------------------------------------------------------------- */

static void push_words(StrVec *out, const char *s)
{
    char *w = xstrdup(s), *save = NULL;
    for (char *t = strtok_r(w, " \t", &save); t; t = strtok_r(NULL, " \t", &save))
        sv_push(out, xstrdup(t));
    free(w);
}

static void device_argv(const Course *c, const char *what, const char *host, StrVec *out)
{
    sv_push(out, xstrdup(c->device));
    sv_push(out, xstrdup(what));
    sv_push(out, xstrdup(host));
}

void course_remote_argv(const Course *c, const char *ssh_command, const char *host,
                        const char *control, StrVec *out)
{
    if (c->device) {
        device_argv(c, "run", host, out);
        return;
    }
    push_words(out, ssh_command && *ssh_command ? ssh_command : "ssh");
    const char *prog = out->len ? strrchr(out->items[0], '/') : NULL;
    prog = prog ? prog + 1 : out->len ? out->items[0] : "";
    if (!strcmp(prog, "ssh")) {
        static const char *const opts[] = {
            "BatchMode=yes", "ConnectTimeout=5", "ServerAliveInterval=5",
            "ServerAliveCountMax=2", NULL };
        if (c->ssh_config) {
            sv_push(out, xstrdup("-F"));
            sv_push(out, xstrdup(c->ssh_config));
        }
        for (int i = 0; opts[i]; i++) {
            sv_push(out, xstrdup("-o"));
            sv_push(out, xstrdup(opts[i]));
        }
        if (control && strlen(control) < 60) {  /* (a socket's path is short) */
            Buf b = {0};
            buf_adds(&b, "ControlPath=");
            buf_adds(&b, control);
            buf_adds(&b, "/cm-%C");
            sv_push(out, xstrdup("-o"));
            sv_push(out, xstrdup("ControlMaster=auto"));
            sv_push(out, xstrdup("-o"));
            sv_push(out, buf_take(&b));
            sv_push(out, xstrdup("-o"));
            sv_push(out, xstrdup("ControlPersist=120"));
        }
        sv_push(out, xstrdup("-T"));
        sv_push(out, xstrdup("--"));
    }
    sv_push(out, xstrdup(host));
    sv_push(out, xstrdup(c->check_shell));
}

void course_check_argv(const Course *c, const char *ssh_command, const char *host,
                       const char *control, StrVec *out)
{
    if (c->device)
        device_argv(c, "check", host, out);
    else
        course_remote_argv(c, ssh_command, host, control, out);
}

char *course_console_line(const Course *c, const char *host)
{
    if (!c->device)
        return NULL;
    Buf b = {0};
    buf_adds(&b, "'");
    for (const char *p = c->device; *p; p++) {
        if (*p == '\'')
            buf_adds(&b, "'\\''");
        else
            buf_add(&b, p, 1);
    }
    buf_adds(&b, "' console ");
    buf_adds(&b, host);         /* (a host's name: a-z 0-9 . _ -) */
    return buf_take(&b);
}

void course_shell_argv(const Course *c, const char *ssh_command, const char *host, StrVec *out)
{
    if (c->device) {
        device_argv(c, "console", host, out);
        return;
    }
    push_words(out, ssh_command && *ssh_command ? ssh_command : "ssh");
    const char *prog = out->len ? strrchr(out->items[0], '/') : NULL;
    prog = prog ? prog + 1 : out->len ? out->items[0] : "";
    if (!strcmp(prog, "ssh") && c->ssh_config) {
        sv_push(out, xstrdup("-F"));
        sv_push(out, xstrdup(c->ssh_config));
    }
    if (!strcmp(prog, "ssh"))
        sv_push(out, xstrdup("--"));
    sv_push(out, xstrdup(host));
}

void course_local_argv(StrVec *out)
{
    sv_push(out, xstrdup("/bin/sh"));
    sv_push(out, xstrdup("-s"));
}

const char COURSE_BOOT_ID[] = "cat /proc/sys/kernel/random/boot_id\n";

int course_is_boot_id(const char *s)
{
    size_t n = strlen(s);
    if (n < 32 || n > 36)
        return 0;
    for (; *s; s++)
        if (!isxdigit((unsigned char)*s) && *s != '-')
            return 0;
    return 1;
}

char *course_rebooted_script(const char *boot, const char *check)
{
    if (!boot || !course_is_boot_id(boot))
        return NULL;
    Buf b = {0};
    buf_adds(&b, "[ \"$(cat /proc/sys/kernel/random/boot_id)\" != '");
    buf_adds(&b, boot);
    buf_adds(&b, "' ] || exit 1\n");
    if (check)
        buf_adds(&b, check);
    return buf_take(&b);
}

int course_reset_argv(const Course *c, const CourseLesson *l, StrVec *out)
{
    if (!c->reset || !l->lab)
        return -1;
    Buf b = {0};
    buf_adds(&b, c->reset);
    buf_adds(&b, " \"$1\"");
    sv_push(out, xstrdup("/bin/sh"));
    sv_push(out, xstrdup("-c"));
    sv_push(out, buf_take(&b));
    sv_push(out, xstrdup("reset"));
    sv_push(out, xstrdup(l->lab));
    return 0;
}

int course_setup_argv(const Course *c, const CourseLesson *l, const char *ssh_command,
                      StrVec *out)
{
    if (!l->setup)
        return -1;
    course_remote_argv(c, ssh_command, l->setup_host, NULL, out);
    return 0;
}

/* --- running apart -------------------------------------------------------- */

#define RUN_KEEP (64 * 1024)                /* output kept: the first 64 KB */

static void cloexec(int fd)
{
    int f = fcntl(fd, F_GETFD);
    if (f >= 0)
        fcntl(fd, F_SETFD, f | FD_CLOEXEC);
}

int course_run_start(CourseRun *r, char *const argv[], const char *cwd, const char *input,
                     int secs)
{
    memset(r, 0, sizeof *r);
    r->pid = -1;
    r->fd = -1;
    int in[2], out[2];
    if (pipe(in) != 0)
        return -1;
    if (pipe(out) != 0) {
        close(in[0]);
        close(in[1]);
        return -1;
    }
    cloexec(in[1]);
    cloexec(out[0]);
    pid_t pid = fork();
    if (pid < 0) {
        close(in[0]);
        close(in[1]);
        close(out[0]);
        close(out[1]);
        return -1;
    }
    if (pid == 0) {
        setpgid(0, 0);                      /* (its own group: a timeout stops all of it) */
        signal(SIGINT, SIG_DFL);
        signal(SIGQUIT, SIG_DFL);
        signal(SIGPIPE, SIG_DFL);
        /* (cnotes's own 0, 1 or 2 may be closed, so a pipe's end can be one
         * of them: moved out of the way first, closed only if not 0-2) */
        int i0 = in[0] > 2 ? in[0] : fcntl(in[0], F_DUPFD, 3);
        int o1 = out[1] > 2 ? out[1] : fcntl(out[1], F_DUPFD, 3);
        if (i0 < 0 || o1 < 0)
            _exit(126);
        dup2(i0, 0);
        dup2(o1, 1);
        dup2(o1, 2);
        if (i0 > 2)
            close(i0);
        if (o1 > 2 && o1 != i0)
            close(o1);
        if (cwd && chdir(cwd) != 0)
            _exit(126);
        execvp(argv[0], argv);
        _exit(127);
    }
    setpgid(pid, pid);                      /* (as the child does: no race with a kill) */
    close(in[0]);
    close(out[1]);
    /* the input fits the pipe's buffer (COURSE_MAX_SCRIPT), so this never waits */
    void (*was)(int) = signal(SIGPIPE, SIG_IGN);
    if (input) {
        size_t n = strlen(input), at = 0;
        while (at < n) {
            ssize_t w = write(in[1], input + at, n - at);
            if (w < 0 && errno == EINTR)
                continue;
            if (w <= 0)
                break;
            at += (size_t)w;
        }
    }
    close(in[1]);
    signal(SIGPIPE, was);
    int fl = fcntl(out[0], F_GETFL);
    if (fl >= 0)
        fcntl(out[0], F_SETFL, fl | O_NONBLOCK);
    r->pid = pid;
    r->fd = out[0];
    r->started = time(NULL);
    r->secs = secs;
    return 0;
}

static void drain(CourseRun *r)
{
    char tmp[4096];
    for (;;) {
        ssize_t n = read(r->fd, tmp, sizeof tmp);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return;
        if (r->out.len < RUN_KEEP)
            buf_add(&r->out, tmp, (size_t)n < RUN_KEEP - r->out.len ? (size_t)n
                                                                    : RUN_KEEP - r->out.len);
    }
}

int course_run_poll(CourseRun *r, int wait, int *status)
{
    if (r->pid < 0) {
        *status = -1;
        return 1;
    }
    for (;;) {
        drain(r);
        int st;
        pid_t w = waitpid(r->pid, &st, WNOHANG);
        if (w < 0 && errno == EINTR)
            continue;
        if (w == r->pid || w < 0) {
            drain(r);
            close(r->fd);
            r->fd = -1;
            r->pid = -1;
            *status = w < 0 ? -1 : WIFEXITED(st) ? WEXITSTATUS(st) : -1;
            if (!r->out.s)
                buf_add(&r->out, "", 0);
            return 1;
        }
        if (r->secs > 0 && time(NULL) - r->started >= r->secs) {
            kill(-r->pid, SIGKILL);
            kill(r->pid, SIGKILL);
            cn_waitpid(r->pid, &st);
            drain(r);
            close(r->fd);
            r->fd = -1;
            r->pid = -1;
            *status = -2;
            if (!r->out.s)
                buf_add(&r->out, "", 0);
            return 1;
        }
        if (!wait)
            return 0;
        struct timespec ts = { 0, 50 * 1000 * 1000 };
        nanosleep(&ts, NULL);
    }
}

void course_run_stop(CourseRun *r)
{
    if (r->pid > 0) {
        int st;
        kill(-r->pid, SIGKILL);
        kill(r->pid, SIGKILL);
        cn_waitpid(r->pid, &st);
    }
    if (r->fd >= 0)
        close(r->fd);
    r->pid = -1;
    r->fd = -1;
    buf_free(&r->out);
}

int course_run(char *const argv[], const char *cwd, const char *input, int secs, Buf *out)
{
    CourseRun r;
    int st = -1;
    if (course_run_start(&r, argv, cwd, input, secs) != 0)
        return -1;
    course_run_poll(&r, 1, &st);
    if (out && r.out.s)
        buf_add(out, r.out.s, r.out.len);
    buf_free(&r.out);
    return st;
}

/* --- --verify ------------------------------------------------------------- */

#define CHECK_SECS 30
#define SOLUTION_SECS 600
#define REBOOT_WAIT 300

static int run_any(const Course *c, const char *ssh, int local, const char *host,
                   const char *script, int secs, Buf *out, int check)
{
    StrVec argv = {0};
    if (local)
        course_local_argv(&argv);
    else if (check)
        course_check_argv(c, ssh, host, NULL, &argv);
    else
        course_remote_argv(c, ssh, host, NULL, &argv);
    sv_push(&argv, NULL);
    int st = course_run(argv.items, c->dir, script, secs, out);
    argv.len--;
    sv_free(&argv);
    return st;
}

static int run_script(const Course *c, const char *ssh, int local, const char *host,
                      const char *script, int secs, Buf *out)
{
    return run_any(c, ssh, local, host, script, secs, out, 0);
}

static int run_check(const Course *c, const char *ssh, int local, const char *host,
                     const char *script, int secs, Buf *out)
{
    return run_any(c, ssh, local, host, script, secs, out, 1);
}

static void show_out(FILE *f, const Buf *b)
{
    if (!b->s || !b->len)
        return;
    size_t lines = 0;
    for (const char *p = b->s; *p && lines < 8; lines++) {
        size_t n = strcspn(p, "\n");
        fprintf(f, "        | %.*s\n", (int)n, p);
        p += n;
        if (*p)
            p++;
    }
}

/* An exam's reset (its lab:) here, then its setup: 0, or -1 (said on f). */
static int exam_start(const Course *c, const CourseExam *e, const char *ssh, int local_ok,
                      FILE *f)
{
    if (e->lab && c->reset) {
        if (!local_ok) {
            fprintf(f, "    FAIL its reset runs here, and local_run is off\n");
            return -1;
        }
        CourseLesson fake;
        memset(&fake, 0, sizeof fake);
        fake.lab = e->lab;
        StrVec ra = {0};
        course_reset_argv(c, &fake, &ra);
        sv_push(&ra, NULL);
        Buf o = {0};
        int st = course_run(ra.items, c->dir, NULL, SOLUTION_SECS, &o);
        ra.len--;
        sv_free(&ra);
        if (st != 0) {
            fprintf(f, "    FAIL reset %s: exit %d\n", e->lab, st);
            show_out(f, &o);
            buf_free(&o);
            return -1;
        }
        buf_free(&o);
    }
    if (e->setup) {
        Buf o = {0};
        int st = run_script(c, ssh, 0, e->setup_host, e->setup, SOLUTION_SECS, &o);
        if (st != 0) {
            fprintf(f, "    FAIL its setup on %s exited %d\n", e->setup_host, st);
            show_out(f, &o);
            buf_free(&o);
            return -1;
        }
        buf_free(&o);
    }
    return 0;
}

int course_run_check(const Course *c, const char *ssh_command, int local, const char *host,
                     const char *script, int secs, Buf *out)
{
    return run_check(c, ssh_command, local, host, script, secs, out);
}

int course_run_script(const Course *c, const char *ssh_command, int local, const char *host,
                      const char *script, int secs, Buf *out)
{
    return run_script(c, ssh_command, local, host, script, secs, out);
}

int course_exam_start(const Course *c, const CourseExam *e, const char *ssh_command,
                      int local_ok, FILE *out)
{
    return exam_start(c, e, ssh_command, local_ok, out);
}

static void final_check(const Course *c, const CourseItem *it, const char *ssh,
                        const char *name, FILE *f, int *bad)
{
    Buf o = {0};
    int st = run_check(c, ssh, it->local, it->host, it->check, CHECK_SECS, &o);
    if (st == 0) {
        fprintf(f, "    ok   %s\n", name);
    } else {
        fprintf(f, "    FAIL %s: its check exited %d after the solution\n", name, st);
        show_out(f, &o);
        (*bad)++;
    }
    buf_free(&o);
}

static void verify_exam(const Course *c, const CourseExam *e, const char *ssh, int local_ok,
                        FILE *f, int *checked, int *bad, int *warned)
{
    fprintf(f, "quiz: %s (%s)\n", e->name, e->file);
    if (exam_start(c, e, ssh, local_ok, f) != 0) {
        (*bad)++;
        return;
    }
    /* As the exam is graded: every solution first, then (if the exam says
     * so) the reboot, then the checks. A failed solution's check is not run. */
    char *done = xmalloc(e->nitems ? e->nitems : 1);
    memset(done, 0, e->nitems ? e->nitems : 1);
    int later = e->reboot != NULL;
    for (size_t k = 0; k < e->nitems; k++) {
        const CourseItem *it = &e->items[k];
        if (it->kind != ITEM_TASK)
            continue;
        char name[80];
        snprintf(name, sizeof name, "%s:%zu", e->file, it->line);
        (*checked)++;
        if ((it->local || (it->solution && it->sol_local)) && !local_ok) {
            fprintf(f, "    FAIL %s: runs here, and local_run is off\n", name);
            (*bad)++;
            continue;
        }
        if (!it->solution) {
            fprintf(f, "    FAIL %s: a check with no solution to verify it by\n", name);
            (*bad)++;
            continue;
        }
        Buf o = {0};
        if (run_check(c, ssh, it->local, it->host, it->check, CHECK_SECS, &o) == 0) {
            fprintf(f, "    warn %s: its check passed before the solution\n", name);
            (*warned)++;
        }
        buf_free(&o);
        int st = run_script(c, ssh, it->sol_local, it->sol_host, it->solution, SOLUTION_SECS, &o);
        if (st != 0) {
            fprintf(f, "    FAIL %s: its solution exited %d\n", name, st);
            show_out(f, &o);
            buf_free(&o);
            (*bad)++;
            continue;
        }
        buf_free(&o);
        done[k] = 1;
        if (!later)
            final_check(c, it, ssh, name, f, bad);
    }
    if (later) {
        course_reboot_host(c, e->reboot, ssh, f);
        for (size_t k = 0; k < e->nitems; k++) {
            if (!done[k])
                continue;
            char name[80];
            snprintf(name, sizeof name, "%s:%zu", e->file, e->items[k].line);
            final_check(c, &e->items[k], ssh, name, f, bad);
        }
    }
    free(done);
}

int course_verify(const Course *c, const char *ssh, int only, int local_ok, FILE *f)
{
    int bad = 0, warned = 0, checked = 0;
    for (size_t i = 0; i < c->nlessons; i++) {
        if (only >= 0 && (size_t)only != i)
            continue;
        const CourseLesson *l = &c->lessons[i];
        fprintf(f, "%2zu. %s\n", i + 1, l->title);
        StrVec ra = {0};
        if (course_reset_argv(c, l, &ra) == 0) {
            if (!local_ok) {
                fprintf(f, "    FAIL its reset runs here, and local_run is off\n");
                sv_free(&ra);
                bad++;
                continue;
            }
            sv_push(&ra, NULL);
            Buf o = {0};
            int st = course_run(ra.items, c->dir, NULL, SOLUTION_SECS, &o);
            ra.len--;
            if (st != 0) {
                fprintf(f, "    FAIL reset %s: exit %d\n", l->lab, st);
                show_out(f, &o);
                buf_free(&o);
                sv_free(&ra);
                bad++;
                continue;
            }
            buf_free(&o);
        }
        sv_free(&ra);
        if (l->setup) {
            Buf o = {0};
            int st = run_script(c, ssh, 0, l->setup_host, l->setup, SOLUTION_SECS, &o);
            if (st != 0) {
                fprintf(f, "    FAIL its setup on %s exited %d\n", l->setup_host, st);
                show_out(f, &o);
                buf_free(&o);
                bad++;
                continue;
            }
            buf_free(&o);
        }
        for (size_t k = 0; k < l->nsteps; k++) {
            const CourseStep *s = &l->steps[k];
            int local_needed = s->kind == CHECK_LOCAL || (s->solution && s->sol_local);
            if (local_needed && !local_ok) {
                fprintf(f, "    FAIL %s: runs here, and local_run is off\n", s->heading);
                bad++;
                continue;
            }
            if (s->kind == CHECK_NONE) {
                if (s->solution) {
                    Buf o = {0};
                    int st = run_script(c, ssh, s->sol_local, s->sol_host, s->solution,
                                        SOLUTION_SECS, &o);
                    if (st != 0) {
                        fprintf(f, "    FAIL %s: its solution exited %d\n", s->heading, st);
                        show_out(f, &o);
                        bad++;
                    }
                    buf_free(&o);
                }
                continue;
            }
            checked++;
            if (!s->solution) {
                fprintf(f, "    FAIL %s: a check with no solution to verify it by\n",
                        s->heading);
                bad++;
                continue;
            }
            char *script = NULL;
            char boot[64] = "";
            if (s->kind == CHECK_REBOOTED) {
                Buf o = {0};
                int st = run_script(c, ssh, 0, s->host, COURSE_BOOT_ID, CHECK_SECS, &o);
                if (st == 0 && o.s)
                    snprintf(boot, sizeof boot, "%.*s", (int)strcspn(o.s, "\r\n"), o.s);
                buf_free(&o);
                script = course_rebooted_script(boot, s->check);
                if (!script) {
                    fprintf(f, "    FAIL %s: could not read %s's boot id\n", s->heading,
                            s->host);
                    bad++;
                    continue;
                }
            } else {
                script = xstrdup(s->check);
            }
            int local = s->kind == CHECK_LOCAL;
            Buf o = {0};
            int before = run_check(c, ssh, local, s->host, script, CHECK_SECS, &o);
            buf_free(&o);
            if (before == 0) {
                fprintf(f, "    warn %s: its check passed before the solution\n", s->heading);
                warned++;
            }
            int st = run_script(c, ssh, s->sol_local, s->sol_host, s->solution, SOLUTION_SECS,
                                &o);
            if (st != 0 && s->kind != CHECK_REBOOTED) {  /* (a reboot cuts ssh off) */
                fprintf(f, "    FAIL %s: its solution exited %d\n", s->heading, st);
                show_out(f, &o);
                buf_free(&o);
                free(script);
                bad++;
                continue;
            }
            buf_free(&o);
            int after = -1;
            time_t until = time(NULL) + (s->kind == CHECK_REBOOTED ? REBOOT_WAIT : 0);
            for (;;) {
                buf_free(&o);
                after = run_check(c, ssh, local, s->host, script, CHECK_SECS, &o);
                if (after == 0 || time(NULL) >= until)
                    break;
                sleep(5);
            }
            if (after == 0) {
                fprintf(f, "    ok   %s\n", s->heading);
            } else {
                fprintf(f, "    FAIL %s: its check exited %d after the solution\n", s->heading,
                        after);
                show_out(f, &o);
                bad++;
            }
            buf_free(&o);
            free(script);
        }
    }
    if (only < 0)
        for (size_t i = 0; i < c->nexams; i++)
            if (c->exams[i].ntasks)
                verify_exam(c, &c->exams[i], ssh, local_ok, f, &checked, &bad, &warned);
    fprintf(f, "\n%d check%s, %d failed, %d warning%s\n", checked, checked == 1 ? "" : "s",
            bad, warned, warned == 1 ? "" : "s");
    return bad ? 1 : 0;
}

int course_verify_exam(const Course *c, const CourseExam *e, const char *ssh, int local_ok,
                       FILE *f)
{
    int checked = 0, bad = 0, warned = 0;
    verify_exam(c, e, ssh, local_ok, f, &checked, &bad, &warned);
    fprintf(f, "\n%d check%s, %d failed, %d warning%s\n", checked, checked == 1 ? "" : "s",
            bad, warned, warned == 1 ? "" : "s");
    return bad ? 1 : 0;
}
