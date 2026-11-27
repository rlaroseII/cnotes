#include "links.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

char *links_clean_target(const char *s, size_t len)
{
    size_t i;
    for (i = 0; i < len; i++)
        if (s[i] == '|' || s[i] == '#')
            break;
    /* Inside tables Obsidian escapes the alias pipe: [[Note\|alias]]. */
    if (i < len && s[i] == '|' && i > 0 && s[i - 1] == '\\')
        i--;
    len = i;

    while (len > 0 && isspace((unsigned char)*s)) {
        s++;
        len--;
    }
    while (len > 0 && isspace((unsigned char)s[len - 1]))
        len--;
    if (len > 3 && strncmp(s + len - 3, ".md", 3) == 0)
        len -= 3;
    for (;;) {
        if (len > 0 && s[0] == '/') {
            s++;
            len--;
        } else if (len >= 2 && s[0] == '.' && s[1] == '/') {
            s += 2;
            len -= 2;
        } else {
            break;
        }
    }
    return len ? xstrndup(s, len) : NULL;
}

void links_scan_init(LinkScan *s, const char *text)
{
    s->p = text;
    s->line_start = 1;
    s->fence_ch = 0;
    s->fence_len = 0;
}

/* If the line at p is a code fence (up to 3 spaces, then 3+ ` or ~), returns
 * its character and sets *run to its length; otherwise returns 0. */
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

static const char *next_line(const char *p)
{
    const char *eol = strchr(p, '\n');
    return eol ? eol + 1 : p + strlen(p);
}

int links_scan_next(LinkScan *s, LinkSpan *out)
{
    const char *p = s->p;
    while (*p) {
        if (s->line_start) {
            s->line_start = 0;
            size_t run = 0;
            char fc = fence_at(p, &run);
            if (fc && (!s->fence_ch || (fc == s->fence_ch && run >= s->fence_len))) {
                if (s->fence_ch) {
                    s->fence_ch = 0;
                } else {
                    s->fence_ch = fc;
                    s->fence_len = run;
                }
                p = next_line(p);
                s->line_start = 1;
                continue;
            }
            if (s->fence_ch) {
                p = next_line(p);
                s->line_start = 1;
                continue;
            }
        }
        if (*p == '\n') {
            p++;
            s->line_start = 1;
            continue;
        }
        if (*p == '`') {            /* code span: a run of n backticks ... */
            size_t n = 0;
            while (p[n] == '`')
                n++;
            const char *q = p + n, *close = NULL;
            while (*q && *q != '\n') {
                if (*q == '`') {
                    size_t m = 0;
                    while (q[m] == '`')
                        m++;
                    if (m == n) {   /* ... closed by a run of exactly n */
                        close = q;
                        break;
                    }
                    q += m;
                } else {
                    q++;
                }
            }
            p = close ? close + n : p + n;
            continue;
        }
        if (p[0] == '[' && p[1] == '[') {
            const char *start = p + 2, *end = start;
            while (*end && *end != '\n' && !(end[0] == ']' && end[1] == ']'))
                end++;
            if (end[0] == ']' && end[1] == ']') {
                out->open = p;
                out->inner = start;
                out->inner_end = end;
                out->close_end = end + 2;
                s->p = end + 2;
                return 1;
            }
            p += 2;
            continue;
        }
        p++;
    }
    s->p = p;
    return 0;
}

void links_parse(const char *text, StrVec *out)
{
    LinkScan sc;
    LinkSpan sp;
    links_scan_init(&sc, text);
    while (links_scan_next(&sc, &sp)) {
        char *name = links_clean_target(sp.inner, (size_t)(sp.inner_end - sp.inner));
        if (name && !sv_has_i(out, name))
            sv_push(out, name);
        else
            free(name);
    }
}

void links_backlinks(const Vault *v, size_t target, IdxVec *out)
{
    for (size_t i = 0; i < v->count; i++) {
        if (i == target)
            continue;
        const Note *n = &v->notes[i];
        for (size_t k = 0; k < n->links.len; k++) {
            if (n->link_idx[k] == (long)target) {
                iv_push(out, i);
                break;
            }
        }
    }
}

int links_is_attachment_name(const char *target)
{
    static const char *const ext[] = {
        "png", "jpg", "jpeg", "gif", "bmp", "svg", "webp", "avif", "pdf",
        "mp3", "wav", "m4a", "ogg", "flac", "3gp", "webm", "mp4", "mov",
        "mkv", "ogv", "canvas", NULL
    };
    const char *base = strrchr(target, '/');
    base = base ? base + 1 : target;
    const char *dot = strrchr(base, '.');
    if (!dot || dot == base)
        return 0;
    for (size_t i = 0; ext[i]; i++)
        if (strcasecmp(dot + 1, ext[i]) == 0)
            return 1;
    return 0;
}
