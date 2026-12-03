/*
 * The help desk's commands: log (a timestamped line in today's note, and
 * in a ticket's), ticket (a ticket's note and its summary), tickets (the
 * open ones), snip (a canned reply with its blanks filled in).
 */
#include "cli.h"
#include "clip.h"
#include "hosts.h"
#include "json.h"
#include "ops.h"
#include "worklog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

static char *note_text(const Ctx *c, const char *rel)
{
    char *path = ops_note_path(c->root, rel);
    char *t = read_file(path);
    free(path);
    return t;
}

static int save_note(const Ctx *c, const char *rel, const char *text)
{
    char *path = ops_note_path(c->root, rel);
    int rc = write_file_atomic(path, text, strlen(text));
    free(path);
    if (rc != 0)
        fprintf(stderr, "cnotes: cannot write %s.md\n", rel);
    return rc;
}

/* The words from argv[from] on, with spaces between. */
static char *joined(const Ctx *c, int from)
{
    Buf b = {0};
    buf_add(&b, "", 0);
    for (int i = from; i < c->argc; i++) {
        if (i > from)
            buf_adds(&b, " ");
        buf_adds(&b, c->argv[i]);
    }
    return buf_take(&b);
}

/* A frontmatter value, as written (quotes taken off). */
static void fm_get(const char *text, const char *key, char *out, size_t n)
{
    out[0] = '\0';
    if (strncmp(text, "---\n", 4) != 0)
        return;
    size_t kl = strlen(key);
    for (const char *p = text + 4; *p && strncmp(p, "---", 3) != 0; ) {
        const char *e = strchr(p, '\n');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        if (l > kl && !strncmp(p, key, kl) && p[kl] == ':') {
            const char *v = p + kl + 1, *z = p + l;
            while (v < z && *v == ' ')
                v++;
            while (z > v && (z[-1] == ' ' || z[-1] == '\r'))
                z--;
            if (z - v >= 2 && (*v == '"' || *v == '\'') && z[-1] == *v)
                v++, z--;
            snprintf(out, n, "%.*s", (int)(z - v), v);
            return;
        }
        if (!e)
            break;
        p = e + 1;
    }
}

static void ticket_rel(const Ctx *c, const char *id, char *out, size_t n)
{
    snprintf(out, n, "%s%s%s", c->set->ticket_folder, c->set->ticket_folder[0] ? "/" : "", id);
}

/* The ticket's title: what its heading says after "ID: ". */
static void ticket_title(const char *text, const char *id, char *out, size_t n)
{
    out[0] = '\0';
    const char *h = strstr(text, "\n# ");
    if (!h)
        return;
    h += 3;
    size_t il = strlen(id);
    if (!strncmp(h, id, il) && h[il] == ':')
        h += il + 1;
    else if (!strncmp(h, id, il) && (h[il] == '\n' || !h[il]))
        return;
    while (*h == ' ')
        h++;
    snprintf(out, n, "%.*s", (int)strcspn(h, "\n"), h);
}

static void now_str(time_t t, char *out, size_t n)
{
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(out, n, "%Y-%m-%dT%H:%M", &tm);
}

/* Makes the ticket's note if it is not there. 1: made; 0: there; -1. */
static int ensure_ticket(const Ctx *c, const char *id, const char *title, time_t now, char *rel,
                         size_t reln)
{
    ticket_rel(c, id, rel, reln);
    char *path = ops_note_path(c->root, rel);
    int there = access(path, F_OK) == 0;
    free(path);
    if (there)
        return 0;
    char *t = wl_ticket_note(id, title, now);
    char err[400];
    int rc = ops_create_note(c->root, rel, t, err, sizeof err);
    free(t);
    if (rc != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
        return -1;
    }
    return 1;
}

/* Sets the ticket's status (and closed:) in its text. Caller frees. */
static char *set_status(const char *text, int close, time_t now)
{
    char when[40];
    now_str(now, when, sizeof when);
    char *a = hosts_set_prop(text, "status", close ? "closed" : "open");
    char *b = hosts_set_prop(a, "closed", close ? when : "");
    free(a);
    return b;
}

