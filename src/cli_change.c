/*
 * Change records: cnotes change ID HOSTS... opens a change's note (plan,
 * steps, rollback, checks) and keeps each host's configuration and
 * snapshots first; cnotes change ID --close keeps them again and writes
 * what changed, as diffs, into the note. The audit trail a change board
 * asks for, from the backups and snapshots cnotes already keeps.
 */
#define _XOPEN_SOURCE 700
#include "cli.h"
#include "hosts.h"
#include "inventory.h"
#include "json.h"
#include "ops.h"
#include "props.h"
#include "worklog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DIFF_LINES 400                      /* a diff longer than this is cut, in the note */

static const char *prop1(const Note *n, const char *name)
{
    const Property *p = props_get(&n->props, name);
    return p && p->values.len ? p->values.items[0] : "";
}

static void change_rel(const Ctx *c, const char *id, char *out, size_t n)
{
    const char *f = c->set->change_folder;
    snprintf(out, n, "%s%s%s", f, f[0] ? "/" : "", id);
}

/* A line in today's ## Log: "change [[changes/ID|ID]] what". */
static void log_change(const Ctx *c, const Vault *v, const char *rel, const char *id,
                       const char *what)
{
    time_t now = cn_now();
    char drel[512], err[400];
    int created;
    if (ops_daily_note(v, c->set, now, drel, sizeof drel, &created, err, sizeof err) != 0)
        return;
    char *path = ops_note_path(c->root, drel);
    char *text = read_file(path);
    Buf entry = {0}, line = {0};
    buf_adds(&entry, "change ");
    if (c->set->markdown_links) {
        buf_adds(&entry, "[");
        buf_adds(&entry, id);
        buf_adds(&entry, "](<");
        buf_adds(&entry, rel);
        buf_adds(&entry, ".md>)");
    } else {
        buf_adds(&entry, "[[");
        buf_adds(&entry, rel);
        buf_adds(&entry, "|");
        buf_adds(&entry, id);
        buf_adds(&entry, "]]");
    }
    buf_adds(&entry, " ");
    buf_adds(&entry, what);
    wl_line(&line, now, 0, 0, entry.s);
    char *with = wl_add_line(text ? text : "", line.s);
    write_file_atomic(path, with, strlen(with));
    free(with);
    free(text);
    free(path);
    buf_free(&entry);
    buf_free(&line);
}

/* Runs backup on the hosts with a backup: profile, and snapshot on those
 * with snapshot:, as `cnotes backup` and `cnotes snapshot` would. */
static void keep_hosts(const Ctx *c, const Vault *v, const IdxVec *hosts)
{
    StrVec b = {0}, sn = {0};
    for (size_t i = 0; i < hosts->len; i++) {
        const Note *n = &v->notes[hosts->items[i]];
        if (*prop1(n, "backup"))
            sv_push(&b, xstrdup(n->title));
        if (*prop1(n, "snapshot"))
            sv_push(&sn, xstrdup(n->title));
    }
    Ctx cc = *c;
    cc.json = 0;
    cc.dry = 0;
    cc.command = NULL;
    if (b.len) {
        cc.argc = (int)b.len;
        cc.argv = b.items;
        cmd_backup(&cc, v);
    }
    if (sn.len) {
        cc.argc = (int)sn.len;
        cc.argv = sn.items;
        cmd_snapshot(&cc, v);
    }
    sv_free(&b);
    sv_free(&sn);
}

/* "- HOST WHAT: PATH" for each kept thing of each host, or "- HOST:
 * nothing kept (...)" */
static void kept_lines(const Ctx *c, const Vault *v, const IdxVec *hosts, Buf *out)
{
    for (size_t i = 0; i < hosts->len; i++) {
        const Note *n = &v->notes[hosts->items[i]];
        StrVec kinds = {0}, paths = {0};
        inv_kept_newest(c, v, n, &kinds, &paths);
        for (size_t k = 0; k < kinds.len; k++) {
            buf_adds(out, "- ");
            buf_adds(out, n->title);
            buf_adds(out, " ");
            buf_adds(out, kinds.items[k]);
            buf_adds(out, ": ");
            buf_adds(out, paths.items[k]);
            buf_adds(out, "\n");
        }
        if (!kinds.len) {
            buf_adds(out, "- ");
            buf_adds(out, n->title);
            buf_adds(out, ": nothing kept (give its note backup: or snapshot: to keep its "
                          "configuration or state)\n");
        }
        sv_free(&kinds);
        sv_free(&paths);
    }
}

