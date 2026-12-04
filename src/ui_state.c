/*
 * The terminal UI's state: which notes are listed and selected, what the
 * preview shows, the trash view, reloading (by hand and when files change).
 */
#define _XOPEN_SOURCE 700         /* POSIX and X/Open (wcwidth) */
#include "ui_app.h"
#include "inventory.h"

#include "hosts.h"
#include "props.h"

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "search.h"

void layout(int rows, int cols, Layout *l)
{
    l->lw = cols / 3;
    if (l->lw < 20) l->lw = 20;
    if (l->lw > 36) l->lw = 36;
    l->rx = l->lw + 1;
    l->rw = cols - l->rx;
    l->bh = (rows - 1) / 3;
    if (l->bh < 5) l->bh = 5;
    if (l->bh > 9) l->bh = 9;
    l->pv_h = rows - 3 - l->bh;
    l->pv_w = l->rw - 2;
}

const Note *current(const App *a)
{
    if (a->view.len == 0)
        return NULL;
    return &a->vault.notes[a->view.items[a->sel]];
}

static int text_query(const App *a)
{
    return a->query[0] && search_text_terms(a->query, NULL) > 0;
}

void refilter(App *a)
{
    a->view.len = 0;
    a->viewhits.len = 0;
    search_notes(&a->vault, a->query, &a->view);
    if (a->hide_prefix) {                   /* (the tutorial: its practice notes only) */
        size_t k = 0, pl = strlen(a->hide_prefix);
        for (size_t i = 0; i < a->view.len; i++)
            if (strncmp(a->vault.notes[a->view.items[i]].rel, a->hide_prefix, pl) != 0)
                a->view.items[k++] = a->view.items[i];
        a->view.len = k;
    }
    if (text_query(a)) {
        IdxVec h = {0};
        for (size_t i = 0; i < a->view.len; i++) {
            h.len = 0;
            search_hits(a->vault.notes[a->view.items[i]].text, a->query, &h);
            iv_push(&a->viewhits, h.len / 2);
        }
        iv_free(&h);
    }
    if (a->sel >= a->view.len)
        a->sel = a->view.len ? a->view.len - 1 : 0;
}

/* The width the preview's tables are laid out for: the preview's, less the
 * line numbers (as wide as the note's last line number needs). */
static int table_width(const App *a, const Note *n)
{
    int rows, cols;
    screen_size(&rows, &cols);
    if (zoomed(a))
        return cols;
    Layout L;
    layout(rows, cols, &L);
    int w = L.pv_w;
    if (a->numbers) {
        size_t lines = 0;
        const char *t = n->text;
        for (const char *p = t; *p; p++)
            lines += *p == '\n';
        if (*t && t[strlen(t) - 1] != '\n')
            lines++;
        int d = 2;                          /* digits, and a space */
        for (; lines >= 10; lines /= 10)
            d++;
        w -= d;
    }
    return w;
}

/* The preview text: the properties (as a table, or as written, or not at
 * all, per the setting), then the note with its embeds filled in, and its
 * tables laid out for the width. */
