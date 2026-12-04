/* Spreadsheets (.xlsx) from what cnotes knows: --xlsx FILE on any command
 * with --json output, the blank inventory sheet (inventory --template),
 * a report of the fleet and the help desk in one workbook, a timesheet
 * from the work log, and any folder or note's tables as a sheet. */
#include "cli.h"
#include "inventory.h"
#include "json.h"
#include "datefmt.h"
#include "worklog.h"
#include "xlsx.h"
#include "clip.h"
#include "hosts.h"
#include "ops.h"
#include "props.h"
#include "tasks.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* ------------------------------------------------------------- the basics */

static void today_iso(char *out, size_t n, long shift_days)
{
    time_t t = cn_now() + (time_t)shift_days * 86400;
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(out, n, "%Y-%m-%d", &tm);
}

/* %-encoded for a URL's query. */
static void url_part(Buf *b, const char *s)
{
    static const char hex[] = "0123456789ABCDEF";
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') ||
            strchr("-_.~", *p)) {
            buf_add(b, (const char *)p, 1);
        } else {
            char e[3] = { '%', hex[*p >> 4], hex[*p & 15] };
            buf_add(b, e, 3);
        }
    }
}

/* obsidian://open?vault=NAME&file=REL: the note, opened in Obsidian. */
static char *note_url(const Vault *v, const char *rel)
{
    const char *base = strrchr(v->root, '/');
    base = base && base[1] ? base + 1 : v->root;
    Buf b = {0};
    buf_adds(&b, "obsidian://open?vault=");
    url_part(&b, base);
    buf_adds(&b, "&file=");
    url_part(&b, rel);
    return buf_take(&b);
}

/* The note a "note" or "path" value names: its rel, or NULL. */
static const char *note_of(const Vault *v, const char *val)
{
    if (!v)
        return NULL;
    size_t rl = strlen(v->root);
    if (!strncmp(val, v->root, rl) && val[rl] == '/')
        val += rl + 1;
    char rel[1024];
    snprintf(rel, sizeof rel, "%s", val);
    size_t l = strlen(rel);
    if (l > 3 && !strcmp(rel + l - 3, ".md"))
        rel[l - 3] = '\0';
    long idx = vault_find_rel(v, rel);
    return idx >= 0 ? v->notes[idx].rel : NULL;
}

static int sv_contains(const StrVec *v, const char *s)
{
    for (size_t i = 0; i < v->len; i++)
        if (!strcmp(v->items[i], s))
            return 1;
    return 0;
}

static int in_list(const char *const *list, const char *s)
{
    for (size_t i = 0; list && list[i]; i++)
        if (!strcmp(list[i], s))
            return 1;
    return 0;
}

/* The style a column's date gets: warranties ended (red) or ending within
 * 90 days (amber), certificates within 30, tasks overdue or due today. */
static int date_style(const char *col, double day)
{
    char t[16];
    today_iso(t, sizeof t, 0);
    double today = xlsx_serial(t);
    int whole = (int)day;
    if (!strcmp(col, "warranty"))
        return whole < today ? XS_DATE_RED : whole < today + 90 ? XS_DATE_AMBER : XS_DATE;
    if (!strcmp(col, "ends"))
        return whole < today ? XS_DATE_RED : whole < today + 30 ? XS_DATE_AMBER : XS_DATE;
    if (!strcmp(col, "due"))
        return whole < today ? XS_DATE_RED : whole == (int)today ? XS_DATE_AMBER : XS_DATE;
    return XS_DATE;
}

static int text_style(const char *col, const char *val)
{
    if (strcmp(col, "state") && strcmp(col, "when"))
        return XS_TEXT;
    static const char *const red[] = { "down", "no-name", "EXPIRED", "failed", "timed out",
                                       "overdue", NULL };
    static const char *const amber[] = { "soon", "today", "closed", NULL };
    static const char *const green[] = { "up", "ok", NULL };
    for (size_t i = 0; red[i]; i++)
        if (!strcasecmp(val, red[i]))
            return XS_RED;
    for (size_t i = 0; amber[i]; i++)
        if (!strcmp(val, amber[i]))
            return XS_AMBER;
    for (size_t i = 0; green[i]; i++)
        if (!strcmp(val, green[i]))
            return XS_GREEN;
    return XS_TEXT;
}

/* One JSON value into the next cell. */
static void put_value(Xlsx *x, const Vault *v, const char *col, const JsonValue *val)
{
    if (!val || val->type == JSON_NULL) {
        xlsx_skip(x);
        return;
    }
    switch (val->type) {
    case JSON_BOOL:
        xlsx_text(x, val->boolean ? "yes" : "no", XS_TEXT);
        return;
    case JSON_NUMBER: {
        char *end = NULL;
        double d = strtod(val->str, &end);
        if (end && !*end && !strcmp(col, "seen") && d > 0 && d < 253402300800.0) {
            time_t t = (time_t)d;           /* (seconds since 1970: when) */
            struct tm tm;
            char iso[32];
            strftime(iso, sizeof iso, "%Y-%m-%d %H:%M", localtime_r(&t, &tm));
            xlsx_date(x, iso, XS_TIME);
            return;
        }
        if (end && !*end)
            xlsx_number(x, d, XS_TEXT);
        else
            xlsx_text(x, val->str, XS_TEXT);
        return;
    }
    case JSON_STRING: {
        static const char *const numeric[] = { "addresses", "usable", "subnets_total", "port",
                                                NULL };
        size_t sl = strlen(val->str);
        if (in_list(numeric, col) && sl && sl <= 15 && strspn(val->str, "0123456789") == sl) {
            xlsx_number(x, strtod(val->str, NULL), XS_TEXT);
            return;
        }
        double day = xlsx_serial(val->str);
        if (day >= 0) {
            xlsx_date(x, val->str, date_style(col, day));
            return;
        }
        const char *rel = !strcmp(col, "note") || !strcmp(col, "path") ? note_of(v, val->str)
                        : NULL;
        if (rel) {
            char *url = note_url(v, rel);
            xlsx_link(x, rel, url);
            free(url);
            return;
        }
        xlsx_text(x, val->str, text_style(col, val->str));
        return;
    }
    case JSON_ARRAY: {
        Buf b = {0};
        buf_add(&b, "", 0);
        size_t objects = 0;
        for (size_t i = 0; i < val->len; i++) {
            const JsonValue *it = &val->items[i];
            if (it->type == JSON_OBJECT || it->type == JSON_ARRAY) {
                objects++;
                continue;
            }
            if (b.len)
                buf_adds(&b, ", ");
            buf_adds(&b, it->type == JSON_BOOL ? (it->boolean ? "yes" : "no")
                         : it->type == JSON_NULL ? "" : it->str);
        }
        if (objects && !b.len) {
            char n[32];
            snprintf(n, sizeof n, "%zu", objects);
            buf_adds(&b, n);
        }
        xlsx_text(x, b.s, XS_TEXT);
        buf_free(&b);
        return;
    }
    default: {                              /* an object: its keys and values */
        Buf b = {0};
        buf_add(&b, "", 0);
        for (size_t i = 0; i < val->len; i++) {
            const JsonValue *it = &val->items[i];
            if (it->type != JSON_STRING && it->type != JSON_NUMBER)
                continue;
            if (b.len)
                buf_adds(&b, "; ");
            buf_adds(&b, val->keys[i]);
            buf_adds(&b, ": ");
            buf_adds(&b, it->str);
        }
        xlsx_text(x, b.s, XS_TEXT);
        buf_free(&b);
        return;
    }
    }
}

static int is_objects(const JsonValue *v)
{
    return v && v->type == JSON_ARRAY && v->len && v->items[0].type == JSON_OBJECT;
}

/* A list of objects as a sheet: a column per key (in the order they come),
 * a row per object; the first key holding a list of objects gives a row
 * per item ("matches.line", "entries.text"). Keys in `skip` are left out.
 * Returns the rows written (the header not counted). */
static size_t objects_sheet(Xlsx *x, const Vault *v, const char *name, const JsonValue *arr,
                            const char *const *skip)
{
    xlsx_sheet(x, name);
    StrVec cols = {0};
    const char *expand = NULL;
    for (size_t r = 0; r < arr->len; r++) {
        const JsonValue *o = &arr->items[r];
        if (o->type != JSON_OBJECT)
            continue;
        for (size_t k = 0; k < o->len; k++) {
            const char *key = o->keys[k];
            if (in_list(skip, key))
                continue;
            if (is_objects(&o->items[k]) && (!expand || !strcmp(expand, key))) {
                expand = key;
                const JsonValue *a = &o->items[k];
                for (size_t e = 0; e < a->len; e++) {
                    const JsonValue *el = &a->items[e];
                    for (size_t s = 0; el->type == JSON_OBJECT && s < el->len; s++) {
                        char full[300];
                        snprintf(full, sizeof full, "%s.%s", key, el->keys[s]);
                        if (!sv_contains(&cols, full))
                            sv_push(&cols, xstrdup(full));
                    }
                }
                continue;
            }
            if (!sv_contains(&cols, key))
                sv_push(&cols, xstrdup(key));
        }
    }
    int scalars = 0;                        /* a list of plain values: one column */
    for (size_t r = 0; r < arr->len; r++)
        scalars |= arr->items[r].type != JSON_OBJECT;
    if (scalars && !cols.len)
        sv_push(&cols, xstrdup("value"));
    xlsx_row(x);
    for (size_t c = 0; c < cols.len; c++)
        xlsx_text(x, cols.items[c], XS_HEAD);
    xlsx_header_row(x);
    size_t rows = 0;
    size_t el = expand ? strlen(expand) : 0;
    for (size_t r = 0; r < arr->len; r++) {
        const JsonValue *o = &arr->items[r];
        if (o->type != JSON_OBJECT) {
            xlsx_row(x);
            put_value(x, v, "value", o);
            rows++;
            continue;
        }
        const JsonValue *sub = expand ? json_object_get(o, expand) : NULL;
        size_t n = is_objects(sub) ? sub->len : 1;
        for (size_t e = 0; e < n; e++) {
            xlsx_row(x);
            rows++;
            for (size_t c = 0; c < cols.len; c++) {
                const char *col = cols.items[c];
                if (expand && !strncmp(col, expand, el) && col[el] == '.') {
                    const JsonValue *item = is_objects(sub) ? &sub->items[e] : NULL;
                    put_value(x, v, col + el + 1,
                              item ? json_object_get(item, col + el + 1) : NULL);
                } else {
                    put_value(x, v, col, json_object_get(o, col));
                }
            }
        }
    }
    sv_free(&cols);
    return rows;
}

