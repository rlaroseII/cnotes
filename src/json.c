#include "json.h"

#include <string.h>

#include "util.h"

typedef struct {
    const char *p;
    int depth;
} Parser;

static void skip_ws(Parser *s)
{
    while (*s->p == ' ' || *s->p == '\t' || *s->p == '\n' || *s->p == '\r')
        s->p++;
}

static int hex4(const char *p, unsigned *out)
{
    unsigned v = 0;
    for (int i = 0; i < 4; i++) {
        char c = p[i];
        v <<= 4;
        if (c >= '0' && c <= '9')
            v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f')
            v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F')
            v |= (unsigned)(c - 'A' + 10);
        else
            return -1;              /* also stops at a NUL: no over-read */
    }
    *out = v;
    return 0;
}

static void put_utf8(Buf *b, unsigned cp)
{
    char t[4];
    size_t n;
    if (cp < 0x80) {
        t[0] = (char)cp;
        n = 1;
    } else if (cp < 0x800) {
        t[0] = (char)(0xC0 | (cp >> 6));
        t[1] = (char)(0x80 | (cp & 0x3F));
        n = 2;
    } else if (cp < 0x10000) {
        t[0] = (char)(0xE0 | (cp >> 12));
        t[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        t[2] = (char)(0x80 | (cp & 0x3F));
        n = 3;
    } else {
        t[0] = (char)(0xF0 | (cp >> 18));
        t[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        t[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        t[3] = (char)(0x80 | (cp & 0x3F));
        n = 4;
    }
    buf_add(b, t, n);
}

/* Parses the string at s->p (which must be '"') into b, or skips it if b is
 * NULL. Returns 0 on success. */
static int parse_string(Parser *s, Buf *b)
{
    if (*s->p != '"')
        return -1;
    s->p++;
    for (;;) {
        char c = *s->p;
        if (c == '\0')
            return -1;
        if (c == '"') {
            s->p++;
            if (b)
                buf_add(b, "", 0);  /* an empty string still gets a buffer */
            return 0;
        }
        if (c != '\\') {
            if (b)
                buf_add(b, s->p, 1);
            s->p++;
            continue;
        }
        char e = s->p[1];
        if (e == '\0')
            return -1;
        s->p += 2;
        const char *lit = NULL;
        switch (e) {
        case '"':  lit = "\""; break;
        case '\\': lit = "\\"; break;
        case '/':  lit = "/";  break;
        case 'b':  lit = "\b"; break;
        case 'f':  lit = "\f"; break;
        case 'n':  lit = "\n"; break;
        case 'r':  lit = "\r"; break;
        case 't':  lit = "\t"; break;
        case 'u': {
            unsigned cp, lo;
            if (hex4(s->p, &cp) != 0)
                return -1;
            s->p += 4;
            if (cp >= 0xD800 && cp < 0xDC00) {
                if (s->p[0] == '\\' && s->p[1] == 'u' && hex4(s->p + 2, &lo) == 0 &&
                    lo >= 0xDC00 && lo < 0xE000) {
                    s->p += 6;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                } else {
                    cp = 0xFFFD;
                }
            } else if (cp >= 0xDC00 && cp < 0xE000) {
                cp = 0xFFFD;
            }
            if (b)
                put_utf8(b, cp);
            break;
        }
        default:
            return -1;
        }
        if (lit && b)
            buf_add(b, lit, 1);
    }
}

static int parse_value(Parser *s);

static int parse_container(Parser *s, char close)
{
    if (++s->depth > 64)
        return -1;
    s->p++;
    skip_ws(s);
    if (*s->p == close) {
        s->p++;
        s->depth--;
        return 0;
    }
    for (;;) {
        skip_ws(s);
        if (close == '}') {
            if (parse_string(s, NULL) != 0)
                return -1;
            skip_ws(s);
            if (*s->p != ':')
                return -1;
            s->p++;
        }
        if (parse_value(s) != 0)
            return -1;
        skip_ws(s);
        if (*s->p == ',') {
            s->p++;
            continue;
        }
        if (*s->p == close) {
            s->p++;
            s->depth--;
            return 0;
        }
        return -1;
    }
}

static int parse_value(Parser *s)
{
    skip_ws(s);
    char c = *s->p;
    if (c == '"')
        return parse_string(s, NULL);
    if (c == '{')
        return parse_container(s, '}');
    if (c == '[')
        return parse_container(s, ']');
    const char *start = s->p;               /* number, true, false, null */
    while (*s->p && strchr("+-0123456789.eEtrufalsn", *s->p))
        s->p++;
    return s->p == start ? -1 : 0;
}

int json_get_string(const char *text, const char *key, char *out, size_t outlen)
{
    Parser s = { text, 0 };
    if (outlen)
        out[0] = '\0';
    if (strncmp(s.p, "\xEF\xBB\xBF", 3) == 0)   /* UTF-8 byte order mark */
        s.p += 3;
    skip_ws(&s);
    if (*s.p != '{')
        return -1;
    s.p++;
    skip_ws(&s);
    if (*s.p == '}')
        return 0;

    for (;;) {
        Buf k = {0};
        skip_ws(&s);
        if (parse_string(&s, &k) != 0) {
            buf_free(&k);
            return -1;
        }
        skip_ws(&s);
        if (*s.p != ':') {
            buf_free(&k);
            return -1;
        }
        s.p++;
        skip_ws(&s);
        int match = strcmp(k.s, key) == 0;
        buf_free(&k);

        if (match && *s.p == '"') {
            Buf v = {0};
            if (parse_string(&s, &v) != 0) {
                buf_free(&v);
                return -1;
            }
            if (outlen) {
                size_t n = v.len < outlen ? v.len : outlen - 1;
                while (n > 0 && n < v.len && ((unsigned char)v.s[n] & 0xC0) == 0x80)
                    n--;                    /* do not split a UTF-8 sequence */
                memcpy(out, v.s, n);
                out[n] = '\0';
            }
            buf_free(&v);
            return 1;
        }
        if (parse_value(&s) != 0)
            return -1;
        skip_ws(&s);
        if (*s.p == ',') {
            s.p++;
            continue;
        }
        return *s.p == '}' ? 0 : -1;
    }
}

/* Length of the valid UTF-8 sequence at p (2-4), or 0. Rejects overlong
 * forms, surrogates and code points past U+10FFFF. */
static size_t utf8_seq(const unsigned char *p)
{
    unsigned c = p[0];
    if (c >= 0xC2 && c <= 0xDF)
        return (p[1] & 0xC0) == 0x80 ? 2 : 0;
    if (c >= 0xE0 && c <= 0xEF) {
        if ((p[1] & 0xC0) != 0x80 || (p[2] & 0xC0) != 0x80)
            return 0;
        if ((c == 0xE0 && p[1] < 0xA0) || (c == 0xED && p[1] >= 0xA0))
            return 0;
        return 3;
    }
    if (c >= 0xF0 && c <= 0xF4) {
        if ((p[1] & 0xC0) != 0x80 || (p[2] & 0xC0) != 0x80 || (p[3] & 0xC0) != 0x80)
            return 0;
        if ((c == 0xF0 && p[1] < 0x90) || (c == 0xF4 && p[1] >= 0x90))
            return 0;
        return 4;
    }
    return 0;
}

void json_put_str(FILE *f, const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    fputc('"', f);
    while (*p) {
        unsigned c = *p;
        if (c == '"' || c == '\\') {
            fputc('\\', f);
            fputc((int)c, f);
            p++;
        } else if (c < 0x20) {
            if (c == '\n')
                fputs("\\n", f);
            else if (c == '\r')
                fputs("\\r", f);
            else if (c == '\t')
                fputs("\\t", f);
            else
                fprintf(f, "\\u%04x", c);
            p++;
        } else if (c < 0x80) {
            fputc((int)c, f);
            p++;
        } else {
            size_t n = utf8_seq(p);
            if (n) {
                fwrite(p, 1, n, f);
                p += n;
            } else {
                fputs("\xEF\xBF\xBD", f);
                p++;
            }
        }
    }
    fputc('"', f);
}
