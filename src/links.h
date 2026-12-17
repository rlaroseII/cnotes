#ifndef LINKS_H
#define LINKS_H

#include "util.h"
#include "vault.h"

/*
 * Walks the links of a note in order, skipping fenced code blocks (``` or
 * ~~~) and `inline code`, as Obsidian does. Links never span lines. Two
 * kinds: wikilinks, [[Note#Heading|shown]], and Markdown links to notes or
 * files in the vault, [shown](folder/My%20Note.md#Heading) (also with the
 * address in <...>). Markdown links with a scheme (https:, mailto:...) are
 * left alone, as are reference links and checkboxes such as "- [x] (done)".
 *     LinkScan sc; LinkSpan sp;
 *     links_scan_init(&sc, text);
 *     while (links_scan_next(&sc, &sp)) ...
 * Use links_span_target() and links_span_anchor() for what a link points
 * at, whatever its kind.
 */
typedef struct {
    const char *p;
    const char *line;   /* start of the current line */
    int line_start;
    char fence_ch;      /* 0 outside a fenced block */
    size_t fence_len;
    char comment;       /* inside %%...%% ('%') or <!-- ... --> ('<'), else 0 */
} LinkScan;

typedef struct {
    const char *open;       /* the first '[' (a '!' before it: an embed) */
    const char *inner;      /* wikilink: text between [[ and ]];
                             * Markdown link: the shown text between [ and ] */
    const char *inner_end;
    const char *close_end;  /* just past "]]" or ")" */
    int md;                 /* 1: a Markdown link */
    const char *dest;       /* Markdown link: the address as written, without */
    const char *dest_end;   /* <...> or a "title" */
    int angle;              /* the address was written in <...> */
} LinkSpan;

void links_scan_init(LinkScan *s, const char *text);
int links_scan_next(LinkScan *s, LinkSpan *out);

/* If a Markdown link to something in the vault starts at p (a '['; line is
 * the start of p's line), fills *out and returns 1. */
int links_md_at(const char *p, const char *line, LinkSpan *out);

/*
 * What a link points at, as links_clean_target() gives it for a wikilink.
 * For a Markdown link: the address up to '#', with %xx decoded and without
 * ".md" or a leading "/"; a leading "./" or "../" is kept (the address is
 * relative to the note's folder: see vault_resolve_link). NULL if empty.
 */
char *links_span_target(const LinkSpan *sp);
/* The heading or block after '#', as links_anchor(), decoded; or NULL. */
char *links_span_anchor(const LinkSpan *sp);
/* Decodes %xx in [s, s + n). Caller frees. */
char *links_url_decode(const char *s, size_t n);

/*
 * Turns the inside of a [[...]] into a link target; NULL if empty. Caller frees.
 *   Note -> "Note"   Note|alias -> "Note"   Note#Heading -> "Note"
 *   Note\|alias -> "Note"  (the escaped pipe Obsidian writes inside tables)
 *   folder/Note.md -> "folder/Note"
 */
char *links_clean_target(const char *s, size_t len);

/*
 * The part after '#' in the inside of a [[...]], without any alias; NULL if
 * there is none. Caller frees.
 *   Note#Plan -> "Plan"   Note#^q1|see -> "^q1"   #Plan -> "Plan"   Note -> NULL
 */
char *links_anchor(const char *s, size_t len);

/*
 * Finds a heading ("Plan", or "Top#Plan": the last part counts) or a block
 * ("^q1") in a note's text, from body_off on. Headings match ignoring case,
 * spacing and the characters # | ^ : [ ] % that Obsidian drops from links.
 * Sets *at to the start of the heading or block line and [*lo, *hi) to what
 * an embed shows: a heading's section up to the next heading of the same or
 * higher level, a block's paragraph or list item. Returns 0, or -1 if absent.
 */
int links_find_anchor(const char *text, size_t body_off, const char *anchor,
                      size_t *at, size_t *lo, size_t *hi);

/* The headings and block ids of a note, in order (fenced code skipped). */
typedef struct {
    int level;          /* 1-6 for a heading, 0 for a block id */
    char *text;         /* heading text, or the block id without '^' */
    size_t line;        /* 1-based */
} Heading;
typedef struct {
    Heading *items;
    size_t len, cap;
} HeadingVec;
void links_headings(const char *text, size_t body_off, HeadingVec *out);
void headings_free(HeadingVec *h);

/*
 * The note's text from its body on, with each line that is just an embed,
 * ![[Note]] or ![[Note#Heading]], followed by the embedded lines. Every
 * embedded line starts with one LINKS_EMBED_MARK per level of nesting (at
 * most 3; an embed of a note already being shown is not repeated). An
 * embedded file gets a line saying what it is (a picture's kind and size,
 * the file's bytes) or that it is not there. `map` receives (offset in the note,
 * offset in out) pairs, one per line of the note, for links_map_offset().
 */
#define LINKS_EMBED_MARK '\x01'
void links_expand(const Vault *v, size_t note, Buf *out, IdxVec *map);

/* Translates an offset in the note's text to one in the expanded text. */
size_t links_map_offset(const IdxVec *map, size_t off);

/*
 * Unlinked mentions: places in other notes where a note's title or one of
 * its aliases appears as plain text, ignoring case, as a whole word. Text in
 * links, code, frontmatter and tags (#word) is not searched.
 */
typedef struct {
    size_t note;    /* where the mention is */
    size_t off;     /* byte offset in that note's text */
    size_t len;     /* length of the mentioned text */
    size_t line;    /* 1-based */
} Mention;
typedef struct {
    Mention *items;
    size_t len, cap;
} MentionVec;
void links_mentions(const Vault *v, size_t target, MentionVec *out);
void mentions_free(MentionVec *m);

/*
 * Date properties link to the daily note of that day, as in Obsidian when
 * daily notes are on: due: 2026-12-01 links to daily/2026-12-01 (with this
 * daily folder and moment.js name format). Adds those links to every note;
 * call after vault_load. `cnotes check` does not count them as broken.
 */
void links_add_date_links(Vault *v, const char *folder, const char *format);

/* Extracts the distinct link targets of `text` into `out`. */
void links_parse(const char *text, StrVec *out);

/* Appends the indices of all notes whose links resolve to notes[target]. */
void links_backlinks(const Vault *v, size_t target, IdxVec *out);

/* The web links in `text` (http:// and https://, bare, <...> or in
 * Markdown's [text](...)), each once, in order of appearance. A URL ends at
 * a space, a quote, < > or a closing bracket it did not open; trailing
 * punctuation (. , ; : ! ?) is not part of it. Appended to `out`. */
void links_urls(const char *text, StrVec *out);

/* True if `target` names a common attachment type (image, pdf, audio, video,
 * canvas), so following a missing one should not create a note. */
int links_is_attachment_name(const char *target);

#endif