/* Any JSON document as sheets: a list as one; an object's lists each as
 * one ("check" broken, orphans), its plain values as a sheet of their own. */
static size_t json_sheets(Xlsx *x, const Vault *v, const char *name, const JsonValue *doc,
                          const char *const *skip)
{
    if (doc->type == JSON_ARRAY)
        return objects_sheet(x, v, name, doc, skip);
    if (doc->type != JSON_OBJECT) {
        xlsx_sheet(x, name);
        xlsx_row(x);
        put_value(x, v, "value", doc);
        return 1;
    }
    size_t rows = 0;
    int plain = 0;
    for (size_t k = 0; k < doc->len; k++)
        plain |= doc->items[k].type != JSON_ARRAY;
    if (plain) {
        xlsx_sheet(x, name);
        xlsx_row(x);
        xlsx_text(x, "field", XS_HEAD);
        xlsx_text(x, "value", XS_HEAD);
        xlsx_header_row(x);
        for (size_t k = 0; k < doc->len; k++) {
            if (doc->items[k].type == JSON_ARRAY)
                continue;
            xlsx_row(x);
            xlsx_text(x, doc->keys[k], XS_TEXT);
            put_value(x, v, doc->keys[k], &doc->items[k]);
            rows++;
        }
    }
    for (size_t k = 0; k < doc->len; k++) {
        if (doc->items[k].type != JSON_ARRAY || !doc->items[k].len)
            continue;                       /* (an empty list: no sheet) */
        char sn[200];
        snprintf(sn, sizeof sn, "%s %s", name, doc->keys[k]);
        rows += objects_sheet(x, v, sn, &doc->items[k], skip);
    }
    return rows;
}

/* What `run(arg)` prints, read back as JSON: 0, and its exit status in
 * *rc; -1 if it printed something that is not JSON (an error is on stderr
 * already). */
static int capture_run(int (*run)(void *), void *arg, JsonValue *out, int *rc)
{
    fflush(stdout);
    FILE *t = tmpfile();
    int saved = t ? dup(1) : -1;
    if (!t || saved < 0 || dup2(fileno(t), 1) != 1) {
        if (t)
            fclose(t);
        if (saved >= 0)
            close(saved);
        fprintf(stderr, "cnotes: no room for a temporary file\n");
        *rc = 1;
        return -1;
    }
    *rc = run(arg);
    fflush(stdout);
    dup2(saved, 1);
    close(saved);
    Buf b = {0};
    buf_add(&b, "", 0);
    rewind(t);
    char chunk[8192];
    size_t n;
    while ((n = fread(chunk, 1, sizeof chunk, t)) > 0)
        buf_add(&b, chunk, n);
    fclose(t);
    int ok = b.len && json_parse(b.s, out) == 0;
    buf_free(&b);
    return ok ? 0 : -1;
}

typedef struct {
    CmdFn fn;
    Ctx c;
    const Vault *v;
} CmdRun;

static int run_cmd(void *arg)
{
    CmdRun *r = arg;
    return r->fn(&r->c, r->v);
}

/* What a command prints with --json, run here and read back. */
static int capture(CmdFn fn, const Ctx *c0, const Vault *v, int argc, char **argv,
                   JsonValue *out, int *rc)
{
    CmdRun r = { fn, *c0, v };
    r.c.json = 1;
    r.c.xlsx = NULL;
    r.c.argc = argc;
    r.c.argv = argv;
    return capture_run(run_cmd, &r, out, rc);
}

typedef struct {
    int argc, split;
    char **argv;
} SubnetRun;

static int run_subnet(void *arg)
{
    SubnetRun *r = arg;
    return cmd_subnet(r->argc, r->argv, 1, r->split);
}

static int save(Xlsx *x, const char *path)
{
    if (xlsx_save(x, path) != 0) {
        fprintf(stderr, "cnotes: cannot write %s: %s\n", path, strerror(errno));
        return -1;
    }
    printf("wrote %s:", path);
    for (int i = 0; i < xlsx_sheets(x); i++) {
        int rows = xlsx_rows(x, i);
        printf("%s %s (%d row%s)", i ? "," : "", xlsx_sheet_name(x, i), rows > 0 ? rows - 1 : 0,
               rows == 2 ? "" : "s");
    }
    printf("\n");
    return 0;
}

int xlsx_command(const Ctx *c, const Vault *v, const char *name, CmdFn fn)
{
    JsonValue doc;
    int rc = 0;
    if (capture(fn, c, v, c->argc, c->argv, &doc, &rc) != 0) {
        if (rc == 0)
            fprintf(stderr, "cnotes: %s has no table to write (--xlsx works where --json "
                            "does)\n", name);
        return rc ? rc : 2;
    }
    Xlsx *x = xlsx_new();
    char sheet[64];
    snprintf(sheet, sizeof sheet, "%c%s", name[0] >= 'a' && name[0] <= 'z' ? name[0] - 32
             : name[0], name + 1);
    json_sheets(x, v, sheet, &doc, NULL);
    json_value_free(&doc);
    int bad = save(x, c->xlsx);
    xlsx_free(x);
    return bad ? 1 : rc;
}

/* ------------------------------------------------- the blank inventory */

static const struct {
    const char *col, *what, *example;
    int width;
} TEMPLATE[] = {
    { "name", "What to call it: its note's name (letters, digits, . _ -)", "core-sw1", 16 },
    { "ip", "Its address or DNS name", "10.0.0.2", 16 },
    { "protocol", "How to connect: ssh (if empty), telnet, serial, rdp, vnc", "ssh", 10 },
    { "port", "If not the protocol's usual one", "22", 6 },
    { "user", "Who to log in as", "admin", 10 },
    { "model", "", "C9300-48P", 14 },
    { "vendor", "", "Cisco", 10 },
    { "serial", "", "FOC2231X0AB", 14 },
    { "os", "Its operating system or firmware version", "IOS-XE 17.9", 14 },
    { "site", "Where it is", "HQ", 10 },
    { "rack", "", "R2 U14", 8 },
    { "warranty", "When its warranty or support ends: 2027-06-30", "2027-06-30", 11 },
    { "backup", "Which commands keep its configuration (cnotes backup)", "ios", 10 },
    { "snapshot", "What else to keep when it changes: disk, routes, listening", "", 12 },
    { "cert", "TLS ports whose certificates to watch: 443, 8443", "", 8 },
    { "tags", "Words to pick it by: core, building-a", "core", 14 },
    { "folder", "The folder under hosts/ it goes in", "hq", 10 },
};
#define NTEMPLATE (sizeof TEMPLATE / sizeof TEMPLATE[0])

int inventory_template(const Ctx *c, const char *path)
{
    size_t pl = strlen(path);
    if (pl > 4 && !strcasecmp(path + pl - 4, ".csv")) {   /* just the heading line */
        Buf b = {0};
        for (size_t i = 0; i < NTEMPLATE; i++) {
            buf_adds(&b, i ? "," : "");
            buf_adds(&b, TEMPLATE[i].col);
        }
        buf_adds(&b, "\n");
        int rc = write_file_atomic(path, b.s, b.len);
        buf_free(&b);
        if (rc != 0) {
            fprintf(stderr, "cnotes: cannot write %s: %s\n", path, strerror(errno));
            return 1;
        }
        printf("wrote %s: the columns cnotes import csv reads\n", path);
        return 0;
    }
    Xlsx *x = xlsx_new();
    xlsx_sheet(x, "Devices");
    xlsx_row(x);
    for (size_t i = 0; i < NTEMPLATE; i++) {
        xlsx_text(x, TEMPLATE[i].col, XS_HEAD);
        xlsx_width(x, (int)i, TEMPLATE[i].width + 2);
    }
    xlsx_header_row(x);
    xlsx_list(x, 2, 2000, "ssh,telnet,serial,rdp,vnc");
    Buf prof = {0};                         /* the backup profiles there are */
    buf_add(&prof, "", 0);
    for (const char *p = c->set->backup_profiles; *p; ) {
        size_t l = strcspn(p, ":\n");
        char name[64];
        snprintf(name, sizeof name, "%.*s", (int)(l < 63 ? l : 63), p);
        int plain = name[0] && strspn(name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                         "0123456789._-") == strlen(name);
        if (p[l] == ':' && plain && prof.len + strlen(name) < 200) {
            buf_adds(&prof, prof.len ? "," : "");
            buf_adds(&prof, name);
        }
        p += strcspn(p, "\n");
        p += *p == '\n';
    }
    for (size_t i = 0; INV_PROFILES[i]; i++)
        if (prof.len + strlen(INV_PROFILES[i]) < 240) {
            buf_adds(&prof, prof.len ? "," : "");
            buf_adds(&prof, INV_PROFILES[i]);
        }
    xlsx_list(x, 12, 2000, prof.s);
    buf_free(&prof);

    xlsx_sheet(x, "How to fill this in");
    xlsx_row(x);
    xlsx_text(x, "column", XS_HEAD);
    xlsx_text(x, "what goes in it", XS_HEAD);
    xlsx_text(x, "for example", XS_HEAD);
    xlsx_header_row(x);
    xlsx_width(x, 1, 60);
    for (size_t i = 0; i < NTEMPLATE; i++) {
        xlsx_row(x);
        xlsx_text(x, TEMPLATE[i].col, XS_TEXT);
        xlsx_text(x, TEMPLATE[i].what, XS_WRAP);
        xlsx_text(x, TEMPLATE[i].example, XS_TEXT);
    }
    xlsx_row(x);
    xlsx_row(x);
    xlsx_text(x, "Then", XS_HEAD);
    xlsx_text(x, "Save the Devices sheet as CSV (File, Save As, CSV) and run: cnotes "
                 "import csv FILE (--update changes the notes there are). Only name or "
                 "ip is needed; leave out what you do not know.", XS_WRAP);
    int bad = save(x, path);
    xlsx_free(x);
    return bad ? 1 : 0;
}