static void build_display(App *a, const Note *n)
{
    Buf head = {0}, body = {0};
    if (a->set->props_mode == PROPS_SOURCE && n->body_off) {
        buf_add(&head, n->text, n->body_off);
    } else if (a->set->props_mode == PROPS_VISIBLE && n->props.len) {
        int w = 0;
        for (size_t k = 0; k < n->props.len; k++) {
            int c = ulen(n->props.items[k].name);
            if (c > w)
                w = c;
        }
        if (w > 18)
            w = 18;
        for (size_t k = 0; k < n->props.len; k++) {
            const Property *p = &n->props.items[k];
            int declared = vault_prop_type(&a->vault, p->name);
            int kind = declared >= 0 && p->kind != PROP_NULL && p->kind != PROP_OTHER ? declared
                                                                                    : p->kind;
            buf_add(&head, (char[]){ PROP_ROW }, 1);
            buf_adds(&head, p->name);
            for (int c = ulen(p->name); c < w; c++)
                buf_adds(&head, " ");
            buf_add(&head, (char[]){ PROP_NAME_END }, 1);
            buf_adds(&head, "  ");
            if (kind == PROP_CHECKBOX && p->values.len) {
                buf_adds(&head, strcmp(p->values.items[0], "true") == 0 ? "\xE2\x98\x91" : "\xE2\x98\x90");
            } else if (p->kind == PROP_NULL) {
                buf_adds(&head, "\xE2\x80\x94");                /* an em dash: empty */
            } else if (p->kind == PROP_OTHER) {
                buf_adds(&head, "(nested; see the file)");
            } else {
                int tags = str_ieq(p->name, "tags");
                for (size_t j = 0; j < p->values.len; j++) {
                    buf_adds(&head, j ? (tags ? " " : ", ") : "");
                    if (tags && p->values.items[j][0] != '#')
                        buf_adds(&head, "#");
                    for (const char *s = p->values.items[j]; *s; s++)
                        buf_add(&head, *s == '\n' ? " " : s, 1);
                }
            }
            buf_adds(&head, "\n");
        }
        buf_adds(&head, "\n");
    }
    links_expand(&a->vault, a->view.items[a->sel], &body, &a->dmap);
    a->disp_w = table_width(a, n);
    a->disp_tables = mdtable_layout(&body, &a->dmap, a->disp_w);
    for (size_t k = 1; k < a->dmap.len; k += 2)
        a->dmap.items[k] += head.len;       /* the table comes first */
    buf_add(&a->disp, head.s ? head.s : "", head.len);
    buf_add(&a->disp, body.s ? body.s : "", body.len);

    /* the file line of each preview line: a property row has its property's
     * line, the raw frontmatter its own, embedded text none */
    a->lnum.len = 0;
    if (a->set->props_mode == PROPS_SOURCE && n->body_off) {
        size_t l = 1;
        for (const char *p = head.s; p && *p; p++)
            if (*p == '\n')
                iv_push(&a->lnum, l++);
    } else if (head.len) {
        for (size_t k = 0; k < n->props.len; k++)
            iv_push(&a->lnum, n->props.items[k].line);
        iv_push(&a->lnum, 0);               /* the blank line after the table */
    }
    size_t pair = 0, raw_line = 1;
    const char *rp = n->text;
    for (const char *p = a->disp.s + head.len; *p; ) {
        size_t off = (size_t)(p - a->disp.s), num = 0;
        while (pair + 1 < a->dmap.len && a->dmap.items[pair + 1] < off)
            pair += 2;
        if (pair + 1 < a->dmap.len && a->dmap.items[pair + 1] == off) {
            const char *to = n->text + a->dmap.items[pair];
            for (; rp < to; rp++)
                raw_line += *rp == '\n';
            num = raw_line;
        }
        iv_push(&a->lnum, num);
        const char *e = strchr(p, '\n');
        if (!e)
            break;
        p = e + 1;
    }
    /* a table's borders and wrapped lines: the line of the row they belong
     * to (the top border, the header's), for y and :N; the gutter shows a
     * number only where it changes */
    size_t k = 0;
    int prev_table = 0;
    for (const char *p = a->disp.s; k < a->lnum.len; k++) {
        int table = *p == MDT_ROW || *p == MDT_HEAD;
        if (table && !a->lnum.items[k]) {
            if (prev_table && k)
                a->lnum.items[k] = a->lnum.items[k - 1];
            else
                for (size_t j = k + 1; j < a->lnum.len && !a->lnum.items[k]; j++)
                    a->lnum.items[k] = a->lnum.items[j];
        }
        prev_table = table;
        const char *e = strchr(p, '\n');
        if (!e)
            break;
        p = e + 1;
    }
    buf_free(&head);
    buf_free(&body);
}

/* Recomputes everything that depends on which note is selected. */
void recompute(App *a)
{
    a->back.len = 0;
    a->ment.len = 0;
    a->hits.len = 0;
    a->bsel = a->lsel = a->pscroll = 0;
    a->cur = 0;
    a->selecting = 0;
    a->kept.len = 0;
    a->scroll_to_hit = 0;
    buf_free(&a->disp);
    a->dmap.len = 0;
    sv_free(&a->urls);
    const Note *n = current(a);
    if (!n)
        return;
    links_urls(n->text, &a->urls);
    links_backlinks(&a->vault, a->view.items[a->sel], &a->back);
    a->ment_due = 1;                        /* found when the keys pause: they scan */
    build_display(a, n);                    /* every note, the slowest step here */
    if (text_query(a)) {
        search_hits(a->disp.s, a->query, &a->hits);
        a->scroll_to_hit = a->hits.len > 0;
    }
}

