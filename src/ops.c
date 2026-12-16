#include "ops.h"

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include "datefmt.h"
#include "worklog.h"
#include "json.h"
#include "links.h"

static void seterr(char *err, size_t n, const char *fmt, ...)
{
    if (!err || !n)
        return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, n, fmt, ap);
    va_end(ap);
}

static char *join_root(const char *root, const char *rel, const char *ext)
{
    size_t rl = strlen(root), n = strlen(rel), el = strlen(ext);
    char *p = xmalloc(rl + n + el + 2);
    memcpy(p, root, rl);
    size_t o = rl;
    if (o == 0 || p[o - 1] != '/')
        p[o++] = '/';
    memcpy(p + o, rel, n);
    memcpy(p + o + n, ext, el + 1);
    return p;
}

char *ops_note_path(const char *root, const char *rel)
{
    return join_root(root, rel, ".md");
}

static const char *base_of(const char *rel)
{
    const char *s = strrchr(rel, '/');
    return s ? s + 1 : rel;
}

static void strip_md(char *s)
{
    size_t n = strlen(s);
    if (n > 3 && strcmp(s + n - 3, ".md") == 0)
        s[n - 3] = '\0';
}

/* Each "/"-separated part must be non-empty, not hidden, not padded. */
static int valid_rel(const char *rel, char *err, size_t errlen)
{
    size_t len = strlen(rel);
    if (len == 0 || len > 400) {
        seterr(err, errlen, "invalid note name");
        return 0;
    }
    const char *seg = rel;
    for (const char *p = rel;; p++) {
        if (*p != '\0' && (unsigned char)*p < 32) {
            seterr(err, errlen, "invalid character in note name");
            return 0;
        }
        if (*p == '/' || *p == '\0') {
            size_t sl = (size_t)(p - seg);
            if (sl == 0 || seg[0] == '.' || seg[0] == ' ' || seg[sl - 1] == ' ') {
                seterr(err, errlen, "invalid note name '%s'", rel);
                return 0;
            }
            if (!*p)
                break;
            seg = p + 1;
        }
    }
    return 1;
}

static int make_dirs(const char *root, const char *rel, char *err, size_t errlen)
{
    char *full = join_root(root, rel, "");
    char *p = full + strlen(full) - strlen(rel);
    for (; *p; p++) {
        if (*p != '/')
            continue;
        *p = '\0';
        if (mkdir(full, 0777) == 0) {
            fsync_dir(full);                /* the new folder stays */
        } else if (errno != EEXIST) {
            seterr(err, errlen, "cannot create folder %s: %s", full, strerror(errno));
            free(full);
            return -1;
        }
        *p = '/';
    }
    free(full);
    return 0;
}

int ops_create_note(const char *root, const char *rel, const char *content,
                    char *err, size_t errlen)
{
    if (!valid_rel(rel, err, errlen))
        return -1;
    if (make_dirs(root, rel, err, errlen) != 0)
        return -1;

    char *path = ops_note_path(root, rel);
    FILE *f = fopen(path, "wx");
    if (!f) {
        seterr(err, errlen, errno == EEXIST ? "%s already exists" : "cannot create %s",
               path);
        free(path);
        return -1;
    }
    int ok = content ? fputs(content, f) >= 0
                     : fprintf(f, "# %s\n\n", base_of(rel)) >= 0;
    ok = fflush(f) == 0 && cn_fsync(fileno(f)) == 0 && ok;
    ok = (fclose(f) == 0) && ok;
    if (!ok)
        seterr(err, errlen, "write failed: %s", path);
    else
        fsync_dir(path);
    free(path);
    return ok ? 0 : -1;
}

/* ------------------------------------------------------------- templates */

char *ops_template_expand(const char *tpl, const char *title, time_t now,
                          const Settings *s)
{
    struct tm tm;
    localtime_r(&now, &tm);

    Buf b = {0};
    for (const char *p = tpl; *p; ) {
        if (p[0] == '{' && p[1] == '{') {
            const char *e = strstr(p + 2, "}}");
            const char *nl = strchr(p + 2, '\n');
            if (e && (!nl || e < nl)) {
                const char *a = p + 2, *z = e;
                while (a < z && *a == ' ')
                    a++;
                while (z > a && z[-1] == ' ')
                    z--;
                size_t l = (size_t)(z - a);
                int is_date = l >= 4 && !strncmp(a, "date", 4) && (l == 4 || a[4] == ':');
                int is_time = l >= 4 && !strncmp(a, "time", 4) && (l == 4 || a[4] == ':');
                if (l == 5 && !strncmp(a, "title", 5)) {
                    buf_adds(&b, title);
                    p = e + 2;
                    continue;
                }
                if (is_date || is_time) {
                    char *fmt = l > 5 ? xstrndup(a + 5, l - 5)
                                      : xstrdup(is_date ? s->date_format : s->time_format);
                    datefmt(&b, fmt, &tm);
                    free(fmt);
                    p = e + 2;
                    continue;
                }
            }
        }
        buf_add(&b, p, 1);
        p++;
    }
    return buf_take(&b);
}

/* Is `rel` inside `folder` (ignoring case)? Sets *skip to the length of
 * "folder/" in rel. */
static int in_folder(const char *rel, const char *folder, size_t *skip)
{
    size_t n;
    if (!*folder || !str_istarts(rel, folder, &n) || rel[n] != '/')
        return 0;
    *skip = n + 1;
    return 1;
}

void ops_template_names(const Vault *v, const Settings *s, StrVec *out)
{
    size_t skip;
    for (size_t i = 0; i < v->count; i++)
        if (in_folder(v->notes[i].rel, s->template_folder, &skip))
            sv_push(out, xstrdup(v->notes[i].rel + skip));
}

/* Text of a template: "name" inside the template folder first, then `name`
 * as a path from the vault root (how daily-notes.json stores it). */