/* ------------------------------------------------------- the work log */

typedef struct {
    char date[11], time[6];
    int minutes;
    char ticket[80];
    char *text;
} TsEntry;

typedef struct {
    TsEntry *items;
    size_t len, cap;
} TsEntries;

static void ts_free(TsEntries *t)
{
    for (size_t i = 0; i < t->len; i++)
        free(t->items[i].text);
    free(t->items);
    memset(t, 0, sizeof *t);
}

/* "[[tickets/4521|4521]] the rest": the ticket's id, and the rest. */
static const char *ticket_of(const char *text, const char *folder, char *id, size_t n)
{
    id[0] = '\0';
    size_t fl = strlen(folder);
    if (strncmp(text, "[[", 2) || strncmp(text + 2, folder, fl) || text[2 + fl] != '/')
        return text;
    const char *s = text + 3 + fl, *e = strstr(s, "]]");
    if (!e)
        return text;
    size_t l = strcspn(s, "|]");
    if (s + l > e)
        return text;
    snprintf(id, n, "%.*s", (int)(l < n - 1 ? l : n - 1), s);
    if (!wl_ticket_id_ok(id)) {
        id[0] = '\0';
        return text;
    }
    e += 2;
    while (*e == ' ')
        e++;
    return e;
}

/* --from and --to: the days, as epoch noons (so no clock change moves a
 * day); this week (Monday to Sunday) if neither is given. */
static int period(const Ctx *c, time_t *from, time_t *to, char *err, size_t en)
{
    time_t now = cn_now();
    struct tm tm;
    localtime_r(&now, &tm);
    tm.tm_hour = 12;
    tm.tm_min = tm.tm_sec = 0;
    tm.tm_isdst = -1;
    time_t today = mktime(&tm);
    int wd = (tm.tm_wday + 6) % 7;          /* Monday 0 */
    *from = today - (time_t)wd * 86400;
    *to = *from + 6 * 86400;
    const char *arg[2] = { c->from, c->to };
    time_t *dst[2] = { from, to };
    for (int i = 0; i < 2; i++) {
        if (!arg[i])
            continue;
        double s = xlsx_serial(arg[i]);
        int y, m, d;
        if (s < 0 || strlen(arg[i]) != 10 || sscanf(arg[i], "%4d-%2d-%2d", &y, &m, &d) != 3) {
            snprintf(err, en, "--%s needs a date like 2026-12-01", i ? "to" : "from");
            return -1;
        }
        struct tm t = { 0 };
        t.tm_year = y - 1900;
        t.tm_mon = m - 1;
        t.tm_mday = d;
        t.tm_hour = 12;
        t.tm_isdst = -1;
        *dst[i] = mktime(&t);
    }
    if (c->from && !c->to)
        *to = today > *from ? today : *from;
    if (c->to && !c->from)
        *from = *to - 6 * 86400;
    if (*to < *from) {
        snprintf(err, en, "--to is before --from");
        return -1;
    }
    if ((*to - *from) / 86400 > 3660) {
        snprintf(err, en, "at most ten years at a time");
        return -1;
    }
    return 0;
}

/* Each log line of the daily notes from `from` to `to`. */
static void ts_collect(const Ctx *c, const Vault *v, time_t from, time_t to, TsEntries *out)
{
    for (time_t day = from; day <= to; day += 86400) {
        struct tm tm;
        localtime_r(&day, &tm);
        Buf rel = {0};
        if (c->set->daily_folder[0]) {
            buf_adds(&rel, c->set->daily_folder);
            buf_adds(&rel, "/");
        }
        datefmt(&rel, c->set->daily_format[0] ? c->set->daily_format : "YYYY-MM-DD", &tm);
        long idx = vault_find_rel(v, rel.s);
        buf_free(&rel);
        if (idx < 0)
            continue;
        char date[11];
        strftime(date, sizeof date, "%Y-%m-%d", &tm);
        WlEntries e = {0};
        wl_entries(v->notes[idx].text, &e);
        for (size_t i = 0; i < e.len; i++) {
            if (out->len == out->cap) {
                out->cap = out->cap ? out->cap * 2 : 64;
                out->items = xrealloc(out->items, out->cap * sizeof *out->items);
            }
            TsEntry *t = &out->items[out->len++];
            memset(t, 0, sizeof *t);
            snprintf(t->date, sizeof t->date, "%s", date);
            const char *w = e.items[i].when;
            const char *hm = strlen(w) >= 16 ? w + 11 : w;     /* (a date in it: its time) */
            snprintf(t->time, sizeof t->time, "%.5s", hm);
            t->minutes = e.items[i].minutes;
            const char *rest = ticket_of(e.items[i].text ? e.items[i].text : "",
                                         c->set->ticket_folder, t->ticket, sizeof t->ticket);
            t->text = xstrdup(rest);
        }
        wl_entries_free(&e);
    }
}

/* A ticket's title, from its note's heading ("# 4521: Printer in B12"). */
static void ticket_title(const Ctx *c, const Vault *v, const char *id, char *out, size_t n)
{
    out[0] = '\0';
    char rel[400];
    snprintf(rel, sizeof rel, "%s/%s", c->set->ticket_folder, id);
    long idx = vault_find_rel(v, rel);
    if (idx < 0)
        return;
    const char *t = v->notes[idx].text + v->notes[idx].body_off;
    const char *h = strstr(t, "\n# ");
    h = !strncmp(t, "# ", 2) ? t + 2 : h ? h + 3 : NULL;
    if (!h)
        return;
    const char *colon = strstr(h, ": ");
    size_t l = strcspn(h, "\n");
    if (colon && colon < h + l)
        snprintf(out, n, "%.*s", (int)(h + l - colon - 2), colon + 2);
}

/* The timesheet's three sheets: every line; minutes by day; by ticket,
 * worked out with SUMIF over the first, so a changed cell changes them. */
static double timesheet_sheets(Xlsx *x, const Ctx *c, const Vault *v, const TsEntries *t)
{
    xlsx_sheet(x, "Timesheet");
    xlsx_row(x);
    static const char *const head[] = { "date", "time", "minutes", "hours", "ticket", "what",
                                        NULL };
    for (size_t i = 0; head[i]; i++)
        xlsx_text(x, head[i], XS_HEAD);
    xlsx_header_row(x);
    xlsx_width(x, 5, 50);
    double total = 0;
    for (size_t i = 0; i < t->len; i++) {
        const TsEntry *e = &t->items[i];
        xlsx_row(x);
        xlsx_date(x, e->date, XS_DATE);
        xlsx_text(x, e->time, XS_TEXT);
        if (e->minutes)
            xlsx_number(x, e->minutes, XS_TEXT);
        else
            xlsx_skip(x);
        char f[40];
        snprintf(f, sizeof f, "C%zu/60", i + 2);
        if (e->minutes)
            xlsx_formula(x, f, e->minutes / 60.0, XS_HOURS);
        else
            xlsx_skip(x);
        xlsx_text(x, e->ticket, XS_TEXT);
        xlsx_text(x, e->text, XS_TEXT);
        total += e->minutes;
    }
    size_t last = t->len + 1;
    xlsx_row(x);
    xlsx_text(x, "Total", XS_TOTAL);
    xlsx_text(x, "", XS_TOTAL);
    char f[60];
    snprintf(f, sizeof f, "SUM(C2:C%zu)", last > 1 ? last : 2);
    xlsx_formula(x, f, total, XS_TOTAL);
    snprintf(f, sizeof f, "SUM(D2:D%zu)", last > 1 ? last : 2);
    xlsx_formula(x, f, total / 60.0, XS_TOTAL_HOURS);

    /* by day */
    xlsx_sheet(x, "By day");
    xlsx_row(x);
    xlsx_text(x, "date", XS_HEAD);
    xlsx_text(x, "minutes", XS_HEAD);
    xlsx_text(x, "hours", XS_HEAD);
    xlsx_text(x, "lines", XS_HEAD);
    xlsx_header_row(x);
    size_t row = 1;
    for (size_t i = 0; i < t->len; i++) {
        if (i && !strcmp(t->items[i].date, t->items[i - 1].date))
            continue;
        double mins = 0, lines = 0;
        for (size_t k = i; k < t->len && !strcmp(t->items[k].date, t->items[i].date); k++) {
            mins += t->items[k].minutes;
            lines++;
        }
        row++;
        xlsx_row(x);
        xlsx_date(x, t->items[i].date, XS_DATE);
        char g[160];
        snprintf(g, sizeof g, "SUMIF(Timesheet!$A$2:$A$%zu,A%zu,Timesheet!$C$2:$C$%zu)",
                 last, row, last);
        xlsx_formula(x, g, mins, XS_TEXT);
        snprintf(g, sizeof g, "B%zu/60", row);
        xlsx_formula(x, g, mins / 60.0, XS_HOURS);
        snprintf(g, sizeof g, "COUNTIF(Timesheet!$A$2:$A$%zu,A%zu)", last, row);
        xlsx_formula(x, g, lines, XS_TEXT);
    }
    xlsx_row(x);
    xlsx_text(x, "Total", XS_TOTAL);
    snprintf(f, sizeof f, "SUM(B2:B%zu)", row > 1 ? row : 2);
    xlsx_formula(x, f, total, XS_TOTAL);
    snprintf(f, sizeof f, "SUM(C2:C%zu)", row > 1 ? row : 2);
    xlsx_formula(x, f, total / 60.0, XS_TOTAL_HOURS);

    /* by ticket */
    xlsx_sheet(x, "By ticket");
    xlsx_row(x);
    xlsx_text(x, "ticket", XS_HEAD);
    xlsx_text(x, "title", XS_HEAD);
    xlsx_text(x, "minutes", XS_HEAD);
    xlsx_text(x, "hours", XS_HEAD);
    xlsx_header_row(x);
    StrVec seen = {0};
    row = 1;
    for (size_t i = 0; i < t->len; i++) {
        const char *id = t->items[i].ticket;
        if (!id[0] || sv_contains(&seen, id))
            continue;
        sv_push(&seen, xstrdup(id));
        double mins = 0;
        for (size_t k = 0; k < t->len; k++)
            if (!strcmp(t->items[k].ticket, id))
                mins += t->items[k].minutes;
        row++;
        char title[300];
        ticket_title(c, v, id, title, sizeof title);
        xlsx_row(x);
        xlsx_text(x, id, XS_TEXT);
        xlsx_text(x, title, XS_TEXT);
        char g[160];
        snprintf(g, sizeof g, "SUMIF(Timesheet!$E$2:$E$%zu,A%zu,Timesheet!$C$2:$C$%zu)",
                 last, row, last);
        xlsx_formula(x, g, mins, XS_TEXT);
        snprintf(g, sizeof g, "C%zu/60", row);
        xlsx_formula(x, g, mins / 60.0, XS_HOURS);
    }
    sv_free(&seen);
    return total;
}

