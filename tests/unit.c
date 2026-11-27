/* Unit tests for the core modules. Build and run: make test */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "datefmt.h"
#include "json.h"
#include "links.h"
#include "search.h"

static int fails, passes;

#define CHECK(cond, ...) do {                                   \
        if (cond) { passes++; } else {                          \
            fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__); putchar('\n'); }               \
    } while (0)

static struct tm make_tm(int y, int mo, int d, int h, int mi, int s)
{
    struct tm tm;
    memset(&tm, 0, sizeof tm);
    tm.tm_year = y - 1900;
    tm.tm_mon = mo - 1;
    tm.tm_mday = d;
    tm.tm_hour = h;
    tm.tm_min = mi;
    tm.tm_sec = s;
    tm.tm_isdst = -1;
    mktime(&tm);            /* fills in tm_wday and tm_yday */
    return tm;
}

static void date_is(const struct tm *tm, const char *fmt, const char *want)
{
    char *got = datefmt_str(fmt, tm);
    CHECK(strcmp(got, want) == 0, "datefmt(\"%s\") = \"%s\", want \"%s\"", fmt, got, want);
    free(got);
}

static void test_datefmt(void)
{
    struct tm a = make_tm(2026, 12, 31, 9, 5, 7);   /* Thursday */
    date_is(&a, "YYYY-MM-DD", "2026-12-31");
    date_is(&a, "dddd, MMMM Do YYYY", "Thursday, December 31st 2026");
    date_is(&a, "ddd MMM D YY", "Thu Dec 31 26");
    date_is(&a, "dd d", "Th 4");
    date_is(&a, "h:mm A", "9:05 AM");
    date_is(&a, "HH:mm:ss", "09:05:07");
    date_is(&a, "hh a", "09 am");
    date_is(&a, "DDDD DDD Q", "365 365 4");
    date_is(&a, "[Week] ww gggg", "Week 01 2027");      /* locale week of Jan 1 */
    date_is(&a, "[W]W GGGG", "W53 2026");               /* ISO 8601 */
    date_is(&a, "YYYY/MM-MMMM/YYYY-MM-DD", "2026/12-December/2026-12-31");
    date_is(&a, "[Today is] dddd", "Today is Thursday");
    date_is(&a, "[unclosed", "[unclo7e4");    /* as moment.js: s, d are tokens */

    struct tm b = make_tm(2027, 1, 3, 15, 0, 0);    /* Sunday */
    date_is(&b, "ww gggg W GGGG", "02 2027 53 2026");
    date_is(&b, "h A", "3 PM");
    date_is(&b, "M/D/YY", "1/3/27");

    struct tm c = make_tm(2026, 3, 1, 0, 0, 0);
    date_is(&c, "Do", "1st");
    date_is(&c, "h a", "12 am");
    struct tm d = make_tm(2026, 3, 11, 12, 0, 0);
    date_is(&d, "Do h A", "11th 12 PM");
    struct tm e = make_tm(2026, 3, 22, 0, 0, 0);
    date_is(&e, "Do", "22nd");
    struct tm f = make_tm(2026, 3, 23, 0, 0, 0);
    date_is(&f, "Do", "23rd");
    struct tm g = make_tm(2026, 1, 1, 0, 0, 0);     /* Thursday: week 1 */
    date_is(&g, "w ww DDDD", "1 01 001");
}

static void json_is(const char *doc, const char *key, int rc, const char *want)
{
    char out[64];
    int got = json_get_string(doc, key, out, sizeof out);
    CHECK(got == rc, "json_get_string(%s) rc %d, want %d", key, got, rc);
    if (rc == 1)
        CHECK(strcmp(out, want) == 0, "json %s = \"%s\", want \"%s\"", key, out, want);
}

static void test_json(void)
{
    const char *doc =
        "\xEF\xBB\xBF {\n"
        "  \"nested\": {\"folder\": \"wrong\", \"a\": [1, 2.5e3, {\"x\": \"y\"}, null]},\n"
        "  \"flag\": true, \"n\": -12,\n"
        "  \"folder\": \"Journal/Daily/\",\n"
        "  \"esc\": \"a\\\"b\\\\c\\/d\\n\",\n"
        "  \"uni\": \"caf\\u00e9 \\ud83d\\ude00\",\n"
        "  \"lone\": \"\\ud83d!\",\n"
        "  \"empty\": \"\"\n"
        "}";
    json_is(doc, "folder", 1, "Journal/Daily/");       /* not the nested one */
    json_is(doc, "esc", 1, "a\"b\\c/d\n");
    json_is(doc, "uni", 1, "caf\xC3\xA9 \xF0\x9F\x98\x80");
    json_is(doc, "lone", 1, "\xEF\xBF\xBD!");
    json_is(doc, "empty", 1, "");
    json_is(doc, "flag", 0, NULL);                     /* not a string */
    json_is(doc, "missing", 0, NULL);
    json_is("{}", "x", 0, NULL);
    json_is("[1]", "x", -1, NULL);
    json_is("{\"a\": }", "x", -1, NULL);
    json_is("{\"a\": \"unterminated", "a", -1, NULL);
    json_is("{\"a\": \"bad \\q\"}", "a", -1, NULL);
    json_is("{\"a\": \"\\u12\"}", "a", -1, NULL);

    char small[6];                       /* "caf" + 'é' (2 bytes) + NUL = 6 */
    json_get_string("{\"k\":\"caf\xC3\xA9s\"}", "k", small, sizeof small);
    CHECK(strcmp(small, "caf\xC3\xA9") == 0, "truncation kept whole chars: %s", small);
    char tiny[5];                        /* must not split the 2-byte 'é' */
    json_get_string("{\"k\":\"caf\xC3\xA9s\"}", "k", tiny, sizeof tiny);
    CHECK(strcmp(tiny, "caf") == 0, "truncation at boundary: %s", tiny);

    char deep[400] = "{\"a\":";
    for (int i = 0; i < 80; i++)
        strcat(deep, "[");
    CHECK(json_get_string(deep, "z", small, sizeof small) == -1, "deep nesting rejected");
}

