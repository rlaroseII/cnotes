#ifndef SEARCH_H
#define SEARCH_H

#include <limits.h>

#include "util.h"
#include "vault.h"

/* A query is a tag query when it is "#" followed by a tag name. */
int search_is_tag(const char *query);

/*
 * Appends the indices of matching notes to `out`.
 *   "#tag"  notes tagged tag or a nested tag/sub (exact tag, not a prefix)
 *   other   case-insensitive substring of the title, an alias, or the text
 * An empty query matches every note.
 */
void search_notes(const Vault *v, const char *query, IdxVec *out);

/* Byte offsets of every non-overlapping, case-insensitive occurrence of
 * `query` in `text`. An empty query finds nothing. */
void search_hits(const char *text, const char *query, IdxVec *out);

#define FUZZY_NONE INT_MIN

/* Fuzzy subsequence score of `cand` against `query` (spaces in the query are
 * ignored). Higher is better; FUZZY_NONE if it does not match. */
int fuzzy_score(const char *cand, const char *query);

/* Notes ranked for a quick switcher: best of title, path and aliases.
 * An empty query lists every note in title order. */
void search_fuzzy(const Vault *v, const char *query, IdxVec *out);

#endif