int cmd_timesheet(const Ctx *c, const Vault *v)
{
    time_t from, to;
    char err[200];
    if (c->argc) {
        fprintf(stderr, "usage: cnotes timesheet [--from DATE] [--to DATE] [--json | --xlsx "
                        "FILE]\n");
        return 2;
    }
    if (period(c, &from, &to, err, sizeof err) != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
        return 2;
    }
    TsEntries t = {0};
    ts_collect(c, v, from, to, &t);
    char f[11], e[11];
    struct tm tm;
    strftime(f, sizeof f, "%Y-%m-%d", localtime_r(&from, &tm));
    strftime(e, sizeof e, "%Y-%m-%d", localtime_r(&to, &tm));
    int rc = 0;
    if (c->xlsx) {
        Xlsx *x = xlsx_new();
        timesheet_sheets(x, c, v, &t);
        rc = save(x, c->xlsx) ? 1 : 0;
        xlsx_free(x);
    } else if (c->json) {
        printf("[");
        for (size_t i = 0; i < t.len; i++) {
            const TsEntry *s = &t.items[i];
            printf("%s{\"date\":\"%s\",\"time\":", i ? "," : "", s->date);
            json_put_str(stdout, s->time);
            printf(",\"minutes\":%d,\"ticket\":", s->minutes);
            if (s->ticket[0])
                json_put_str(stdout, s->ticket);
            else
                printf("null");
            printf(",\"text\":");
            json_put_str(stdout, s->text);
            printf("}");
        }
        printf("]\n");
    } else {
        printf("%s to %s\n", f, e);
        int total = 0;
        for (size_t i = 0; i < t.len; i++) {
            if (i && !strcmp(t.items[i].date, t.items[i - 1].date))
                continue;
            int mins = 0, lines = 0;
            for (size_t k = i; k < t.len && !strcmp(t.items[k].date, t.items[i].date); k++) {
                mins += t.items[k].minutes;
                lines++;
            }
            char d[40];
            wl_duration_str(mins, d, sizeof d);
            printf("  %s  %-14s %d line%s\n", t.items[i].date, mins ? d : "-", lines,
                   lines == 1 ? "" : "s");
            total += mins;
        }
        StrVec seen = {0};
        for (size_t i = 0; i < t.len; i++) {
            const char *id = t.items[i].ticket;
            if (!id[0] || sv_contains(&seen, id))
                continue;
            if (!seen.len)
                printf("tickets\n");
            sv_push(&seen, xstrdup(id));
            int mins = 0;
            for (size_t k = 0; k < t.len; k++)
                if (!strcmp(t.items[k].ticket, id))
                    mins += t.items[k].minutes;
            char d[40], title[300];
            wl_duration_str(mins, d, sizeof d);
            ticket_title(c, v, id, title, sizeof title);
            printf("  %-12s %-14s %s\n", id, mins ? d : "-", title);
        }
        sv_free(&seen);
        char d[40];
        wl_duration_str(total, d, sizeof d);
        printf("%zu log line%s, %s recorded (--xlsx FILE for a sheet)\n", t.len,
               t.len == 1 ? "" : "s", total ? d : "no time");
    }
    ts_free(&t);
    return rc;
}

/* ------------------------------------------------------------ table */

/* Notes under `folder` (and its folders), in title order. */
static void folder_notes(const Vault *v, const char *folder, IdxVec *out)
{
    size_t fl = strlen(folder);
    for (size_t i = 0; i < v->count; i++)
        if (!fl || (!strncmp(v->notes[i].rel, folder, fl) && v->notes[i].rel[fl] == '/'))
            iv_push(out, i);
}

static int folder_exists(const Vault *v, const char *folder)
{
    Buf p = {0};
    buf_adds(&p, v->root);
    buf_adds(&p, "/");
    buf_adds(&p, folder);
    struct stat st;
    int ok = stat(p.s, &st) == 0 && S_ISDIR(st.st_mode);
    buf_free(&p);
    return ok;
}

/* A table: its heading (or ""), the header cells, the rows. */
typedef struct {
    char *heading;
    StrVec head;
    StrVec *rows;
    size_t nrows;
} MdTable;

static void split_cells(const char *line, size_t len, StrVec *out)
{
    const char *p = line, *end = line + len;
    while (p < end && (*p == ' ' || *p == '\t'))
        p++;
    if (p < end && *p == '|')
        p++;
    while (end > p && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r'))
        end--;
    if (end > p && end[-1] == '|' && !(end - 1 > p && end[-2] == '\\'))
        end--;
    Buf cell = {0};
    buf_add(&cell, "", 0);
    for (; p <= end; p++) {
        if (p == end || (*p == '|')) {
            char *s = buf_take(&cell);
            char *a = s;
            while (*a == ' ' || *a == '\t')
                a++;
            size_t l = strlen(a);
            while (l && (a[l - 1] == ' ' || a[l - 1] == '\t'))
                l--;
            sv_push(out, xstrndup(a, l));
            free(s);
            buf_add(&cell, "", 0);
            if (p == end)
                break;
            continue;
        }
        if (*p == '\\' && p + 1 < end && p[1] == '|') {
            buf_add(&cell, "|", 1);
            p++;
            continue;
        }
        buf_add(&cell, p, 1);
    }
    buf_free(&cell);
}

static int is_rule(const char *line, size_t len)
{
    int dash = 0, pipes = 0;
    for (size_t i = 0; i < len; i++) {
        char ch = line[i];
        if (ch == '-')
            dash = 1;
        else if (ch == '|')
            pipes++;
        else if (!strchr(": \t\r", ch))
            return 0;
    }
    return dash && pipes;
}

/* The note's tables (outside code blocks), each under the heading before it. */
static size_t note_tables(const char *text, MdTable **out)
{
    size_t n = 0;
    *out = NULL;
    char heading[300] = "";
    int fence = 0;
    char fch = 0;
    size_t flen = 0;
    const char *p = text;
    while (*p) {
        size_t l = strcspn(p, "\n");
        const char *s = p;
        while (*s == ' ' && s < p + l)
            s++;
        if ((*s == '`' || *s == '~') && (size_t)(p + l - s) >= 3 && s[1] == *s && s[2] == *s) {
            size_t k = 0;
            while (s + k < p + l && s[k] == *s)
                k++;
            if (!fence) {
                fence = 1;
                fch = *s;
                flen = k;
            } else if (*s == fch && k >= flen) {
                fence = 0;
            }
        } else if (!fence && *s == '#') {
            const char *h = s;
            while (*h == '#')
                h++;
            if (*h == ' ')
                snprintf(heading, sizeof heading, "%.*s", (int)(p + l - h - 1), h + 1);
        } else if (!fence && *s == '|' && p[l] == '\n') {
            const char *nx = p + l + 1;
            size_t nl = strcspn(nx, "\n");
            if (is_rule(nx, nl)) {
                *out = xrealloc(*out, (n + 1) * sizeof **out);
                MdTable *t = &(*out)[n++];
                memset(t, 0, sizeof *t);
                t->heading = xstrdup(heading);
                split_cells(p, l, &t->head);
                p = nx + nl + (nx[nl] == '\n');
                for (;;) {
                    const char *r = p;
                    size_t rl = strcspn(r, "\n");
                    const char *rs = r;
                    while (*rs == ' ' && rs < r + rl)
                        rs++;
                    if (!rl || *rs != '|')
                        break;
                    t->rows = xrealloc(t->rows, (t->nrows + 1) * sizeof *t->rows);
                    memset(&t->rows[t->nrows], 0, sizeof *t->rows);
                    split_cells(r, rl, &t->rows[t->nrows]);
                    t->nrows++;
                    p = r + rl + (r[rl] == '\n');
                    if (!*p)
                        break;
                }
                continue;
            }
        }
        p += l + (p[l] == '\n');
    }
    return n;
}

static void tables_free(MdTable *t, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        free(t[i].heading);
        sv_free(&t[i].head);
        for (size_t r = 0; r < t[i].nrows; r++)
            sv_free(&t[i].rows[r]);
        free(t[i].rows);
    }
    free(t);
}

