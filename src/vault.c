#include "vault.h"

#include <ctype.h>
#include <dirent.h>
#include <regex.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "json.h"
#include "links.h"
#include "meta.h"

/* ------------------------------------------------------------ name index */

typedef struct {
    char *key;       /* lowercase; NULL = empty slot */
    size_t idx;
} Slot;

struct NameIndex {
    Slot *slots;
    size_t cap;      /* power of two, at least twice the entry count */
};

/* Is entry a a better answer than entry b for an ambiguous name? */
typedef int (*BetterFn)(const void *ctx, size_t a, size_t b);

static size_t hash_str(const char *s)
{
    size_t h = (size_t)1469598103934665603ULL;
    for (; *s; s++) {
        h ^= (unsigned char)*s;
        h *= (size_t)1099511628211ULL;
    }
    return h;
}

static int depth(const char *rel)
{
    int d = 0;
    for (; *rel; rel++)
        d += *rel == '/';
    return d;
}

/* Shallower path first, then shorter, then alphabetical: deterministic. */
static int better_rel(const char *ra, const char *rb)
{
    int da = depth(ra), db = depth(rb);
    if (da != db)
        return da < db;
    size_t la = strlen(ra), lb = strlen(rb);
    if (la != lb)
        return la < lb;
    return strcmp(ra, rb) < 0;
}

static int better_note(const void *ctx, size_t a, size_t b)
{
    const Vault *v = ctx;
    return better_rel(v->notes[a].rel, v->notes[b].rel);
}

static int better_att(const void *ctx, size_t a, size_t b)
{
    const StrVec *s = ctx;
    return better_rel(s->items[a], s->items[b]);
}

static struct NameIndex *index_new(size_t entries)
{
    struct NameIndex *ix = xmalloc(sizeof *ix);
    ix->cap = 16;
    while (ix->cap < entries * 2)
        ix->cap <<= 1;
    ix->slots = xmalloc(ix->cap * sizeof *ix->slots);
    memset(ix->slots, 0, ix->cap * sizeof *ix->slots);
    return ix;
}

/* Takes ownership of `key`. With `better` NULL the first entry always stays;
 * otherwise a better entry replaces it. */
static void index_put(struct NameIndex *ix, char *key, size_t idx,
                      BetterFn better, const void *ctx)
{
    size_t m = ix->cap - 1, h = hash_str(key) & m;
    for (;;) {
        Slot *s = &ix->slots[h];
        if (!s->key) {
            s->key = key;
            s->idx = idx;
            return;
        }
        if (strcmp(s->key, key) == 0) {
            if (better && s->idx != idx && better(ctx, idx, s->idx))
                s->idx = idx;
            free(key);
            return;
        }
        h = (h + 1) & m;
    }
}

static long index_get(const struct NameIndex *ix, const char *key)
{
    if (!ix || !*key)
        return -1;
    size_t m = ix->cap - 1, h = hash_str(key) & m;
    for (;;) {
        const Slot *s = &ix->slots[h];
        if (!s->key)
            return -1;
        if (strcmp(s->key, key) == 0)
            return (long)s->idx;
        h = (h + 1) & m;
    }
}

static void index_free(struct NameIndex *ix)
{
    if (!ix)
        return;
    for (size_t i = 0; i < ix->cap; i++)
        free(ix->slots[i].key);
    free(ix->slots);
    free(ix);
}

/* "a/b/C" becomes reachable as "a/b/c", "b/c" and "c". */
static void put_suffixes(struct NameIndex *ix, const char *rel, size_t idx,
                         BetterFn better, const void *ctx)
{
    char *low = str_lower(rel), *p = low;
    while ((p = strchr(p, '/')) != NULL) {
        p++;
        index_put(ix, xstrdup(p), idx, better, ctx);
    }
    index_put(ix, low, idx, better, ctx);
}

static void build_indexes(Vault *v)
{
    size_t total = 0;
    for (size_t i = 0; i < v->count; i++)
        total += (size_t)depth(v->notes[i].rel) + 1 + v->notes[i].aliases.len;
    v->index = index_new(total);
    for (size_t i = 0; i < v->count; i++)
        put_suffixes(v->index, v->notes[i].rel, i, better_note, v);
    for (size_t i = 0; i < v->count; i++)      /* aliases never override */
        for (size_t k = 0; k < v->notes[i].aliases.len; k++)
            index_put(v->index, str_lower(v->notes[i].aliases.items[k]), i, NULL, NULL);

    total = 0;
    for (size_t i = 0; i < v->attachments.len; i++)
        total += (size_t)depth(v->attachments.items[i]) + 1;
    v->att_index = index_new(total);
    for (size_t i = 0; i < v->attachments.len; i++)
        put_suffixes(v->att_index, v->attachments.items[i], i, better_att,
                     &v->attachments);
}

