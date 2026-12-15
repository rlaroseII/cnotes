#ifndef PRINTOUT_H
#define PRINTOUT_H
/*
 * A note laid out for paper, as plain text: the title on top, headings
 * underlined, lists and tasks indented, tables in columns, code indented,
 * callouts and quotes behind a bar, links as their words (a web link's
 * address after them), no frontmatter. No I/O here: cli_print.c sends it
 * to a printer.
 */
#include "util.h"

typedef struct {
    int width;              /* columns on the page (0: 78) */
    size_t from, to;        /* only these lines of the file (1-based); 0, 0: all */
} PrintOpts;

/* `text` (body from `body_off`) as plain text into `out`; `title` on top
 * (NULL: none). Control bytes in the note never reach `out`. */
void printout(const char *title, const char *text, size_t body_off, const PrintOpts *o,
              Buf *out);

/* "12-40", "12" or "12-" (to the end) into *from, *to (to 0: the end).
 * Returns 0, or -1 if it is not a range of lines. */
int printout_range(const char *s, size_t *from, size_t *to);

#endif