/* A cell's text as a number, a date or text. */
static void put_cell(Xlsx *x, const char *s)
{
    char *end = NULL;
    double d = strtod(s, &end);
    if (*s && end && !*end && strspn(s, "0123456789.-") == strlen(s) &&
        !(s[0] == '0' && s[1] && s[1] != '.')) {
        xlsx_number(x, d, XS_TEXT);         /* (not 007, which is a name) */
        return;
    }
    if (xlsx_serial(s) >= 0)
        xlsx_date(x, s, XS_DATE);
    else
        xlsx_text(x, s, XS_TEXT);
}

static void csv_out(FILE *f, const char *s)
{
    int guard = (s[0] == '=' || s[0] == '+' || s[0] == '-' || s[0] == '@') &&
                strspn(s, "0123456789.-") != strlen(s);
    if (guard || strpbrk(s, ",\"\n\r")) {
        fputc('"', f);
        if (guard)
            fputc('\'', f);                 /* (a formula in a spreadsheet: kept as text) */
        for (const char *p = s; *p; p++) {
            if (*p == '"')
                fputc('"', f);
            fputc(*p, f);
        }
        fputc('"', f);
    } else {
        fputs(s, f);
    }
}

/* Rows of strings as aligned columns (each at most 32 wide). */
static void print_grid(const StrVec *head, const StrVec *rows, size_t nrows)
{
    size_t nc = head->len;
    for (size_t r = 0; r < nrows; r++)
        if (rows[r].len > nc)
            nc = rows[r].len;
    int *w = xmalloc((nc ? nc : 1) * sizeof *w);
    for (size_t c = 0; c < nc; c++) {
        w[c] = c < head->len ? (int)strlen(head->items[c]) : 0;
        for (size_t r = 0; r < nrows; r++)
            if (c < rows[r].len && (int)strlen(rows[r].items[c]) > w[c])
                w[c] = (int)strlen(rows[r].items[c]);
        if (w[c] > 32)
            w[c] = 32;
    }
    for (size_t c = 0; c < nc; c++)
        printf("%-*.*s%s", w[c], w[c], c < head->len ? head->items[c] : "",
               c + 1 < nc ? "  " : "\n");
    for (size_t r = 0; r < nrows; r++)
        for (size_t c = 0; c < nc; c++)
            printf("%-*.*s%s", w[c], w[c], c < rows[r].len ? rows[r].items[c] : "",
                   c + 1 < nc ? "  " : "\n");
    free(w);
}

/* A folder's notes as rows: the note, then each property there is. */
static int folder_table(const Ctx *c, const Vault *v, const char *folder)
{
    IdxVec ids = {0};
    folder_notes(v, folder, &ids);
    StrVec cols = {0};
    sv_push(&cols, xstrdup("note"));
    int sub = 0;
    size_t fl = strlen(folder);
    for (size_t i = 0; i < ids.len; i++) {
        const Note *n = &v->notes[ids.items[i]];
        sub |= strchr(n->rel + (fl ? fl + 1 : 0), '/') != NULL;
        for (size_t k = 0; k < n->props.len; k++)
            if (!sv_contains(&cols, n->props.items[k].name))
                sv_push(&cols, xstrdup(n->props.items[k].name));
    }
    if (sub)
        sv_push(&cols, xstrdup("folder"));
    /* the cells, as text */
    StrVec *rows = xmalloc((ids.len ? ids.len : 1) * sizeof *rows);
    for (size_t i = 0; i < ids.len; i++) {
        const Note *n = &v->notes[ids.items[i]];
        memset(&rows[i], 0, sizeof rows[i]);
        for (size_t k = 0; k < cols.len; k++) {
            const char *col = cols.items[k];
            Buf b = {0};
            buf_add(&b, "", 0);
            if (k == 0) {
                buf_adds(&b, n->title);
            } else if (sub && k == cols.len - 1) {
                const char *slash = strrchr(n->rel, '/');
                if (slash && slash > n->rel + fl)
                    buf_add(&b, n->rel + (fl ? fl + 1 : 0),
                            (size_t)(slash - n->rel) - (fl ? fl + 1 : 0));
            } else {
                const Property *p = props_get(&n->props, col);
                for (size_t q = 0; p && q < p->values.len; q++) {
                    buf_adds(&b, q ? ", " : "");
                    buf_adds(&b, p->values.items[q]);
                }
            }
            sv_push(&rows[i], buf_take(&b));
        }
    }
    int rc = 0;
    if (c->xlsx) {
        Xlsx *x = xlsx_new();
        const char *last = strrchr(folder, '/');
        xlsx_sheet(x, fl ? (last ? last + 1 : folder) : "Notes");
        xlsx_row(x);
        for (size_t k = 0; k < cols.len; k++)
            xlsx_text(x, cols.items[k], XS_HEAD);
        xlsx_header_row(x);
        for (size_t i = 0; i < ids.len; i++) {
            const Note *n = &v->notes[ids.items[i]];
            xlsx_row(x);
            char *url = note_url(v, n->rel);
            xlsx_link(x, n->title, url);
            free(url);
            for (size_t k = 1; k < cols.len; k++) {
                const char *s = rows[i].items[k];
                double day = xlsx_serial(s);
                if (day >= 0)
                    xlsx_date(x, s, date_style(cols.items[k], day));
                else
                    xlsx_text(x, s, text_style(cols.items[k], s));
            }
        }
        rc = save(x, c->xlsx) ? 1 : 0;
        xlsx_free(x);
    } else if (c->json) {
        printf("[");
        for (size_t i = 0; i < ids.len; i++) {
            printf("%s{", i ? "," : "");
            for (size_t k = 0; k < cols.len; k++) {
                printf("%s", k ? "," : "");
                json_put_str(stdout, cols.items[k]);
                printf(":");
                json_put_str(stdout, rows[i].items[k]);
            }
            printf(",\"path\":");
            json_put_str(stdout, v->notes[ids.items[i]].rel);
            printf("}");
        }
        printf("]\n");
    } else if (c->csv) {
        for (size_t k = 0; k < cols.len; k++) {
            if (k)
                putchar(',');
            csv_out(stdout, cols.items[k]);
        }
        putchar('\n');
        for (size_t i = 0; i < ids.len; i++) {
            for (size_t k = 0; k < cols.len; k++) {
                if (k)
                    putchar(',');
                csv_out(stdout, rows[i].items[k]);
            }
            putchar('\n');
        }
    } else {
        print_grid(&cols, rows, ids.len);
        printf("%zu note%s\n", ids.len, ids.len == 1 ? "" : "s");
    }
    for (size_t i = 0; i < ids.len; i++)
        sv_free(&rows[i]);
    free(rows);
    sv_free(&cols);
    iv_free(&ids);
    return rc;
}

static int note_table(const Ctx *c, const Vault *v, long idx)
{
    const Note *n = &v->notes[idx];
    MdTable *t;
    size_t nt = note_tables(n->text + n->body_off, &t);
    if (!nt) {
        fprintf(stderr, "cnotes: %s has no tables (and no folder is called that)\n", n->title);
        return 1;
    }
    int rc = 0;
    if (c->xlsx) {
        Xlsx *x = xlsx_new();
        for (size_t i = 0; i < nt; i++) {
            char name[64];
            if (t[i].heading[0])
                snprintf(name, sizeof name, "%.31s", t[i].heading);
            else
                snprintf(name, sizeof name, "Table %zu", i + 1);
            xlsx_sheet(x, name);
            xlsx_row(x);
            for (size_t k = 0; k < t[i].head.len; k++)
                xlsx_text(x, t[i].head.items[k], XS_HEAD);
            xlsx_header_row(x);
            for (size_t r = 0; r < t[i].nrows; r++) {
                xlsx_row(x);
                for (size_t k = 0; k < t[i].rows[r].len; k++)
                    put_cell(x, t[i].rows[r].items[k]);
            }
        }
        rc = save(x, c->xlsx) ? 1 : 0;
        xlsx_free(x);
    } else if (c->json) {
        printf("[");
        for (size_t i = 0; i < nt; i++) {
            printf("%s{\"heading\":", i ? "," : "");
            json_put_str(stdout, t[i].heading);
            printf(",\"header\":[");
            for (size_t k = 0; k < t[i].head.len; k++) {
                printf("%s", k ? "," : "");
                json_put_str(stdout, t[i].head.items[k]);
            }
            printf("],\"rows\":[");
            for (size_t r = 0; r < t[i].nrows; r++) {
                printf("%s[", r ? "," : "");
                for (size_t k = 0; k < t[i].rows[r].len; k++) {
                    printf("%s", k ? "," : "");
                    json_put_str(stdout, t[i].rows[r].items[k]);
                }
                printf("]");
            }
            printf("]}");
        }
        printf("]\n");
    } else if (c->csv) {
        for (size_t i = 0; i < nt; i++) {
            if (i)
                putchar('\n');
            for (size_t k = 0; k < t[i].head.len; k++) {
                if (k)
                    putchar(',');
                csv_out(stdout, t[i].head.items[k]);
            }
            putchar('\n');
            for (size_t r = 0; r < t[i].nrows; r++) {
                for (size_t k = 0; k < t[i].rows[r].len; k++) {
                    if (k)
                        putchar(',');
                    csv_out(stdout, t[i].rows[r].items[k]);
                }
                putchar('\n');
            }
        }
    } else {
        for (size_t i = 0; i < nt; i++) {
            if (i)
                putchar('\n');
            if (t[i].heading[0])
                printf("%s\n", t[i].heading);
            print_grid(&t[i].head, t[i].rows, t[i].nrows);
        }
    }
    tables_free(t, nt);
    return rc;
}

