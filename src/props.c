#include "props.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "json.h"

static int is_digits(const char *s, size_t n)
{
    if (!n)
        return 0;
    for (size_t i = 0; i < n; i++)
        if (!isdigit((unsigned char)s[i]))
            return 0;
    return 1;
}

static int looks_date(const char *s, size_t n)
{
    return n == 10 && is_digits(s, 4) && s[4] == '-' && is_digits(s + 5, 2) && s[7] == '-' &&
           is_digits(s + 8, 2);
}

/* 2020-08-21T10:30, with optional :ss, fraction and zone */
static int looks_datetime(const char *s, size_t n)
{
    if (n < 16 || !looks_date(s, 10) || (s[10] != 'T' && s[10] != ' ') ||
        !is_digits(s + 11, 2) || s[13] != ':' || !is_digits(s + 14, 2))
        return 0;
    for (size_t i = 16; i < n; i++)
        if (!strchr("0123456789:.+-Z", s[i]))
            return 0;
    return 1;
}

static int looks_number(const char *s, size_t n)
{
    size_t i = 0, digits = 0;
    if (i < n && (s[i] == '-' || s[i] == '+'))
        i++;
    while (i < n && isdigit((unsigned char)s[i]))
        i++, digits++;
    if (i < n && s[i] == '.') {
        i++;
        while (i < n && isdigit((unsigned char)s[i]))
            i++, digits++;
    }
    return digits && i == n;
}

/* The kind of an unquoted scalar. */
static int scalar_kind(const char *s, size_t n)
{
    if (n == 0)
        return PROP_NULL;
    if ((n == 4 && strncmp(s, "null", 4) == 0) || (n == 1 && *s == '~'))
        return PROP_NULL;
    if ((n == 4 && strncmp(s, "true", 4) == 0) || (n == 5 && strncmp(s, "false", 5) == 0))
        return PROP_CHECKBOX;
    if (looks_number(s, n))
        return PROP_NUMBER;
    if (looks_date(s, n))
        return PROP_DATE;
    if (looks_datetime(s, n))
        return PROP_DATETIME;
    return PROP_TEXT;
}

static void trim(const char **s, size_t *n)
{
    while (*n && isspace((unsigned char)**s))
        (*s)++, (*n)--;
    while (*n && isspace((unsigned char)(*s)[*n - 1]))
        (*n)--;
}

/* Drops a " # comment" that is outside quotes. */
static size_t strip_comment(const char *s, size_t n)
{
    char q = 0;
    for (size_t i = 0; i < n; i++) {
        if (q) {
            if (s[i] == q)
                q = 0;
        } else if (s[i] == '"' || s[i] == '\'') {
            if (i == 0 || s[i - 1] == ' ' || s[i - 1] == '[' || s[i - 1] == ',')
                q = s[i];
        } else if (s[i] == '#' && (i == 0 || s[i - 1] == ' ' || s[i - 1] == '\t')) {
            while (i && (s[i - 1] == ' ' || s[i - 1] == '\t'))
                i--;
            return i;
        }
    }
    return n;
}

/* A scalar's text: unquoted ("a \" b", 'it''s') or as is. *quoted set. */
static char *scalar(const char *s, size_t n, int *quoted)
{
    trim(&s, &n);
    *quoted = 0;
    if (n >= 2 && (s[0] == '"' || s[0] == '\'') && s[n - 1] == s[0]) {
        *quoted = 1;
        Buf b = {0};
        char q = s[0];
        for (size_t i = 1; i + 1 < n; i++) {
            if (q == '"' && s[i] == '\\' && i + 2 < n) {
                char e = s[++i];
                buf_add(&b, e == 'n' ? "\n" : e == 't' ? "\t" : &s[i], 1);
            } else if (q == '\'' && s[i] == '\'' && s[i + 1] == '\'') {
                buf_add(&b, "'", 1);
                i++;
            } else {
                buf_add(&b, &s[i], 1);
            }
        }
        if (!b.s)
            buf_add(&b, "", 0);
        return buf_take(&b);
    }
    return xstrndup(s, n);
}

static Property *new_prop(PropVec *p, const char *name, size_t nl, size_t line)
{
    if (p->len == p->cap) {
        p->cap = p->cap ? p->cap * 2 : 2;  /* most notes have one or two */
        p->items = xrealloc(p->items, p->cap * sizeof *p->items);
    }
    Property *x = &p->items[p->len++];
    memset(x, 0, sizeof *x);
    x->name = xstrndup(name, nl);
    x->line = line;
    return x;
}