/* Lowercase lookup key: no leading "/" or "./", optionally no ".md". */
static char *norm_key(const char *t, int strip_md)
{
    while (t[0] == '/' || (t[0] == '.' && t[1] == '/'))
        t += t[0] == '/' ? 1 : 2;
    char *k = str_lower(t);
    size_t n = strlen(k);
    if (strip_md && n > 3 && strcmp(k + n - 3, ".md") == 0)
        k[n - 3] = '\0';
    return k;
}

long vault_resolve(const Vault *v, const char *target)
{
    char *k = norm_key(target, 1);
    long r = index_get(v->index, k);
    free(k);
    return r;
}

long vault_resolve_attachment(const Vault *v, const char *target)
{
    char *k = norm_key(target, 0);
    long r = index_get(v->att_index, k);
    free(k);
    return r;
}

/* `target` taken from the folder of `from_rel`, with "." and ".." worked
 * out: "projects/Plan" + "../people/Ann" -> "people/Ann". NULL if it climbs
 * out of the vault. */
static char *rel_join(const char *from_rel, const char *target)
{
    StrVec parts = {0};
    const char *slash = strrchr(from_rel, '/');
    char *all = xmalloc(strlen(from_rel) + strlen(target) + 2);
    sprintf(all, "%.*s%s%s", slash ? (int)(slash - from_rel) : 0, from_rel, slash ? "/" : "",
            target);
    int ok = 1;
    for (char *seg = all, *next; ok && seg; seg = next) {
        next = strchr(seg, '/');
        if (next)
            *next++ = '\0';
        if (!*seg || !strcmp(seg, "."))
            continue;
        if (!strcmp(seg, "..")) {
            if (parts.len)
                free(parts.items[--parts.len]);
            else
                ok = 0;
            continue;
        }
        sv_push(&parts, xstrdup(seg));
    }
    free(all);
    char *out = NULL;
    if (ok && parts.len) {
        Buf b = {0};
        for (size_t i = 0; i < parts.len; i++) {
            buf_adds(&b, i ? "/" : "");
            buf_adds(&b, parts.items[i]);
        }
        out = buf_take(&b);
    }
    sv_free(&parts);
    return out;
}

long vault_resolve_link(const Vault *v, const char *from_rel, const char *target, int md,
                        char **shown)
{
    if (shown)
        *shown = NULL;
    int dotted = !strncmp(target, "./", 2) || !strncmp(target, "../", 3) ||
                 !strcmp(target, ".") || !strcmp(target, "..");
    /* Markdown links are relative to the note's folder; so are [[wikilinks]]
     * that start with ./ or ../ (Obsidian's "Relative path to file"). */
    if ((md || dotted) && from_rel) {       /* the note's own folder first */
        int strict = dotted;
        char *r = rel_join(from_rel, target);
        long found = LINK_MISSING;
        if (r) {
            long i = vault_resolve(v, r);
            long at = vault_resolve_attachment(v, r);
            if (i >= 0 && str_ieq(v->notes[i].rel, r))
                found = i;
            else if (at >= 0 && str_ieq(v->attachments.items[at], r))
                found = LINK_ATTACHMENT;
        }
        if (found != LINK_MISSING || strict) {
            if (shown && r)
                *shown = r;
            else
                free(r);
            return found;
        }
        free(r);
    }
    long i = vault_resolve(v, target);
    if (i >= 0)
        return i;
    return vault_resolve_attachment(v, target) >= 0 ? LINK_ATTACHMENT : LINK_MISSING;
}