int cmd_table(const Ctx *c, const Vault *v)
{
    if (c->argc != 1) {
        fprintf(stderr, "usage: cnotes table FOLDER|NOTE [--csv | --json | --xlsx FILE]\n"
                        "  a folder: a row per note, a column per property\n"
                        "  a note: its tables\n");
        return 2;
    }
    char folder[1024];
    snprintf(folder, sizeof folder, "%s", c->argv[0]);
    size_t fl = strlen(folder);
    while (fl && folder[fl - 1] == '/')
        folder[--fl] = '\0';
    int dotdot = !strcmp(folder, "..") || !strncmp(folder, "../", 3) || strstr(folder, "/../") ||
                 (fl >= 3 && !strcmp(folder + fl - 3, "/.."));
    if (!dotdot && folder[0] != '/' && (fl == 0 || !strcmp(folder, ".") ||
                                        folder_exists(v, folder)))
        return folder_table(c, v, !strcmp(folder, ".") ? "" : folder);
    long idx = vault_resolve(v, c->argv[0]);
    if (idx < 0) {
        fprintf(stderr, "cnotes: no note or folder '%s'\n", c->argv[0]);
        return 1;
    }
    return note_table(c, v, idx);
}

/* ------------------------------------------------------------ report */

/* The hosts' details, from inventory --json, for the warranty sheet. */
static size_t warranty_sheet(Xlsx *x, const Vault *v, const JsonValue *inv, int *ended)
{
    char limit[16];
    today_iso(limit, sizeof limit, 90);
    char today[16];
    today_iso(today, sizeof today, 0);
    double lim = xlsx_serial(limit), now = xlsx_serial(today);
    xlsx_sheet(x, "Warranty");
    xlsx_row(x);
    static const char *const head[] = { "name", "warranty", "days left", "model", "serial",
                                        "site", "note", NULL };
    for (size_t i = 0; head[i]; i++)
        xlsx_text(x, head[i], XS_HEAD);
    xlsx_header_row(x);
    size_t n = 0;
    *ended = 0;
    /* in date order: a pass per row, picking the earliest not yet written */
    size_t total = inv->type == JSON_ARRAY ? inv->len : 0;
    char *done = xmalloc(total + 1);
    memset(done, 0, total + 1);
    for (;;) {
        long best = -1;
        double bd = 0;
        for (size_t i = 0; i < total; i++) {
            const JsonValue *w = json_object_get(&inv->items[i], "warranty");
            double d = w && w->type == JSON_STRING ? xlsx_serial(w->str) : -1;
            if (done[i] || d < 0 || d >= lim)
                continue;
            if (best < 0 || d < bd) {
                best = (long)i;
                bd = d;
            }
        }
        if (best < 0)
            break;
        done[best] = 1;
        const JsonValue *o = &inv->items[best];
        *ended += bd < now;
        xlsx_row(x);
        put_value(x, v, "name", json_object_get(o, "name"));
        put_value(x, v, "warranty", json_object_get(o, "warranty"));
        xlsx_number(x, (double)((long)bd - (long)now), bd < now ? XS_RED : XS_AMBER);
        put_value(x, v, "model", json_object_get(o, "model"));
        put_value(x, v, "serial", json_object_get(o, "serial"));
        put_value(x, v, "site", json_object_get(o, "site"));
        put_value(x, v, "note", json_object_get(o, "note"));
        n++;
    }
    free(done);
    return n;
}

/* How many of a list's objects have `key` = one of `vals`. */
static size_t count_where(const JsonValue *arr, const char *key, const char *const *vals)
{
    size_t n = 0;
    for (size_t i = 0; arr && arr->type == JSON_ARRAY && i < arr->len; i++) {
        const JsonValue *f = json_object_get(&arr->items[i], key);
        if (f && f->type == JSON_STRING && in_list(vals, f->str))
            n++;
    }
    return n;
}

static void summary_line(Xlsx *x, const char *what, double n, const char *note, int style)
{
    if (x) {
        xlsx_row(x);
        xlsx_text(x, what, XS_TEXT);
        xlsx_number(x, n, style);
        xlsx_text(x, note, XS_TEXT);
    } else {
        char num[40];
        snprintf(num, sizeof num, n == (double)(long)n ? "%.0f" : "%.1f", n);
        printf("  %-34s %8s  %s\n", what, num, note);
    }
}

int cmd_report(const Ctx *c, const Vault *v)
{
    time_t from, to;
    char err[200];
    if (period(c, &from, &to, err, sizeof err) != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
        return 2;
    }
    Xlsx *x = c->xlsx ? xlsx_new() : NULL;
    if (x) {
        xlsx_sheet(x, "Summary");           /* first; filled in at the end */
    }
    int rc;
    JsonValue inv, st, certs, tickets;
    int have_inv = capture(cmd_inventory, c, v, c->argc, c->argv, &inv, &rc) == 0;
    size_t nhosts = have_inv && inv.type == JSON_ARRAY ? inv.len : 0;
    int ended = 0;
    size_t nwar = 0;
    if (have_inv && x) {
        json_sheets(x, v, "Inventory", &inv, NULL);
        nwar = warranty_sheet(x, v, &inv, &ended);
    } else if (have_inv) {
        Xlsx *scratch = xlsx_new();         /* (the counts, without a file) */
        nwar = warranty_sheet(scratch, v, &inv, &ended);
        xlsx_free(scratch);
    }
    int have_st = nhosts && capture(cmd_status, c, v, c->argc, c->argv, &st, &rc) == 0;
    static const char *const downs[] = { "down", "no-name", "unknown", NULL },
                             *const ups[] = { "up", "closed", "local", NULL };
    if (have_st && x)
        json_sheets(x, v, "Status", &st, NULL);
    /* certificates: only where a note asks for them, and without adding tasks */
    int any_cert = 0;
    for (size_t i = 0; have_inv && i < nhosts; i++) {
        const JsonValue *nt = json_object_get(&inv.items[i], "note");
        long idx = nt && nt->type == JSON_STRING ? vault_find_rel(v, nt->str) : -1;
        if (idx >= 0 && props_get(&v->notes[idx].props, "cert"))
            any_cert = 1;
    }
    int have_certs = 0;
    if (any_cert && cn_on_path("openssl")) {
        Ctx cc = *c;
        cc.dry = 1;
        have_certs = capture(cmd_certs, &cc, v, c->argc, c->argv, &certs, &rc) == 0;
        if (have_certs && x)
            json_sheets(x, v, "Certificates", &certs, NULL);
    }
    static const char *const certs_bad[] = { "EXPIRED", "soon", "no certificate (no TLS there?)",
                                             "timed out", "unreadable certificate",
                                             "not host:port", NULL };
    /* backups */
    JsonValue bk;
    int have_bk = nhosts && capture(cmd_backups, c, v, c->argc, c->argv, &bk, &rc) == 0;
    if (have_bk && x && bk.type == JSON_ARRAY && bk.len)
        json_sheets(x, v, "Backups", &bk, NULL);
    /* tickets */
    Ctx tc = *c;
    tc.all = 1;
    int have_t = capture(cmd_tickets, &tc, v, 0, NULL, &tickets, &rc) == 0;
    static const char *const skip_entries[] = { "entries", NULL };
    if (have_t && x && tickets.type == JSON_ARRAY && tickets.len)
        json_sheets(x, v, "Tickets", &tickets, skip_entries);
    static const char *const open_t[] = { "open", NULL };
    /* the period's work log */
    TsEntries t = {0};
    ts_collect(c, v, from, to, &t);
    double minutes = 0;
    if (x && t.len)
        minutes = timesheet_sheets(x, c, v, &t);
    else
        for (size_t i = 0; i < t.len; i++)
            minutes += t.items[i].minutes;

    char f[11], e[11], made[20];
    struct tm tm;
    strftime(f, sizeof f, "%Y-%m-%d", localtime_r(&from, &tm));
    strftime(e, sizeof e, "%Y-%m-%d", localtime_r(&to, &tm));
    time_t now = cn_now();
    strftime(made, sizeof made, "%Y-%m-%d %H:%M", localtime_r(&now, &tm));
    char period_s[80];
    snprintf(period_s, sizeof period_s, "%s to %s", f, e);
    if (x) {
        xlsx_use(x, 0);
        xlsx_row(x);
        xlsx_text(x, "cnotes report", XS_HEAD);
        xlsx_text(x, "", XS_HEAD);
        xlsx_text(x, "", XS_HEAD);
        xlsx_row(x);
        xlsx_text(x, "made", XS_TEXT);
        xlsx_date(x, made, XS_TIME);
        xlsx_row(x);
        xlsx_text(x, "vault", XS_TEXT);
        xlsx_text(x, v->root, XS_TEXT);
        xlsx_row(x);
        xlsx_width(x, 0, 36);
        xlsx_width(x, 2, 50);
    } else {
        printf("report, %s (the work log: %s)\n", made, period_s);
    }
    size_t down = have_st ? count_where(&st, "state", downs) : 0;
    size_t up = have_st ? count_where(&st, "state", ups) : 0;
    size_t cbad = have_certs ? count_where(&certs, "state", certs_bad) : 0;
    size_t topen = have_t ? count_where(&tickets, "status", open_t) : 0;
    summary_line(x, "hosts", (double)nhosts, "", XS_TEXT);
    summary_line(x, "answering", (double)up, have_st ? "" : "(not checked)", XS_TEXT);
    summary_line(x, "not answering", (double)down, down ? "see Status" : "",
                 down ? XS_RED : XS_TEXT);
    summary_line(x, "warranties ended", ended, ended ? "see Warranty" : "",
                 ended ? XS_RED : XS_TEXT);
    summary_line(x, "warranties ending within 90 days", (double)nwar - ended,
                 nwar - (size_t)ended ? "see Warranty" : "", nwar - (size_t)ended ? XS_AMBER
                 : XS_TEXT);
    if (have_certs)
        summary_line(x, "certificates to see to", (double)cbad, cbad ? "see Certificates" : "",
                     cbad ? XS_AMBER : XS_TEXT);
    summary_line(x, "open tickets", (double)topen, "", XS_TEXT);
    char hrs[120];
    snprintf(hrs, sizeof hrs, "%s%s", period_s, t.len && x ? "; see Timesheet" : "");
    summary_line(x, "hours logged", minutes / 60.0, hrs, XS_HOURS);
    int bad = 0;
    if (x) {
        bad = save(x, c->xlsx);
        xlsx_free(x);
    } else {
        printf("(--xlsx FILE for the workbook: these, and a sheet for each)\n");
    }
    if (have_inv)
        json_value_free(&inv);
    if (have_st)
        json_value_free(&st);
    if (have_certs)
        json_value_free(&certs);
    if (have_bk)
        json_value_free(&bk);
    if (have_t)
        json_value_free(&tickets);
    ts_free(&t);
    return bad ? 1 : 0;
}

