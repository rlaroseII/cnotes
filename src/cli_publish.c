/*
 * cnotes publish FOLDER: a folder of notes as a static website, for people
 * without cnotes or Obsidian: a page per note (links between them work,
 * each page lists what links to it), an index with a filter, and the
 * images and files the pages use. Plain HTML and one stylesheet in each
 * page; nothing to install, serve it from anywhere or open it as files.
 */
#define _XOPEN_SOURCE 700
#include "cli.h"
#include "inventory.h"
#include "props.h"
#include "publish.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define MANIFEST ".cnotes-site"

static const char CSS[] =
    ":root{--bg:#fdfdfc;--fg:#1f2328;--mute:#6b7280;--line:#e5e7eb;--accent:#2563eb;"
    "--code:#f3f4f6;--mark:#fde68a}"
    "@media(prefers-color-scheme:dark){:root{--bg:#16181d;--fg:#e6e6e6;--mute:#9ca3af;"
    "--line:#2d3139;--accent:#7aa2f7;--code:#22262e;--mark:#7c6a1c}}"
    "*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--fg);"
    "font:16px/1.6 system-ui,-apple-system,'Segoe UI',sans-serif}"
    "nav,main,footer{max-width:46rem;margin:0 auto;padding:0 1.2rem}"
    "nav{padding-top:1rem;font-size:.9rem}nav a{color:var(--mute);text-decoration:none}"
    "main{padding-bottom:2rem}h1,h2,h3,h4{line-height:1.25;margin:1.6em 0 .5em}"
    "h1.title{margin-top:.6em}a{color:var(--accent)}"
    ".unpublished{color:var(--mute);border-bottom:1px dotted var(--mute)}"
    "code{background:var(--code);padding:.1em .3em;border-radius:4px;font-size:.9em}"
    "pre{background:var(--code);padding:.8rem 1rem;border-radius:6px;overflow-x:auto}"
    "pre code{padding:0;background:none}blockquote{margin:1em 0;padding:.1em 1em;"
    "border-left:3px solid var(--line);color:var(--mute)}"
    ".callout{margin:1em 0;padding:.5em 1em;border-left:3px solid var(--accent);"
    "background:var(--code);border-radius:4px}.callout-title{font-weight:600;margin:.3em 0}"
    ".callout-warning,.callout-caution,.callout-danger{border-color:#d97706}"
    "table{border-collapse:collapse;margin:1em 0;display:block;overflow-x:auto}"
    "th,td{border:1px solid var(--line);padding:.35em .7em;text-align:left}"
    "mark{background:var(--mark);color:inherit}img{max-width:100%}"
    "li.task{list-style:none;margin-left:-1.3em}"
    ".tag{color:var(--accent);font-size:.9em}.props{font-size:.9em;color:var(--mute);"
    "margin:.5em 0 1.5em}.props td{border:none;padding:.1em .8em .1em 0}"
    ".backlinks{margin-top:3rem;padding-top:1rem;border-top:1px solid var(--line);"
    "font-size:.95em}.backlinks h2{font-size:1rem;color:var(--mute);margin-top:0}"
    "footer{color:var(--mute);font-size:.8rem;padding-bottom:2rem}"
    "#q{width:100%;padding:.5em .7em;font-size:1rem;border:1px solid var(--line);"
    "border-radius:6px;background:var(--bg);color:var(--fg);margin:.5em 0 1em}"
    "ul.pages{padding-left:1.2em}.folder{color:var(--mute);font-size:.85em}";

typedef struct {
    const Ctx *c;
    const Vault *v;
    const char *folder;     /* "" for the whole vault */
    char *pub;              /* per note: 1 if it gets a page */
    size_t from;            /* the note being written */
    char prefix[256];       /* "../" per folder deep the page is */
    StrVec *files;          /* attachments to copy (vault-relative) */
} Site;