void display_refit(App *a)
{
    const Note *n = current(a);
    if (!n || !a->disp_tables || a->trashview || table_width(a, n) == a->disp_w)
        return;
    size_t cur = a->cur;
    buf_free(&a->disp);
    a->dmap.len = 0;
    build_display(a, n);
    size_t lines = line_count(a->disp.s ? a->disp.s : "");
    a->cur = cur < lines ? cur : lines ? lines - 1 : 0;
    if (text_query(a)) {
        a->hits.len = 0;
        search_hits(a->disp.s, a->query, &a->hits);
    }
    scroll_rows(a, 0);                      /* (in range for the new rows) */
}

/* The unlinked mentions of the selected note, if not found yet. recompute
 * leaves them until the keys pause (or something needs them), so moving
 * through a large vault stays quick. */
void ensure_mentions(App *a)
{
    if (!a->ment_due)
        return;
    a->ment_due = 0;
    a->ment.len = 0;
    if (current(a) && !a->trashview)
        links_mentions(&a->vault, a->view.items[a->sel], &a->ment);
}

long find_in_view(const App *a, size_t note_idx)
{
    for (size_t i = 0; i < a->view.len; i++)
        if (a->view.items[i] == note_idx)
            return (long)i;
    return -1;
}

void select_note(App *a, size_t note_idx)
{
    long pos = find_in_view(a, note_idx);
    if (pos < 0) {                  /* hidden by the filter: drop the filter */
        a->query[0] = '\0';
        refilter(a);
        pos = find_in_view(a, note_idx);
    }
    if (pos < 0 && a->hide_prefix) {        /* a note the tutorial left out: show them all */
        a->hide_prefix = NULL;
        refilter(a);
        pos = find_in_view(a, note_idx);
    }
    a->sel = pos < 0 ? 0 : (size_t)pos;
    recompute(a);
}

const TrashItem *trash_cur(const App *a)
{
    return a->trashview && a->trsel < a->trash.len ? &a->trash.items[a->trsel] : NULL;
}

/* Reads the selected deleted note for the preview. */
void trash_load(App *a)
{
    buf_free(&a->trashtext);
    a->pscroll = 0;
    a->cur = 0;
    a->selecting = 0;
    a->kept.len = 0;
    const TrashItem *t = trash_cur(a);
    if (!t)
        return;
    Buf rel = {0};
    buf_adds(&rel, ".trash/");
    buf_adds(&rel, t->rel);
    char *path = ops_note_path(a->root, rel.s);
    char *text = read_file(path);
    if (text)
        buf_adds(&a->trashtext, text);
    free(text);
    free(path);
    buf_free(&rel);
}

void trash_refresh(App *a)
{
    trash_free(&a->trash);
    ops_trash_list(a->root, &a->trash);
    if (a->trsel >= a->trash.len)
        a->trsel = a->trash.len ? a->trash.len - 1 : 0;
    trash_load(a);
}

/* "just now", "5 min ago", "3 h ago", "yesterday", or the date */
void age_of(long long when, char *buf, size_t n)
{
    long long d = (long long)cn_now() - when;
    if (d < 60) {
        snprintf(buf, n, "just now");
    } else if (d < 3600) {
        snprintf(buf, n, "%lld min ago", d / 60);
    } else if (d < 86400) {
        snprintf(buf, n, "%lld h ago", d / 3600);
    } else if (d < 2 * 86400) {
        snprintf(buf, n, "yesterday");
    } else {
        time_t t = (time_t)when;
        struct tm tm;
        localtime_r(&t, &tm);
        strftime(buf, n, "%Y-%m-%d", &tm);
    }
}

/* Re-reads the vault and tries to keep `keep` (a path in the vault, or a
 * name) selected. */
