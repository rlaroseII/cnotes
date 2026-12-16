#include "tasks.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

#define CALENDAR "\xF0\x9F\x93\x85"     /* U+1F4C5 📅 */
#define VS16 "\xEF\xB8\x8F"             /* U+FE0F emoji presentation selector */
#define REPEAT "\xF0\x9F\x94\x81"       /* U+1F501 🔁 */
#define DONE "\xE2\x9C\x85"              /* U+2705 ✅ */
#define MAXSPANS 4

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

typedef struct {
    int due, remind;
    const char *due_at;                 /* the date's digits, or NULL */
    const char *rep, *rep_end;          /* the repeat rule's text, or NULL */
    const char *rep_lo, *rep_hi;        /* the whole repeat field */
} Fields;

static void add_span(Span *spans, int *n, const char *lo, const char *hi)
{
    if (*n < MAXSPANS) {
        spans[*n].lo = lo;
        spans[*n].hi = hi;
        (*n)++;
    }
}

/* Skips an emoji's optional presentation selector and the spaces after it. */
static const char *after_emoji(const char *q, const char *e)
{
    if ((size_t)(e - q) >= 3 && memcmp(q, VS16, 3) == 0)
        q += 3;
    while (q < e && *q == ' ')
        q++;
    return q;
}

/* Finds the due date, reminder time, repeat rule and done date in [s, e),
 * recording the spans to hide from the task's text (in order). The repeat
 * span is recorded separately, because it is hidden only if understood. */
static void find_fields(const char *s, const char *e, Fields *f, Span *spans, int *nspans)
{
    memset(f, 0, sizeof *f);
    f->remind = -1;
    *nspans = 0;
    if (!s || !e)
        return;
    for (const char *p = s; p < e; p++) {
        const char *v, *end = NULL;
        if (!f->due && (size_t)(e - p) >= 4 && memcmp(p, CALENDAR, 4) == 0) {
            const char *q = after_emoji(p + 4, e);
            if (e - q >= 10 && (f->due = parse_date(q)) != 0) {
                f->due_at = q;
                end = q + 10;
            }
        } else if ((size_t)(e - p) >= 3 && memcmp(p, DONE, 3) == 0) {
            const char *q = after_emoji(p + 3, e);
            if (e - q >= 10 && parse_date(q))
                end = q + 10;
        } else if (!f->rep && (size_t)(e - p) >= 4 && memcmp(p, REPEAT, 4) == 0) {
            const char *q = after_emoji(p + 4, e), *r = q;
            /* up to the next field or emoji: ✅ ⏳ ➕ are U+2xxx (E2 ..),
             * 📅 🛫 and most others are 4-byte (F0 ..) */
            while (r < e && (unsigned char)*r != 0xE2 && (unsigned char)*r < 0xF0 &&
                   *r != '[' && *r != '(')
                r++;
            const char *z = r;
            while (z > q && (z[-1] == ' ' || z[-1] == '\t' || z[-1] == '\r'))
                z--;
            if (z > q) {
                f->rep = q;
                f->rep_end = z;
                f->rep_lo = p;
                f->rep_hi = r;
                p = r - 1;
            }
            continue;
        } else if (!f->due && field_at(p, e, "due", &v)) {
            int d = e - v >= 10 ? parse_date(v) : 0;
            if (d && (end = field_end(p, v + 10, e)) != NULL) {
                f->due = d;
                f->due_at = v;
            }
        } else if (f->remind < 0 && field_at(p, e, "remind", &v)) {
            size_t n;
            int t = tasks_parse_time(v, &n);
            if (t >= 0 && v + n <= e && (end = field_end(p, v + n, e)) != NULL)
                f->remind = t;
        } else if (!f->rep && field_at(p, e, "repeat", &v)) {
            char close = *p == '[' ? ']' : ')';
            const char *r = v;
            while (r < e && *r != close)
                r++;
            if (r < e) {
                const char *z = r;
                while (z > v && z[-1] == ' ')
                    z--;
                f->rep = v;
                f->rep_end = z;
                f->rep_lo = p;
                f->rep_hi = r + 1;
                p = r;
            }
            continue;
        }
        if (end) {
            add_span(spans, nspans, p, end);
            p = end - 1;
        }
    }
}