/* Splits "a, 'b, c', d" (the inside of [...]) into items. */
static void flow_items(const char *s, size_t n, StrVec *out)
{
    size_t start = 0;
    char q = 0;
    int depth = 0;
    for (size_t i = 0; i <= n; i++) {
        if (i < n && q) {
            if (s[i] == q)
                q = 0;
            continue;
        }
        if (i < n && (s[i] == '"' || s[i] == '\'')) {
            q = s[i];
            continue;
        }
        if (i < n && (s[i] == '[' || s[i] == '{'))
            depth++;
        if (i < n && (s[i] == ']' || s[i] == '}'))
            depth--;
        if (i < n && (s[i] != ',' || depth > 0))
            continue;
        int quoted;
        char *v = scalar(s + start, i - start, &quoted);
        if (*v || quoted)
            sv_push(out, v);
        else
            free(v);
        start = i + 1;
    }
}

static void from_json(const JsonValue *v, Property *x)
{
    switch (v->type) {
    case JSON_NULL:
        x->kind = PROP_NULL;
        break;
    case JSON_BOOL:
        x->kind = PROP_CHECKBOX;
        sv_push(&x->values, xstrdup(v->boolean ? "true" : "false"));
        break;
    case JSON_NUMBER:
        x->kind = PROP_NUMBER;
        sv_push(&x->values, xstrdup(v->str));
        break;
    case JSON_STRING: {
        size_t n = strlen(v->str);
        x->kind = looks_date(v->str, n) ? PROP_DATE : looks_datetime(v->str, n) ? PROP_DATETIME
                                                                                 : PROP_TEXT;
        sv_push(&x->values, xstrdup(v->str));
        break;
    }
    case JSON_ARRAY:
        x->kind = PROP_LIST;
        for (size_t k = 0; k < v->len; k++)
            if (v->items[k].type == JSON_STRING || v->items[k].type == JSON_NUMBER)
                sv_push(&x->values, xstrdup(v->items[k].str));
            else if (v->items[k].type == JSON_BOOL)
                sv_push(&x->values, xstrdup(v->items[k].boolean ? "true" : "false"));
        break;
    default:
        x->kind = PROP_OTHER;
    }
}

static void parse_json(const char *lo, const char *hi, size_t first_line, PropVec *out)
{
    char *t = xstrndup(lo, (size_t)(hi - lo));
    JsonValue doc;
    if (json_parse(t, &doc) == 0) {
        if (doc.type == JSON_OBJECT)
            for (size_t k = 0; k < doc.len; k++) {
                const char *key = doc.keys[k];
                Property *x = new_prop(out, key, strlen(key), first_line);
                x->raw = xstrdup("");
                from_json(&doc.items[k], x);
            }
        json_value_free(&doc);
    }
    free(t);
}

static const char *eol_of(const char *p, const char *hi)
{
    const char *e = memchr(p, '\n', (size_t)(hi - p));
    return e ? e : hi;
}

/* Is the line at p a top-level "key:" line? Sets the key's span. */
static int key_line(const char *p, const char *e, const char **k, size_t *kl, const char **rest)
{
    if (p >= e || *p == ' ' || *p == '\t' || *p == '#' || *p == '-' || *p == '\r')
        return 0;
    if (*p == '"' || *p == '\'') {                  /* "my key": value */
        const char *q = memchr(p + 1, *p, (size_t)(e - p - 1));
        if (!q || q + 1 >= e || q[1] != ':')
            return 0;
        *k = p + 1;
        *kl = (size_t)(q - p - 1);
        *rest = q + 2;
        return 1;
    }
    for (const char *q = p; q < e; q++)
        if (*q == ':' && (q + 1 == e || q[1] == ' ' || q[1] == '\t' || q[1] == '\r')) {
            *k = p;
            *kl = (size_t)(q - p);
            while (*kl && (p[*kl - 1] == ' ' || p[*kl - 1] == '\t'))
                (*kl)--;
            *rest = q + 1;
            return *kl > 0;
        }
    return 0;
}