int vault_exclude(Vault *v, const char *patterns)
{
    int bad = 0;
    for (size_t i = 0; i < v->count; i++)
        v->notes[i].excluded = 0;
    for (const char *p = patterns ? patterns : ""; *p; ) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        char *pat = xstrndup(p, n);
        p += n + (e != NULL);
        size_t pl = strlen(pat);
        if (!pl) {
            free(pat);
            continue;
        }
        regex_t re;
        int is_re = pl > 2 && pat[0] == '/' && pat[pl - 1] == '/';
        int backref = 0;                    /* \1: glibc may take exponential time */
        for (size_t k = 0; k + 1 < pl; k++)  /* on it, and a vault's own settings */
            if (pat[k] == '\\' && isdigit((unsigned char)pat[k + 1]))   /* are not trusted */
                backref = 1;
        if (is_re) {
            pat[pl - 1] = '\0';
            if (backref || regcomp(&re, pat + 1, REG_EXTENDED | REG_NOSUB) != 0) {
                bad++;
                free(pat);
                continue;
            }
        }
        Buf path = {0};
        for (size_t i = 0; i < v->count; i++) {
            Note *nt = &v->notes[i];
            path.len = 0;
            buf_adds(&path, nt->rel);
            buf_adds(&path, ".md");
            if (is_re ? regexec(&re, path.s, 0, NULL, 0) == 0 : strncmp(path.s, pat, pl) == 0)
                nt->excluded = 1;
        }
        buf_free(&path);
        if (is_re)
            regfree(&re);
        free(pat);
    }
    return bad;
}

long vault_find_rel(const Vault *v, const char *rel)
{
    char *k = norm_key(rel, 1);
    long r = -1;
    for (size_t i = 0; i < v->count && r < 0; i++)
        if (str_ieq(v->notes[i].rel, k))
            r = (long)i;
    free(k);
    return r;
}

/* ------------------------------------------------------------------ scan */

static int has_md_ext(const char *name)
{
    size_t n = strlen(name);
    return n > 3 && strcmp(name + n - 3, ".md") == 0;
}

static char *join_path(const char *dir, const char *name)
{
    size_t dl = strlen(dir), nl = strlen(name);
    int slash = dl > 0 && dir[dl - 1] != '/';
    char *p = xmalloc(dl + nl + 2);
    memcpy(p, dir, dl);
    if (slash)
        p[dl++] = '/';
    memcpy(p + dl, name, nl + 1);
    return p;
}

static const char *rel_of(const Vault *v, const char *path)
{
    const char *rel = path + strlen(v->root);
    while (*rel == '/')
        rel++;
    return rel;
}

/* One pass over the note's links: the distinct targets (n->links, and in
 * n->link_md whether each was a Markdown link, which resolve differently:
 * vault_resolve_link), and each distinct target#anchor (n->refs). */
static void parse_links(Note *n)
{
    LinkScan sc;
    LinkSpan sp;
    size_t cap = 0;
    links_scan_init(&sc, n->text);
    while (links_scan_next(&sc, &sp)) {
        char *t = links_span_target(&sp);
        char *an = links_span_anchor(&sp);
        size_t link = LINKREF_SELF;
        if (t) {
            for (size_t k = 0; k < n->links.len; k++)
                if (str_ieq(n->links.items[k], t) && n->link_md.items[k] == (size_t)sp.md) {
                    link = k;
                    break;
                }
            if (link == LINKREF_SELF) {     /* a new target */
                link = n->links.len;
                sv_push(&n->links, xstrdup(t));
                iv_push(&n->link_md, (size_t)sp.md);
            }
        }
        int named = t != NULL;
        free(t);
        if (link == LINKREF_SELF && (named || !an)) {
            free(an);                       /* empty link */
            continue;
        }
        int embed = sp.open > n->text && sp.open[-1] == '!';
        size_t k;
        for (k = 0; k < n->nrefs; k++) {
            const LinkRef *r = &n->refs[k];
            if (r->link == link && ((!r->anchor && !an) ||
                                    (r->anchor && an && str_ieq(r->anchor, an))))
                break;
        }
        if (k < n->nrefs) {
            n->refs[k].embed |= embed;
            free(an);
            continue;
        }
        if (n->nrefs == cap) {
            cap = cap ? cap * 2 : 4;
            n->refs = xrealloc(n->refs, cap * sizeof *n->refs);
        }
        n->refs[n->nrefs++] = (LinkRef){ link, an, embed, 0 };
    }
}

static int names_only;                      /* vault_load_names: read no note */

