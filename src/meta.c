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

static char *str_lower_n(const char *s, size_t n)
{
    char *raw = xstrndup(s, n), *low = str_lower(raw);
    free(raw);
    return low;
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

enum { K_NONE, K_TAGS, K_ALIASES };

static void parse_frontmatter(Note *n, const char *lo, const char *hi)
{
    int cur = K_NONE;
    for (const char *p = lo; p < hi; ) {
        const char *eol = memchr(p, '\n', (size_t)(hi - p));
        const char *end = eol ? eol : hi;
        const char *line = p;
        size_t ll = (size_t)(end - line);
        p = eol ? eol + 1 : hi;
        while (ll && line[ll - 1] == '\r')
            ll--;
        if (!ll)
            continue;

        size_t i = 0;
        while (i < ll && (line[i] == ' ' || line[i] == '\t'))
            i++;

        if (i < ll && line[i] == '-' && (i + 1 == ll || line[i + 1] == ' ')) {
            if (cur != K_NONE) {                /* "- item" under a list key */
                int is_tag = cur == K_TAGS;
                char *c = clean_item(line + i + 1, ll - i - 1, is_tag);
                if (c)
                    add_unique(is_tag ? &n->tags : &n->aliases, c);
            }
            continue;
        }
        if (i > 0)                              /* nested YAML: ignore */
            continue;

        const char *colon = memchr(line, ':', ll);
        cur = K_NONE;
        if (!colon)
            continue;
        size_t kl = (size_t)(colon - line);
        char *key = str_lower_n(line, kl);
        if (strcmp(key, "tags") == 0 || strcmp(key, "tag") == 0)
            cur = K_TAGS;
        else if (strcmp(key, "aliases") == 0 || strcmp(key, "alias") == 0)
            cur = K_ALIASES;
        free(key);
        if (cur == K_NONE)
            continue;

        const char *val = colon + 1;
        size_t vl = ll - kl - 1;
        while (vl && isspace((unsigned char)*val)) {
            val++;
            vl--;
        }
        while (vl && isspace((unsigned char)val[vl - 1]))
            vl--;
        if (vl && val[0] == '[') {
            val++;
            vl--;
            if (vl && val[vl - 1] == ']')
                vl--;
        }
        if (vl)
            add_items(cur == K_TAGS ? &n->tags : &n->aliases, val, vl,
                      cur == K_TAGS);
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
    if (n->body_off)
        parse_frontmatter(n, lo, hi);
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
