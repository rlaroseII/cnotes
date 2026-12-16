/*
 * The work log, tickets and snippets: text in, text out.
 *
 * A log line goes at the end of the note's "## Log" section:
 *
 *   ## Log
 *   - 09:14 called Ann: printer offline
 *   - 09:40 (20 min) replaced the toner; prints
 *
 * In a ticket's note the lines carry the date too, since a ticket can
 * last days. The (N min) is the time spent, when it was given.
 */
#include "worklog.h"
#include "ops.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

int wl_ticket_id_ok(const char *id)
{
    size_t n = strlen(id);
    if (n < 1 || n > 64 || id[0] == '.' || id[0] == '-')
        return 0;
    for (const char *p = id; *p; p++)
        if (!isalnum((unsigned char)*p) && *p != '.' && *p != '_' && *p != '-')
            return 0;
    return 1;
}

int wl_duration(const char *s)
{
    while (*s == ' ')
        s++;
    if (!*s)
        return -1;
    double total = 0;
    int parts = 0;
    while (*s) {
        if (!isdigit((unsigned char)*s) && *s != '.')
            return -1;
        char *end;
        double v = strtod(s, &end);
        if (end == s || v < 0 || v > 100000)
            return -1;
        s = end;
        while (*s == ' ')
            s++;
        if (*s == 'h' || *s == 'H') {
            total += v * 60;
            s++;
        } else if (*s == 'm' || *s == 'M') {
            total += v;
            s++;
            if (!strncasecmp(s, "in", 2))   /* (min) */
                s += 2;
        } else if (!*s && !parts) {
            total += v;                     /* a bare number: minutes */
        } else {
            return -1;
        }
        parts++;
        while (*s == ' ')
            s++;
    }
    if (total < 1 || total > 60.0 * 24 * 365)
        return -1;
    return (int)(total + 0.5);
}

void wl_duration_str(int minutes, char *out, size_t n)
{
    if (minutes < 60)
        snprintf(out, n, "%d min", minutes);
    else if (minutes % 60)
        snprintf(out, n, "%d h %d min", minutes / 60, minutes % 60);
    else
        snprintf(out, n, "%d h", minutes / 60);
}

/* A heading line: its level (1-6), or 0. */
static int heading_level(const char *p, const char *e)
{
    int l = 0;
    while (p + l < e && p[l] == '#')
        l++;
    return l >= 1 && l <= 6 && p + l < e && p[l] == ' ' ? l : 0;
}

/* Code fences as Markdown has them: ``` or ~~~ (3 or more) opens one;
 * only the same character, at least as many, and nothing after, closes
 * it. Returns 1 if the line [p, e) opened or closed one (updating *ch and
 * *len: 0 when none is open). */
static int fence_step(const char *p, const char *e, char *ch, size_t *len)
{
    while (p < e && *p == ' ')
        p++;
    if (e - p < 3 || (*p != '`' && *p != '~'))
        return 0;
    char c = *p;
    size_t n = 0;
    while (p + n < e && p[n] == c)
        n++;
    if (n < 3)
        return 0;
    if (!*len) {
        *ch = c;
        *len = n;
        return 1;
    }
    if (c != *ch || n < *len)
        return 0;
    for (const char *q = p + n; q < e; q++)
        if (*q != ' ' && *q != '\t' && *q != '\r')
            return 0;
    *len = 0;
    return 1;
}

/* Is the heading [p, e) "Log" (any level, any case)? */
static int is_heading_named(const char *p, const char *e, const char *name, int *level)
{
    int l = heading_level(p, e);
    if (!l)
        return 0;
    const char *t = p + l;
    while (t < e && *t == ' ')
        t++;
    const char *z = e;
    while (z > t && (z[-1] == ' ' || z[-1] == '\r' || z[-1] == '#'))
        z--;
    *level = l;
    size_t nl = strlen(name);
    return (size_t)(z - t) == nl && !strncasecmp(t, name, nl);
}

/* Where the Log section's text starts and ends (after its last line that
 * is not blank), or -1 if there is no Log section. */