static void add_note(Vault *v, char *path, const char *filename)
{
    char *text = names_only ? (access(path, R_OK) == 0 ? xstrdup("") : NULL)
                            : read_file(path);
    if (!text) {
        free(path);
        return;
    }
    if (v->count == v->cap) {
        v->cap = v->cap ? v->cap * 2 : 64;
        v->notes = xrealloc(v->notes, v->cap * sizeof *v->notes);
    }
    Note *n = &v->notes[v->count++];
    memset(n, 0, sizeof *n);

    const char *rel = rel_of(v, path);
    n->path = path;
    n->rel = xstrndup(rel, strlen(rel) - 3);
    n->title = xstrndup(filename, strlen(filename) - 3);
    n->text = text;
    meta_parse(n);
    parse_links(n);
}

#define MAX_DEPTH 128                       /* folders deeper are not read */
#define MAX_NOTE_BYTES (64L << 20)          /* larger .md files: not notes */

/* A temp file of write_file_stage's more than an hour old: what was being
 * written then never replaced its note (cnotes stopped first), and the
 * journal, if any, has already been finished. A fresh one may be another
 * cnotes writing right now, so it is left alone. */
static int is_stale_tmp(const char *name, const struct stat *st)
{
    size_t n = strlen(name), t = strlen(".md.cnotes-tmp");
    return n > t && strcmp(name + n - t, ".md.cnotes-tmp") == 0 &&
           st->st_mtime < time(NULL) - 3600;
}

static void scan_dir(Vault *v, const char *dir, int depth)
{
    DIR *d = depth < MAX_DEPTH ? opendir(dir) : NULL;
    if (!d)
        return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.')
            continue;               /* ., .., .git, .obsidian, .trash, ... */
        char *path = join_path(dir, e->d_name);
        struct stat st;
        /* lstat: symlinks are skipped, so symlink loops cannot hang us */
        int ok = lstat(path, &st) == 0;
        if (ok && S_ISDIR(st.st_mode)) {
            scan_dir(v, path, depth + 1);
            free(path);
        } else if (ok && S_ISREG(st.st_mode) && has_md_ext(e->d_name) &&
                   st.st_size <= MAX_NOTE_BYTES) {
            add_note(v, path, e->d_name);   /* takes ownership of path */
        } else if (ok && S_ISREG(st.st_mode) && is_stale_tmp(e->d_name, &st)) {
            unlink(path);                   /* left by a write that never finished */
            free(path);
        } else {
            if (ok && S_ISREG(st.st_mode))
                sv_push(&v->attachments, xstrdup(rel_of(v, path)));
            free(path);
        }
    }
    closedir(d);
}

/* Notes sort by title ignoring case (str_icmp), then by path. Each title is
 * folded once (str_fold_key) rather than at every comparison, which was a
 * fifth of loading a large vault. */
typedef struct {
    char *key;
    const Note *n;
} SortKey;

static int cmp_key(const void *a, const void *b)
{
    const SortKey *x = a, *y = b;
    int c = strcmp(x->key, y->key);
    return c ? c : strcmp(x->n->rel, y->n->rel);
}

static void sort_notes(Vault *v)
{
    SortKey *k = xmalloc(v->count * sizeof *k);
    for (size_t i = 0; i < v->count; i++)
        k[i] = (SortKey){ str_fold_key(v->notes[i].title), &v->notes[i] };
    qsort(k, v->count, sizeof *k, cmp_key);
    Note *sorted = xmalloc(v->count * sizeof *sorted);
    for (size_t i = 0; i < v->count; i++) {
        sorted[i] = *k[i].n;
        free(k[i].key);
    }
    free(k);
    free(v->notes);
    v->notes = sorted;
    v->cap = v->count;
}

/* .obsidian/types.json: {"types": {"due": "date", "cast": "multitext"}} */
static void load_types(Vault *v)
{
    char *path = join_path(v->root, ".obsidian/types.json");
    char *text = read_file(path);
    free(path);
    if (!text)
        return;
    JsonValue doc;
    if (json_parse(text, &doc) == 0) {
        const JsonValue *t = json_object_get(&doc, "types");
        for (size_t k = 0; t && t->type == JSON_OBJECT && k < t->len; k++) {
            int kind = t->items[k].type == JSON_STRING ? props_kind_from_obsidian(t->items[k].str) : -1;
            if (kind >= 0) {
                sv_push(&v->ptype_names, xstrdup(t->keys[k]));
                iv_push(&v->ptype_kinds, (size_t)kind);
            }
        }
        json_value_free(&doc);
    }
    free(text);
}