void reload(App *a, const char *keep)
{
    char *want = keep ? xstrdup(keep) : NULL;

    vault_free(&a->vault);
    if (vault_load(&a->vault, a->root) != 0)
        snprintf(a->msg, sizeof a->msg, "cannot reopen vault '%s'", a->root);
    else if (a->vault.recovered)
        snprintf(a->msg, sizeof a->msg, "finished a change that was interrupted (%zu file%s)",
                 a->vault.recovered, a->vault.recovered == 1 ? "" : "s");
    links_add_date_links(&a->vault, a->set->daily_folder, a->set->daily_format);
    vault_exclude(&a->vault, a->set->exclude);
    if (a->trashview)
        trash_refresh(a);

    sv_free(&a->tagnames);
    iv_free(&a->tagcounts);
    vault_tags(&a->vault, &a->tagnames, &a->tagcounts);
    sv_free(&a->propnames);
    iv_free(&a->propcounts);
    iv_free(&a->propkinds);
    vault_props(&a->vault, &a->propnames, &a->propcounts, &a->propkinds);
    if (a->prsel >= a->propnames.len)
        a->prsel = a->propnames.len ? a->propnames.len - 1 : 0;
    if (a->tsel >= a->tagnames.len)
        a->tsel = a->tagnames.len ? a->tagnames.len - 1 : 0;

    a->sel = 0;
    refilter(a);
    long idx = -1;
    if (want) {
        idx = vault_find_rel(&a->vault, want);
        if (idx < 0)
            idx = vault_resolve(&a->vault, want);
    }
    if (idx >= 0)
        select_note(a, (size_t)idx);
    else
        recompute(a);
    free(want);
    if (a->sessview)
        sessions_load(a);                   /* its rows point at notes by number */
}

long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* Every five seconds while no key is pressed: has the cnotes program on disk
 * been replaced (make install, a package update) since this one started?
 * Then the status line says so, once: what runs is still the old one, as a
 * cnotes left open in a tmux window would be. */
int check_self(App *a)
{
    static char *exe;
    static struct stat was;
    static int known, told;
    static long long last;
    long long t = now_ms();
    if (told || t - last < 5000)
        return 0;
    last = t;
    if (!known) {
        exe = cn_self_exe();
        known = exe && stat(exe, &was) == 0 ? 1 : -1;
        return 0;
    }
    struct stat now;
    if (known < 0 || stat(exe, &now) != 0)
        return 0;
    if (now.st_ino == was.st_ino && now.st_mtime == was.st_mtime && now.st_size == was.st_size)
        return 0;
    told = 1;
    snprintf(a->msg, sizeof a->msg, "a new cnotes was installed while this one ran: q, then "
             "start it again for the new one");
    return 1;
}

/* Every two seconds or so while no key is pressed: if the vault's files changed
 * (in Obsidian, an editor, a sync), and have stopped changing for a check
 * (a file being written, such as an SSH recording, waits), reloads, keeping
 * the note, the pane and the place in it. A check looks at every file, so
 * in a very large vault they come less often: at least 100 times as long
 * apart as one takes, which keeps waiting to about 1% of a CPU. */
int check_disk(App *a)
{
    long long t = now_ms();
    long long every = a->disk_cost * 100 > 2000 ? a->disk_cost * 100 : 2000;
    if (t - a->disk_checked < every)
        return 0;
    unsigned long long s = vault_fingerprint(a->root);
    a->disk_checked = now_ms();
    a->disk_cost = a->disk_checked - t;
    if (s == a->vault.stamp || s != a->disk_seen) {
        a->disk_seen = s;                   /* as loaded, or still changing */
        return 0;
    }
    const Note *n = current(a);
    char *keep = n ? xstrdup(n->rel) : NULL;
    size_t ps = a->pscroll, cur = a->cur;
    int focus = a->focus, zoom = a->zoom;
    reload(a, keep);
    const Note *m = current(a);
    if (keep && m && !strcmp(m->rel, keep)) {   /* the same note: the same place */
        a->focus = focus;
        a->zoom = zoom;
        size_t lines = line_count(preview_text(a));
        a->cur = cur < lines ? cur : (lines ? lines - 1 : 0);
        a->pscroll = ps;
        scroll_rows(a, 0);
    }
    cn_log("files changed on disk: reloaded (%zu notes)", a->vault.count);
    free(keep);                             /* quietly, as Obsidian does */
    return 1;
}

/* ---------------------------------------------------------------- sessions */

/* "2026-12-01T13:49" (last_connected) as a Unix time, or 0. */
static long long iso_time(const char *s)
{
    int y, mo, d, h = 0, mi = 0;
    if (!s || sscanf(s, "%d-%d-%dT%d:%d", &y, &mo, &d, &h, &mi) < 3)
        return 0;
    struct tm tm;
    memset(&tm, 0, sizeof tm);
    tm.tm_year = y - 1900;
    tm.tm_mon = mo - 1;
    tm.tm_mday = d;
    tm.tm_hour = h;
    tm.tm_min = mi;
    tm.tm_isdst = -1;
    return (long long)mktime(&tm);
}

