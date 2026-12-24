/*
 * A small XML reader for the files other tools write (xml.h): tags,
 * attributes, text, CDATA, the five entities and numeric references.
 * Comments, <?...?> and <!DOCTYPE> are passed over. No libxml: cnotes
 * links nothing.
 */
#define _XOPEN_SOURCE 700
#include "xml.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --- text ----------------------------------------------------------- */

static void put_utf8(Buf *b, unsigned cp)
{
    char u[4];
    size_t n;
    if (cp < 0x80) {
        u[0] = (char)cp;
        n = 1;
    } else if (cp < 0x800) {
        u[0] = (char)(0xC0 | cp >> 6);
        u[1] = (char)(0x80 | (cp & 0x3F));
        n = 2;
    } else if (cp < 0x10000) {
        u[0] = (char)(0xE0 | cp >> 12);
        u[1] = (char)(0x80 | (cp >> 6 & 0x3F));
        u[2] = (char)(0x80 | (cp & 0x3F));
        n = 3;
    } else {
        u[0] = (char)(0xF0 | cp >> 18);
        u[1] = (char)(0x80 | (cp >> 12 & 0x3F));
        u[2] = (char)(0x80 | (cp >> 6 & 0x3F));
        u[3] = (char)(0x80 | (cp & 0x3F));
        n = 4;
    }
    buf_add(b, u, n);
}

char *xml_text(const char *s, const char *e)
{
    Buf b = {0};
    buf_add(&b, "", 0);
    while (s < e) {
        unsigned char c = (unsigned char)*s;
        if (c == '&') {
            const char *semi = memchr(s, ';', (size_t)(e - s) < 12 ? (size_t)(e - s) : 12);
            if (semi) {
                size_t n = (size_t)(semi - s - 1);
                const char *name = s + 1;
                unsigned cp = 0;
                int ok = 1;
                if (n == 2 && !memcmp(name, "lt", 2))
                    cp = '<';
                else if (n == 2 && !memcmp(name, "gt", 2))
                    cp = '>';
                else if (n == 3 && !memcmp(name, "amp", 3))
                    cp = '&';
                else if (n == 4 && !memcmp(name, "quot", 4))
                    cp = '"';
                else if (n == 4 && !memcmp(name, "apos", 4))
                    cp = '\'';
                else if (n >= 2 && name[0] == '#') {
                    char num[12];
                    snprintf(num, sizeof num, "%.*s", (int)n - 1, name + 1);
                    char *end = NULL;
                    unsigned long v = (num[0] == 'x' || num[0] == 'X') ? strtoul(num + 1, &end, 16)
                                                                       : strtoul(num, &end, 10);
                    ok = end && !*end && end != num && v > 0 && v <= 0x10FFFF &&
                         !(v >= 0xD800 && v <= 0xDFFF);
                    cp = (unsigned)v;
                } else {
                    ok = 0;
                }
                if (ok) {
                    if (cp >= 0x20 || cp == '\n' || cp == '\t')
                        if (cp != 0x7F)
                            put_utf8(&b, cp);
                    s = semi + 1;
                    continue;
                }
            }
        }
        if (c >= 0x20 || c == '\n' || c == '\t' || c >= 0x80) {
            if (c != 0x7F)
                buf_add(&b, s, 1);
        }
        s++;
    }
    return buf_take(&b);
}

/* --- tags ------------------------------------------------------------ */

/* Where the CDATA block whose text starts at p ends ("]]>"), or `end`. */
static const char *cdata_end(const char *p, const char *end)
{
    for (; p + 2 < end; p++)
        if (p[0] == ']' && p[1] == ']' && p[2] == '>')
            return p;
    return end;
}