static void links_are(const char *text, const char *want)
{
    StrVec v = {0};
    links_parse(text, &v);
    char got[512] = "";
    for (size_t i = 0; i < v.len; i++) {
        if (i)
            strcat(got, ",");
        strcat(got, v.items[i]);
    }
    CHECK(strcmp(got, want) == 0, "links_parse: got \"%s\", want \"%s\"", got, want);
    sv_free(&v);
}

static void test_links(void)
{
    links_are("[[A]] [[b|alias]] [[C#Head]] [[d/E.md]] [[ ]] [[unclosed", "A,b,C,d/E");
    links_are("[[A]] and [[a]] dup", "A");
    links_are("`[[code]]` [[real]]", "real");
    links_are("``a ` [[in double]]`` [[after]]", "after");
    links_are("` unclosed [[seen]]", "seen");
    links_are("```\n[[fenced]]\n```\n[[out]]", "out");
    links_are("~~~md\n[[tilde]]\n```\n[[still in]]\n~~~\n[[out]]", "out");
    links_are("````\n```\n[[inner]]\n````\n[[out]]", "out");
    links_are("    ```\n[[indented 4 is not a fence]]", "indented 4 is not a fence");
    links_are("![[embed.png]] [[./rel]] [[/abs]]", "embed.png,rel,abs");
    links_are("[[a\nb]] [[ok]]", "ok");
    links_are("| [[Table Note\\|alias]] | [[img.png\\|200]] |", "Table Note,img.png");
    links_are("[[a\\b]]", "a\\b");          /* a backslash elsewhere stays */

    CHECK(links_is_attachment_name("img/Photo.PNG"), "png is an attachment");
    CHECK(links_is_attachment_name("a.canvas"), "canvas is an attachment");
    CHECK(!links_is_attachment_name("v1.2"), "v1.2 is a note name");
    CHECK(!links_is_attachment_name(".png"), "dotfile is not");
    CHECK(!links_is_attachment_name("Meeting 11.27"), "dated note is not");
}

static void test_search(void)
{
    IdxVec h = {0};
    search_hits("Foo foo FOO fo", "foo", &h);
    CHECK(h.len == 3 && h.items[0] == 0 && h.items[1] == 4 && h.items[2] == 8,
          "search_hits found %zu", h.len);
    h.len = 0;
    search_hits("aaaa", "aa", &h);
    CHECK(h.len == 2, "hits do not overlap: %zu", h.len);
    h.len = 0;
    search_hits("abc", "", &h);
    CHECK(h.len == 0, "empty query finds nothing");
    iv_free(&h);

    CHECK(fuzzy_score("Daily Notes", "dn") != FUZZY_NONE, "subsequence matches");
    CHECK(fuzzy_score("Daily Notes", "nd") == FUZZY_NONE, "order matters");
    CHECK(fuzzy_score("Ideas", "") == 0, "empty query scores 0");
    CHECK(fuzzy_score("Ideas", "ideas") > fuzzy_score("Ideas and more", "ideas"),
          "exact beats longer");
    CHECK(fuzzy_score("C Notes", "cn") > fuzzy_score("archive", "cn") ||
          fuzzy_score("archive", "cn") == FUZZY_NONE, "word starts win");
    CHECK(fuzzy_score("projects/C Notes", "c notes") != FUZZY_NONE, "spaces ignored");
    CHECK(fuzzy_score("Home", "homes") == FUZZY_NONE, "longer query fails");
    CHECK(search_is_tag("#a") && !search_is_tag("#") && !search_is_tag("a#"),
          "tag query detection");
}

int main(void)
{
    setenv("TZ", "UTC", 1);
    tzset();
    test_datefmt();
    test_json();
    test_links();
    test_search();
    printf("unit: %d passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
