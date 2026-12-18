/*
 * The help cards (help.h): placeholders, finding a card, filtering its
 * examples, putting an example into a note, and printing them for
 * cnotes help.
 */
#define _POSIX_C_SOURCE 200809L
#include "help.h"
#include "json.h"
#include "recur.h"
#include "tasks.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

char *help_expand(const char *text, time_t now)
{
    Buf b = {0};
    buf_add(&b, "", 0);
    for (const char *p = text; *p; ) {
        const char *s = strstr(p, "{%date");
        const char *e = s ? strstr(s, "%}") : NULL;
        if (!s || !e) {
            buf_adds(&b, p);
            break;
        }
        buf_add(&b, p, (size_t)(s - p));
        long n = 0;
        int ours = 1;
        const char *q = s + 6;
        if ((*q == '+' || *q == '-') && isdigit((unsigned char)q[1])) {
            size_t d = strspn(q + 1, "0123456789");
            ours = d <= 4;                  /* (days: at most 9999 either way) */
            if (ours)
                n = strtol(q, NULL, 10);
            q += 1 + d;
        }
        if (!ours || q != e) {              /* not ours: as written */
            buf_add(&b, s, 2);
            p = s + 2;
            continue;
        }
        char d[16];
        tasks_fmt_date(ymd_add_days(tasks_today(now), n), d);
        buf_adds(&b, d);
        p = e + 2;
    }
    return buf_take(&b);
}

/* Does `word` start the text at s (any case), up to a word's end? */
static int starts_word(const char *s, size_t slen, const char *word)
{
    size_t wl = strlen(word);
    return wl && wl <= slen && str_ieq_n(s, wl, word);
}

int help_find(const char *word)
{
    if (!word)
        return -1;
    while (*word == ' ' || *word == ':')
        word++;
    if (!*word)
        return -1;
    for (int i = 0; i < HELP_NCARDS; i++)
        if (str_ieq(HELP_CARDS[i].title, word))
            return i;
    for (int i = 0; i < HELP_NCARDS; i++)   /* a name in "also" */
        for (const char *p = HELP_CARDS[i].also; *p; ) {
            size_t n = strcspn(p, ",");
            while (n && p[n - 1] == ' ')
                n--;
            if (n == strlen(word) && str_ieq_n(p, n, word))
                return i;
            p += strcspn(p, ",");
            p += strspn(p, ", ");
        }
    for (int i = 0; i < HELP_NCARDS; i++)   /* the start of a word of the title */
        for (const char *p = HELP_CARDS[i].title; *p; ) {
            p += strspn(p, " (),:");
            size_t n = strcspn(p, " (),:");
            if (starts_word(p, n, word))
                return i;
            p += n;
        }
    return -1;
}

int help_matches(const HelpCard *c, int i, const char *q)
{
    const HelpEx *e = &c->ex[i];
    if (e->kind == HX_GROUP)
        return 0;
    if (!q || !*q)
        return 1;
    return str_ifind(c->title, q, NULL) || str_ifind(e->what, q, NULL) ||
           str_ifind(e->text, q, NULL);
}

int help_count(const HelpCard *c, const char *q)
{
    int n = 0;
    for (int i = 0; i < c->n; i++)
        n += help_matches(c, i, q);
    return n;
}

const char *help_kind_word(int kind)
{
    switch (kind) {
    case HX_KEY: return "key";
    case HX_CMD: return "command";
    case HX_SEARCH: return "search";
    case HX_CONF: return "setting";
    case HX_VIM: return "vim";
    }
    return "";
}

void help_plain(const char *s, Buf *out)
{
    for (; *s; s++)
        if (*s != '`')
            buf_add(out, s, 1);
}

/* The line starting at p: its length without the newline. */
static size_t line_len(const char *p)
{
    size_t n = strcspn(p, "\n");
    return n && p[n - 1] == '\r' ? n - 1 : n;
}

static size_t count_lines(const char *s, size_t upto)
{
    size_t n = 1;
    for (size_t i = 0; i < upto && s[i]; i++)
        n += s[i] == '\n';
    return n;
}

/* A property's name on a line of frontmatter ("type: place" -> "type"), or
 * 0 if the line goes on the one before (an indented list item). */
static size_t prop_name(const char *p, size_t len)
{
    if (!len || *p == ' ' || *p == '\t' || *p == '-' || *p == '#')
        return 0;
    const char *c = memchr(p, ':', len);
    if (!c)
        return 0;
    size_t n = (size_t)(c - p);
    while (n && p[n - 1] == ' ')
        n--;
    return n;
}

/* A line that is only a link or an embed ([[x]], ![[x.png]], ![](x.png)):
 * attachments, one after another, need no blank line between them. */