/* The hosts the arguments name (names, folders, #tags), or none. */
static int pick_hosts(const Ctx *c, const Vault *v, char *const *names, size_t n, IdxVec *out)
{
    StrVec none = {0};
    inv_select(v, c->set->ssh_folder, names, n, out, &none);
    for (size_t i = 0; i < none.len; i++)
        fprintf(stderr, "cnotes: '%s' is not a host, folder or #tag in %s/\n", none.items[i],
                c->set->ssh_folder);
    int bad = none.len > 0;
    sv_free(&none);
    return bad ? -1 : 0;
}

static int change_open(const Ctx *c, const Vault *v, const char *id, const char *rel)
{
    IdxVec hosts = {0};
    if (c->argc < 2) {
        fprintf(stderr, "cnotes: change %s: which hosts? (cnotes change %s sw01 sw02, a "
                "folder, or #tag)\n", id, id);
        return 2;
    }
    if (pick_hosts(c, v, c->argv + 1, (size_t)c->argc - 1, &hosts) != 0 || !hosts.len) {
        free(hosts.items);
        return 2;
    }
    keep_hosts(c, v, &hosts);
    time_t now = cn_now();
    struct tm tm;
    char when[20];
    strftime(when, sizeof when, "%Y-%m-%d %H:%M", localtime_r(&now, &tm));
    Buf t = {0};
    buf_adds(&t, "---\nchange: ");
    buf_adds(&t, id);
    if (c->title) {
        buf_adds(&t, "\ntitle: \"");
        for (const char *p = c->title; *p; p++)
            if (*p != '"' && *p != '\n' && *p != '\\')
                buf_add(&t, p, 1);
        buf_adds(&t, "\"");
    }
    buf_adds(&t, "\nstatus: open\nopened: ");
    buf_adds(&t, when);
    buf_adds(&t, "\nhosts: [");
    for (size_t i = 0; i < hosts.len; i++) {
        buf_adds(&t, i ? ", " : "");
        buf_adds(&t, v->notes[hosts.items[i]].title);
    }
    buf_adds(&t, "]\ntags: [change]\n---\n# ");
    buf_adds(&t, id);
    if (c->title) {
        buf_adds(&t, " ");
        buf_adds(&t, c->title);
    }
    buf_adds(&t, "\n\nHosts: ");
    for (size_t i = 0; i < hosts.len; i++) {
        const Note *n = &v->notes[hosts.items[i]];
        char r[600];
        snprintf(r, sizeof r, "%s", n->rel);
        size_t rl = strlen(r);
        if (rl > 3 && !strcmp(r + rl - 3, ".md"))
            r[rl - 3] = '\0';
        buf_adds(&t, i ? ", " : "");
        buf_adds(&t, "[[");
        buf_adds(&t, r);
        buf_adds(&t, "|");
        buf_adds(&t, n->title);
        buf_adds(&t, "]]");
    }
    buf_adds(&t, "\n\n## Plan\n\nWhat changes, why, and when.\n\n"
                 "## Steps\n\n```sh\n\n```\n\n"
                 "## Rollback\n\n```sh\n\n```\n\n"
                 "## Checks\n\n- [ ] \n\n"
                 "## Before\n\n");
    buf_adds(&t, "Kept ");
    buf_adds(&t, when);
    buf_adds(&t, ":\n\n");
    kept_lines(c, v, &hosts, &t);
    char *path = ops_note_path(c->root, rel);
    int bad = ops_create_note(c->root, rel, t.s, NULL, 0) != 0;
    if (bad)
        fprintf(stderr, "cnotes: cannot write %s.md\n", rel);
    else {
        printf("opened %s (%zu host%s): write the plan in %s.md; cnotes change %s --close "
               "when it is done\n", id, hosts.len, hosts.len == 1 ? "" : "s", rel, id);
        log_change(c, v, rel, id, "opened");
    }
    free(path);
    buf_free(&t);
    free(hosts.items);
    return bad ? 1 : 0;
}

/* The "- HOST WHAT: PATH" lines under ## Before. */
static void before_lines(const char *text, StrVec *hosts, StrVec *kinds, StrVec *paths)
{
    const char *p = strstr(text, "\n## Before\n");
    if (!p)
        return;
    p += 11;
    while (*p && strncmp(p, "## ", 3) != 0) {
        const char *e = strchr(p, '\n');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        if (l > 2 && !strncmp(p, "- ", 2)) {
            char line[1200];
            snprintf(line, sizeof line, "%.*s", (int)(l - 2), p + 2);
            char *colon = strstr(line, ": ");
            char *sp = strchr(line, ' ');
            if (colon && sp && sp < colon && strncmp(colon + 2, "nothing kept", 12) != 0) {
                *colon = '\0';
                *sp = '\0';
                sv_push(hosts, xstrdup(line));
                sv_push(kinds, xstrdup(sp + 1));
                sv_push(paths, xstrdup(colon + 2));
            }
        }
        if (!e)
            break;
        p = e + 1;
    }
}

/* A kept version's file: vault-relative, under the hosts folder (a path
 * from the note's own text, so not trusted to stay there). */