static char *template_text(const Vault *v, const Settings *s, const char *name)
{
    char *want = xstrdup(name);
    strip_md(want);
    long i = -1;
    if (s->template_folder[0]) {
        Buf b = {0};
        buf_adds(&b, s->template_folder);
        buf_adds(&b, "/");
        buf_adds(&b, want);
        i = vault_find_rel(v, b.s);
        buf_free(&b);
    }
    if (i < 0)
        i = vault_find_rel(v, want);
    free(want);
    return i >= 0 ? xstrdup(v->notes[i].text) : NULL;
}

int ops_new_note_rel(const Settings *s, const char *current_rel,
                      const char *name, char *out, size_t outlen)
{
    while (*name == '/')
        name++;
    const char *dir = "";
    size_t dl = 0;
    if (!strchr(name, '/')) {
        if (s->new_location == NEW_FOLDER) {
            dir = s->new_folder;
            dl = strlen(dir);
        } else if (s->new_location == NEW_CURRENT && current_rel) {
            const char *sl = strrchr(current_rel, '/');
            if (sl) {
                dir = current_rel;
                dl = (size_t)(sl - current_rel);
            }
        }
    }
    int n;
    if (dl)
        n = snprintf(out, outlen, "%.*s/%s", (int)dl, dir, name);
    else
        n = snprintf(out, outlen, "%s", name);
    strip_md(out);
    return n < 0 || (size_t)n >= outlen ? -1 : 0;   /* -1: too long, cut short */
}

int ops_new_note(const Vault *v, const Settings *s, const char *rel,
                 const char *tpl_name, char *err, size_t errlen)
{
    const char *use = tpl_name ? tpl_name
                    : s->new_note_template[0] ? s->new_note_template : NULL;
    char *content = NULL;
    if (use) {
        char *tpl = template_text(v, s, use);
        if (!tpl) {
            seterr(err, errlen, "template '%s' not found", use);
            return -1;
        }
        content = ops_template_expand(tpl, base_of(rel), cn_now(), s);
        free(tpl);
    }
    int r = ops_create_note(v->root, rel, content, err, errlen);
    free(content);
    return r;
}

int ops_daily_note(const Vault *v, const Settings *s, time_t now,
                   char *rel_out, size_t rel_len, int *created,
                   char *err, size_t errlen)
{
    struct tm tm;
    localtime_r(&now, &tm);
    *created = 0;

    char *name = datefmt_str(s->daily_format[0] ? s->daily_format : "YYYY-MM-DD", &tm);
    char *n = name;
    while (*n == '/')
        n++;
    size_t nl = strlen(n);
    while (nl && n[nl - 1] == '/')
        n[--nl] = '\0';
    if (!nl) {
        seterr(err, errlen, "the daily note format gives an empty name");
        free(name);
        return -1;
    }
    if (s->daily_folder[0])
        snprintf(rel_out, rel_len, "%s/%s", s->daily_folder, n);
    else
        snprintf(rel_out, rel_len, "%s", n);
    free(name);

    long i = vault_find_rel(v, rel_out);
    if (i >= 0) {
        snprintf(rel_out, rel_len, "%s", v->notes[i].rel);   /* disk casing */
        return 0;
    }

    char *content = NULL;
    if (s->daily_template[0]) {
        char *tpl = template_text(v, s, s->daily_template);
        if (tpl) {
            content = ops_template_expand(tpl, base_of(rel_out), now, s);
            free(tpl);
        } else {
            seterr(err, errlen, "daily template '%s' not found; created without it",
                   s->daily_template);
        }
    }
    int r = ops_create_note(v->root, rel_out, content, err, errlen);
    free(content);
    if (r == 0)
        *created = 1;
    return r;
}

/* ---------------------------------------------------------------- rename */

/* Copy of `text` with the title part of every link that resolves to
 * `target` replaced by `new_name`. Returns NULL if nothing changed. */
/* `name` as it goes in a Markdown link's address: what would end or break
 * the address is %-encoded (spaces as %20), unless it is written in <...>. */
static void md_encode(Buf *b, const char *name, int angle)
{
    for (const char *p = name; *p; p++)
        if (!angle && strchr(" %()#<>[]|^", *p)) {
            char hex[4];
            snprintf(hex, sizeof hex, "%%%02X", (unsigned char)*p);
            buf_adds(b, hex);
        } else {
            buf_add(b, p, 1);
        }
}

static char *rewrite_links(const Vault *v, size_t target, const char *from_rel,
                           const char *text, const char *old_title, const char *new_name,
                           size_t *count)
{
    Buf b = {0};
    const char *copied = text;
    size_t n = 0;
    LinkScan sc;
    LinkSpan sp;

    links_scan_init(&sc, text);
    while (links_scan_next(&sc, &sp)) {
        if (sp.md) {                        /* [shown](folder/Old%20Name.md#H) */
            char *t = links_span_target(&sp);
            long r = t ? vault_resolve_link(v, from_rel, t, 1, NULL) : -1;
            free(t);
            if (r != (long)target)
                continue;
            const char *be = sp.dest;       /* the file name, without .md or #... */
            while (be < sp.dest_end && *be != '#')
                be++;
            if (be - sp.dest > 3 && strncasecmp(be - 3, ".md", 3) == 0)
                be -= 3;
            const char *bs = be;
            while (bs > sp.dest && bs[-1] != '/')
                bs--;
            char *was = links_url_decode(bs, (size_t)(be - bs));
            int same = str_ieq(was, old_title);
            free(was);
            if (!same)
                continue;
            buf_add(&b, copied, (size_t)(bs - copied));
            md_encode(&b, new_name, sp.angle);
            copied = be;
            n++;
            continue;
        }
        const char *te = sp.inner;          /* target ends at | or # */
        while (te < sp.inner_end && *te != '|' && *te != '#')
            te++;
        if (te < sp.inner_end && *te == '|' && te > sp.inner && te[-1] == '\\')
            te--;                           /* table-escaped pipe: \| */
        const char *ts = sp.inner;
        while (ts < te && isspace((unsigned char)*ts))
            ts++;
        const char *tz = te;
        while (tz > ts && isspace((unsigned char)tz[-1]))
            tz--;
        if (tz == ts)
            continue;

        char *clean = links_clean_target(ts, (size_t)(tz - ts));
        long r = clean ? vault_resolve_link(v, from_rel, clean, 0, NULL) : -1;
        free(clean);
        if (r != (long)target)
            continue;

        const char *be = tz;                /* title part, minus ".md" */
        if (tz - ts > 3 && strncmp(tz - 3, ".md", 3) == 0)
            be = tz - 3;
        const char *bs = be;
        while (bs > ts && bs[-1] != '/')
            bs--;
        /* a link that reached the note through an alias keeps working */
        if (!str_ieq_n(bs, (size_t)(be - bs), old_title))
            continue;

        buf_add(&b, copied, (size_t)(bs - copied));
        buf_adds(&b, new_name);
        copied = be;
        n++;
    }
    if (!n) {
        buf_free(&b);
        return NULL;
    }
    buf_adds(&b, copied);
    *count += n;
    return buf_take(&b);
}