static int is_link_line(const char *p, size_t len)
{
    while (len && (*p == ' ' || *p == '\t')) {
        p++;
        len--;
    }
    while (len && (p[len - 1] == ' ' || p[len - 1] == '\t'))
        len--;
    if (len < 4)
        return 0;
    int opens = !strncmp(p, "[[", 2) || !strncmp(p, "![[", 3) || !strncmp(p, "![", 2) ||
                p[0] == '[';
    int closes = (p[len - 1] == ']' && p[len - 2] == ']') || p[len - 1] == ')';
    return opens && closes && !memchr(p, '\n', len);
}

static int is_item(const char *p, size_t len)
{
    while (len && (*p == ' ' || *p == '\t')) {
        p++;
        len--;
    }
    if (len >= 2 && (*p == '-' || *p == '*' || *p == '+') && p[1] == ' ')
        return 1;
    size_t d = 0;
    while (d < len && isdigit((unsigned char)p[d]))
        d++;
    return d && d + 1 < len && (p[d] == '.' || p[d] == ')') && p[d + 1] == ' ';
}

/* The frontmatter of `t`: the offset of its closing --- line, or 0 if the
 * text has none (-1: it opens and never closes). */
static long fm_close(const char *t)
{
    if (strncmp(t, "---", 3) || line_len(t) != 3)
        return 0;
    for (const char *p = strchr(t, '\n'); p; p = strchr(p, '\n')) {
        p++;
        size_t n = line_len(p);
        if ((n == 3 && !strncmp(p, "---", 3)) || (n == 3 && !strncmp(p, "...", 3)))
            return (long)(p - t);
        if (!*p)
            break;
    }
    return -1;
}

static char *insert_props(const char *t, const char *ex, size_t *first, size_t *last,
                          char *why, size_t wn)
{
    long ec = fm_close(ex);
    if (ec <= 0) {
        snprintf(why, wn, "the example's properties are not closed");
        return NULL;
    }
    long tc = fm_close(t);
    if (tc < 0) {
        snprintf(why, wn, "the note's properties (from its first ---) have no closing ---: "
                 "fix that first");
        return NULL;
    }
    const char *body = strchr(ex, '\n') + 1, *bend = ex + ec;
    if (tc == 0) {                          /* none yet: the example's, at the top */
        Buf b = {0};
        buf_add(&b, ex, (size_t)ec + line_len(ex + ec));
        buf_adds(&b, "\n");
        *first = 1;
        *last = count_lines(b.s, b.len - 1);
        buf_adds(&b, t);
        return buf_take(&b);
    }
    Buf add = {0}, kept = {0};
    buf_add(&add, "", 0);
    int take = 0;
    for (const char *p = body; p < bend; ) {
        size_t n = line_len(p);
        size_t name = prop_name(p, n);
        if (name) {                         /* a property: does the note have it? */
            take = 1;
            for (const char *q = strchr(t, '\n') + 1; q < t + tc; q = strchr(q, '\n') + 1) {
                size_t qn = line_len(q), qname = prop_name(q, qn);
                if (qname == name && !strncmp(q, p, name)) {
                    take = 0;
                    break;
                }
            }
            if (!take) {
                if (kept.len)
                    buf_adds(&kept, ", ");
                buf_add(&kept, p, name);
            }
        }
        if (take) {
            buf_add(&add, p, n);
            buf_adds(&add, "\n");
        }
        p += strcspn(p, "\n");
        p += *p == '\n';
    }
    if (!add.len) {
        snprintf(why, wn, "it has %s already", kept.s ? kept.s : "them");
        buf_free(&add);
        buf_free(&kept);
        return NULL;
    }
    Buf b = {0};
    buf_add(&b, t, (size_t)tc);
    *first = count_lines(t, (size_t)tc);
    buf_add(&b, add.s, add.len);
    *last = *first + count_lines(add.s, add.len - 1) - 1;
    buf_adds(&b, t + tc);
    if (kept.len)                           /* (said, not an error) */
        snprintf(why, wn, "kept its own %s", kept.s);
    buf_free(&add);
    buf_free(&kept);
    return buf_take(&b);
}