int vault_prop_type(const Vault *v, const char *name)
{
    for (size_t k = 0; k < v->ptype_names.len; k++)
        if (str_ieq(v->ptype_names.items[k], name))
            return (int)v->ptype_kinds.items[k];
    return -1;
}

/* A file's modification time to the nanosecond: macOS and the BSDs name
 * the field st_mtimespec, Linux and POSIX 2008 st_mtim. */
#if defined(__APPLE__)
#define ST_MTIM(st) ((st)->st_mtimespec)
#else
#define ST_MTIM(st) ((st)->st_mtim)
#endif

static unsigned long long fp_entry(const char *path, const struct stat *st)
{
    unsigned long long h = 1469598103934665603ULL;   /* FNV-1a */
    for (const char *p = path; *p; p++)
        h = (h ^ (unsigned char)*p) * 1099511628211ULL;
    unsigned long long parts[3] = { (unsigned long long)st->st_size,
                                    (unsigned long long)ST_MTIM(st).tv_sec,
                                    (unsigned long long)ST_MTIM(st).tv_nsec };
    for (int k = 0; k < 3; k++)
        h = (h ^ parts[k]) * 1099511628211ULL;
    return h;
}

/* Sums the entries (in any order: readdir's order may change) under dir. */
static unsigned long long fp_dir(const char *dir, int depth)
{
    unsigned long long sum = 0;
    DIR *d = depth < MAX_DEPTH ? opendir(dir) : NULL;
    if (!d)
        return 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.')
            continue;
        char *path = join_path(dir, e->d_name);
        struct stat st;
        if (lstat(path, &st) == 0 && (S_ISDIR(st.st_mode) || S_ISREG(st.st_mode))) {
            sum += fp_entry(path, &st);
            if (S_ISDIR(st.st_mode))
                sum += fp_dir(path, depth + 1);
        }
        free(path);
    }
    closedir(d);
    return sum;
}

unsigned long long vault_fingerprint(const char *root)
{
    unsigned long long sum = fp_dir(root, 0);
    char *types = join_path(root, ".obsidian/types.json");
    struct stat st;
    if (stat(types, &st) == 0)
        sum += fp_entry(types, &st);
    free(types);
    return sum;
}

static int load(Vault *v, const char *root, int names)
{
    memset(v, 0, sizeof *v);
    struct stat st;
    if (stat(root, &st) != 0 || !S_ISDIR(st.st_mode))
        return -1;
    v->root = xstrdup(root);
    v->recovered = journal_recover(root);   /* a change cut short: finish it */
    if (!names)
        v->stamp = vault_fingerprint(root); /* before reading: a change made */
    names_only = names;                        /* meanwhile shows up next time */
    scan_dir(v, root, 0);
    names_only = 0;
    if (v->count && v->count < v->cap) {    /* the doubling's room, given back */
        v->notes = xrealloc(v->notes, v->count * sizeof *v->notes);
        v->cap = v->count;
    }
    if (v->count > 1)
        sort_notes(v);

    for (size_t i = 1; i < v->count; i++)
        if (str_ieq(v->notes[i].title, v->notes[i - 1].title))
            v->notes[i].dup_title = v->notes[i - 1].dup_title = 1;

    build_indexes(v);
    load_types(v);
    for (size_t i = 0; i < v->count; i++) {
        Note *n = &v->notes[i];
        n->link_idx = xmalloc((n->links.len + 1) * sizeof *n->link_idx);
        for (size_t k = 0; k < n->links.len; k++) {
            char *shown;
            n->link_idx[k] = vault_resolve_link(v, n->rel, n->links.items[k],
                                                (int)n->link_md.items[k], &shown);
            if (shown) {                    /* found from the note's folder: its path */
                free(n->links.items[k]);
                n->links.items[k] = shown;
            }
        }
    }
    return 0;
}

int vault_load(Vault *v, const char *root)
{
    return load(v, root, 0);
}

int vault_load_names(Vault *v, const char *root)
{
    return load(v, root, 1);
}

