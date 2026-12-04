#ifndef SPELL_H
#define SPELL_H
/* Spelling, by the checker already installed (hunspell or aspell, through
 * their ispell pipe): what of a note is prose, and what the checker said.
 * No I/O here: cli_spell.c runs the checker. */
#include "util.h"

/* The note's text with everything that is not prose turned to spaces, line
 * for line and column for column: the frontmatter, code (fenced and inline),
 * links' targets and addresses, tags, HTML, and words a dictionary has no
 * business with (with a digit, _, /, @ or ://). Each line starts with '^'
 * (the pipe's "this is text" mark). */
void spell_mask(const char *text, Buf *out);

typedef struct {
    size_t line;            /* 1-based, in the note */
    size_t col;             /* 1-based, in bytes */
    char *word;
    char *suggest;          /* "brown, brawn", or "" */
} SpellMiss;

typedef struct {
    SpellMiss *items;
    size_t len, cap;
} SpellMisses;

/* The checker's answer to spell_mask's lines: its & and # lines, by line
 * (each input line's answer ends with an empty line). Words in `ignore`
 * (one per line, any case) are left out. At most `max_suggest` suggestions. */
void spell_parse(const char *answer, const char *ignore, int max_suggest, SpellMisses *out);
void spell_free(SpellMisses *m);

#endif
