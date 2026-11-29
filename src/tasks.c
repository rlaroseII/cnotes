#include "tasks.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

#define CALENDAR "\xF0\x9F\x93\x85"     /* U+1F4C5 📅 */
#define VS16 "\xEF\xB8\x8F"             /* U+FE0F emoji presentation selector */

static int days_in_month(int y, int m)
{
    static const int d[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (m == 2 && (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)))
        return 29;
    return d[m - 1];
}

/* Parses YYYY-MM-DD at p into YYYYMMDD; 0 if it is not a valid date. */
static int parse_date(const char *p)
{
    for (int i = 0; i < 10; i++) {
        if (i == 4 || i == 7) {
            if (p[i] != '-')
                return 0;
        } else if (!isdigit((unsigned char)p[i])) {
            return 0;
        }
    }
    if (isdigit((unsigned char)p[10]))
        return 0;
    int y = atoi(p), m = (p[5] - '0') * 10 + (p[6] - '0'), d = (p[8] - '0') * 10 + (p[9] - '0');
    if (y < 1000 || m < 1 || m > 12 || d < 1 || d > days_in_month(y, m))
        return 0;
    return y * 10000 + m * 100 + d;
}

/* Finds a due date in [s, e). Sets *lo, *hi to the span to hide from the
 * task's text. Returns the date or 0. */
static int find_due(const char *s, const char *e, const char **lo, const char **hi)
{
    for (const char *p = s; p < e; p++) {
        if ((size_t)(e - p) >= 4 && memcmp(p, CALENDAR, 4) == 0) {
            const char *q = p + 4;
            if ((size_t)(e - q) >= 3 && memcmp(q, VS16, 3) == 0)
                q += 3;
            while (q < e && *q == ' ')
                q++;
            if (e - q >= 10) {
                int d = parse_date(q);
                if (d) {
                    *lo = p;
                    *hi = q + 10;
                    return d;
                }
            }
        }
        if ((*p == '[' || *p == '(') && (size_t)(e - p) >= 6 && memcmp(p + 1, "due::", 5) == 0) {
            char close = *p == '[' ? ']' : ')';
            const char *q = p + 6;
            while (q < e && *q == ' ')
                q++;
            if (e - q >= 10) {
                int d = parse_date(q);
                const char *r = q + 10;
                while (r < e && *r == ' ')
                    r++;
                if (d && r < e && *r == close) {
                    *lo = p;
                    *hi = r + 1;
                    return d;
                }
            }
        }
    }
    return 0;
}

/* The task's text: [s, e) without the due-date span, spaces tidied. */
static char *task_text(const char *s, const char *e, const char *lo, const char *hi)
{
    Buf b = {0};
    if (lo) {
        buf_add(&b, s, (size_t)(lo - s));
        buf_add(&b, hi, (size_t)(e - hi));
    } else {
        buf_add(&b, s, (size_t)(e - s));
    }
    buf_add(&b, "", 0);
    char *t = buf_take(&b), *w = t;
    int space = 1;                      /* collapse runs, drop leading */
    for (char *r = t; *r; r++) {
        if (*r == ' ' || *r == '\t' || *r == '\r') {
            if (!space)
                *w++ = ' ';
            space = 1;
        } else {
            *w++ = *r;
            space = 0;
        }
    }
    while (w > t && w[-1] == ' ')
        w--;
    *w = '\0';
    return t;
}

static char fence_at(const char *p, size_t *run)
{
    int sp = 0;
    while (*p == ' ' && sp < 4) {
        p++;
        sp++;
    }
    if (sp > 3 || (*p != '`' && *p != '~'))
        return 0;
    size_t n = 0;
    while (p[n] == *p)
        n++;
    if (n < 3)
        return 0;
    *run = n;
    return *p;
}

static void push(TaskVec *v, Task t)
{
    if (v->len == v->cap) {
        v->cap = v->cap ? v->cap * 2 : 32;
        v->items = xrealloc(v->items, v->cap * sizeof *v->items);
    }
    v->items[v->len++] = t;
}