/* A note's page, relative to the site: its path under the folder, .html */
static void page_rel(const Site *s, const Note *n, Buf *out)
{
    size_t fl = strlen(s->folder);
    const char *r = fl ? n->rel + fl + 1 : n->rel;
    buf_adds(out, r);
    if (str_ieq(r, "index"))                /* (index.html is the site's own, and Index.html
                                               would be the same file on macOS and Windows) */
        buf_adds(out, " (note)");
    buf_adds(out, ".html");
}

static int is_image(const char *name)
{
    const char *dot = strrchr(name, '.');
    static const char *const ext[] = { ".png", ".jpg", ".jpeg", ".gif", ".svg", ".webp",
                                       ".avif", ".bmp", NULL };
    for (size_t i = 0; dot && ext[i]; i++)
        if (!str_ieq(dot, ext[i]))
            continue;
        else
            return 1;
    return 0;
}

static int site_link(void *ctx, const char *target, int md, int embed, char *href, size_t n)
{
    Site *s = ctx;
    const Note *from = &s->v->notes[s->from];
    char t[1100];                           /* (a Markdown link names the file: .md off) */
    snprintf(t, sizeof t, "%s", target);
    size_t tl = strlen(t);
    if (md && tl > 3 && str_ieq(t + tl - 3, ".md"))
        t[tl - 3] = '\0';
    long idx = vault_resolve_link(s->v, from->rel, t, md, NULL);
    Buf b = {0};
    int r = 0;
    if (idx >= 0 && s->pub[idx]) {
        buf_adds(&b, s->prefix);
        Buf p = {0};
        page_rel(s, &s->v->notes[idx], &p);
        pub_url(&b, p.s);
        buf_free(&p);
        r = 1;
    } else if (idx == LINK_ATTACHMENT) {
        long a = vault_resolve_attachment(s->v, target);
        if (a < 0 && md) {                  /* (a path from the note's folder) */
            char rel[1200];
            const char *slash = strrchr(from->rel, '/');
            snprintf(rel, sizeof rel, "%.*s%s%s", slash ? (int)(slash - from->rel) : 0,
                     from->rel, slash ? "/" : "", target);
            a = vault_resolve_attachment(s->v, rel);
        }
        if (a >= 0) {
            const char *rel = s->v->attachments.items[a];
            int have = 0;
            for (size_t i = 0; i < s->files->len && !have; i++)
                have = !strcmp(s->files->items[i], rel);
            if (!have)
                sv_push(s->files, xstrdup(rel));
            buf_adds(&b, s->prefix);
            buf_adds(&b, "_files/");
            pub_url(&b, rel);
            r = embed && is_image(rel) ? 2 : 1;
        }
    }
    if (r && b.len < n)
        memcpy(href, b.s, b.len + 1);
    else
        r = 0;
    buf_free(&b);
    return r;
}

static int mkdirs(const char *path)
{
    char buf[4096];
    if (snprintf(buf, sizeof buf, "%s", path) >= (int)sizeof buf)
        return -1;
    for (char *p = buf + 1; *p; p++)
        if (*p == '/') {
            *p = '\0';
            if (mkdir(buf, 0755) != 0 && errno != EEXIST)
                return -1;
            *p = '/';
        }
    return mkdir(buf, 0755) != 0 && errno != EEXIST ? -1 : 0;
}

/* Writes `rel` (site-relative) with `data`, its folders made; adds it to `made`. */
static int put(const char *dir, const char *rel, const char *data, size_t len, StrVec *made)
{
    Buf p = {0};
    buf_adds(&p, dir);
    buf_adds(&p, "/");
    buf_adds(&p, rel);
    char *slash = strrchr(p.s, '/');
    *slash = '\0';
    int bad = mkdirs(p.s) != 0;
    *slash = '/';
    if (!bad)
        bad = write_file_atomic(p.s, data, len) != 0;
    if (bad)
        fprintf(stderr, "cnotes: cannot write %s: %s\n", p.s, strerror(errno));
    else {
        chmod(p.s, 0644);
        sv_push(made, xstrdup(rel));
    }
    buf_free(&p);
    return bad ? -1 : 0;
}