static char *kept_path(const Ctx *c, const char *rel)
{
    const char *f = c->set->ssh_folder;
    size_t fl = strlen(f);
    if (strstr(rel, "..") || rel[0] == '/' || (fl && (strncmp(rel, f, fl) || rel[fl] != '/')))
        return NULL;
    Buf b = {0};
    buf_adds(&b, c->root);
    buf_adds(&b, "/");
    buf_adds(&b, rel);
    return buf_take(&b);
}

static char *set_fm(const char *text, const char *key, const char *value)
{
    return hosts_set_prop(text, key, value);
}

static int change_close(const Ctx *c, const Vault *v, const char *id, const char *rel)
{
    char *path = ops_note_path(c->root, rel);
    char *text = read_file(path);
    if (!text) {
        fprintf(stderr, "cnotes: no change %s (%s.md)\n", id, rel);
        free(path);
        return 2;
    }
    long idx = vault_find_rel(v, rel);
    const Property *hp = idx >= 0 ? props_get(&v->notes[idx].props, "hosts") : NULL;
    if (idx >= 0 && !strcmp(prop1(&v->notes[idx], "status"), "closed")) {
        fprintf(stderr, "cnotes: change %s is closed already\n", id);
        free(text);
        free(path);
        return 2;
    }
    IdxVec hosts = {0};                     /* (a host whose note is gone: said, and the
                                               others still kept and compared) */
    if (hp && hp->values.len)
        pick_hosts(c, v, hp->values.items, hp->values.len, &hosts);
    keep_hosts(c, v, &hosts);
    time_t now = cn_now();
    struct tm tm;
    char when[20];
    strftime(when, sizeof when, "%Y-%m-%d %H:%M", localtime_r(&now, &tm));

    StrVec bh = {0}, bk = {0}, bp = {0};
    before_lines(text, &bh, &bk, &bp);
    Buf after = {0}, diffs = {0};
    buf_adds(&after, "Kept ");
    buf_adds(&after, when);
    buf_adds(&after, ":\n\n");
    kept_lines(c, v, &hosts, &after);
    size_t changed = 0;
    for (size_t h = 0; h < hosts.len; h++) {
        const Note *n = &v->notes[hosts.items[h]];
        StrVec kinds = {0}, paths = {0};
        inv_kept_newest(c, v, n, &kinds, &paths);
        for (size_t k = 0; k < kinds.len; k++) {
            const char *old = NULL;
            for (size_t i = 0; i < bh.len; i++)
                if (!strcmp(bh.items[i], n->title) && !strcmp(bk.items[i], kinds.items[k]))
                    old = bp.items[i];
            char head[600];
            snprintf(head, sizeof head, "### %s %s\n\n", n->title, kinds.items[k]);
            buf_adds(&diffs, head);
            if (!old) {
                buf_adds(&diffs, "Nothing was kept before the change to compare with.\n\n");
                continue;
            }
            if (!strcmp(old, paths.items[k])) {
                buf_adds(&diffs, "No change.\n\n");
                continue;
            }
            char *pa = kept_path(c, old), *pb = kept_path(c, paths.items[k]);
            char *ta = pa ? read_file(pa) : NULL, *tb = pb ? read_file(pb) : NULL;
            int add = 0, rem = 0;
            char *d = ta && tb ? inv_diff(ta, tb, old, paths.items[k], 3, &add, &rem) : NULL;
            if (!d || !*d) {
                buf_adds(&diffs, ta && tb ? "No change.\n\n" : "A kept version is missing.\n\n");
            } else {
                changed++;
                char sum[120];
                snprintf(sum, sizeof sum, "%d line%s added, %d removed:\n\n```diff\n", add,
                         add == 1 ? "" : "s", rem);
                buf_adds(&diffs, sum);
                size_t lines = 0;
                const char *q = d;
                while (*q && lines < DIFF_LINES) {
                    const char *e = strchr(q, '\n');
                    size_t l = e ? (size_t)(e - q) + 1 : strlen(q);
                    if (l >= 3 && !strncmp(q, "```", 3))
                        buf_adds(&diffs, " ");   /* (a fence inside would end the block) */
                    buf_add(&diffs, q, l);
                    q += l;
                    lines++;
                }
                if (diffs.len && diffs.s[diffs.len - 1] != '\n')
                    buf_adds(&diffs, "\n");
                buf_adds(&diffs, "```\n\n");
                if (*q) {
                    char more[300];
                    snprintf(more, sizeof more, "(cut at %d lines: `cnotes %s %s` shows all)\n\n",
                             DIFF_LINES, !strcmp(kinds.items[k], "configuration") ?
                             "backup-diff" : "snapshot-diff", n->title);
                    buf_adds(&diffs, more);
                }
            }
            free(d);
            free(ta);
            free(tb);
            free(pa);
            free(pb);
        }
        sv_free(&kinds);
        sv_free(&paths);
    }
    if (!diffs.len)
        buf_adds(&diffs, "Nothing was kept for these hosts.\n");
    while (after.len && after.s[after.len - 1] == '\n')
        after.s[--after.len] = '\0';
    while (diffs.len && diffs.s[diffs.len - 1] == '\n')
        diffs.s[--diffs.len] = '\0';
    char *t1 = hosts_add_visit(text, "After", after.s);
    char *t2 = hosts_add_visit(t1, "What changed", diffs.s);
    char *t3 = set_fm(t2, "status", "closed");
    char *t4 = set_fm(t3, "closed", when);
    int bad = write_file_atomic(path, t4, strlen(t4)) != 0;
    if (bad) {
        fprintf(stderr, "cnotes: cannot write %s.md\n", rel);
    } else {
        printf("closed %s: %zu change%s found, in %s.md under ## What changed\n", id, changed,
               changed == 1 ? "" : "s", rel);
        char what[80];
        snprintf(what, sizeof what, "closed (%zu change%s)", changed, changed == 1 ? "" : "s");
        log_change(c, v, rel, id, what);
    }
    free(t1);
    free(t2);
    free(t3);
    free(t4);
    buf_free(&after);
    buf_free(&diffs);
    sv_free(&bh);
    sv_free(&bk);
    sv_free(&bp);
    free(hosts.items);
    free(text);
    free(path);
    return bad ? 1 : 0;
}