static int cmp_session(const void *x, const void *y)
{
    const Session *a = x, *b = y;
    if (a->last != b->last)
        return a->last > b->last ? -1 : 1;  /* last used first */
    return str_icmp(a->name, b->name);
}

/* The hosts to show in S: every host note (in the hosts folder and its
 * folders) and every host in ~/.ssh/config, last connected first, with
 * those open in a tmux window right now marked. */
void sessions_load(App *a)
{
    char keep[256] = "";                    /* the bar stays on its host */
    if (a->sesssel < a->nsess)
        snprintf(keep, sizeof keep, "%s", a->sess[a->sesssel].name);
    free(a->sess);
    a->sess = NULL;
    a->nsess = 0;
    const char *folder = a->set->ssh_folder, *home = getenv("HOME");
    char conf[1024] = "";
    if (home)
        snprintf(conf, sizeof conf, "%s/.ssh/config", home);
    StrVec names = {0};
    hosts_list(conf[0] ? conf : NULL, &a->vault, folder, &names);

    Buf open_now = {0};                     /* windows named after hosts */
    char *tv[] = { "tmux", "list-windows", "-a", "-F", "#{window_name}", NULL };
    int have = getenv("TMUX") && hosts_run(tv, &open_now) == 0 && open_now.s;

    a->sess = xmalloc((names.len + 1) * sizeof *a->sess);
    size_t fl = strlen(folder);
    for (size_t i = 0; i < names.len; i++) {
        Session *s = &a->sess[a->nsess++];
        memset(s, 0, sizeof *s);
        snprintf(s->name, sizeof s->name, "%s", names.items[i]);
        s->note = hosts_find(&a->vault, folder, s->name);
        if (s->note >= 0) {
            const Note *n = &a->vault.notes[s->note];
            HostSession hs;
            char err[400];
            if (hosts_session(n, s->name, &hs, err, sizeof err) == 0) {
                hosts_session_where(&hs, s->where, sizeof s->where);
                s->proto = hs.proto;
            } else
                snprintf(s->where, sizeof s->where, "a setting is not allowed: e to fix it");
            static const char *const dev[] = { "model", "os", "site" };
            for (size_t k = 0; k < 3; k++) {    /* what the device is, and where */
                const Property *dp = props_get(&n->props, dev[k]);
                if (!dp || !dp->values.len || !dp->values.items[0][0])
                    continue;
                size_t il = strlen(s->info);
                snprintf(s->info + il, sizeof s->info - il, "%s%s", il ? " \xC2\xB7 " : "",
                         dp->values.items[0]);
            }
            const Property *lc = props_get(&n->props, "last_connected");
            s->last = lc && lc->values.len ? iso_time(lc->values.items[0]) : 0;
            const char *in = fl ? n->rel + fl + 1 : n->rel, *slash = strrchr(in, '/');
            if (slash && (size_t)(slash - in) < sizeof s->folder)
                snprintf(s->folder, sizeof s->folder, "%.*s", (int)(slash - in), in);
        } else {
            snprintf(s->where, sizeof s->where, "%s (from ~/.ssh/config)", s->name);
        }
        for (size_t k = 0; k < a->stat_names.len; k++)   /* the last status check */
            if (!strcmp(a->stat_names.items[k], s->name)) {
                s->state = (int)a->stat_state.items[k];
                s->seen = atoll(a->stat_seen.items[k]);
            }
        if (have) {
            size_t nl = strlen(s->name);
            for (const char *p = open_now.s; *p; ) {
                const char *e = strchr(p, '\n');
                size_t l = e ? (size_t)(e - p) : strlen(p);
                if (l == nl && !memcmp(p, s->name, nl))
                    s->live = 1;
                p += l + (e != NULL);
            }
        }
    }
    sv_free(&names);
    buf_free(&open_now);
    if (a->sessq[0]) {                      /* / : only hosts that match */
        char *q = str_fold_key(a->sessq);
        size_t kept = 0;
        for (size_t i = 0; i < a->nsess; i++) {
            const Session *se = &a->sess[i];
            char all[1400];
            snprintf(all, sizeof all, "%.200s/%.255s %.900s", se->folder, se->name, se->where);
            char *f = str_fold_key(all);
            if (strstr(f, q))
                a->sess[kept++] = *se;
            free(f);
        }
        a->nsess = kept;
        free(q);
    }
    if (a->sesssel >= a->nsess)
        a->sesssel = 0;
    if (a->nsess > 1)
        qsort(a->sess, a->nsess, sizeof *a->sess, cmp_session);
    for (size_t i = 0; keep[0] && i < a->nsess; i++)
        if (!strcmp(a->sess[i].name, keep))
            a->sesssel = i;
    if (a->sesssel >= a->nsess)
        a->sesssel = a->nsess ? a->nsess - 1 : 0;
}