/* Copies, or says why it could not. 0 when it went somewhere. */
static int to_clipboard(const Ctx *c, const char *text, const char *what)
{
    const char *via;
    if (cn_clip_copy(c->set, text, &via) == 0) {
        fprintf(stderr, "copied %s (via %s)\n", what, via);
        return 0;
    }
    if (!c->set->clipboard[0] && isatty(1)) {
        Buf e = {0};                        /* the terminal's own clipboard */
        cn_clip_osc52(text, &e);
        fwrite(e.s, 1, e.len, stdout);
        fflush(stdout);
        buf_free(&e);
        fprintf(stderr, "copied %s (via the terminal; if pasting gives nothing, install "
                        "wl-clipboard or xclip, or set clipboard in the settings)\n", what);
        return 0;
    }
    fprintf(stderr, "cnotes: no clipboard here: install wl-clipboard or xclip, or set "
                    "clipboard in the settings (or leave out --copy)\n");
    return -1;
}

/* --- log ------------------------------------------------------------------ */

int cmd_log(const Ctx *c, const Vault *v)
{
    if (c->argc < 1 && !c->close) {
        fprintf(stderr, "cnotes log TEXT [--ticket ID] [--spent 20m] [--close]\n"
                        "  cnotes log \"called Ann: the printer is offline\"\n"
                        "  cnotes log --ticket 4521 --spent 20m \"replaced the toner\"\n");
        return 2;
    }
    if (c->close && !c->ticket) {
        fprintf(stderr, "cnotes: --close closes a ticket: give --ticket ID\n");
        return 2;
    }
    char *text = joined(c, 0);
    if (c->close) {
        char *t = xstrdup(text[0] ? text : "");
        free(text);
        Buf b = {0};
        buf_adds(&b, "closed");
        if (t[0]) {
            buf_adds(&b, ": ");
            buf_adds(&b, t);
        }
        free(t);
        text = buf_take(&b);
    }
    time_t now = cn_now();
    int rc = 0;
    char trel[600] = "";
    if (c->ticket) {
        int made = ensure_ticket(c, c->ticket, NULL, now, trel, sizeof trel);
        if (made < 0) {
            free(text);
            return 1;
        }
        char *t = note_text(c, trel);
        Buf line = {0};
        wl_line(&line, now, 1, c->spent, text);
        char *with = wl_add_line(t ? t : "", line.s);
        if (c->close) {
            char *closed = set_status(with, 1, now);
            free(with);
            with = closed;
        }
        rc |= save_note(c, trel, with);
        free(with);
        free(t);
        buf_free(&line);
    }
    char drel[512], err[400] = "";
    int created;
    if (ops_daily_note(v, c->set, now, drel, sizeof drel, &created, err, sizeof err) != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
        free(text);
        return 1;
    }
    char *d = note_text(c, drel);
    Buf entry = {0};
    if (c->ticket) {                        /* the day's note links the ticket */
        if (c->set->markdown_links) {
            buf_adds(&entry, "[");
            buf_adds(&entry, c->ticket);
            buf_adds(&entry, "](<");
            buf_adds(&entry, trel);
            buf_adds(&entry, ".md>) ");
        } else {
            buf_adds(&entry, "[[");
            buf_adds(&entry, trel);
            buf_adds(&entry, "|");
            buf_adds(&entry, c->ticket);
            buf_adds(&entry, "]] ");
        }
    }
    buf_adds(&entry, text);
    Buf line = {0};
    wl_line(&line, now, 0, c->spent, entry.s);
    char *with = wl_add_line(d ? d : "", line.s);
    rc |= save_note(c, drel, with);
    free(with);
    free(d);
    buf_free(&line);
    buf_free(&entry);
    free(text);
    if (rc)
        return 1;
    if (c->json) {
        printf("{\"daily\":");
        json_put_str(stdout, drel);
        printf(",\"ticket\":");
        if (c->ticket)
            json_put_str(stdout, trel);
        else
            printf("null");
        printf("}\n");
    } else if (c->ticket) {
        printf("logged in %s and %s%s\n", trel, drel, c->close ? "; the ticket is closed" : "");
    } else {
        printf("logged in %s\n", drel);
    }
    return 0;
}

/* --- ticket, tickets ------------------------------------------------------ */

typedef struct {
    char id[80], title[300], status[20], opened[40], closed[40];
    int minutes;
    WlEntries e;
} Ticket;