char *help_insert(const char *note, const char *example, size_t *first, size_t *last,
                  char *why, size_t wn)
{
    const char *t = note ? note : "";
    if (why && wn)
        why[0] = '\0';
    if (!example || !*example) {
        snprintf(why, wn, "nothing to put in");
        return NULL;
    }
    if (!strncmp(example, "---\n", 4))
        return insert_props(t, example, first, last, why, wn);
    Buf b = {0};
    buf_adds(&b, t);
    if (b.len && b.s[b.len - 1] != '\n')
        buf_adds(&b, "\n");
    if (b.len) {                            /* a blank line first, unless... */
        size_t ls = b.len - 1;
        while (ls && b.s[ls - 1] != '\n')
            ls--;
        size_t n = line_len(b.s + ls);
        int blank = 1;
        for (size_t i = 0; i < n; i++)
            blank &= b.s[ls + i] == ' ' || b.s[ls + i] == '\t';
        if (!blank && !(is_item(b.s + ls, n) && is_item(example, line_len(example))) &&
            !(is_link_line(b.s + ls, n) && is_link_line(example, line_len(example))))
            buf_adds(&b, "\n");
    }
    size_t at = b.len;
    buf_adds(&b, example);
    if (b.s[b.len - 1] != '\n')
        buf_adds(&b, "\n");
    *first = count_lines(b.s, at);
    *last = count_lines(b.s, b.len - 1);
    return buf_take(&b);
}

/* Prints `s` wrapped at `width` columns (bytes: the cards are English),
 * each line after `indent` spaces. */
static void print_wrapped(FILE *f, const char *s, int indent, int width)
{
    Buf plain = {0};
    buf_add(&plain, "", 0);
    help_plain(s, &plain);
    const char *p = plain.s;
    while (*p) {
        size_t n = strlen(p);
        if ((int)n > width) {
            n = (size_t)width;
            while (n > 0 && p[n] != ' ')
                n--;
            if (!n)
                n = strcspn(p, " ");
        }
        fprintf(f, "%*s%.*s\n", indent, "", (int)n, p);
        p += n;
        p += strspn(p, " ");
    }
    buf_free(&plain);
}

void help_print_list(FILE *f)
{
    fprintf(f, "Help topics: cnotes help TOPIC shows one (in cnotes: ?, or :help TOPIC).\n\n");
    for (int i = 0; i < HELP_NCARDS; i++) {
        const HelpCard *c = &HELP_CARDS[i];
        fprintf(f, "  %-30s %2d examples\n", c->title, help_count(c, ""));
    }
}

void help_print_card(FILE *f, int card, time_t now)
{
    const HelpCard *c = &HELP_CARDS[card];
    fprintf(f, "%s\n\n", c->title);
    print_wrapped(f, c->intro, 2, 76);
    for (int i = 0; i < c->n; i++) {
        const HelpEx *e = &c->ex[i];
        if (e->kind == HX_GROUP) {
            fprintf(f, "\n  %s\n", e->what);
            continue;
        }
        Buf what = {0};
        buf_add(&what, "", 0);
        help_plain(e->what, &what);
        const char *k = help_kind_word(e->kind);
        fprintf(f, "\n  %s%s%s%s\n", what.s, *k ? "  (" : "", k, *k ? ")" : "");
        buf_free(&what);
        char *x = help_expand(e->text, now);
        for (const char *p = x; *p; ) {
            size_t n = strcspn(p, "\n");
            fprintf(f, n ? "      %.*s\n" : "\n", (int)n, p);
            p += n;
            p += *p == '\n';
        }
        free(x);
    }
    const char *ch = c->guide + strlen("Guide/");
    fprintf(f, "\n  More: the guide, chapter %s (cnotes guide %.2s)\n", ch, ch);
}

static void json_card(FILE *f, const HelpCard *c, time_t now)
{
    fputs("{\"title\":", f);
    json_put_str(f, c->title);
    fputs(",\"guide\":", f);
    json_put_str(f, c->guide);
    fputs(",\"also\":", f);
    json_put_str(f, c->also);
    fputs(",\"intro\":", f);
    json_put_str(f, c->intro);
    fputs(",\"examples\":[", f);
    const char *group = "";
    int first = 1;
    for (int i = 0; i < c->n; i++) {
        const HelpEx *e = &c->ex[i];
        if (e->kind == HX_GROUP) {
            group = e->what;
            continue;
        }
        static const char *const kinds[] = { "", "note", "key", "command", "search", "setting", "vim" };
        char *x = help_expand(e->text, now);
        fputs(first ? "{\"kind\":" : ",{\"kind\":", f);
        first = 0;
        json_put_str(f, kinds[e->kind]);
        fputs(",\"what\":", f);
        json_put_str(f, e->what);
        fputs(",\"text\":", f);
        json_put_str(f, x);
        fputs(",\"group\":", f);
        json_put_str(f, group);
        fputc('}', f);
        free(x);
    }
    fputs("]}", f);
}

void help_print_json(FILE *f, int card, time_t now)
{
    if (card >= 0) {
        json_card(f, &HELP_CARDS[card], now);
        fputc('\n', f);
        return;
    }
    fputc('[', f);
    for (int i = 0; i < HELP_NCARDS; i++) {
        if (i)
            fputc(',', f);
        json_card(f, &HELP_CARDS[i], now);
    }
    fputs("]\n", f);
}