const Session *session_cur(const App *a)
{
    return a->sessview && a->sesssel < a->nsess ? &a->sess[a->sesssel] : NULL;
}

/* The Links pane's rows: the note's links, then its web links. */
size_t links_count(const App *a)
{
    const Note *n = current(a);
    return n ? n->nrefs + a->urls.len : 0;
}

/* Before a jump (a link, a backlink, the switcher, the task list): the
 * note we are on goes on the back list, and the forward list is gone. */
void nav_mark(App *a)
{
    const Note *n = current(a);
    if (!n || a->sessview || a->trashview)
        return;
    StrVec *b = &a->hback;
    if (!b->len || strcmp(b->items[b->len - 1], n->rel) != 0) {
        if (b->len >= 200) {                /* (the oldest goes) */
            free(b->items[0]);
            memmove(b->items, b->items + 1, (b->len - 1) * sizeof *b->items);
            b->len--;
        }
        sv_push(b, xstrdup(n->rel));
    }
    sv_free(&a->hfwd);
}

/* Backspace or [ (back), ] (forward): the note before (or after) in this
 * session's jumps, skipping notes that are gone. */
void nav_step(App *a, int back)
{
    StrVec *from = back ? &a->hback : &a->hfwd, *to = back ? &a->hfwd : &a->hback;
    const Note *cur = current(a);
    char here[600];
    snprintf(here, sizeof here, "%s", cur && !a->sessview && !a->trashview ? cur->rel : "");
    while (from->len) {
        char *rel = from->items[--from->len];
        long idx = vault_find_rel(&a->vault, rel);
        if (idx >= 0 && strcmp(rel, here) != 0) {
            if (here[0])
                sv_push(to, xstrdup(here));
            if (a->tagview || a->propview || a->sessview || a->trashview)
                a->focus = FOCUS_LIST;      /* (else where you were: Links, say) */
            a->tagview = a->propview = a->sessview = a->trashview = 0;
            select_note(a, (size_t)idx);
            snprintf(a->msg, sizeof a->msg, "%s %s%s", back ? "back to" : "forward to",
                     a->vault.notes[idx].title,
                     back ? "  (] goes forward again)" : "");
            free(rel);
            return;
        }
        free(rel);                          /* (deleted since, or where we are) */
    }
    snprintf(a->msg, sizeof a->msg, "%s", back
             ? "nothing to go back to: Backspace (or [) returns after you follow a link"
             : "nothing to go forward to");
}

/* Where you were (the note, and Sessions if it was open), for next time:
 * $XDG_STATE_HOME/cnotes/place-<vault>. */
void place_save(const App *a)
{
    const Note *n = current(a);
    char *path = cn_state_path(a->root, "place");
    if (!path)
        return;
    Buf b = {0};
    buf_adds(&b, "note=");
    buf_adds(&b, n ? n->rel : "");
    buf_adds(&b, a->sessview ? "\nview=sessions\n" : "\nview=notes\n");
    cn_mkdir_parents(path);
    if (write_file_atomic(path, b.s, b.len) != 0) {
        /* (best effort: next time starts at the top) */
    }
    buf_free(&b);
    free(path);
}

/* Back where place_save left off. Returns 1 if Sessions should open. */
int place_restore(App *a)
{
    char *path = cn_state_path(a->root, "place");
    char *text = path ? read_file(path) : NULL;
    free(path);
    if (!text)
        return 0;
    int sessions = 0;
    for (char *l = text; *l; ) {
        char *e = strchr(l, '\n');
        if (e)
            *e = '\0';
        if (!strncmp(l, "note=", 5) && l[5]) {
            long idx = vault_find_rel(&a->vault, l + 5);
            if (idx >= 0)
                select_note(a, (size_t)idx);
        } else if (!strcmp(l, "view=sessions")) {
            sessions = 1;
        }
        if (!e)
            break;
        l = e + 1;
    }
    free(text);
    return sessions;
}