/* Writes the notes in `fresh` (NULL: unchanged) and moves notes[idx] to
 * new_rel at newpath, all or nothing, under a journal: what rename and move
 * share. `verb` goes in the message when a note changed on disk meanwhile. */
static int apply_move(const Vault *v, size_t idx, char **fresh, const char *new_rel,
                      const char *newpath, const char *verb, char *err, size_t errlen)
{
    const Note *old = &v->notes[idx];
    int rc = 0;
    /* nothing written over edits made since */
    for (size_t i = 0; i < v->count && rc == 0; i++) {
        if (!fresh[i])
            continue;
        char *disk = read_file(v->notes[i].path);
        if (!disk || strcmp(disk, v->notes[i].text) != 0) {
            seterr(err, errlen, "%s changed on disk since it was read; reload "
                   "(r) and %s again (nothing was changed)", v->notes[i].rel, verb);
            rc = -1;
        }
        free(disk);
    }
    /* All or nothing: every changed note is written beside itself first;
     * only when all of those worked do they replace the notes, and if the
     * rename itself then fails, the notes get their old text back. */
    char **staged = xmalloc((v->count + 1) * sizeof *staged);
    char *committed = xmalloc(v->count + 1);
    memset(staged, 0, (v->count + 1) * sizeof *staged);
    memset(committed, 0, v->count + 1);
    for (size_t i = 0; i < v->count && rc == 0; i++)
        if (fresh[i] && !(staged[i] = write_file_stage(v->notes[i].path, fresh[i],
                                                         strlen(fresh[i])))) {
            seterr(err, errlen, "could not write %s: %s (nothing was changed)",
                   v->notes[i].path, strerror(errno));
            rc = -1;
        }
    /* Everything new is on disk: a journal of the steps left, so a crash
     * from here on is finished at the next start instead of leaving
     * links to a name that does not exist yet. */
    Journal jn = {0};
    for (size_t i = 0; i < v->count; i++)
        if (staged[i])
            journal_commit_note(&jn, v->notes[i].rel);
    journal_move_note(&jn, old->rel, new_rel);
    if (rc == 0 && journal_begin(v->root, &jn) != 0) {
        seterr(err, errlen, "could not write the journal in %s: %s (nothing was changed)",
               v->root, strerror(errno));
        rc = -1;
    }
    size_t done = 0;
    for (size_t i = 0; i < v->count && rc == 0; i++) {
        if (!staged[i])
            continue;
        char *t = staged[i];
        staged[i] = NULL;
        if (write_file_commit_unsynced(t) != 0) {   /* (the journal covers them; */
            seterr(err, errlen, "could not replace %s: %s", v->notes[i].path,   /* their */
                   strerror(errno));                /* folders are flushed below) */
            rc = -1;
        } else {
            committed[i] = 1;           /* to undo, if what follows fails */
            done++;
        }
    }
    if (rc == 0) {
        cn_crash_point();
        if (rename(old->path, newpath) != 0) {
            seterr(err, errlen, "could not rename file: %s", strerror(errno));
            rc = -1;
        }
    }
    if (rc == 0) {                      /* all of it on disk before the journal goes */
        const char **dirs = xmalloc((v->count + 1) * sizeof *dirs);
        size_t nd = 0;
        for (size_t i = 0; i < v->count; i++)
            if (committed[i])
                dirs[nd++] = v->notes[i].path;
        dirs[nd++] = newpath;
        fsync_dirs_of(dirs, nd);
        free(dirs);
    }
    journal_end(&jn);                   /* done, or undone below */
    if (rc != 0) {                      /* put back what was already changed */
        size_t restored = 0;
        for (size_t i = 0; i < v->count; i++) {
            write_file_discard(staged[i]);
            if (committed[i] &&
                write_file_atomic(v->notes[i].path, v->notes[i].text,
                                  strlen(v->notes[i].text)) == 0)
                restored++;
        }
        if (restored < done) {
            size_t el = strlen(err);
            snprintf(err + el, errlen - el, " (%zu note%s could not be put back)",
                     done - restored, done - restored == 1 ? "" : "s");
        } else {
            size_t el = strlen(err);
            snprintf(err + el, errlen - el, " (nothing was changed)");
        }
    }
    free(staged);
    free(committed);
    return rc;
}