static int cmp_span(const void *a, const void *b)
{
    const Span *x = a, *y = b;
    return x->lo < y->lo ? -1 : x->lo > y->lo;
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
                    Span spans[MAXSPANS + 1];
                    int nspans;
                    Fields f;
                    const char *body = m + 4 < e ? m + 5 : e;
                    find_fields(body, e, &f, spans, &nspans);

                    Task t;
                    memset(&t, 0, sizeof t);
                    t.kind = TASK_PLAIN;
                    if (f.rep && rule_parse(f.rep, (size_t)(f.rep_end - f.rep), &t.rule) == 0) {
                        if (f.due)
                            t.kind = TASK_REPEATING;
                        else if (rule_standalone(&t.rule))
                            t.kind = TASK_ROUTINE;
                    }
                    if (t.kind != TASK_PLAIN) {     /* understood: hide it */
                        t.repeat = xstrndup(f.rep, (size_t)(f.rep_end - f.rep));
                        spans[nspans].lo = f.rep_lo;
                        spans[nspans].hi = f.rep_hi;
                        nspans++;
                        qsort(spans, (size_t)nspans, sizeof *spans, cmp_span);
                    }
                    t.note = idx;
                    t.line = line;
                    t.off = (size_t)(m + 2 - n->text);
                    t.status = st;
                    t.closed = closed;
                    t.due = f.due;
                    t.remind = f.remind;
                    t.text = task_text(body, e, spans, nspans);
                    t.line_off = (size_t)(p - n->text);
                    t.line_end = (size_t)(e - n->text);
                    t.due_off = f.due_at ? (size_t)(f.due_at - n->text) : (size_t)-1;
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
    if ((x->kind == TASK_ROUTINE) != (y->kind == TASK_ROUTINE))
        return x->kind == TASK_ROUTINE ? 1 : -1;    /* routines last */
    if (x->kind == TASK_ROUTINE && x->remind != y->remind)
        return x->remind < y->remind ? -1 : 1;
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
    for (size_t i = 0; i < t->len; i++) {
        free(t->items[i].text);
        free(t->items[i].repeat);
    }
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

int tasks_complete(const Vault *v, const Task *t, int today, int *next,
                   char *err, size_t errlen)
{
    *next = 0;
    if (t->kind == TASK_ROUTINE) {
        snprintf(err, errlen, "this repeats (%s) and is never ticked off; "
                 "to stop it, delete the line or its repeat", t->repeat);
        return -2;
    }
    if (t->kind == TASK_PLAIN || t->due_off == (size_t)-1)
        return tasks_set_done(v, t, 1, err, errlen);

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

    int from = t->rule.when_done ? today : (t->due > today ? t->due : today);
    int nd = rule_next(&t->rule, from, t->rule.when_done ? today : t->due);
    if (!nd) {
        snprintf(err, errlen, "could not work out the next date for '%s'", t->repeat);
        free(disk);
        return -1;
    }

    size_t lo = t->line_off, hi = t->line_end;
    int cr = hi > lo && disk[hi - 1] == '\r';
    size_t body_hi = cr ? hi - 1 : hi;
    char date[16];

    /* the next occurrence: same line, open, new date, no done date */
    Buf b = {0};
    buf_add(&b, disk, lo);
    char *copy = xstrndup(disk + lo, body_hi - lo);
    copy[t->off - lo] = ' ';
    tasks_fmt_date(nd, date);
    memcpy(copy + (t->due_off - lo), date, 10);
    char *dp = strstr(copy, DONE);
    if (dp) {                               /* drop an old "✅ date" */
        const char *q = after_emoji(dp + 3, copy + strlen(copy));
        if (strlen(q) >= 10 && parse_date(q)) {
            char *from_sp = dp;
            while (from_sp > copy && from_sp[-1] == ' ')
                from_sp--;
            memmove(from_sp, q + 10, strlen(q + 10) + 1);
        }
    }
    buf_adds(&b, copy);
    buf_adds(&b, cr ? "\r\n" : "\n");
    free(copy);

    /* this occurrence: done today */
    char *done = xstrndup(disk + lo, body_hi - lo);
    done[t->off - lo] = 'x';
    buf_adds(&b, done);
    free(done);
    tasks_fmt_date(today, date);
    buf_adds(&b, " " DONE " ");
    buf_adds(&b, date);
    buf_adds(&b, disk + body_hi);           /* the rest of the file */

    int rc = write_file_atomic(n->path, b.s, b.len);
    if (rc != 0)
        snprintf(err, errlen, "could not write %s", n->path);
    else
        *next = nd;
    buf_free(&b);
    free(disk);
    return rc;
}

/* --- adding, editing, deleting ---------------------------------------------------------------- */

int tasks_parse_due(const char *s, int today)
{
    while (*s == ' ')
        s++;
    char w[32];
    size_t n = strlen(s);
    while (n && s[n - 1] == ' ')
        n--;
    if (n >= sizeof w)
        return -1;
    for (size_t i = 0; i < n; i++)
        w[i] = (char)tolower((unsigned char)s[i]);
    w[n] = '\0';
    if (!n || !strcmp(w, "none") || !strcmp(w, "-"))
        return 0;
    if (!strcmp(w, "today"))
        return today;
    if (!strcmp(w, "tomorrow"))
        return ymd_add_days(today, 1);
    if (w[0] == '+' && n > 1 && n < 6) {
        for (size_t i = 1; i < n; i++)
            if (!isdigit((unsigned char)w[i]))
                return -1;
        return ymd_add_days(today, atoi(w + 1));
    }
    static const char *days[] = { "sun", "mon", "tue", "wed", "thu", "fri", "sat" };
    for (int d = 0; d < 7; d++)
        if (n >= 3 && !strncmp(w, days[d], 3)) {
            struct tm tm;
            time_t t = tasks_local_time(today, 12 * 60);
            localtime_r(&t, &tm);
            int ahead = (d - tm.tm_wday + 7) % 7;
            return ymd_add_days(today, ahead ? ahead : 7);
        }
    if (n == 10) {
        int d = parse_date(w);
        return d ? d : -1;
    }
    if (n == 5 && w[2] == '-') {                /* MM-DD: this year, or next if it has passed */
        char full[48];
        snprintf(full, sizeof full, "%04d-%.5s", today / 10000, w);
        int d = parse_date(full);
        if (!d)
            return -1;
        if (d < today) {
            snprintf(full, sizeof full, "%04d-%.5s", today / 10000 + 1, w);
            d = parse_date(full);
        }
        return d ? d : -1;
    }
    return -1;
}

void tasks_new_line(Buf *out, const char *text, int due)
{
    buf_adds(out, "- [ ] ");
    buf_adds(out, text);
    if (due > 0) {
        char d[16];
        tasks_fmt_date(due, d);
        buf_adds(out, " [due:: ");
        buf_adds(out, d);
        buf_adds(out, "]");
    }
}

/* The note's text as on disk, if it is still what the vault loaded. */
static char *unchanged(const Vault *v, const Task *t, char *err, size_t errlen)
{
    const Note *n = &v->notes[t->note];
    char *disk = read_file(n->path);
    if (!disk) {
        snprintf(err, errlen, "cannot read %s", n->path);
        return NULL;
    }
    if (strcmp(disk, n->text) != 0 || t->line_end > strlen(disk) || t->off + 1 >= t->line_end ||
        disk[t->off + 1] != ']') {
        snprintf(err, errlen, "%s changed since it was loaded; reload and try again", n->title);
        free(disk);
        return NULL;
    }
    return disk;
}

static int splice(const Vault *v, const Task *t, char *disk, size_t from, size_t to, const char *with,
                  char *err, size_t errlen)
{
    Buf b = {0};
    buf_add(&b, disk, from);
    buf_adds(&b, with);
    buf_adds(&b, disk + to);
    int rc = write_file_atomic(v->notes[t->note].path, b.s, b.len);
    if (rc != 0)
        snprintf(err, errlen, "could not write %s", v->notes[t->note].path);
    buf_free(&b);
    free(disk);
    return rc;
}

int tasks_edit(const Vault *v, const Task *t, const char *text, int due, char *err, size_t errlen)
{
    char *disk = unchanged(v, t, err, errlen);
    if (!disk)
        return -1;
    const char *ls = disk + t->line_off, *le = disk + t->line_end;
    int emoji_due = 0, emoji_rep = 0;
    for (const char *p = ls; p + 4 <= le; p++) {
        emoji_due |= !memcmp(p, CALENDAR, 4);
        emoji_rep |= !memcmp(p, REPEAT, 4);
    }
    Buf b = {0};
    buf_add(&b, ls, t->off + 2 - t->line_off);  /* indent, marker, [status] */
    buf_adds(&b, " ");
    buf_adds(&b, text);
    if (due > 0) {
        char d[16];
        tasks_fmt_date(due, d);
        buf_adds(&b, emoji_due ? " " CALENDAR " " : " [due:: ");
        buf_adds(&b, d);
        if (!emoji_due)
            buf_adds(&b, "]");
    }
    if (t->remind >= 0) {
        char hm[8];
        tasks_fmt_time(t->remind, hm);
        buf_adds(&b, " [remind:: ");
        buf_adds(&b, hm);
        buf_adds(&b, "]");
    }
    if (t->repeat) {
        buf_adds(&b, emoji_rep ? " " REPEAT " " : " [repeat:: ");
        buf_adds(&b, t->repeat);
        if (!emoji_rep)
            buf_adds(&b, "]");
    }
    int rc = splice(v, t, disk, t->line_off, t->line_end, b.s, err, errlen);
    buf_free(&b);
    return rc;
}

int tasks_delete(const Vault *v, const Task *t, char *err, size_t errlen)
{
    char *disk = unchanged(v, t, err, errlen);
    if (!disk)
        return -1;
    size_t to = t->line_end;
    if (disk[to] == '\n')
        to++;
    return splice(v, t, disk, t->line_off, to, "", err, errlen);
}
