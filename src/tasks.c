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

int tasks_parse_time(const char *p, size_t *len)
{
    size_t i = 0;
    int h = 0;
    while (i < 2 && isdigit((unsigned char)p[i]))
        h = h * 10 + (p[i++] - '0');
    if (i == 0 || p[i] != ':' || !isdigit((unsigned char)p[i + 1]) ||
        !isdigit((unsigned char)p[i + 2]) || isdigit((unsigned char)p[i + 3]))
        return -1;
    int m = (p[i + 1] - '0') * 10 + (p[i + 2] - '0');
    if (h > 23 || m > 59)
        return -1;
    if (len)
        *len = i + 3;
    return h * 60 + m;
}

typedef struct {
    const char *lo, *hi;
} Span;

/* "[name:: value]" or "(name:: value)" at p within [p, e): sets *val to the
 * value's first non-space character and *close to the closing bracket.
 * The value must be followed only by spaces before the bracket, which the
 * caller checks after parsing it. */
static int field_at(const char *p, const char *e, const char *name, const char **val)
{
    size_t n = strlen(name);
    if ((*p != '[' && *p != '(') || (size_t)(e - p) < n + 3 ||
        memcmp(p + 1, name, n) != 0 || memcmp(p + 1 + n, "::", 2) != 0)
        return 0;
    const char *q = p + 1 + n + 2;
    while (q < e && *q == ' ')
        q++;
    *val = q;
    return 1;
}

/* Closes a field whose value ended at r: spaces, then the matching bracket.
 * Returns the end of the field (past the bracket), or NULL. */
static const char *field_end(const char *open, const char *r, const char *e)
{
    char close = *open == '[' ? ']' : ')';
    while (r < e && *r == ' ')
        r++;
    return r < e && *r == close ? r + 1 : NULL;
}

/* Finds the due date and reminder time in [s, e); records the spans to hide
 * from the task's text (at most 2, in order). */
static void find_fields(const char *s, const char *e, int *due, int *remind,
                        Span *spans, int *nspans)
{
    *due = 0;
    *remind = -1;
    *nspans = 0;
    for (const char *p = s; p < e; p++) {
        const char *v, *end = NULL;
        if (!*due && (size_t)(e - p) >= 4 && memcmp(p, CALENDAR, 4) == 0) {
            const char *q = p + 4;
            if ((size_t)(e - q) >= 3 && memcmp(q, VS16, 3) == 0)
                q += 3;
            while (q < e && *q == ' ')
                q++;
            if (e - q >= 10 && (*due = parse_date(q)) != 0)
                end = q + 10;
        } else if (!*due && field_at(p, e, "due", &v)) {
            int d = e - v >= 10 ? parse_date(v) : 0;
            if (d && (end = field_end(p, v + 10, e)) != NULL)
                *due = d;
        } else if (*remind < 0 && field_at(p, e, "remind", &v)) {
            size_t n;
            int t = tasks_parse_time(v, &n);
            if (t >= 0 && v + n <= e && (end = field_end(p, v + n, e)) != NULL)
                *remind = t;
        }
        if (end && *nspans < 2) {
            spans[*nspans].lo = p;
            spans[*nspans].hi = end;
            (*nspans)++;
            p = end - 1;
        }
    }
}

/* The task's text: [s, e) without the field spans, spaces tidied. */
static char *task_text(const char *s, const char *e, const Span *spans, int nspans)
{
    Buf b = {0};
    const char *p = s;
    for (int i = 0; i < nspans; i++) {
        buf_add(&b, p, (size_t)(spans[i].lo - p));
        p = spans[i].hi;
    }
    buf_add(&b, p, (size_t)(e - p));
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
                    Span spans[2];
                    int due, remind, nspans;
                    const char *body = m + 4 < e ? m + 5 : e;
                    find_fields(body, e, &due, &remind, spans, &nspans);
                    Task t = { idx, line, (size_t)(m + 2 - n->text), st, closed,
                               due, remind, task_text(body, e, spans, nspans) };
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
    if (x->due && x->remind != y->remind)   /* same day: by time, timed first */
        return x->remind < 0 ? 1 : y->remind < 0 ? -1 : (x->remind < y->remind ? -1 : 1);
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

void tasks_fmt_time(int minutes, char *buf)
{
    unsigned m = minutes > 0 ? (unsigned)minutes % 1440 : 0;
    snprintf(buf, 6, "%02u:%02u", m / 60, m % 60);
}

time_t tasks_local_time(int ymd, int minutes)
{
    struct tm tm;
    memset(&tm, 0, sizeof tm);
    tm.tm_year = ymd / 10000 - 1900;
    tm.tm_mon = (ymd / 100) % 100 - 1;
    tm.tm_mday = ymd % 100;
    tm.tm_hour = minutes / 60;
    tm.tm_min = minutes % 60;
    tm.tm_isdst = -1;               /* let mktime work out summer time */
    return mktime(&tm);
}