int ops_rename(const Vault *v, size_t idx, const char *raw, int dry_run,
               RenameReport *rep, char *err, size_t errlen)
{
    memset(rep, 0, sizeof *rep);
    rep->dry_run = dry_run;

    while (*raw == ' ')
        raw++;
    size_t len = strlen(raw);
    while (len && raw[len - 1] == ' ')
        len--;
    if (len > 3 && strncmp(raw + len - 3, ".md", 3) == 0)
        len -= 3;
    if (len == 0 || len > 200 || raw[0] == '.' || memchr(raw, '/', len)) {
        seterr(err, errlen, "invalid note name");
        return -1;
    }
    for (size_t i = 0; i < len; i++)
        if ((unsigned char)raw[i] < 32) {
            seterr(err, errlen, "invalid character in note name");
            return -1;
        }
    char *name = xstrndup(raw, len);

    const Note *old = &v->notes[idx];
    if (strcmp(name, old->title) == 0) {
        seterr(err, errlen, "name is unchanged");
        free(name);
        return -1;
    }

    const char *slash = strrchr(old->rel, '/');
    size_t dirlen = slash ? (size_t)(slash - old->rel) + 1 : 0;
    if (dirlen + len >= sizeof rep->new_rel) {  /* would be cut short: refuse */
        seterr(err, errlen, "the new name makes the path too long");
        free(name);
        return -1;
    }
    snprintf(rep->new_rel, sizeof rep->new_rel, "%.*s%s", (int)dirlen, old->rel, name);

    for (size_t j = 0; j < v->count; j++)
        if (j != idx && str_ieq(v->notes[j].rel, rep->new_rel)) {
            seterr(err, errlen, "%s already exists", rep->new_rel);
            free(name);
            return -1;
        }
    char *newpath = ops_note_path(v->root, rep->new_rel);
    if (!str_ieq(rep->new_rel, old->rel) && access(newpath, F_OK) == 0) {
        seterr(err, errlen, "%s already exists", newpath);
        free(newpath);
        free(name);
        return -1;
    }

    char **fresh = xmalloc((v->count + 1) * sizeof *fresh);
    for (size_t i = 0; i < v->count; i++) {
        size_t before = rep->links_changed;
        fresh[i] = rewrite_links(v, idx, v->notes[i].rel, v->notes[i].text, old->title, name,
                                 &rep->links_changed);
        if (rep->links_changed != before)
            rep->notes_changed++;
    }

    int rc = dry_run ? 0 : apply_move(v, idx, fresh, rep->new_rel, newpath, "rename",
                                      err, errlen);
    for (size_t i = 0; i < v->count; i++)
        free(fresh[i]);
    free(fresh);
    free(newpath);
    free(name);
    return rc;
}

/* ------------------------------------------------------------------ move */

/* `to` (a vault path) as written from the folder of the note at `from_rel`:
 * "projects/Plan" to "people/Ann" -> "../people/Ann". */
static char *rel_path_from(const char *from_rel, const char *to)
{
    const char *fs = strrchr(from_rel, '/');
    size_t flen = fs ? (size_t)(fs - from_rel) + 1 : 0;   /* the folder, with '/' */
    size_t common = 0;                     /* folders the two share, with '/' */
    for (size_t i = 0; i < flen && from_rel[i] == to[i]; i++)
        if (from_rel[i] == '/')
            common = i + 1;
    Buf b = {0};
    for (size_t i = common; i < flen; i++)
        if (from_rel[i] == '/')
            buf_adds(&b, "../");
    buf_adds(&b, to + common);
    return buf_take(&b);
}

static int is_dotted(const char *t, size_t n)
{
    return (n >= 2 && !strncmp(t, "./", 2)) || (n >= 3 && !strncmp(t, "../", 3));
}

/* Copy of note `i`'s text with its links fixed for notes[idx] moving to
 * new_rel: in other notes, links to it written with a folder (and plain
 * [[Title]] links when another note shares its title); in the note itself,
 * links written relative to its folder. NULL if nothing changed. */
static char *rewrite_for_move(const Vault *v, size_t idx, size_t i, const char *new_rel,
                              size_t *count)
{
    const Note *n = &v->notes[i], *moved = &v->notes[idx];
    const char *text = n->text;
    Buf b = {0};
    const char *copied = text;
    size_t changes = 0;
    LinkScan sc;
    LinkSpan sp;

    links_scan_init(&sc, text);
    while (links_scan_next(&sc, &sp)) {
        const char *ts, *tz;                /* the target as written */
        if (sp.md) {
            ts = sp.dest;
            tz = sp.dest;
            while (tz < sp.dest_end && *tz != '#')
                tz++;
            if (tz == ts || memchr(ts, ':', (size_t)(tz - ts)))
                continue;                   /* #heading only, or a web address */
        } else {
            ts = sp.inner;
            tz = sp.inner;
            while (tz < sp.inner_end && *tz != '|' && *tz != '#')
                tz++;
            if (tz < sp.inner_end && *tz == '|' && tz > sp.inner && tz[-1] == '\\')
                tz--;
            while (ts < tz && isspace((unsigned char)*ts))
                ts++;
            while (tz > ts && isspace((unsigned char)tz[-1]))
                tz--;
            if (tz == ts)
                continue;
        }
        char *t = sp.md ? links_span_target(&sp) : links_clean_target(ts, (size_t)(tz - ts));
        if (!t)
            continue;
        char *shown;
        long r = vault_resolve_link(v, n->rel, t, sp.md, &shown);
        int dotted = is_dotted(t, strlen(t));
        int has_slash = strchr(t, '/') != NULL;
        int ext = (tz - ts > 3 && strncasecmp(tz - 3, ".md", 3) == 0) || sp.md;
        free(t);

        char *dest = NULL;                  /* the vault path it should point at */
        int relative = 0;                   /* write it relative to the note */
        if (i != idx && r == (long)idx) {
            if (has_slash || moved->dup_title) {
                dest = xstrdup(new_rel);
                relative = dotted || shown != NULL;
            }
        } else if (i == idx && (dotted || sp.md) && shown && r != LINK_MISSING) {
            dest = xstrdup(r == (long)idx ? new_rel : r >= 0 ? v->notes[r].rel : shown);
            if (r < 0)
                ext = 0;                    /* an attachment: its name is its path */
            relative = 1;
        }
        free(shown);
        if (!dest)
            continue;

        char *w = relative ? rel_path_from(i == idx ? new_rel : n->rel, dest) : xstrdup(dest);
        if (relative && !sp.md && !is_dotted(w, strlen(w))) {
            free(w);                        /* [[./Name]] is [[Name]] here: */
            w = xstrdup(dest);              /* the vault path can't be mistaken */
        }
        free(dest);
        Buf nb = {0};
        if (sp.md)
            md_encode(&nb, w, sp.angle);
        else
            buf_adds(&nb, w);
        if (ext && r >= 0)
            buf_adds(&nb, ".md");
        free(w);
        char *nw = buf_take(&nb);
        size_t nl = strlen(nw);
        if (nl != (size_t)(tz - ts) || memcmp(nw, ts, nl) != 0) {
            buf_add(&b, copied, (size_t)(ts - copied));
            buf_adds(&b, nw);
            copied = tz;
            changes++;
        }
        free(nw);
    }
    if (!changes) {
        buf_free(&b);
        return NULL;
    }
    buf_adds(&b, copied);
    *count += changes;
    return buf_take(&b);
}