int xlsx_subnet(int argc, char **argv, int split, const char *path)
{
    SubnetRun r = { argc, split, argv };
    JsonValue doc;
    int rc = 0;
    if (capture_run(run_subnet, &r, &doc, &rc) != 0)
        return rc ? rc : 2;
    Xlsx *x = xlsx_new();
    static const char *const skip[] = { "subnets", NULL };
    json_sheets(x, NULL, "Subnet", &doc, skip);
    /* --split: a row per subnet, each worked out as subnet would */
    int sheet = 0;
    for (size_t i = 0; doc.type == JSON_ARRAY && i < doc.len; i++) {
        const JsonValue *subs = json_object_get(&doc.items[i], "subnets");
        for (size_t k = 0; subs && subs->type == JSON_ARRAY && k < subs->len && k < 4096; k++) {
            if (subs->items[k].type != JSON_STRING)
                continue;
            char *one[] = { subs->items[k].str, NULL };
            SubnetRun sr = { 1, 0, one };
            JsonValue d;
            int r2;
            if (capture_run(run_subnet, &sr, &d, &r2) != 0)
                continue;
            const JsonValue *o = d.type == JSON_ARRAY && d.len ? &d.items[0] : NULL;
            static const char *const cols[] = { "network", "prefix", "netmask", "first",
                                                "last", "broadcast", "usable", NULL };
            if (o && !sheet) {
                xlsx_sheet(x, "Subnets");
                xlsx_row(x);
                for (size_t c = 0; cols[c]; c++)
                    xlsx_text(x, cols[c], XS_HEAD);
                xlsx_header_row(x);
                sheet = 1;
            }
            if (o) {
                xlsx_row(x);
                for (size_t c = 0; cols[c]; c++)
                    put_value(x, NULL, cols[c], json_object_get(o, cols[c]));
            }
            json_value_free(&d);
        }
    }
    json_value_free(&doc);
    int bad = save(x, path);
    xlsx_free(x);
    return bad ? 1 : rc;
}

/* ------------------------------------------------------------ the handoff */

/* A shift's handoff: what is down, open, due, ending soon, changed since
 * this time yesterday, and the day's work log, in one place. Each line is
 * kept as words for --json (and --xlsx) and as a Markdown line. */
typedef struct {
    int sec;
    StrVec kv;              /* key, value, key, value ... */
    char *md;
} HRow;

typedef struct {
    HRow *items;
    size_t len, cap;
} HRows;

enum { H_DOWN, H_TICKETS, H_TASKS, H_ENDING, H_CHANGED, H_LOG, H_COUNT };
static const char *const H_KEY[H_COUNT] = { "down", "tickets", "tasks", "ending", "changed",
                                            "log" };
static const char *const H_HEAD[H_COUNT] = { "Down", "Open tickets", "Tasks due",
                                             "Ending soon", "Changed since yesterday",
                                             "Today's log" };
static const char *const H_NONE[H_COUNT] = { "nothing down", "no open tickets",
                                             "nothing due", "nothing ending", "no changes",
                                             "nothing logged yet" };

static HRow *h_row(HRows *r, int sec)
{
    if (r->len == r->cap) {
        r->cap = r->cap ? r->cap * 2 : 16;
        r->items = xrealloc(r->items, r->cap * sizeof *r->items);
    }
    HRow *row = &r->items[r->len++];
    memset(row, 0, sizeof *row);
    row->sec = sec;
    return row;
}

static void h_kv(HRow *row, const char *k, const char *v)
{
    sv_push(&row->kv, xstrdup(k));
    sv_push(&row->kv, xstrdup(v ? v : ""));
}

static const char *jstr(const JsonValue *o, const char *k)
{
    const JsonValue *x = json_object_get(o, k);
    return x && (x->type == JSON_STRING || x->type == JSON_NUMBER) && x->str ? x->str : "";
}

/* [[rel|title]] (or [title](<rel.md>)), rel without .md */
static void h_link(Buf *b, const Settings *s, const char *rel, const char *title)
{
    char r[700];
    snprintf(r, sizeof r, "%s", rel);
    size_t n = strlen(r);
    if (n > 3 && !strcmp(r + n - 3, ".md"))
        r[n - 3] = '\0';
    if (!r[0]) {
        buf_adds(b, title);
    } else if (s->markdown_links) {
        buf_adds(b, "[");
        buf_adds(b, title);
        buf_adds(b, "](<");
        buf_adds(b, r);
        buf_adds(b, ".md>)");
    } else {
        buf_adds(b, "[[");
        buf_adds(b, r);
        buf_adds(b, "|");
        buf_adds(b, title);
        buf_adds(b, "]]");
    }
}

static void h_free(HRows *r)
{
    for (size_t i = 0; i < r->len; i++) {
        sv_free(&r->items[i].kv);
        free(r->items[i].md);
    }
    free(r->items);
}

/* Days from today to YYYY-MM-DD (negative: past), or a large number. */
static long h_days(const char *date)
{
    char today[16];
    today_iso(today, sizeof today, 0);
    double a = xlsx_serial(today), b = xlsx_serial(date);
    return b < 0 ? 1L << 30 : (long)b - (long)a;
}