static void head(Buf *b, const char *title, const char *prefix, const char *site)
{
    buf_adds(b, "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n"
                "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
                "<meta name=\"generator\" content=\"cnotes\">\n<title>");
    pub_escape(b, title, strlen(title));
    buf_adds(b, "</title>\n<style>");
    buf_adds(b, CSS);
    buf_adds(b, "</style>\n</head>\n<body>\n<nav><a href=\"");
    buf_adds(b, prefix);
    buf_adds(b, "index.html\">");
    pub_escape(b, site, strlen(site));
    buf_adds(b, "</a></nav>\n<main>\n");
}

static void foot(Buf *b, const char *made)
{
    buf_adds(b, "</main>\n<footer>");
    pub_escape(b, made, strlen(made));
    buf_adds(b, "</footer>\n</body>\n</html>\n");
}

/* Does the note's text start with a "# " heading (shown, so no title above it)? */
static int starts_with_h1(const Note *n)
{
    const char *p = n->text + n->body_off;
    while (*p == '\n' || *p == '\r' || *p == ' ')
        p++;
    return p[0] == '#' && p[1] == ' ';
}

static int hidden(const Note *n)
{
    const Property *p = props_get(&n->props, "publish");
    const char *v = p && p->values.len ? p->values.items[0] : "";
    return str_ieq(v, "false") || str_ieq(v, "no") || str_ieq(v, "off");
}