int ops_move(const Vault *v, size_t idx, const char *folder, int dry_run,
             RenameReport *rep, char *err, size_t errlen)
{
    memset(rep, 0, sizeof *rep);
    rep->dry_run = dry_run;

    while (*folder == ' ' || *folder == '/')
        folder++;
    size_t len = strlen(folder);
    while (len && (folder[len - 1] == ' ' || folder[len - 1] == '/'))
        len--;
    for (size_t k = 0; k < len; k++) {      /* no ., .. or hidden folders */
        if ((k == 0 || folder[k - 1] == '/') && folder[k] == '.') {
            seterr(err, errlen, "invalid folder name");
            return -1;
        }
        if ((unsigned char)folder[k] < 32 || (folder[k] == '/' && folder[k + 1] == '/')) {
            seterr(err, errlen, "invalid folder name");
            return -1;
        }
    }
    const Note *old = &v->notes[idx];
    size_t tl = strlen(old->title);
    if (len + 1 + tl >= sizeof rep->new_rel) {
        seterr(err, errlen, "the folder makes the path too long");
        return -1;
    }
    size_t at = 0;                          /* fits: checked just above */
    if (len) {
        memcpy(rep->new_rel, folder, len);
        rep->new_rel[len] = '/';
        at = len + 1;
    }
    memcpy(rep->new_rel + at, old->title, tl + 1);
    if (strcmp(rep->new_rel, old->rel) == 0) {
        seterr(err, errlen, "%s is already in that folder", old->rel);
        return -1;
    }
    for (size_t j = 0; j < v->count; j++)
        if (j != idx && str_ieq(v->notes[j].rel, rep->new_rel)) {
            seterr(err, errlen, "%s already exists", rep->new_rel);
            return -1;
        }
    char *newpath = ops_note_path(v->root, rep->new_rel);
    if (!str_ieq(rep->new_rel, old->rel) && access(newpath, F_OK) == 0) {
        seterr(err, errlen, "%s already exists", newpath);
        free(newpath);
        return -1;
    }

    char **fresh = xmalloc((v->count + 1) * sizeof *fresh);
    for (size_t i = 0; i < v->count; i++) {
        size_t before = rep->links_changed;
        fresh[i] = rewrite_for_move(v, idx, i, rep->new_rel, &rep->links_changed);
        if (rep->links_changed != before)
            rep->notes_changed++;
    }
    int rc = 0;
    if (!dry_run)
        rc = make_dirs(v->root, rep->new_rel, err, errlen);
    if (!dry_run && rc == 0)
        rc = apply_move(v, idx, fresh, rep->new_rel, newpath, "move", err, errlen);
    for (size_t i = 0; i < v->count; i++)
        free(fresh[i]);
    free(fresh);
    free(newpath);
    return rc;
}

/* ---------------------------------------------------------------- delete */

int ops_delete(const Vault *v, const Settings *s, size_t idx, int dry_run,
               DeleteReport *rep, char *err, size_t errlen)
{
    memset(rep, 0, sizeof *rep);
    const Note *n = &v->notes[idx];
    IdxVec back = {0};
    links_backlinks(v, idx, &back);
    rep->backlinks = back.len;
    iv_free(&back);
    rep->permanent = s->delete_permanent;

    if (rep->permanent) {
        if (!dry_run && unlink(n->path) != 0) {
            seterr(err, errlen, "could not delete %s: %s", n->path, strerror(errno));
            return -1;
        }
        if (!dry_run)
            fsync_dir(n->path);
        return 0;
    }

    /* .trash/<rel>.md, or .trash/<rel> 2.md and so on if that is taken */
    char rel[600];
    if (strlen(n->rel) > 500) {         /* leaves room for ".trash/" and " 999" */
        seterr(err, errlen, "path too long to move to .trash: %s", n->rel);
        return -1;
    }
    char *dest = NULL;
    for (int k = 1; k < 1000; k++) {
        if (k == 1)
            snprintf(rel, sizeof rel, ".trash/%s", n->rel);
        else
            snprintf(rel, sizeof rel, ".trash/%s %d", n->rel, k);
        free(dest);
        dest = ops_note_path(v->root, rel);
        struct stat st;
        if (lstat(dest, &st) != 0)
            break;
    }
    snprintf(rep->moved_to, sizeof rep->moved_to, "%s.md", rel);
    if (dry_run) {
        free(dest);
        return 0;
    }
    if (make_dirs(v->root, rel, err, errlen) != 0) {
        free(dest);
        return -1;
    }
    if (rename(n->path, dest) != 0) {
        if (errno == EXDEV)
            seterr(err, errlen, "could not move %s to .trash: it is on another "
                   "filesystem (set delete_mode = permanent to delete instead)",
                   n->path);
        else
            seterr(err, errlen, "could not move %s to .trash: %s", n->path,
                   strerror(errno));
        free(dest);
        return -1;
    }
    fsync_dir(n->path);                     /* gone from here, */
    fsync_dir(dest);                        /* there in .trash */
    free(dest);
    return 0;
}