int cmd_handoff(const Ctx *c, const Vault *v)
{
    const Settings *s = c->set;
    int window = c->days > 0 ? c->days : 30;
    time_t now = cn_now();
    struct tm tm;
    char made[20], since[20], hm[8];
    strftime(made, sizeof made, "%Y-%m-%d %H:%M", localtime_r(&now, &tm));
    strftime(hm, sizeof hm, "%H:%M", &tm);
    time_t ago = now - 86400;
    strftime(since, sizeof since, "%Y-%m-%d_%H%M%S", localtime_r(&ago, &tm));
    HRows rows = {0};
    int rc = 0;

    /* the hosts: down, certificates, warranties, what changed */
    JsonValue inv;
    int have_inv = capture(cmd_inventory, c, v, c->argc, c->argv, &inv, &rc) == 0 &&
                   inv.type == JSON_ARRAY;
    size_t nhosts = have_inv ? inv.len : 0;
    if (nhosts) {
        JsonValue st;
        if (capture(cmd_status, c, v, c->argc, c->argv, &st, &rc) == 0 &&
            st.type == JSON_ARRAY) {
            for (size_t i = 0; i < st.len; i++) {
                const char *state = jstr(&st.items[i], "state"), *name = jstr(&st.items[i], "name");
                if (strcmp(state, "down") && strcmp(state, "no-name"))
                    continue;
                const char *rel = "";
                for (size_t k = 0; k < inv.len; k++)
                    if (!strcmp(jstr(&inv.items[k], "name"), name))
                        rel = jstr(&inv.items[k], "note");
                HRow *r = h_row(&rows, H_DOWN);
                h_kv(r, "name", name);
                h_kv(r, "host", jstr(&st.items[i], "host"));
                h_kv(r, "state", state);
                h_kv(r, "why", jstr(&st.items[i], "why"));
                h_kv(r, "note", rel);
                Buf m = {0};
                buf_adds(&m, "- ");
                h_link(&m, s, rel, name);
                if (!strcmp(state, "no-name")) {
                    buf_adds(&m, ": its name does not resolve (");
                    buf_adds(&m, jstr(&st.items[i], "host"));
                    buf_adds(&m, ")");
                } else {
                    buf_adds(&m, " is down");
                    if (*jstr(&st.items[i], "why")) {
                        buf_adds(&m, ": ");
                        buf_adds(&m, jstr(&st.items[i], "why"));
                    }
                }
                r->md = buf_take(&m);
            }
            json_value_free(&st);
        }
        int any_cert = 0;
        for (size_t i = 0; i < nhosts; i++) {
            long idx = vault_find_rel(v, jstr(&inv.items[i], "note"));
            if (idx >= 0 && props_get(&v->notes[idx].props, "cert"))
                any_cert = 1;
        }
        JsonValue certs;
        Ctx cc = *c;
        cc.dry = 1;                         /* (no tasks added) */
        cc.days = window;
        if (any_cert && cn_on_path("openssl") &&
            capture(cmd_certs, &cc, v, c->argc, c->argv, &certs, &rc) == 0) {
            for (size_t i = 0; certs.type == JSON_ARRAY && i < certs.len; i++) {
                const JsonValue *o = &certs.items[i];
                const char *state = jstr(o, "state");
                if (strcmp(state, "EXPIRED") && strcmp(state, "soon"))
                    continue;
                const char *host = jstr(o, "host"), *rel = "";
                for (size_t k = 0; k < inv.len; k++)
                    if (!strcmp(jstr(&inv.items[k], "name"), host))
                        rel = jstr(&inv.items[k], "note");
                HRow *r = h_row(&rows, H_ENDING);
                h_kv(r, "what", "certificate");
                h_kv(r, "name", host);
                h_kv(r, "on", jstr(o, "target"));
                h_kv(r, "ends", jstr(o, "ends"));
                h_kv(r, "days", jstr(o, "days"));
                h_kv(r, "note", rel);
                Buf m = {0};
                buf_adds(&m, "- certificate on ");
                h_link(&m, s, rel, host);
                buf_adds(&m, " (");
                buf_adds(&m, jstr(o, "target"));
                buf_adds(&m, ") ");
                buf_adds(&m, !strcmp(state, "EXPIRED") ? "ended " : "ends ");
                buf_adds(&m, jstr(o, "ends"));
                if (*jstr(o, "days")) {
                    buf_adds(&m, !strcmp(state, "EXPIRED") ? " (" : " (in ");
                    buf_adds(&m, jstr(o, "days"));
                    buf_adds(&m, " days)");
                }
                r->md = buf_take(&m);
            }
            json_value_free(&certs);
        }
        for (size_t i = 0; i < nhosts; i++) {
            const JsonValue *o = &inv.items[i];
            const char *w = jstr(o, "warranty");
            long d = *w ? h_days(w) : 1L << 30;
            if (d > window)
                continue;
            char ds[24];
            snprintf(ds, sizeof ds, "%ld", d);
            HRow *r = h_row(&rows, H_ENDING);
            h_kv(r, "what", "warranty");
            h_kv(r, "name", jstr(o, "name"));
            h_kv(r, "on", jstr(o, "model"));
            h_kv(r, "ends", w);
            h_kv(r, "days", ds);
            h_kv(r, "note", jstr(o, "note"));
            Buf m = {0};
            buf_adds(&m, "- warranty of ");
            h_link(&m, s, jstr(o, "note"), jstr(o, "name"));
            buf_adds(&m, d < 0 ? " ended " : " ends ");
            buf_adds(&m, w);
            char left[40];
            snprintf(left, sizeof left, d < 0 ? " (%ld days ago)" : d == 1 ? " (tomorrow)" :
                     d == 0 ? " (today)" : " (in %ld days)", d < 0 ? -d : d);
            buf_adds(&m, left);
            r->md = buf_take(&m);
        }
        for (size_t i = 0; i < nhosts; i++) {
            const JsonValue *o = &inv.items[i];
            long idx = vault_find_rel(v, jstr(o, "note"));
            if (idx < 0)
                continue;
            StrVec what = {0};
            inv_changes_since(c, v, &v->notes[idx], since, &what);
            for (size_t k = 0; k < what.len; k++) {
                const char *name = jstr(o, "name");
                char see[400];
                if (!strcmp(what.items[k], "configuration"))
                    snprintf(see, sizeof see, "cnotes backup-diff %s", name);
                else
                    snprintf(see, sizeof see, "cnotes snapshot-diff %s %s", name,
                             what.items[k] + 9);
                HRow *r = h_row(&rows, H_CHANGED);
                h_kv(r, "name", name);
                h_kv(r, "what", what.items[k]);
                h_kv(r, "see", see);
                h_kv(r, "note", jstr(o, "note"));
                Buf m = {0};
                buf_adds(&m, "- ");
                h_link(&m, s, jstr(o, "note"), name);
                buf_adds(&m, ": ");
                buf_adds(&m, what.items[k]);
                buf_adds(&m, " (`");
                buf_adds(&m, see);
                buf_adds(&m, "`)");
                r->md = buf_take(&m);
            }
            sv_free(&what);
        }
    }
    if (have_inv)
        json_value_free(&inv);

    /* open tickets */
    JsonValue tickets;
    if (capture(cmd_tickets, c, v, 0, NULL, &tickets, &rc) == 0) {
        for (size_t i = 0; tickets.type == JSON_ARRAY && i < tickets.len; i++) {
            const JsonValue *o = &tickets.items[i];
            if (strcmp(jstr(o, "status"), "open"))
                continue;
            const JsonValue *e = json_object_get(o, "entries");
            const JsonValue *last = e && e->type == JSON_ARRAY && e->len ? &e->items[e->len - 1]
                                                                       : NULL;
            HRow *r = h_row(&rows, H_TICKETS);
            h_kv(r, "id", jstr(o, "id"));
            h_kv(r, "title", jstr(o, "title"));
            h_kv(r, "opened", jstr(o, "opened"));
            h_kv(r, "last", last ? jstr(last, "when") : "");
            h_kv(r, "last_entry", last ? jstr(last, "text") : "");
            h_kv(r, "note", jstr(o, "path"));
            Buf m = {0};
            buf_adds(&m, "- ");
            h_link(&m, s, jstr(o, "path"), jstr(o, "id"));
            if (*jstr(o, "title")) {
                buf_adds(&m, " ");
                buf_adds(&m, jstr(o, "title"));
            }
            buf_adds(&m, " (opened ");
            buf_adds(&m, jstr(o, "opened"));
            buf_adds(&m, ")");
            if (last) {
                buf_adds(&m, "; last, ");
                buf_adds(&m, jstr(last, "when"));
                buf_adds(&m, ": ");
                buf_adds(&m, jstr(last, "text"));
            }
            r->md = buf_take(&m);
        }
        json_value_free(&tickets);
    }

    /* tasks due today or before */
    TaskVec tv = {0};
    tasks_collect(v, s->template_folder, 0, &tv);
    int today = tasks_today(now);
    for (size_t i = 0; i < tv.len; i++) {
        const Task *t = &tv.items[i];
        if (!t->due || t->due > today || t->kind == TASK_ROUTINE)
            continue;
        const Note *n = &v->notes[t->note];
        char date[16], line[24];
        tasks_fmt_date(t->due, date);
        snprintf(line, sizeof line, "%zu", t->line);
        HRow *r = h_row(&rows, H_TASKS);
        h_kv(r, "text", t->text);
        h_kv(r, "due", date);
        h_kv(r, "note", n->rel);
        h_kv(r, "line", line);
        Buf m = {0};
        buf_adds(&m, "- ");
        buf_adds(&m, t->text);
        buf_adds(&m, t->due < today ? " (was due " : " (due today, ");
        buf_adds(&m, date);
        buf_adds(&m, ", ");
        h_link(&m, s, n->rel, n->title);
        buf_adds(&m, ")");
        r->md = buf_take(&m);
    }
    tasks_free(&tv);

    /* today's work log */
    TsEntries t = {0};
    ts_collect(c, v, now, now, &t);
    for (size_t i = 0; i < t.len; i++) {
        const TsEntry *e = &t.items[i];
        char mins[16];
        snprintf(mins, sizeof mins, "%d", e->minutes);
        HRow *r = h_row(&rows, H_LOG);
        h_kv(r, "time", e->time);
        h_kv(r, "minutes", mins);
        h_kv(r, "ticket", e->ticket);
        h_kv(r, "text", e->text);
        Buf m = {0};
        buf_adds(&m, "- ");
        buf_adds(&m, e->time);
        if (e->minutes > 0) {
            char d[40];
            wl_duration_str(e->minutes, d, sizeof d);
            buf_adds(&m, " (");
            buf_adds(&m, d);
            buf_adds(&m, ")");
        }
        buf_adds(&m, " ");
        if (e->ticket[0]) {
            char trel[400];
            snprintf(trel, sizeof trel, "%s%s%s", s->ticket_folder, s->ticket_folder[0] ? "/" : "",
                     e->ticket);
            h_link(&m, s, trel, e->ticket);
            buf_adds(&m, " ");
        }
        buf_adds(&m, e->text);
        r->md = buf_take(&m);
    }
    ts_free(&t);

    if (c->json) {
        printf("{\"made\":");
        json_put_str(stdout, made);
        for (int sec = 0; sec < H_COUNT; sec++) {
            printf(",\"%s\":[", H_KEY[sec]);
            int first = 1;
            for (size_t i = 0; i < rows.len; i++) {
                if (rows.items[i].sec != sec)
                    continue;
                printf("%s{", first ? "" : ",");
                first = 0;
                const StrVec *kv = &rows.items[i].kv;
                for (size_t k = 0; k + 1 < kv->len; k += 2) {
                    printf("%s\"%s\":", k ? "," : "", kv->items[k]);
                    json_put_str(stdout, kv->items[k + 1]);
                }
                printf("}");
            }
            printf("]");
        }
        printf("}\n");
        h_free(&rows);
        return 0;
    }
    Buf md = {0};
    for (int sec = 0; sec < H_COUNT; sec++) {
        size_t n = 0;
        for (size_t i = 0; i < rows.len; i++)
            n += rows.items[i].sec == sec;
        if (sec == H_DOWN && !nhosts)
            continue;                       /* (no hosts in the vault: no such section) */
        char head[120];
        snprintf(head, sizeof head, "### %s (%zu)\n\n", H_HEAD[sec], n);
        buf_adds(&md, head);
        for (size_t i = 0; i < rows.len; i++)
            if (rows.items[i].sec == sec) {
                buf_adds(&md, rows.items[i].md);
                buf_adds(&md, "\n");
            }
        if (!n) {
            buf_adds(&md, H_NONE[sec]);
            buf_adds(&md, "\n");
        }
        buf_adds(&md, "\n");
    }
    h_free(&rows);
    if (!c->save) {
        printf("## Handoff %s\n\n%s", made, md.s ? md.s : "");
        buf_free(&md);
        return 0;
    }
    char drel[512], err[400] = "";
    int created;
    if (ops_daily_note(v, s, now, drel, sizeof drel, &created, err, sizeof err) != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
        buf_free(&md);
        return 1;
    }
    char *path = ops_note_path(c->root, drel);
    char *text = read_file(path);
    char heading[40];
    snprintf(heading, sizeof heading, "Handoff %s", hm);
    while (md.len && md.s[md.len - 1] == '\n')
        md.s[--md.len] = '\0';
    char *with = hosts_add_visit(text ? text : "", heading, md.s ? md.s : "");
    int bad = write_file_atomic(path, with, strlen(with));
    if (bad)
        fprintf(stderr, "cnotes: cannot write %s.md\n", drel);
    else
        printf("the handoff is in today's note (%s), under ## %s\n", drel, heading);
    free(with);
    free(text);
    free(path);
    buf_free(&md);
    return bad ? 1 : 0;
}