void vault_free(Vault *v)
{
    for (size_t i = 0; i < v->count; i++) {
        Note *n = &v->notes[i];
        free(n->path);
        free(n->rel);
        free(n->title);
        free(n->text);
        free(n->link_idx);
        for (size_t k = 0; k < n->nrefs; k++)
            free(n->refs[k].anchor);
        free(n->refs);
        sv_free(&n->links);
        iv_free(&n->link_md);
        sv_free(&n->tags);
        sv_free(&n->aliases);
        props_free(&n->props);
    }
    sv_free(&v->ptype_names);
    iv_free(&v->ptype_kinds);
    index_free(v->index);
    index_free(v->att_index);
    sv_free(&v->attachments);
    free(v->notes);
    free(v->root);
    memset(v, 0, sizeof *v);
}

/* ------------------------------------------------------------------ tags */

typedef struct {
    char *name;
    size_t count;
} TagCount;

static int cmp_tag(const void *a, const void *b)
{
    return strcmp(((const TagCount *)a)->name, ((const TagCount *)b)->name);
}

void vault_tags(const Vault *v, StrVec *names, IdxVec *counts)
{
    TagCount *t = NULL;
    size_t n = 0, cap = 0;

    for (size_t i = 0; i < v->count; i++) {
        const StrVec *tags = &v->notes[i].tags;
        for (size_t k = 0; k < tags->len; k++) {
            size_t j;
            for (j = 0; j < n; j++)
                if (strcmp(t[j].name, tags->items[k]) == 0)
                    break;
            if (j < n) {
                t[j].count++;
                continue;
            }
            if (n == cap) {
                cap = cap ? cap * 2 : 32;
                t = xrealloc(t, cap * sizeof *t);
            }
            t[n].name = xstrdup(tags->items[k]);
            t[n].count = 1;
            n++;
        }
    }
    if (n > 1)
        qsort(t, n, sizeof *t, cmp_tag);
    for (size_t j = 0; j < n; j++) {
        sv_push(names, t[j].name);          /* ownership moves to `names` */
        iv_push(counts, t[j].count);
    }
    free(t);
}

typedef struct {
    const char *name;
    size_t count;
    size_t kinds[PROP_OTHER + 1];
} PropCount;

static int cmp_propcount(const void *a, const void *b)
{
    const PropCount *x = a, *y = b;
    int r = str_icmp(x->name, y->name);
    return r ? r : strcmp(x->name, y->name);
}

static int common_kind(const Vault *v, const PropCount *p)
{
    int declared = vault_prop_type(v, p->name);
    if (declared >= 0)
        return declared;
    int best = PROP_NULL;
    size_t most = 0;
    for (int k = 0; k <= PROP_OTHER; k++)
        if (k != PROP_NULL && p->kinds[k] > most) {
            most = p->kinds[k];
            best = k;
        }
    return best;
}

static size_t collect_props(const Vault *v, PropCount **out)
{
    PropCount *t = NULL;
    size_t n = 0, cap = 0;
    for (size_t i = 0; i < v->count; i++) {
        const PropVec *pv = &v->notes[i].props;
        for (size_t k = 0; k < pv->len; k++) {
            size_t j;
            for (j = 0; j < n; j++)
                if (str_ieq(t[j].name, pv->items[k].name))
                    break;
            if (j == n) {
                if (n == cap) {
                    cap = cap ? cap * 2 : 32;
                    t = xrealloc(t, cap * sizeof *t);
                }
                memset(&t[n], 0, sizeof t[n]);
                t[n].name = pv->items[k].name;
                n++;
            }
            t[j].count++;
            t[j].kinds[pv->items[k].kind]++;
        }
    }
    *out = t;
    return n;
}

void vault_props(const Vault *v, StrVec *names, IdxVec *counts, IdxVec *kinds)
{
    PropCount *t;
    size_t n = collect_props(v, &t);
    if (n > 1)
        qsort(t, n, sizeof *t, cmp_propcount);
    for (size_t j = 0; j < n; j++) {
        sv_push(names, xstrdup(t[j].name));
        iv_push(counts, t[j].count);
        iv_push(kinds, (size_t)common_kind(v, &t[j]));
    }
    free(t);
}

int vault_prop_kind(const Vault *v, const char *name)
{
    PropCount *t;
    size_t n = collect_props(v, &t);
    int kind = vault_prop_type(v, name);
    for (size_t j = 0; j < n && kind < 0; j++)
        if (str_ieq(t[j].name, name))
            kind = common_kind(v, &t[j]);
    free(t);
    return kind < 0 ? PROP_TEXT : kind;
}