void ops_link_text(const Vault *v, size_t target, int markdown, Buf *out)
{
    const Note *t = &v->notes[target];
    const char *name = vault_resolve(v, t->title) == (long)target ? t->title : t->rel;
    if (markdown) {
        buf_adds(out, "[");
        buf_adds(out, t->title);
        buf_adds(out, "](");
        md_encode(out, name, 0);
        buf_adds(out, ".md)");
    } else {
        buf_adds(out, "[[");
        buf_adds(out, name);
        buf_adds(out, "]]");
    }
}

int ops_link_mention(const Vault *v, const Mention *m, size_t target, int markdown,
                     char *err, size_t errlen)
{
    const Note *n = &v->notes[m->note], *t = &v->notes[target];
    char *disk = read_file(n->path);
    if (!disk) {
        snprintf(err, errlen, "cannot read %s", n->path);
        return -1;
    }
    if (strcmp(disk, n->text) != 0) {
        snprintf(err, errlen, "%s changed since it was loaded; reload and try again",
                 n->title);
        free(disk);
        return -1;
    }
    char *said = xstrndup(n->text + m->off, m->len);
    const char *name = vault_resolve(v, t->title) == (long)target ? t->title : t->rel;
    const char *ls = n->text + m->off;
    while (ls > n->text && ls[-1] != '\n')
        ls--;
    while (*ls == ' ' || *ls == '\t')
        ls++;
    const char *pipe = *ls == '|' ? "\\|" : "|";      /* inside a table */

    Buf b = {0};
    buf_add(&b, disk, m->off);
    if (markdown) {                         /* [words](Title.md), as Obsidian writes */
        buf_adds(&b, "[");
        buf_adds(&b, said);
        buf_adds(&b, "](");
        md_encode(&b, name, 0);
        buf_adds(&b, ".md)");
        buf_adds(&b, disk + m->off + m->len);
        int rc = write_file_atomic(n->path, b.s, b.len);
        if (rc != 0)
            snprintf(err, errlen, "could not write %s", n->path);
        buf_free(&b);
        free(said);
        free(disk);
        return rc;
    }
    buf_adds(&b, "[[");
    /* the words as the link only if they are the title: Obsidian does not
     * resolve aliases in links, so those get [[Title|words]] */
    if (str_ieq(said, t->title) && vault_resolve(v, said) == (long)target) {
        buf_adds(&b, said);
    } else {
        buf_adds(&b, name);
        buf_adds(&b, pipe);
        buf_adds(&b, said);
    }
    buf_adds(&b, "]]");
    buf_adds(&b, disk + m->off + m->len);
    int rc = write_file_atomic(n->path, b.s, b.len);
    if (rc != 0)
        snprintf(err, errlen, "could not write %s", n->path);
    buf_free(&b);
    free(said);
    free(disk);
    return rc;
}

/* A property name as YAML needs it written: quoted when it would otherwise
 * read differently. */
static void yaml_key(Buf *b, const char *name)
{
    int plain = *name && !strchr("-?:,[]{}#&*!|>'\"%@` ", *name) &&
                name[strlen(name) - 1] != ' ' && !strstr(name, ": ") && !strstr(name, " #");
    if (plain) {
        buf_adds(b, name);
        return;
    }
    buf_adds(b, "\"");
    for (const char *p = name; *p; p++) {
        if (*p == '"' || *p == '\\')
            buf_adds(b, "\\");
        buf_add(b, p, 1);
    }
    buf_adds(b, "\"");
}

static int rename_in_types(const Vault *v, const char *old, const char *new_name, int dry_run)
{
    if (vault_prop_type(v, old) < 0)
        return 0;
    Buf path = {0};
    buf_adds(&path, v->root);
    buf_adds(&path, "/.obsidian/types.json");
    char *text = read_file(path.s);
    JsonValue doc;
    int rc = 0;
    if (text && json_parse(text, &doc) == 0) {
        const JsonValue *t = json_object_get(&doc, "types");
        Buf out = {0};
        buf_adds(&out, "{\n  \"types\": {");
        for (size_t k = 0; t && t->type == JSON_OBJECT && k < t->len; k++) {
            const char *key = str_ieq(t->keys[k], old) ? new_name : t->keys[k];
            char *ks = NULL, *vs = NULL;
            size_t kl, vl;
            FILE *f = open_memstream(&ks, &kl);
            json_put_str(f, key);
            fclose(f);
            f = open_memstream(&vs, &vl);
            json_put_str(f, t->items[k].type == JSON_STRING ? t->items[k].str : "text");
            fclose(f);
            buf_adds(&out, k ? ",\n    " : "\n    ");
            buf_adds(&out, ks);
            buf_adds(&out, ": ");
            buf_adds(&out, vs);
            free(ks);
            free(vs);
        }
        buf_adds(&out, "\n  }\n}\n");
        if (!dry_run)
            rc = write_file_atomic(path.s, out.s, out.len);
        buf_free(&out);
        json_value_free(&doc);
    }
    free(text);
    buf_free(&path);
    return rc;
}