int cmd_publish(const Ctx *c, const Vault *v)
{
    if (c->argc != 1) {
        fprintf(stderr, "usage: cnotes publish FOLDER [--to DIR] [--title TEXT] [--dry-run]\n"
                        "  a folder of notes as a website (. for the whole vault); "
                        "~/cnotes-site/FOLDER unless --to\n");
        return 2;
    }
    char folder[512];
    snprintf(folder, sizeof folder, "%s", c->argv[0]);
    size_t fl = strlen(folder);
    while (fl && folder[fl - 1] == '/')
        folder[--fl] = '\0';
    if (!strcmp(folder, "."))
        folder[0] = '\0', fl = 0;
    if (fl && !inv_folder_ok(folder)) {
        fprintf(stderr, "cnotes: '%s' is not a folder in the vault\n", folder);
        return 2;
    }
    Site s = { c, v, folder, xmalloc(v->count + 1), 0, "", NULL };
    StrVec files = {0}, made = {0};
    s.files = &files;
    size_t npages = 0;
    for (size_t i = 0; i < v->count; i++) {
        const Note *n = &v->notes[i];
        int in = !fl || (!strncmp(n->rel, folder, fl) && n->rel[fl] == '/');
        s.pub[i] = (char)(in && !hidden(n) && !n->excluded);
        npages += (size_t)s.pub[i];
    }
    if (!npages) {
        fprintf(stderr, "cnotes: no notes in '%s' to publish\n", fl ? folder : ".");
        free(s.pub);
        return 2;
    }
    char dir[2048];
    const char *home = getenv("HOME");
    const char *base = fl ? strrchr(folder, '/') : NULL;
    base = base ? base + 1 : fl ? folder : "vault";
    if (c->to)
        snprintf(dir, sizeof dir, "%s", c->to);
    else
        snprintf(dir, sizeof dir, "%s/cnotes-site/%s", home ? home : ".", base);
    const char *site = c->title ? c->title : base;

    /* the folder: new, empty, or one cnotes made (its manifest) */
    Buf mp = {0};
    buf_adds(&mp, dir);
    buf_adds(&mp, "/" MANIFEST);
    char *old = read_file(mp.s);
    struct stat st;
    if (!old && stat(dir, &st) == 0) {
        int empty = 1;
        if (S_ISDIR(st.st_mode))            /* (rmdir works only on an empty one) */
            empty = rmdir(dir) == 0 && mkdir(dir, 0755) == 0;
        if (!S_ISDIR(st.st_mode) || !empty) {
            fprintf(stderr, "cnotes: %s is not empty and not a site cnotes made: choose "
                    "another with --to\n", dir);
            buf_free(&mp);
            free(s.pub);
            return 2;
        }
    }
    if (c->dry) {
        printf("would write %zu page%s and the index to %s\n", npages, npages == 1 ? "" : "s",
               dir);
        buf_free(&mp);
        free(old);
        free(s.pub);
        return 0;
    }

    time_t now = cn_now();
    struct tm tm;
    char when[40], made_s[120];
    strftime(when, sizeof when, "%Y-%m-%d %H:%M", localtime_r(&now, &tm));
    snprintf(made_s, sizeof made_s, "Published %s with cnotes", when);
    int bad = 0;
    for (size_t i = 0; i < v->count; i++) {
        if (!s.pub[i])
            continue;
        const Note *n = &v->notes[i];
        s.from = i;
        Buf pr = {0};
        page_rel(&s, n, &pr);
        s.prefix[0] = '\0';
        for (const char *q = pr.s; *q; q++)
            if (*q == '/' && strlen(s.prefix) + 4 < sizeof s.prefix)
                strcat(s.prefix, "../");
        Buf b = {0};
        head(&b, n->title, s.prefix, site);
        if (!starts_with_h1(n)) {
            buf_adds(&b, "<h1 class=\"title\">");
            pub_escape(&b, n->title, strlen(n->title));
            buf_adds(&b, "</h1>\n");
        }
        size_t shown = 0;                   /* the note's properties, as a small table */
        for (size_t k = 0; k < n->props.len; k++) {
            const Property *p = &n->props.items[k];
            if (str_ieq(p->name, "publish") || str_ieq(p->name, "aliases") ||
                str_ieq(p->name, "cssclasses") || str_ieq(p->name, "secret") || !p->values.len)
                continue;
            buf_adds(&b, shown++ ? "<tr><td>" : "<table class=\"props\">\n<tr><td>");
            pub_escape(&b, p->name, strlen(p->name));
            buf_adds(&b, "</td><td>");
            for (size_t j = 0; j < p->values.len; j++) {
                if (j)
                    buf_adds(&b, ", ");
                pub_escape(&b, p->values.items[j], strlen(p->values.items[j]));
            }
            buf_adds(&b, "</td></tr>\n");
        }
        if (shown)
            buf_adds(&b, "</table>\n");
        pub_render(n->text, n->body_off, site_link, &s, &b);
        size_t nb = 0;                      /* what links here */
        for (size_t j = 0; j < v->count; j++) {
            if (j == i || !s.pub[j])
                continue;
            const Note *m = &v->notes[j];
            int links = 0;
            for (size_t k = 0; k < m->links.len && !links; k++)
                links = m->link_idx[k] == (long)i;
            if (!links)
                continue;
            buf_adds(&b, nb++ ? "<li><a href=\"" : "<section class=\"backlinks\">\n"
                                                    "<h2>Linked from</h2>\n<ul>\n<li><a href=\"");
            Buf mr = {0};
            page_rel(&s, m, &mr);
            buf_adds(&b, s.prefix);
            pub_url(&b, mr.s);
            buf_free(&mr);
            buf_adds(&b, "\">");
            pub_escape(&b, m->title, strlen(m->title));
            buf_adds(&b, "</a></li>\n");
        }
        if (nb)
            buf_adds(&b, "</ul>\n</section>\n");
        foot(&b, made_s);
        bad |= put(dir, pr.s, b.s, b.len, &made) != 0;
        buf_free(&b);
        buf_free(&pr);
    }
    for (size_t i = 0; i < files.len; i++) {   /* the images and files they use */
        Buf src = {0}, rel = {0};
        buf_adds(&src, v->root);
        buf_adds(&src, "/");
        buf_adds(&src, files.items[i]);
        size_t len;
        char *data = read_file_len(src.s, &len);
        buf_adds(&rel, "_files/");
        buf_adds(&rel, files.items[i]);
        if (data)
            bad |= put(dir, rel.s, data, len, &made) != 0;
        free(data);
        buf_free(&src);
        buf_free(&rel);
    }
    Buf ix = {0};                           /* the index */
    s.prefix[0] = '\0';
    head(&ix, site, "", site);
    buf_adds(&ix, "<h1 class=\"title\">");
    pub_escape(&ix, site, strlen(site));
    buf_adds(&ix, "</h1>\n<input id=\"q\" type=\"search\" placeholder=\"Filter the pages\" "
                  "aria-label=\"Filter the pages\">\n<ul class=\"pages\" id=\"pages\">\n");
    for (size_t i = 0; i < v->count; i++) {
        if (!s.pub[i])
            continue;
        const Note *n = &v->notes[i];
        Buf pr = {0}, key = {0};
        page_rel(&s, n, &pr);
        for (const char *q = n->rel + (fl ? fl + 1 : 0); *q; q++)
            buf_add(&key, &(char){ (char)(*q >= 'A' && *q <= 'Z' ? *q + 32 : *q) }, 1);
        buf_adds(&ix, "<li data-t=\"");
        pub_escape(&ix, key.s, key.len);
        buf_adds(&ix, "\"><a href=\"");
        pub_url(&ix, pr.s);
        buf_adds(&ix, "\">");
        pub_escape(&ix, n->title, strlen(n->title));
        buf_adds(&ix, "</a>");
        const char *sl = strrchr(n->rel + (fl ? fl + 1 : 0), '/');
        if (sl) {
            const char *f0 = n->rel + (fl ? fl + 1 : 0);
            buf_adds(&ix, " <span class=\"folder\">");
            pub_escape(&ix, f0, (size_t)(sl - f0));
            buf_adds(&ix, "</span>");
        }
        buf_adds(&ix, "</li>\n");
        buf_free(&pr);
        buf_free(&key);
    }
    buf_adds(&ix, "</ul>\n<script>document.getElementById('q').oninput=function(){"
                  "var q=this.value.toLowerCase();document.querySelectorAll('#pages li')"
                  ".forEach(function(li){li.style.display=li.dataset.t.indexOf(q)<0?'none':''})"
                  "}</script>\n");
    foot(&ix, made_s);
    bad |= put(dir, "index.html", ix.s, ix.len, &made) != 0;
    buf_free(&ix);

    /* the files an earlier publish wrote that this one did not: gone */
    size_t removed = 0;
    for (const char *p = old ? old : ""; *p; ) {
        const char *e = strchr(p, '\n');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        char rel[2048];
        snprintf(rel, sizeof rel, "%.*s", (int)(l < 2000 ? l : 2000), p);
        int keep = !rel[0] || strstr(rel, "..") || rel[0] == '/';
        for (size_t i = 0; i < made.len && !keep; i++)
            keep = !strcmp(made.items[i], rel);
        if (!keep) {
            Buf f = {0};
            buf_adds(&f, dir);
            buf_adds(&f, "/");
            buf_adds(&f, rel);
            if (unlink(f.s) == 0) {
                removed++;
                for (char *sl = strrchr(f.s, '/'); sl && sl > f.s + strlen(dir);
                     sl = strrchr(f.s, '/')) {
                    *sl = '\0';
                    if (rmdir(f.s) != 0)
                        break;              /* (only folders left empty) */
                }
            }
            buf_free(&f);
        }
        if (!e)
            break;
        p = e + 1;
    }
    Buf man = {0};
    for (size_t i = 0; i < made.len; i++) {
        buf_adds(&man, made.items[i]);
        buf_adds(&man, "\n");
    }
    write_file_atomic(mp.s, man.s ? man.s : "", man.len);
    char *abs = realpath(dir, NULL);
    printf("published %zu page%s%s to %s%s\n  open file://%s/index.html, or copy the folder to "
           "a web server\n", npages, npages == 1 ? "" : "s", files.len ? " and their files" : "",
           dir, removed ? " (pages gone since the last time: removed)" : "", abs ? abs : dir);
    free(abs);
    buf_free(&man);
    buf_free(&mp);
    free(old);
    free(s.pub);
    sv_free(&files);
    sv_free(&made);
    return bad ? 1 : 0;
}
