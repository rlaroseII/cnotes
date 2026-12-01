#include "meta.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static void add_unique(StrVec *v, char *s)
{
    if (sv_has_i(v, s))
        free(s);
    else
        sv_push(v, s);
}

/* Trims, unquotes and (for tags) lowercases and drops leading '#'. */
static char *clean_item(const char *s, size_t len, int is_tag)
{
    while (len && isspace((unsigned char)*s)) {
        s++;
        len--;
    }
    while (len && isspace((unsigned char)s[len - 1]))
        len--;
    if (len >= 2 && (s[0] == '"' || s[0] == '\'') && s[len - 1] == s[0]) {
        s++;
        len -= 2;
    }
    if (is_tag)
        while (len && *s == '#') {
            s++;
            len--;
        }
    if (!len)
        return NULL;
    char *r = xstrndup(s, len);
    if (is_tag) {
        char *low = str_lower(r);
        free(r);
        r = low;
    }
    return r;
}

/* Splits "a, b" (tags: also on spaces) and adds each item. */
static void add_items(StrVec *dst, const char *s, size_t len, int is_tag)
{
    size_t start = 0;
    for (size_t i = 0; i <= len; i++) {
        int sep = i == len || s[i] == ',' ||
                  (is_tag && isspace((unsigned char)s[i]));
        if (!sep)
            continue;
        char *item = clean_item(s + start, i - start, is_tag);
        if (item)
            add_unique(dst, item);
        start = i + 1;
    }
}

/* Returns the body offset, or 0 if there is no frontmatter. */
static size_t find_frontmatter(const char *t, const char **lo, const char **hi)
{
    if (strncmp(t, "---", 3) != 0)
        return 0;
    const char *p = t + 3;
    while (*p == ' ' || *p == '\t' || *p == '\r')
        p++;
    if (*p != '\n')
        return 0;
    p++;
    *lo = p;
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t ll = eol ? (size_t)(eol - p) : strlen(p), tl = ll;
        while (tl && (p[tl - 1] == '\r' || p[tl - 1] == ' ' || p[tl - 1] == '\t'))
            tl--;
        if (tl == 3 && (strncmp(p, "---", 3) == 0 || strncmp(p, "...", 3) == 0)) {
            *hi = p;
            return (size_t)((eol ? eol + 1 : p + ll) - t);
        }
        if (!eol)
            break;
        p = eol + 1;
    }
    return 0;
}

/* tags and aliases come from the properties of those names: a list, or a
 * text value split on commas (tags also on spaces), as Obsidian reads them */
static void from_props(Note *n)
{
    const Property *t = props_get(&n->props, "tags");
    if (t)
        for (size_t k = 0; k < t->values.len; k++)
            add_items(&n->tags, t->values.items[k], strlen(t->values.items[k]), 1);
    const Property *a = props_get(&n->props, "aliases");
    if (a) {
        if (a->kind == PROP_LIST) {
            for (size_t k = 0; k < a->values.len; k++) {
                char *c = clean_item(a->values.items[k], strlen(a->values.items[k]), 0);
                if (c)
                    add_unique(&n->aliases, c);
            }
        } else {
            for (size_t k = 0; k < a->values.len; k++)
                add_items(&n->aliases, a->values.items[k], strlen(a->values.items[k]), 0);
        }
    }
}

static int is_tag_char(unsigned char c)
{
    return isalnum(c) || c == '_' || c == '-' || c == '/' || c >= 0x80;
}

static void scan_line_tags(Note *n, const char *s, const char *e)
{
    int code = 0;
    for (const char *p = s; p < e; p++) {
        p += strcspn(p, "#`\n");            /* straight to what matters */
        if (p >= e || !*p)
            break;
        if (*p == '`') {
            code = !code;
            continue;
        }
        if (code || *p != '#')
            continue;
        if (p > s && !isspace((unsigned char)p[-1]))
            continue;                           /* "a#b", "[[x#y]]", URLs */

        const char *q = p + 1;
        int has_alpha = 0;
        while (q < e && is_tag_char((unsigned char)*q)) {
            if (!isdigit((unsigned char)*q) && *q != '/')
                has_alpha = 1;
            q++;
        }
        size_t len = (size_t)(q - (p + 1));
        while (len && p[len] == '/')
            len--;
        if (len && has_alpha) {
            char *raw = xstrndup(p + 1, len);
            char *low = str_lower(raw);
            free(raw);
            add_unique(&n->tags, low);
        }
        p = q - 1;
    }
}

static void scan_body_tags(Note *n)
{
    const char *p = n->text + n->body_off;
    int fence = 0;
    while (*p) {
        const char *eol = strchr(p, '\n');
        const char *end = eol ? eol : p + strlen(p);
        const char *q = p;
        while (q < end && (*q == ' ' || *q == '\t'))
            q++;
        if (end - q >= 3 && (strncmp(q, "```", 3) == 0 || strncmp(q, "~~~", 3) == 0))
            fence = !fence;
        else if (!fence)
            scan_line_tags(n, p, end);
        p = eol ? eol + 1 : end;
    }
}

void meta_parse(Note *n)
{
    const char *lo = NULL, *hi = NULL;
    n->body_off = find_frontmatter(n->text, &lo, &hi);
    if (n->body_off) {
        props_parse(lo, hi, 2, &n->props);
        from_props(n);
    }
    scan_body_tags(n);
}

int note_has_tag(const Note *n, const char *tag)
{
    size_t len = strlen(tag);
    for (size_t i = 0; i < n->tags.len; i++) {
        const char *t = n->tags.items[i];
        if (strcmp(t, tag) == 0 || (strncmp(t, tag, len) == 0 && t[len] == '/'))
            return 1;
    }
    return 0;
}