static void ticket_read(const char *text, const char *id, Ticket *t)
{
    memset(t, 0, sizeof *t);
    snprintf(t->id, sizeof t->id, "%s", id);
    ticket_title(text, id, t->title, sizeof t->title);
    fm_get(text, "status", t->status, sizeof t->status);
    if (!t->status[0])
        snprintf(t->status, sizeof t->status, "open");
    fm_get(text, "opened", t->opened, sizeof t->opened);
    fm_get(text, "closed", t->closed, sizeof t->closed);
    for (char *p = t->opened; *p; p++)
        if (*p == 'T')
            *p = ' ';
    for (char *p = t->closed; *p; p++)
        if (*p == 'T')
            *p = ' ';
    wl_entries(text, &t->e);
    for (size_t i = 0; i < t->e.len; i++)
        t->minutes += t->e.items[i].minutes;
}

static void ticket_json(const Ticket *t, const char *rel)
{
    printf("{\"id\":");
    json_put_str(stdout, t->id);
    printf(",\"title\":");
    json_put_str(stdout, t->title);
    printf(",\"status\":");
    json_put_str(stdout, t->status);
    printf(",\"opened\":");
    json_put_str(stdout, t->opened);
    printf(",\"closed\":");
    if (t->closed[0])
        json_put_str(stdout, t->closed);
    else
        printf("null");
    printf(",\"minutes\":%d,\"path\":", t->minutes);
    json_put_str(stdout, rel);
    printf(",\"entries\":[");
    for (size_t i = 0; i < t->e.len; i++) {
        printf("%s{\"when\":", i ? "," : "");
        json_put_str(stdout, t->e.items[i].when);
        printf(",\"minutes\":%d,\"text\":", t->e.items[i].minutes);
        json_put_str(stdout, t->e.items[i].text);
        printf("}");
    }
    printf("]}");
}

/* The summary, as pasted into a ticketing system. */
static void ticket_summary(const Ticket *t, Buf *out)
{
    char spent[40] = "";
    if (t->minutes)
        wl_duration_str(t->minutes, spent, sizeof spent);
    buf_adds(out, "Ticket ");
    buf_adds(out, t->id);
    if (t->title[0]) {
        buf_adds(out, ": ");
        buf_adds(out, t->title);
    }
    buf_adds(out, "\nStatus: ");
    buf_adds(out, t->status);
    if (t->opened[0]) {
        buf_adds(out, " \xC2\xB7 opened ");
        buf_adds(out, t->opened);
    }
    if (t->closed[0]) {
        buf_adds(out, " \xC2\xB7 closed ");
        buf_adds(out, t->closed);
    }
    char n[80];
    snprintf(n, sizeof n, " \xC2\xB7 %zu entr%s", t->e.len, t->e.len == 1 ? "y" : "ies");
    buf_adds(out, n);
    if (spent[0]) {
        buf_adds(out, " \xC2\xB7 ");
        buf_adds(out, spent);
        buf_adds(out, " logged");
    }
    buf_adds(out, "\n");
    if (t->e.len)
        buf_adds(out, "\n");
    for (size_t i = 0; i < t->e.len; i++) {
        const WlEntry *e = &t->e.items[i];
        buf_adds(out, e->when[0] ? e->when : "?");
        buf_adds(out, "  ");
        if (e->minutes) {
            char d[40];
            wl_duration_str(e->minutes, d, sizeof d);
            buf_adds(out, "(");
            buf_adds(out, d);
            buf_adds(out, ") ");
        }
        buf_adds(out, e->text);
        buf_adds(out, "\n");
    }
}

