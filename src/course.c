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
    int kind;               /* 0 another block, 1 check, 2 solution, 3 setup */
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
    else
        return 0;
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
            if ((fi.kind == 1 || fi.kind == 2) && !cur) {
                fail(err, errlen, "%s:%zu: a %s before the first step (## heading)", rel,
                     line, fi.kind == 1 ? "check" : "solution");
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
            /* (a quote: more to read, in the lesson's note, not the box) */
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

void course_free(Course *c)
{
    free(c->dir);
    free(c->name);
    free(c->title);
    free(c->check_shell);
    free(c->ssh_config);
    free(c->reset);
    sv_free(&c->hosts);
    free(c->start);
    for (size_t i = 0; i < c->nlessons; i++)
        lesson_free(&c->lessons[i]);
    free(c->lessons);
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
    }
    if (rc == 0) {
        c->name = xstrdup(name);
        c->title = xstrdup(title);
        c->check_shell = xstrdup(shell ? shell : "sh -s");
        c->ssh_config = cfg ? join2(real, cfg) : NULL;
        c->reset = dup_or_null(reset);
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
    buf_adds(&b, "\nchecks there run: ");
    buf_adds(&b, c->check_shell);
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

static int put_note(const char *vault, const char *rel, const char *text, int fresh)
{
    char *path = join2(vault, rel);
    struct stat st;
    int rc = 0;
    if (fresh || stat(path, &st) != 0) {
        cn_mkdir_parents(path);
        rc = write_file_atomic(path, text, strlen(text));
    }
    free(path);
    return rc;
}

int course_write_vault(const Course *c, const char *vault, int fresh)
{
    int rc = 0;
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
    rc |= put_note(vault, "Start here.md", b.s, fresh);
    buf_free(&b);
    for (size_t i = 0; i < c->nlessons; i++) {
        const CourseLesson *l = &c->lessons[i];
        char *rel = course_note_rel(c, i, "Lessons");
        rc |= put_note(vault, rel, l->note, fresh);
        free(rel);
        Buf s = {0};
        for (size_t k = 0; k < l->nsteps; k++) {
            if (!l->steps[k].solution)
                continue;
            if (!s.len) {
                buf_adds(&s, "# Solutions: ");
                buf_adds(&s, l->title);
                buf_adds(&s, "\n\nFor when you are stuck. Try it first: the exam has no "
                         "solutions.\n");
            }
            buf_adds(&s, "\n## ");
            buf_adds(&s, l->steps[k].heading);
            buf_adds(&s, l->steps[k].sol_local ? "\n\nOn this computer:\n\n```sh\n"
                                                : "\n\n```sh\n");
            buf_adds(&s, l->steps[k].solution);
            buf_adds(&s, "```\n");
        }
        if (s.len) {
            rel = course_note_rel(c, i, "Solutions");
            rc |= put_note(vault, rel, s.s, fresh);
            free(rel);
        }
        buf_free(&s);
    }
    for (size_t i = 0; i < c->hosts.len; i++) {
        Buf h = {0}, r = {0};
        buf_adds(&h, "---\nhost: ");
        buf_adds(&h, c->hosts.items[i]);
        buf_adds(&h, "\ntags: [lab]\n---\n# ");
        buf_adds(&h, c->hosts.items[i]);
        buf_adds(&h, "\n\nOne of the course's lab computers. `C` connects.\n");
        buf_adds(&r, "hosts/");
        buf_adds(&r, c->hosts.items[i]);
        buf_adds(&r, ".md");
        rc |= put_note(vault, r.s, h.s, 0);  /* (yours once made: notes go in it) */
        buf_free(&h);
        buf_free(&r);
    }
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

void course_remote_argv(const Course *c, const char *ssh_command, const char *host,
                        const char *control, StrVec *out)
{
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

static int run_script(const Course *c, const char *ssh, int local, const char *host,
                      const char *script, int secs, Buf *out)
{
    StrVec argv = {0};
    if (local)
        course_local_argv(&argv);
    else
        course_remote_argv(c, ssh, host, NULL, &argv);
    sv_push(&argv, NULL);
    int st = course_run(argv.items, c->dir, script, secs, out);
    argv.len--;
    sv_free(&argv);
    return st;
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
            int before = run_script(c, ssh, local, s->host, script, CHECK_SECS, &o);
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
                after = run_script(c, ssh, local, s->host, script, CHECK_SECS, &o);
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
    fprintf(f, "\n%d check%s, %d failed, %d warning%s\n", checked, checked == 1 ? "" : "s",
            bad, warned, warned == 1 ? "" : "s");
    return bad ? 1 : 0;
}