static int find_section(const char *text, const char *name, size_t *start, size_t *end)
{
    int level = 0, in = 0;
    char fch = 0;
    size_t flen = 0, last = 0;
    for (const char *p = text; *p; ) {
        const char *e = strchr(p, '\n');
        const char *le = e ? e : p + strlen(p);
        if (fence_step(p, le, &fch, &flen)) {
            ;
        } else if (!flen) {
            int l = heading_level(p, le), lv;
            if (in && l && l <= level) {
                *end = last;
                return 0;
            }
            if (!in && is_heading_named(p, le, name, &lv)) {
                in = 1;
                level = lv;
                *start = (size_t)((e ? e + 1 : le) - text);
                last = *start;
                p = e ? e + 1 : le;
                continue;
            }
        }
        if (in) {
            const char *q = p;
            while (q < le && (*q == ' ' || *q == '\t' || *q == '\r'))
                q++;
            if (q < le)
                last = (size_t)((e ? e + 1 : le) - text);
        }
        p = e ? e + 1 : le;
    }
    if (!in)
        return -1;
    *end = last;
    return 0;
}

char *wl_add_line(const char *text, const char *line)
{
    return wl_add_under(text, WL_HEADING, line);
}

char *wl_add_under(const char *text, const char *heading, const char *line)
{
    size_t start, end;
    Buf b = {0};
    if (find_section(text, heading, &start, &end) == 0) {
        buf_add(&b, text, end);
        if (end > 0 && text[end - 1] != '\n')
            buf_adds(&b, "\n");
        buf_adds(&b, line);
        buf_adds(&b, "\n");
        buf_adds(&b, text + end);
        return buf_take(&b);
    }
    buf_adds(&b, text);
    size_t n = b.len;
    if (n && b.s[n - 1] != '\n')
        buf_adds(&b, "\n");
    char fch = 0;                           /* a fence left open: closed first */
    size_t flen = 0;
    for (const char *p = text; *p; ) {
        const char *e = strchr(p, '\n');
        const char *le = e ? e : p + strlen(p);
        fence_step(p, le, &fch, &flen);
        p = e ? e + 1 : le;
    }
    for (size_t k = 0; k < flen; k++)
        buf_add(&b, &fch, 1);
    if (flen)
        buf_adds(&b, "\n");
    if (b.len && !(b.len >= 2 && b.s[b.len - 2] == '\n'))
        buf_adds(&b, "\n");                 /* a blank line before the heading */
    buf_adds(&b, "## ");
    buf_adds(&b, heading);
    buf_adds(&b, "\n");
    buf_adds(&b, line);
    buf_adds(&b, "\n");
    return buf_take(&b);
}

void wl_line(Buf *out, time_t when, int with_date, int minutes, const char *text)
{
    struct tm tm;
    localtime_r(&when, &tm);
    char t[40];
    strftime(t, sizeof t, with_date ? "%Y-%m-%d %H:%M" : "%H:%M", &tm);
    buf_adds(out, "- ");
    buf_adds(out, t);
    if (minutes > 0) {
        char d[40];
        wl_duration_str(minutes, d, sizeof d);
        buf_adds(out, " (");
        buf_adds(out, d);
        buf_adds(out, ")");
    }
    buf_adds(out, " ");
    for (const char *p = text; *p; p++)     /* one line, whatever was typed */
        buf_add(out, *p == '\n' || *p == '\r' || *p == '\t' ? " " : p, 1);
}

char *wl_ticket_note(const char *id, const char *title, time_t opened)
{
    struct tm tm;
    localtime_r(&opened, &tm);
    char t[40];
    strftime(t, sizeof t, "%Y-%m-%dT%H:%M", &tm);
    Buf b = {0};
    buf_adds(&b, "---\nticket: \"");
    buf_adds(&b, id);                       /* (checked: no quotes in it) */
    buf_adds(&b, "\"\nstatus: open\nopened: ");
    buf_adds(&b, t);
    buf_adds(&b, "\n---\n# ");
    buf_adds(&b, id);
    if (title && *title) {
        buf_adds(&b, ": ");
        for (const char *p = title; *p; p++)
            buf_add(&b, *p == '\n' || *p == '\r' ? " " : p, 1);
    }
    buf_adds(&b, "\n\n## " WL_HEADING "\n");
    return buf_take(&b);
}