int cmd_ticket(const Ctx *c, const Vault *v)
{
    (void)v;
    if (c->argc < 1) {
        fprintf(stderr, "cnotes ticket ID [TITLE] [--copy] [--close] [--reopen]\n"
                        "  cnotes ticket 4521 Printer in B12   (made if it is new)\n"
                        "  cnotes ticket 4521 --copy            (its summary, to paste)\n");
        return 2;
    }
    const char *id = c->argv[0];
    if (!wl_ticket_id_ok(id)) {
        fprintf(stderr, "cnotes: '%s' is not a ticket id (letters, digits, . _ -)\n", id);
        return 2;
    }
    if (c->close && c->reopen) {
        fprintf(stderr, "cnotes: --close or --reopen, not both\n");
        return 2;
    }
    time_t now = cn_now();
    char rel[600];
    char *title = joined(c, 1);
    int made;
    if (c->close || c->reopen) {
        ticket_rel(c, id, rel, sizeof rel);
        char *path = ops_note_path(c->root, rel);
        made = access(path, F_OK) == 0 ? 0 : -2;
        free(path);
        if (made == -2) {
            fprintf(stderr, "cnotes: there is no ticket %s (in %s/)\n", id,
                    c->set->ticket_folder);
            free(title);
            return 1;
        }
    } else {
        made = ensure_ticket(c, id, title, now, rel, sizeof rel);
    }
    free(title);
    if (made < 0)
        return 1;
    char *text = note_text(c, rel);
    if (!text) {
        fprintf(stderr, "cnotes: cannot read %s.md\n", rel);
        return 1;
    }
    if (c->close || c->reopen) {
        Buf line = {0};
        wl_line(&line, now, 1, 0, c->close ? "closed" : "reopened");
        char *with = wl_add_line(text, line.s);
        char *st = set_status(with, c->close, now);
        free(with);
        free(text);
        buf_free(&line);
        text = st;
        if (save_note(c, rel, text) != 0) {
            free(text);
            return 1;
        }
    }
    Ticket t;
    ticket_read(text, id, &t);
    free(text);
    int rc = 0;
    if (c->json) {
        ticket_json(&t, rel);
        printf("\n");
    } else {
        Buf s = {0};
        ticket_summary(&t, &s);
        if (made == 1)
            fprintf(stderr, "made %s.md\n", rel);
        if (c->copy) {
            char what[120];
            snprintf(what, sizeof what, "the summary of ticket %s", id);
            rc = to_clipboard(c, s.s, what) ? 1 : 0;
        } else {
            fputs(s.s, stdout);
        }
        buf_free(&s);
    }
    wl_entries_free(&t.e);
    return rc;
}

int cmd_tickets(const Ctx *c, const Vault *v)
{
    if (c->argc) {
        fprintf(stderr, "cnotes: tickets takes no arguments (--all: closed ones too)\n");
        return 2;
    }
    const char *f = c->set->ticket_folder;
    size_t fl = strlen(f);
    int shown = 0;
    if (c->json)
        printf("[");
    for (size_t i = 0; i < v->count; i++) {
        const Note *n = &v->notes[i];
        if (fl && (strncmp(n->rel, f, fl) != 0 || n->rel[fl] != '/'))
            continue;
        const char *id = n->rel + (fl ? fl + 1 : 0);
        if (strchr(id, '/') || !wl_ticket_id_ok(id))
            continue;
        Ticket t;
        ticket_read(n->text, id, &t);
        if (!c->all && !strcasecmp(t.status, "closed")) {
            wl_entries_free(&t.e);
            continue;
        }
        if (c->json) {
            if (shown)
                printf(",");
            ticket_json(&t, n->rel);
        } else {
            char spent[40] = "";
            if (t.minutes)
                wl_duration_str(t.minutes, spent, sizeof spent);
            printf("%-14s %-7s %-17s %3zu  %-12s %s\n", t.id, t.status,
                   t.opened[0] ? t.opened : "-", t.e.len, spent[0] ? spent : "-", t.title);
        }
        shown++;
        wl_entries_free(&t.e);
    }
    if (c->json)
        printf("]\n");
    else if (!shown)
        printf("no %stickets in %s/ (cnotes ticket ID TITLE makes one)\n", c->all ? "" : "open ",
               f);
    return 0;
}

/* --- snip ------------------------------------------------------------------ */

/* The snippet called `name` (its title, or its path in the folder), or -1. */
static long find_snippet(const Ctx *c, const Vault *v, const char *name)
{
    const char *f = c->set->snippet_folder;
    size_t fl = strlen(f);
    for (size_t i = 0; i < v->count; i++) {
        const Note *n = &v->notes[i];
        if (fl && (strncmp(n->rel, f, fl) != 0 || n->rel[fl] != '/'))
            continue;
        const char *in = n->rel + (fl ? fl + 1 : 0);
        if (!strcasecmp(in, name) || !strcasecmp(n->title, name))
            return (long)i;
    }
    return -1;
}

/* A line typed at the terminal, for a blank. */
static char *ask(const char *blank)
{
    fprintf(stderr, "%s: ", blank);
    fflush(stderr);
    char buf[2000];
    if (!fgets(buf, sizeof buf, stdin))
        return NULL;
    buf[strcspn(buf, "\r\n")] = '\0';
    return xstrdup(buf);
}