int ops_rename_property(const Vault *v, const char *old, const char *new_name, int dry_run,
                        size_t *changed, size_t *skipped, char *err, size_t errlen)
{
    *changed = *skipped = 0;
    size_t nl = strlen(new_name);
    while (nl && (new_name[nl - 1] == ' ' || new_name[nl - 1] == '\t'))
        nl--;
    if (!nl || strchr(new_name, '\n')) {
        snprintf(err, errlen, "a property needs a name");
        return -1;
    }
    char *name = xstrndup(new_name, nl);
    char **fresh = xmalloc((v->count + 1) * sizeof *fresh);
    memset(fresh, 0, (v->count + 1) * sizeof *fresh);
    int rc = 0;
    for (size_t i = 0; i < v->count; i++) {
        const Note *n = &v->notes[i];
        const Property *p = props_get(&n->props, old);
        if (!p)
            continue;
        const char *fm = n->text + 3;
        while (*fm == ' ' || *fm == '\t' || *fm == '\r' || *fm == '\n')
            fm++;
        const Property *clash = props_get(&n->props, name);
        if (*fm == '{' || (clash && clash != p)) {
            (*skipped)++;
            continue;
        }
        const char *line = n->text;             /* the line the name is on */
        for (size_t l = 1; l < p->line && line; l++) {
            line = strchr(line, '\n');
            if (line)
                line++;
        }
        if (!line)
            continue;
        const char *ke = line;                  /* the name as written */
        if (*line == '"' || *line == '\'') {
            ke = strchr(line + 1, *line);
            ke = ke ? ke + 1 : line;
        } else {
            while (*ke && *ke != ':' && *ke != '\n')
                ke++;
            while (ke > line && (ke[-1] == ' ' || ke[-1] == '\t'))
                ke--;
        }
        (*changed)++;
        if (dry_run)
            continue;
        char *disk = read_file(n->path);
        if (!disk || strcmp(disk, n->text) != 0) {
            snprintf(err, errlen, "%s changed since it was loaded; reload and try again "
                     "(nothing was changed)", n->title);
            free(disk);
            rc = -1;
            break;
        }
        Buf b = {0};
        buf_add(&b, disk, (size_t)(line - n->text));
        yaml_key(&b, name);
        buf_adds(&b, disk + (ke - n->text));
        free(disk);
        fresh[i] = buf_take(&b);
    }
    /* All or nothing, as a note rename: every changed note is staged, then a
     * journal, then they replace the notes (finished at the next start if
     * cnotes stops part way). */
    char **staged = xmalloc((v->count + 1) * sizeof *staged);
    memset(staged, 0, (v->count + 1) * sizeof *staged);
    for (size_t i = 0; i < v->count && rc == 0; i++)
        if (fresh[i] && !(staged[i] = write_file_stage(v->notes[i].path, fresh[i],
                                                         strlen(fresh[i])))) {
            snprintf(err, errlen, "could not write %s (nothing was changed)", v->notes[i].path);
            rc = -1;
        }
    Journal jn = {0};
    for (size_t i = 0; i < v->count; i++)
        if (staged[i])
            journal_commit_note(&jn, v->notes[i].rel);
    if (rc == 0 && jn.b.len && journal_begin(v->root, &jn) != 0) {
        snprintf(err, errlen, "could not write the journal in %s (nothing was changed)", v->root);
        rc = -1;
    }
    char *committed = xmalloc(v->count + 1);
    memset(committed, 0, v->count + 1);
    for (size_t i = 0; i < v->count && rc == 0; i++) {
        char *t = staged[i];
        staged[i] = NULL;
        if (t && write_file_commit_unsynced(t) != 0) {
            snprintf(err, errlen, "could not replace %s", v->notes[i].path);
            rc = -1;
        } else if (t) {
            committed[i] = 1;
        }
    }
    if (rc == 0) {                          /* on disk before the journal goes */
        const char **dirs = xmalloc((v->count + 1) * sizeof *dirs);
        size_t nd = 0;
        for (size_t i = 0; i < v->count; i++)
            if (committed[i])
                dirs[nd++] = v->notes[i].path;
        fsync_dirs_of(dirs, nd);
        free(dirs);
    }
    journal_end(&jn);                       /* done, or undone here: */
    size_t lost = 0;
    for (size_t i = 0; i < v->count; i++) {
        write_file_discard(staged[i]);
        if (rc != 0 && committed[i] &&
            write_file_atomic(v->notes[i].path, v->notes[i].text, strlen(v->notes[i].text)) != 0)
            lost++;
    }
    if (rc != 0) {
        size_t el = strlen(err);
        if (lost)
            snprintf(err + el, errlen - el, " (%zu note%s could not be put back)", lost,
                     lost == 1 ? "" : "s");
        else if (!strstr(err, "nothing was changed"))
            snprintf(err + el, errlen - el, " (nothing was changed)");
    }
    for (size_t i = 0; i < v->count; i++)
        free(fresh[i]);
    free(fresh);
    free(staged);
    free(committed);
    if (rc != 0) {
        free(name);
        return -1;
    }
    if (rename_in_types(v, old, name, dry_run) != 0) {
        snprintf(err, errlen, "could not update .obsidian/types.json");
        free(name);
        return -1;
    }
    free(name);
    return 0;
}

/* ------------------------------------------------------------- the trash */

static void trash_push(TrashVec *t, TrashItem x)
{
    if (t->len == t->cap) {
        t->cap = t->cap ? t->cap * 2 : 16;
        t->items = xrealloc(t->items, t->cap * sizeof *t->items);
    }
    t->items[t->len++] = x;
}