int xml_next(const char *p, const char *end, XmlTag *t)
{
    for (;;) {
        const char *lt = memchr(p, '<', (size_t)(end - p));
        if (!lt || lt + 1 >= end)
            return 0;
        if (lt + 3 < end && !memcmp(lt, "<!--", 4)) {
            const char *c = NULL;
            for (const char *q = lt + 4; q + 2 < end; q++)
                if (q[0] == '-' && q[1] == '-' && q[2] == '>') {
                    c = q + 3;
                    break;
                }
            if (!c)
                return 0;
            p = c;
            continue;
        }
        if (end - lt > 9 && !memcmp(lt, "<![CDATA[", 9)) {
            const char *c = cdata_end(lt + 9, end);
            if (c == end)
                return 0;
            p = c + 3;
            continue;
        }
        if (lt[1] == '?' || lt[1] == '!') {
            const char *gt = memchr(lt, '>', (size_t)(end - lt));
            if (!gt)
                return 0;
            p = gt + 1;
            continue;
        }
        const char *q = lt + 1;
        t->close = 0;
        if (*q == '/') {
            t->close = 1;
            q++;
        }
        t->name = q;
        while (q < end && *q != ' ' && *q != '\t' && *q != '\n' && *q != '\r' && *q != '>' &&
               *q != '/')
            q++;
        t->nlen = (size_t)(q - t->name);
        t->attrs = q;
        char quote = 0;
        while (q < end && (quote || *q != '>')) {
            if (quote && *q == quote)
                quote = 0;
            else if (!quote && (*q == '"' || *q == '\''))
                quote = *q;
            q++;
        }
        if (q >= end)
            return 0;               /* cut off mid-tag */
        t->aend = q;
        t->self = q > t->attrs && q[-1] == '/';
        if (t->self)
            t->aend = q - 1;
        t->after = q + 1;
        return 1;
    }
}

int xml_is(const XmlTag *t, const char *name)
{
    return t->nlen == strlen(name) && !memcmp(t->name, name, t->nlen);
}

char *xml_attr(const XmlTag *t, const char *key)
{
    size_t kl = strlen(key);
    for (const char *q = t->attrs; q + kl + 2 <= t->aend; q++) {
        if (memcmp(q, key, kl) != 0)
            continue;
        if (q > t->attrs && q[-1] != ' ' && q[-1] != '\t' && q[-1] != '\n' && q[-1] != '\r')
            continue;
        const char *v = q + kl;
        while (v < t->aend && (*v == ' ' || *v == '\t'))
            v++;
        if (v >= t->aend || *v != '=')
            continue;
        v++;
        while (v < t->aend && (*v == ' ' || *v == '\t'))
            v++;
        if (v >= t->aend || (*v != '"' && *v != '\''))
            continue;
        char quote = *v++;
        const char *ve = memchr(v, quote, (size_t)(t->aend - v));
        if (!ve)
            return NULL;
        return xml_text(v, ve);
    }
    return NULL;
}

void xml_attr_into(const XmlTag *t, const char *key, char *out, size_t n)
{
    char *v = xml_attr(t, key);
    snprintf(out, n, "%s", v ? v : "");
    free(v);
}

long xml_attr_long(const XmlTag *t, const char *key, long def)
{
    char *v = xml_attr(t, key);
    char *end = NULL;
    long n = v && *v ? strtol(v, &end, 10) : def;
    if (v && (!end || *end))
        n = def;
    free(v);
    return n;
}

char *xml_body(const char *p, const char *end, const char *name, const char **after)
{
    Buf b = {0};
    size_t nl = strlen(name);
    buf_add(&b, "", 0);
    while (p < end) {
        const char *lt = memchr(p, '<', (size_t)(end - p));
        if (!lt)
            lt = end;
        char *t = xml_text(p, lt);
        buf_adds(&b, t);
        free(t);
        p = lt;
        if (p >= end)
            break;
        if (end - p > 9 && !memcmp(p, "<![CDATA[", 9)) {
            const char *c = cdata_end(p + 9, end);
            for (const char *q = p + 9; q < c; q++) {
                unsigned char ch = (unsigned char)*q;
                if ((ch >= 0x20 && ch != 0x7F) || ch == '\n' || ch == '\t')
                    buf_add(&b, q, 1);
            }
            p = c < end ? c + 3 : end;
            continue;
        }
        int done = p + 2 + nl <= end && p[1] == '/' && !memcmp(p + 2, name, nl) &&
                   (p + 2 + nl == end || strchr(" \t\r\n>", p[2 + nl]));
        const char *gt = memchr(p, '>', (size_t)(end - p));
        p = gt ? gt + 1 : end;
        if (done)
            break;
    }
    if (after)
        *after = p;
    return buf_take(&b);
}