/* "(20 min)", "(1 h 30 min)", "(2 h)" at p: minutes, and where it ends. */
static int paren_minutes(const char *p, const char **after)
{
    if (*p != '(')
        return 0;
    const char *e = strchr(p, ')');
    if (!e || e - p > 30)
        return 0;
    char in[32];
    snprintf(in, sizeof in, "%.*s", (int)(e - p - 1), p + 1);
    int m = wl_duration(in);
    if (m < 0)
        return 0;
    *after = e + 1;
    return m;
}

void wl_entries(const char *text, WlEntries *out)
{
    size_t start, end;
    if (find_section(text, WL_HEADING, &start, &end) != 0)
        return;
    for (const char *p = text + start; p < text + end; ) {
        const char *e = memchr(p, '\n', (size_t)(text + end - p));
        const char *le = e ? e : text + end;
        const char *q = p;
        while (q < le && (*q == ' ' || *q == '\t'))
            q++;
        if (le - q > 2 && (q[0] == '-' || q[0] == '*') && q[1] == ' ') {
            q += 2;
            WlEntry en;
            memset(&en, 0, sizeof en);
            int y, mo, d, h, mi, used = 0;
            char tail[2], ln[24];               /* (scanned on this line alone) */
            snprintf(ln, sizeof ln, "%.*s", (int)(le - q < 23 ? le - q : 23), q);
            if (sscanf(ln, "%4d-%2d-%2d %2d:%2d%n", &y, &mo, &d, &h, &mi, &used) == 5 &&
                used == 16 && ln[10] == ' ')
                snprintf(en.when, sizeof en.when, "%.16s", q);
            else if (sscanf(ln, "%2d:%2d%1[ ]", &h, &mi, tail) == 3 && ln[2] == ':')
                used = 5, snprintf(en.when, sizeof en.when, "%.5s", q);
            else
                used = 0;
            q += used;
            if (q > le)
                q = le;
            while (q < le && *q == ' ')
                q++;
            const char *after;
            int m = paren_minutes(q, &after);
            if (m > 0 && after <= le) {
                en.minutes = m;
                q = after;
                while (q < le && *q == ' ')
                    q++;
            }
            const char *z = le;
            while (z > q && (z[-1] == ' ' || z[-1] == '\r'))
                z--;
            en.text = xstrndup(q, (size_t)(z - q));
            if (out->len == out->cap) {
                out->cap = out->cap ? out->cap * 2 : 16;
                out->items = xrealloc(out->items, out->cap * sizeof *out->items);
            }
            out->items[out->len++] = en;
        }
        p = e ? e + 1 : le;
    }
}

void wl_entries_free(WlEntries *e)
{
    for (size_t i = 0; i < e->len; i++)
        free(e->items[i].text);
    free(e->items);
    memset(e, 0, sizeof *e);
}

/* --- snippets ------------------------------------------------------------ */

/* The blank {{ name }} at p: the name, trimmed, and where it ends; 0 if
 * there is none (on one line, at most 64 characters). */
static int blank_at(const char *p, const char **na, size_t *nl, const char **after)
{
    if (p[0] != '{' || p[1] != '{')
        return 0;
    const char *e = strstr(p + 2, "}}");
    const char *nlp = strchr(p + 2, '\n');
    if (!e || (nlp && nlp < e) || e - p > 70)
        return 0;
    const char *a = p + 2, *z = e;
    while (a < z && *a == ' ')
        a++;
    while (z > a && z[-1] == ' ')
        z--;
    if (z == a)
        return 0;
    *na = a;
    *nl = (size_t)(z - a);
    *after = e + 2;
    return 1;
}

static int builtin(const char *a, size_t l)
{
    return (l == 5 && !strncmp(a, "title", 5)) ||
           (l >= 4 && (!strncmp(a, "date", 4) || !strncmp(a, "time", 4)) &&
            (l == 4 || a[4] == ':'));
}