static void trash_walk(const char *dir, const char *rel, int depth, TrashVec *out)
{
    DIR *d = opendir(dir);
    if (!d || depth > 32) {
        if (d)
            closedir(d);
        return;
    }
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.')
            continue;
        Buf path = {0}, r = {0};
        buf_adds(&path, dir);
        buf_adds(&path, "/");
        buf_adds(&path, e->d_name);
        if (*rel) {
            buf_adds(&r, rel);
            buf_adds(&r, "/");
        }
        buf_adds(&r, e->d_name);
        struct stat st;
        if (lstat(path.s, &st) == 0) {
            size_t n = strlen(e->d_name);
            if (S_ISDIR(st.st_mode)) {
                trash_walk(path.s, r.s, depth + 1, out);
            } else if (S_ISREG(st.st_mode) && n > 3 && strcmp(e->d_name + n - 3, ".md") == 0) {
                char *item = buf_take(&r);
                strip_md(item);
                trash_push(out, (TrashItem){ item, NULL, (long long)st.st_ctime });
            }
        }
        buf_free(&path);
        buf_free(&r);
    }
    closedir(d);
}

static int cmp_trash(const void *a, const void *b)
{
    const TrashItem *x = a, *y = b;
    if (x->deleted != y->deleted)
        return x->deleted > y->deleted ? -1 : 1;    /* newest first */
    return strcmp(x->rel, y->rel);
}

void ops_trash_list(const char *root, TrashVec *out)
{
    char *dir = join_root(root, ".trash", "");
    size_t start = out->len;
    trash_walk(dir, "", 0, out);
    free(dir);
    for (size_t i = start; i < out->len; i++) {
        TrashItem *t = &out->items[i];
        /* "Ideas 2" is "Ideas" deleted a second time, if "Ideas" is (or was)
         * there too: only then did cnotes add the number */
        char *as = xstrdup(t->rel);
        char *sp = strrchr(as, ' ');
        if (sp && sp[1] >= '2' && sp[1] <= '9' && strspn(sp + 1, "0123456789") == strlen(sp + 1)) {
            *sp = '\0';
            int sibling = 0;
            for (size_t j = start; j < out->len && !sibling; j++)
                sibling = strcmp(out->items[j].rel, as) == 0;
            if (!sibling)
                *sp = ' ';                      /* a note really called "X 2" */
        }
        t->restore_as = as;
    }
    if (out->len - start > 1)
        qsort(out->items + start, out->len - start, sizeof *out->items, cmp_trash);
}

void trash_free(TrashVec *t)
{
    for (size_t i = 0; i < t->len; i++) {
        free(t->items[i].rel);
        free(t->items[i].restore_as);
    }
    free(t->items);
    memset(t, 0, sizeof *t);
}

/* Removes the folders above .trash/<rel> that are now empty. */
static void prune_trash_dirs(const char *root, const char *rel)
{
    char *trash = join_root(root, ".trash", "");
    char *p = join_root(trash, rel, "");
    for (char *s = strrchr(p, '/'); s && (size_t)(s - p) > strlen(trash); s = strrchr(p, '/')) {
        *s = '\0';
        if (rmdir(p) != 0)
            break;                              /* not empty: stop */
    }
    free(p);
    free(trash);
}

static int trash_rel_ok(const char *trash_rel, char *err, size_t errlen)
{
    if (!*trash_rel || trash_rel[0] == '/' || strstr(trash_rel, "..")) {
        seterr(err, errlen, "not a note in the trash: %s", trash_rel);
        return 0;
    }
    return 1;
}

int ops_restore(const char *root, const char *trash_rel, const char *as,
                char *err, size_t errlen)
{
    if (!trash_rel_ok(trash_rel, err, errlen))
        return -1;
    char *name = xstrdup(as);
    strip_md(name);
    if (!valid_rel(name, err, errlen)) {
        free(name);
        return -1;
    }
    Buf tr = {0};
    buf_adds(&tr, ".trash/");
    buf_adds(&tr, trash_rel);
    char *from = ops_note_path(root, tr.s), *to = ops_note_path(root, name);
    buf_free(&tr);
    struct stat st;
    int rc = -1;
    if (lstat(from, &st) != 0) {
        seterr(err, errlen, "%s is not in the trash", trash_rel);
    } else if (lstat(to, &st) == 0) {
        seterr(err, errlen, "a note called %s is already there; restore it under another name",
               name);
    } else if (make_dirs(root, name, err, errlen) == 0) {
        if (rename(from, to) != 0) {
            seterr(err, errlen, "could not restore %s: %s", trash_rel, strerror(errno));
        } else {
            fsync_dir(to);
            fsync_dir(from);
            prune_trash_dirs(root, trash_rel);
            rc = 0;
        }
    }
    free(from);
    free(to);
    free(name);
    return rc;
}

int ops_trash_purge(const char *root, const char *trash_rel, char *err, size_t errlen)
{
    if (!trash_rel_ok(trash_rel, err, errlen))
        return -1;
    Buf tr = {0};
    buf_adds(&tr, ".trash/");
    buf_adds(&tr, trash_rel);
    char *path = ops_note_path(root, tr.s);
    buf_free(&tr);
    int rc = unlink(path);
    if (rc != 0)
        seterr(err, errlen, "could not delete %s: %s", trash_rel, strerror(errno));
    else
        fsync_dir(path), prune_trash_dirs(root, trash_rel);
    free(path);
    return rc ? -1 : 0;
}

int ops_add_task(const Vault *v, const Settings *s, time_t now, const char *line,
                 char *rel_out, size_t rel_len, char *err, size_t errlen)
{
    int created;
    char warn[400] = "";
    if (ops_daily_note(v, s, now, rel_out, rel_len, &created, warn, sizeof warn) != 0) {
        seterr(err, errlen, "%s", warn);
        return -1;
    }
    char *path = ops_note_path(v->root, rel_out);
    char *text = read_file(path);
    char *with = wl_add_item(text ? text : "", "Tasks", line);
    int rc = write_file_atomic(path, with, strlen(with));
    if (rc != 0)
        seterr(err, errlen, "cannot write %s.md", rel_out);
    free(with);
    free(text);
    free(path);
    return rc;
}