int cmd_change(const Ctx *c, const Vault *v)
{
    if (c->argc < 1) {
        fprintf(stderr, "usage: cnotes change ID HOSTS... [--title TEXT]   open: keep each "
                        "host's configuration and snapshots\n"
                        "       cnotes change ID --close                   keep them again; "
                        "what changed, into the note\n");
        return 2;
    }
    const char *id = c->argv[0];
    if (!wl_ticket_id_ok(id)) {
        fprintf(stderr, "cnotes: '%s' is not a change's id (letters, digits, . _ -; as "
                "CHG0012345)\n", id);
        return 2;
    }
    char rel[600];
    change_rel(c, id, rel, sizeof rel);
    if (c->close) {
        if (c->argc > 1) {
            fprintf(stderr, "cnotes: change %s --close takes its hosts from the note\n", id);
            return 2;
        }
        return change_close(c, v, id, rel);
    }
    long have = vault_find_rel(v, rel);
    if (have >= 0) {
        int closed = !strcmp(prop1(&v->notes[have], "status"), "closed");
        fprintf(stderr, "cnotes: change %s exists (%s.md, %s)%s\n", id, rel,
                closed ? "closed" : "open", closed ? ": give the new one another id" :
                "; --close ends it");
        return 2;
    }
    return change_open(c, v, id, rel);
}

int cmd_changes(const Ctx *c, const Vault *v)
{
    const char *f = c->set->change_folder;
    size_t fl = strlen(f);
    int shown = 0;
    if (c->json)
        printf("[");
    for (size_t i = 0; i < v->count; i++) {
        const Note *n = &v->notes[i];
        if (fl && (strncmp(n->rel, f, fl) != 0 || n->rel[fl] != '/'))
            continue;
        if (!*prop1(n, "change"))
            continue;
        const char *st = prop1(n, "status");
        if (!c->all && !strcmp(st, "closed"))
            continue;
        const Property *hp = props_get(&n->props, "hosts");
        Buf h = {0};
        for (size_t k = 0; hp && k < hp->values.len; k++) {
            buf_adds(&h, k ? ", " : "");
            buf_adds(&h, hp->values.items[k]);
        }
        if (c->json) {
            printf("%s{\"id\":", shown ? "," : "");
            json_put_str(stdout, prop1(n, "change"));
            printf(",\"title\":");
            json_put_str(stdout, prop1(n, "title"));
            printf(",\"status\":");
            json_put_str(stdout, st);
            printf(",\"opened\":");
            json_put_str(stdout, prop1(n, "opened"));
            printf(",\"closed\":");
            json_put_str(stdout, prop1(n, "closed"));
            printf(",\"hosts\":");
            json_put_str(stdout, h.s ? h.s : "");
            printf(",\"note\":");
            json_put_str(stdout, n->rel);
            printf("}");
        } else {
            printf("%-14s %-7s %-16s %-24s %s\n", prop1(n, "change"), st, prop1(n, "opened"),
                   h.s ? h.s : "", prop1(n, "title"));
        }
        buf_free(&h);
        shown++;
    }
    if (c->json)
        printf("]\n");
    else if (!shown)
        printf("no %schanges (cnotes change ID HOSTS... opens one)\n", c->all ? "" : "open ");
    return 0;
}