void snip_blanks(const char *tpl, StrVec *out)
{
    for (const char *p = tpl; *p; ) {
        const char *a, *after;
        size_t l;
        if (blank_at(p, &a, &l, &after)) {
            if (!builtin(a, l)) {
                int seen = 0;
                for (size_t i = 0; i < out->len && !seen; i++)
                    seen = strlen(out->items[i]) == l && !strncmp(out->items[i], a, l);
                if (!seen)
                    sv_push(out, xstrndup(a, l));
            }
            p = after;
            continue;
        }
        p++;
    }
}

char *snip_fill(const char *tpl, const StrVec *names, const StrVec *values, const char *title,
                time_t now, const Settings *s, StrVec *missing)
{
    Buf b = {0};
    buf_add(&b, "", 0);
    for (const char *p = tpl; *p; ) {
        const char *a, *after;
        size_t l;
        if (blank_at(p, &a, &l, &after)) {
            const char *val = NULL;
            for (size_t i = 0; names && i < names->len && !val; i++)
                if (strlen(names->items[i]) == l && !strncasecmp(names->items[i], a, l))
                    val = values->items[i];
            if (val) {
                buf_adds(&b, val);          /* (as given: not expanded again) */
            } else if (builtin(a, l)) {
                char *one = xstrndup(p, (size_t)(after - p));
                char *x = ops_template_expand(one, title, now, s);
                buf_adds(&b, x);
                free(x);
                free(one);
            } else {
                buf_add(&b, p, (size_t)(after - p));
                if (missing) {
                    int seen = 0;
                    for (size_t i = 0; i < missing->len && !seen; i++)
                        seen = strlen(missing->items[i]) == l &&
                               !strncmp(missing->items[i], a, l);
                    if (!seen)
                        sv_push(missing, xstrndup(a, l));
                }
            }
            p = after;
            continue;
        }
        buf_add(&b, p, 1);
        p++;
    }
    return buf_take(&b);
}

/* a list item: "- ", "* ", "+ ", "1. " after any indent */
static int list_item(const char *p, const char *e)
{
    while (p < e && (*p == ' ' || *p == '\t'))
        p++;
    if (p + 1 < e && (*p == '-' || *p == '*' || *p == '+') && p[1] == ' ')
        return 1;
    const char *d = p;
    while (d < e && *d >= '0' && *d <= '9')
        d++;
    return d > p && d + 1 < e && (*d == '.' || *d == ')') && d[1] == ' ';
}

/* "- [ ]" and nothing else (spaces aside) */
static int empty_box(const char *p, const char *e)
{
    while (p < e && (*p == ' ' || *p == '\t'))
        p++;
    while (e > p && (e[-1] == ' ' || e[-1] == '\r'))
        e--;
    return e - p == 5 && (*p == '-' || *p == '*' || *p == '+') && !memcmp(p + 1, " [ ]", 4);
}

char *wl_add_item(const char *text, const char *heading, const char *line)
{
    size_t start, end;
    if (find_section(text, heading, &start, &end) != 0)
        return wl_add_under(text, heading, line);
    size_t at = start, from = start, to = start;    /* where it goes; [from, to): a line it replaces */
    char fch = 0;
    size_t flen = 0;
    for (const char *p = text + start; p < text + end; ) {
        const char *e = strchr(p, '\n');
        const char *le = e && e < text + end ? e : text + end;
        if (!fence_step(p, le, &fch, &flen) && !flen) {
            if (empty_box(p, le)) {
                from = (size_t)(p - text);
                to = (size_t)(le - text);
                break;
            }
            if (list_item(p, le))
                at = (size_t)((le < text + end && *le == '\n' ? le + 1 : le) - text);
        }
        p = le < text + end ? le + 1 : le;
    }
    Buf b = {0};
    if (to > from) {
        buf_add(&b, text, from);
        buf_adds(&b, line);
        buf_adds(&b, text + to);
    } else {
        buf_add(&b, text, at);
        if (at > 0 && text[at - 1] != '\n')
            buf_adds(&b, "\n");
        buf_adds(&b, line);
        buf_adds(&b, "\n");
        buf_adds(&b, text + at);
    }
    return buf_take(&b);
}