static void scan_note(const Vault *v, size_t idx, int include_closed, TaskVec *out)
{
    const Note *n = &v->notes[idx];
    const char *p = n->text + n->body_off;
    size_t line = 1;
    for (const char *c = n->text; c < p; c++)
        line += *c == '\n';
    char fence = 0;
    size_t fence_len = 0;

    for (; *p; line++) {
        const char *eol = strchr(p, '\n');
        const char *e = eol ? eol : p + strlen(p);
        size_t run = 0;
        char fc = fence_at(p, &run);
        if (fc && (!fence || (fc == fence && run >= fence_len))) {
            if (fence) {
                fence = 0;
            } else {
                fence = fc;
                fence_len = run;
            }
        } else if (!fence) {
            const char *q = p;
            while (q < e && (*q == ' ' || *q == '\t'))
                q++;
            const char *m = q;
            if (q < e && (*q == '-' || *q == '*' || *q == '+')) {
                m = q + 1;
            } else {
                while (m < e && isdigit((unsigned char)*m))
                    m++;
                if (m > q && m < e && (*m == '.' || *m == ')'))
                    m++;
                else
                    m = q;
            }
            if (m > q && e - m >= 4 && m[0] == ' ' && m[1] == '[' && m[3] == ']' &&
                (m + 4 == e || m[4] == ' ' || m[4] == '\t' || m[4] == '\r') &&
                (unsigned char)m[2] >= 0x20 && (unsigned char)m[2] < 0x7F) {
                char st = m[2];
                int closed = st == 'x' || st == 'X' || st == '-';
                if (!closed || include_closed) {
                    const char *lo = NULL, *hi = NULL;
                    const char *body = m + 4 < e ? m + 5 : e;
                    int due = find_due(body, e, &lo, &hi);
                    Task t = { idx, line, (size_t)(m + 2 - n->text), st, closed,
                               due, task_text(body, e, lo, hi) };
                    push(out, t);
                }
            }
        }
        p = eol ? eol + 1 : e;
    }
}

static int in_folder(const char *rel, const char *folder)
{
    size_t n;
    return *folder && str_istarts(rel, folder, &n) && rel[n] == '/';
}

static const Vault *g_sort_vault;

static int cmp_task(const void *a, const void *b)
{
    const Task *x = a, *y = b;
    if (x->due != y->due) {
        if (!x->due || !y->due)
            return x->due ? -1 : 1;     /* dated before undated */
        return x->due < y->due ? -1 : 1;
    }
    if (x->note != y->note) {
        int c = str_icmp(g_sort_vault->notes[x->note].title,
                         g_sort_vault->notes[y->note].title);
        if (c)
            return c;
        return x->note < y->note ? -1 : 1;
    }
    return x->line < y->line ? -1 : x->line > y->line;
}

void tasks_collect(const Vault *v, const char *skip_folder, int include_closed,
                   TaskVec *out)
{
    for (size_t i = 0; i < v->count; i++)
        if (!in_folder(v->notes[i].rel, skip_folder ? skip_folder : ""))
            scan_note(v, i, include_closed, out);
    g_sort_vault = v;
    if (out->len > 1)
        qsort(out->items, out->len, sizeof *out->items, cmp_task);
    g_sort_vault = NULL;
}

void tasks_free(TaskVec *t)
{
    for (size_t i = 0; i < t->len; i++)
        free(t->items[i].text);
    free(t->items);
    t->items = NULL;
    t->len = t->cap = 0;
}

int tasks_today(time_t now)
{
    struct tm tm;
    localtime_r(&now, &tm);
    return (tm.tm_year + 1900) * 10000 + (tm.tm_mon + 1) * 100 + tm.tm_mday;
}

void tasks_fmt_date(int ymd, char *buf)
{
    unsigned u = ymd > 0 ? (unsigned)ymd : 0;
    snprintf(buf, 11, "%04u-%02u-%02u", (u / 10000) % 10000, (u / 100) % 100, u % 100);
}

int tasks_set_done(const Vault *v, const Task *t, int done, char *err, size_t errlen)
{
    const Note *n = &v->notes[t->note];
    char *disk = read_file(n->path);
    if (!disk) {
        snprintf(err, errlen, "cannot read %s", n->path);
        return -1;
    }
    if (strcmp(disk, n->text) != 0) {
        snprintf(err, errlen, "%s changed since it was loaded; reload and try again",
                 n->title);
        free(disk);
        return -1;
    }
    disk[t->off] = done ? 'x' : ' ';
    int rc = write_file_atomic(n->path, disk, strlen(disk));
    if (rc != 0)
        snprintf(err, errlen, "could not write %s", n->path);
    free(disk);
    return rc;
}