void props_parse(const char *lo, const char *hi, size_t first_line, PropVec *out)
{
    const char *f = lo;
    while (f < hi && isspace((unsigned char)*f))
        f++;
    if (f < hi && *f == '{') {
        parse_json(f, hi, first_line, out);
        return;
    }
    size_t line = first_line;
    for (const char *p = lo; p < hi; ) {
        const char *e = eol_of(p, hi), *k, *rest;
        size_t kl;
        if (!key_line(p, e, &k, &kl, &rest)) {
            p = e < hi ? e + 1 : hi;
            line++;
            continue;
        }
        Property *x = new_prop(out, k, kl, line);
        const char *v = rest;
        size_t vn = (size_t)(e - v);
        vn = strip_comment(v, vn);
        trim(&v, &vn);

        /* the lines that belong to this key: indented, or "- item" */
        const char *b = e < hi ? e + 1 : hi, *bend = b;
        size_t blines = 0;
        while (bend < hi) {
            const char *be = eol_of(bend, hi);
            const char *s = bend;
            while (s < be && (*s == ' ' || *s == '\t'))
                s++;
            int blank = s == be || (s < be && *s == '\r');
            if (!(blank || bend[0] == ' ' || bend[0] == '\t' || bend[0] == '-' || bend[0] == '#'))
                break;
            bend = be < hi ? be + 1 : hi;
            blines++;
        }

        if (vn == 0) {
            int items = 0, other = 0;
            for (const char *q = b; q < bend; ) {
                const char *qe = eol_of(q, bend), *s = q;
                while (s < qe && (*s == ' ' || *s == '\t'))
                    s++;
                size_t sn = (size_t)(qe - s);
                while (sn && (s[sn - 1] == '\r' || s[sn - 1] == ' '))
                    sn--;
                if (sn && *s == '-' && (sn == 1 || s[1] == ' ')) {
                    int quoted;
                    size_t in = strip_comment(s + 1, sn - 1);
                    char *it = scalar(s + 1, in, &quoted);
                    if (*it || quoted)
                        sv_push(&x->values, it);
                    else
                        free(it);
                    items++;
                } else if (sn && *s != '#') {
                    other++;
                }
                q = qe < bend ? qe + 1 : bend;
            }
            x->kind = other ? PROP_OTHER : items ? PROP_LIST : PROP_NULL;
            if (x->kind == PROP_OTHER)
                sv_free(&x->values);
            x->raw = xstrndup(b, (size_t)(bend - b));
        } else if (*v == '[') {
            size_t in = vn - 1;
            const char *s = v + 1;
            if (in && s[in - 1] == ']')
                in--;
            flow_items(s, in, &x->values);
            x->kind = PROP_LIST;
            x->raw = xstrndup(v, vn);
        } else if (*v == '{') {
            x->kind = PROP_OTHER;
            x->raw = xstrndup(v, vn);
        } else if (*v == '|' || *v == '>') {         /* block text */
            Buf t = {0};
            for (const char *q = b; q < bend; ) {
                const char *qe = eol_of(q, bend), *s = q;
                while (s < qe && (*s == ' ' || *s == '\t'))
                    s++;
                size_t sn = (size_t)(qe - s);
                while (sn && s[sn - 1] == '\r')
                    sn--;
                if (t.len)
                    buf_adds(&t, *v == '|' ? "\n" : " ");
                buf_add(&t, s, sn);
                q = qe < bend ? qe + 1 : bend;
            }
            while (t.len && (t.s[t.len - 1] == '\n' || t.s[t.len - 1] == ' '))
                t.s[--t.len] = '\0';
            if (!t.s)
                buf_add(&t, "", 0);
            x->kind = PROP_TEXT;
            sv_push(&x->values, buf_take(&t));
            x->raw = xstrndup(v, (size_t)(bend - v));
        } else {
            int quoted;
            char *s = scalar(v, vn, &quoted);
            x->kind = quoted ? PROP_TEXT : scalar_kind(s, strlen(s));
            if (x->kind == PROP_NULL)
                free(s);
            else
                sv_push(&x->values, s);
            x->raw = xstrndup(v, vn);
        }
        if (vn == 0 || *v == '|' || *v == '>') {
            p = bend;
            line += 1 + blines;
        } else {
            p = e < hi ? e + 1 : hi;
            line++;
        }
    }
}

void props_free(PropVec *p)
{
    for (size_t i = 0; i < p->len; i++) {
        free(p->items[i].name);
        free(p->items[i].raw);
        sv_free(&p->items[i].values);
    }
    free(p->items);
    memset(p, 0, sizeof *p);
}

const Property *props_get(const PropVec *p, const char *name)
{
    for (size_t i = 0; i < p->len; i++)
        if (str_ieq(p->items[i].name, name))
            return &p->items[i];
    return NULL;
}

const char *props_kind_name(int kind)
{
    static const char *const n[] = { "empty", "text", "number", "checkbox", "date", "datetime",
                                     "list", "other" };
    return kind >= 0 && kind <= PROP_OTHER ? n[kind] : "other";
}

int props_kind_from_obsidian(const char *t)
{
    static const struct { const char *name; int kind; } m[] = {
        { "text", PROP_TEXT }, { "multitext", PROP_LIST }, { "number", PROP_NUMBER },
        { "checkbox", PROP_CHECKBOX }, { "date", PROP_DATE }, { "datetime", PROP_DATETIME },
        { "tags", PROP_LIST }, { "aliases", PROP_LIST },
    };
    for (size_t i = 0; i < sizeof m / sizeof m[0]; i++)
        if (strcmp(t, m[i].name) == 0)
            return m[i].kind;
    return -1;
}

void props_split(const char *s, int on_spaces, StrVec *out)
{
    size_t start = 0, n = strlen(s);
    for (size_t i = 0; i <= n; i++) {
        if (i < n && s[i] != ',' && !(on_spaces && isspace((unsigned char)s[i])))
            continue;
        int quoted;
        char *v = scalar(s + start, i - start, &quoted);
        if (*v)
            sv_push(out, v);
        else
            free(v);
        start = i + 1;
    }
}
