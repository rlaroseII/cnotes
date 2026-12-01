#include "json.h"

#include <stdlib.h>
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
        if ((unsigned char)c < 0x20)
            return -1;                      /* a raw control character: not JSON */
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

/* ------------------------------------------------------------ the DOM */

static int build(Parser *s, JsonValue *v);

static void push_item(JsonValue *v, char *key, JsonValue *item)
{
    v->items = xrealloc(v->items, (v->len + 1) * sizeof *v->items);
    if (v->type == JSON_OBJECT) {
        v->keys = xrealloc(v->keys, (v->len + 1) * sizeof *v->keys);
        v->keys[v->len] = key;
    }
    v->items[v->len++] = *item;
}

static int build_container(Parser *s, JsonValue *v, char close)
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
        char *key = NULL;
        if (close == '}') {
            Buf k = {0};
            if (parse_string(s, &k) != 0) {
                buf_free(&k);
                return -1;
            }
            key = buf_take(&k);
            skip_ws(s);
            if (*s->p != ':') {
                free(key);
                return -1;
            }
            s->p++;
        }
        JsonValue item;
        if (build(s, &item) != 0) {
            free(key);
            return -1;
        }
        push_item(v, key, &item);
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

static int build(Parser *s, JsonValue *v)
{
    memset(v, 0, sizeof *v);
    skip_ws(s);
    char c = *s->p;
    if (c == '"') {
        Buf b = {0};
        v->type = JSON_STRING;
        if (parse_string(s, &b) != 0) {
            buf_free(&b);
            return -1;
        }
        v->str = buf_take(&b);
        return 0;
    }
    if (c == '{' || c == '[') {
        v->type = c == '{' ? JSON_OBJECT : JSON_ARRAY;
        if (build_container(s, v, c == '{' ? '}' : ']') != 0) {
            json_value_free(v);
            return -1;
        }
        return 0;
    }
    if (strncmp(s->p, "true", 4) == 0 || strncmp(s->p, "false", 5) == 0) {
        v->type = JSON_BOOL;
        v->boolean = *s->p == 't';
        s->p += v->boolean ? 4 : 5;
        return 0;
    }
    if (strncmp(s->p, "null", 4) == 0) {
        v->type = JSON_NULL;
        s->p += 4;
        return 0;
    }
    const char *start = s->p, *digit = NULL;
    while (*s->p && strchr("+-0123456789.eE", *s->p)) {
        if (!digit && *s->p >= '0' && *s->p <= '9')
            digit = s->p;
        s->p++;
    }
    if (!digit)                             /* "-" or "." alone is no number */
        return -1;
    v->type = JSON_NUMBER;
    v->str = xstrndup(start, (size_t)(s->p - start));
    return 0;
}

int json_parse(const char *text, JsonValue *out)
{
    Parser s = { text, 0 };
    if (build(&s, out) != 0)
        return -1;
    skip_ws(&s);
    if (*s.p) {
        json_value_free(out);
        return -1;
    }
    return 0;
}

void json_value_free(JsonValue *v)
{
    for (size_t k = 0; k < v->len; k++) {
        json_value_free(&v->items[k]);
        if (v->keys)
            free(v->keys[k]);
    }
    free(v->items);
    free(v->keys);
    free(v->str);
    memset(v, 0, sizeof *v);
}

const JsonValue *json_object_get(const JsonValue *obj, const char *key)
{
    if (!obj || obj->type != JSON_OBJECT)
        return NULL;
    for (size_t k = 0; k < obj->len; k++)
        if (strcmp(obj->keys[k], key) == 0)
            return &obj->items[k];
    return NULL;
}
