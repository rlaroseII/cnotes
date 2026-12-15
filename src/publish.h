#ifndef PUBLISH_H
#define PUBLISH_H
/* A note's Markdown as HTML, for cnotes publish: a static site anyone can
 * open without cnotes. Everything from the note is escaped (its own HTML
 * included), and a link only becomes one to http(s), mailto or a page or
 * file the site has. No I/O here: cli_publish.c writes the files. */
#include "util.h"

/* What a link points to, asked of the caller: `target` as written (no
 * anchor), `md` 1 for a Markdown link, `embed` 1 for ![[...]]. Return 1 and
 * write the href (relative to the page, %-encoded) to `href`, 2 for an
 * image the site has (same), or 0 for none (the words shown as text). */
typedef int (*PubLink)(void *ctx, const char *target, int md, int embed, char *href, size_t n);

/* The pages' stylesheet (one <style> each): screen, dark mode, and paper,
 * where the menus, the filter and the backlinks are left off. */
extern const char publish_css[];

/* `text` from `body_off` (after the frontmatter) as HTML into `out`. */
void pub_render(const char *text, size_t body_off, PubLink link, void *ctx, Buf *out);

/* &, <, >, " and ' escaped. */
void pub_escape(Buf *out, const char *s, size_t n);

/* A heading's id, as [[note#Heading]] links to it: lowercase letters and
 * digits (and any UTF-8), the rest runs of '-'. */
void pub_slug(const char *s, size_t n, char *out, size_t outn);

/* `path` %-encoded for an href ('/' kept). */
void pub_url(Buf *out, const char *path);

#endif