int cmd_snip(const Ctx *c, const Vault *v)
{
    const char *f = c->set->snippet_folder;
    size_t fl = strlen(f);
    if (c->argc == 0) {                     /* the list */
        int shown = 0;
        if (c->json)
            printf("[");
        for (size_t i = 0; i < v->count; i++) {
            const Note *n = &v->notes[i];
            if (fl && (strncmp(n->rel, f, fl) != 0 || n->rel[fl] != '/'))
                continue;
            StrVec b = {0};
            snip_blanks(n->text + n->body_off, &b);
            if (c->json) {
                printf("%s{\"name\":", shown ? "," : "");
                json_put_str(stdout, n->rel + (fl ? fl + 1 : 0));
                printf(",\"blanks\":[");
                for (size_t k = 0; k < b.len; k++) {
                    if (k)
                        printf(",");
                    json_put_str(stdout, b.items[k]);
                }
                printf("]}");
            } else {
                printf("%-28s", n->rel + (fl ? fl + 1 : 0));
                for (size_t k = 0; k < b.len; k++)
                    printf(" %s=", b.items[k]);
                printf("\n");
            }
            sv_free(&b);
            shown++;
        }
        if (c->json)
            printf("]\n");
        else if (!shown)
            printf("no snippets yet: a note in %s/ is one; {{name}} in it is a blank to fill "
                   "(cnotes snip NAME name=...)\n", f);
        return 0;
    }
    int words = 1;                          /* the name: the words before a BLANK=TEXT */
    while (words < c->argc && !strchr(c->argv[words], '='))
        words++;
    Buf nb = {0};
    for (int k = 0; k < words; k++) {
        if (k)
            buf_adds(&nb, " ");
        buf_adds(&nb, c->argv[k]);
    }
    char *name = buf_take(&nb);
    long i = find_snippet(c, v, name);
    if (i < 0) {
        fprintf(stderr, "cnotes: no snippet '%s' in %s/ (cnotes snip lists them)\n", name, f);
        free(name);
        return 1;
    }
    free(name);
    const Note *n = &v->notes[i];
    StrVec names = {0}, values = {0}, missing = {0};
    for (int k = words; k < c->argc; k++) {
        const char *eq = strchr(c->argv[k], '=');
        if (!eq || eq == c->argv[k]) {
            fprintf(stderr, "cnotes: '%s' is not BLANK=TEXT (user=jdoe)\n", c->argv[k]);
            sv_free(&names);
            sv_free(&values);
            return 2;
        }
        sv_push(&names, xstrndup(c->argv[k], (size_t)(eq - c->argv[k])));
        sv_push(&values, xstrdup(eq + 1));
    }
    const char *body = n->text + n->body_off;
    while (*body == '\n' || *body == '\r')
        body++;
    char *out = snip_fill(body, &names, &values, n->title, cn_now(), c->set, &missing);
    if (missing.len && isatty(0) && isatty(2)) {    /* ask for what was not given */
        for (size_t k = 0; k < missing.len; k++) {
            char *a = ask(missing.items[k]);
            if (!a)
                break;
            sv_push(&names, xstrdup(missing.items[k]));
            sv_push(&values, a);
        }
        free(out);
        sv_free(&missing);
        out = snip_fill(body, &names, &values, n->title, cn_now(), c->set, &missing);
    }
    int rc = 0;
    if (missing.len) {
        fprintf(stderr, "cnotes: the snippet needs");
        for (size_t k = 0; k < missing.len; k++)
            fprintf(stderr, "%s %s=...", k ? "," : "", missing.items[k]);
        fprintf(stderr, "\n");
        rc = 2;
    } else if (c->json) {
        printf("{\"name\":");
        json_put_str(stdout, n->rel + (fl ? fl + 1 : 0));
        printf(",\"text\":");
        json_put_str(stdout, out);
        printf("}\n");
    } else if (c->copy) {
        char what[300];
        snprintf(what, sizeof what, "the snippet %s", n->title);
        rc = to_clipboard(c, out, what) ? 1 : 0;
    } else {
        fputs(out, stdout);
        if (out[0] && out[strlen(out) - 1] != '\n')
            putchar('\n');
    }
    free(out);
    sv_free(&names);
    sv_free(&values);
    sv_free(&missing);
    return rc;
}
