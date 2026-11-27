#ifndef LINKS_H
#define LINKS_H

#include "util.h"
#include "vault.h"

/*
 * Walks the [[...]] links of a note in order, skipping fenced code blocks
 * (``` or ~~~) and `inline code`, as Obsidian does. Links never span lines.
 *     LinkScan sc; LinkSpan sp;
 *     links_scan_init(&sc, text);
 *     while (links_scan_next(&sc, &sp)) ...
 */
typedef struct {
    const char *p;
    int line_start;
    char fence_ch;      /* 0 outside a fenced block */
    size_t fence_len;
} LinkScan;

typedef struct {
    const char *open;       /* the first '[' */
    const char *inner;      /* text between [[ and ]] */
    const char *inner_end;
    const char *close_end;  /* just past "]]" */
} LinkSpan;

void links_scan_init(LinkScan *s, const char *text);
int links_scan_next(LinkScan *s, LinkSpan *out);

/*
 * Turns the inside of a [[...]] into a link target; NULL if empty. Caller frees.
 *   Note -> "Note"   Note|alias -> "Note"   Note#Heading -> "Note"
 *   Note\|alias -> "Note"  (the escaped pipe Obsidian writes inside tables)
 *   folder/Note.md -> "folder/Note"
 */
char *links_clean_target(const char *s, size_t len);

/* Extracts the distinct link targets of `text` into `out`. */
void links_parse(const char *text, StrVec *out);

/* Appends the indices of all notes whose links resolve to notes[target]. */
void links_backlinks(const Vault *v, size_t target, IdxVec *out);

/* True if `target` names a common attachment type (image, pdf, audio, video,
 * canvas), so following a missing one should not create a note. */
int links_is_attachment_name(const char *target);

#endif
