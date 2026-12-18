#ifndef SEARCH_H
#define SEARCH_H

#include <limits.h>

#include "util.h"
#include "vault.h"

/* A query is a tag query when it is "#" followed by a tag name. */
int search_is_tag(const char *query);

/*
 * Appends the indices of matching notes to `out`. Queries work as in
 * Obsidian, ignoring case:
 *   budget review       both words, anywhere in the note (title and aliases too)
 *   "budget review"     the exact phrase
 *   -draft              notes without the word
 *   a OR b, (a OR b) c  either; parentheses group
 *   #tag, tag:tag       tagged tag, or a nested tag/sub
 *   file:WORDS          in the file name      path:WORDS  in the path
 *   content:WORDS       in the text only
 *   line:(a b)          a and b on the same line
 *   task:X, task-todo:X, task-done:X   in a task, an open one, a finished one;
 *                       with no X, notes that have such a task
 *   [prop]              notes with that property     [prop:null]  ...with it empty
 *   [prop:VALUE]        ...with a value containing VALUE (any query: a OR b)
 * An operator's value is a word, a "phrase" or a (group). An empty query
 * matches every note.
 */
void search_notes(const Vault *v, const char *query, IdxVec *out);

/* Collects the words and phrases of a query that are looked for in a note's
 * text (not negated ones, tags or file and path names), for highlighting.
 * Returns how many; `out` may be NULL. */
size_t search_text_terms(const char *query, StrVec *out);

/* Every non-overlapping, case-insensitive occurrence in `text` of the
 * query's text terms, as pairs of byte offsets: out[2k] is where match k
 * starts, out[2k+1] where it ends (a match can be longer or shorter than the
 * term in bytes, e.g. "ſ" matches "s"). */
void search_hits(const char *text, const char *query, IdxVec *out);

/*
 * Tab completion for a text box. Finds what the end of `input` could become:
 *   SEARCH_COMPLETE_QUERY  the last word of a search: #tag, -#tag, tag:tag,
 *                          path:folder/, file:name, or an operator (task-todo:)
 *   SEARCH_COMPLETE_FOLDER the whole text, as folder/ names for a new note
 *   SEARCH_COMPLETE_NOTE   the same, and the notes: folder/Title, found by
 *                          its path or its title (a note that exists opens)
 * Candidates go to `out` (sorted, each the full replacement for the part
 * from *start on). A finished value ends with a space; folders and
 * operators don't, so more can follow.
 */
enum { SEARCH_COMPLETE_QUERY, SEARCH_COMPLETE_FOLDER, SEARCH_COMPLETE_NOTE };
void search_complete(const Vault *v, const char *input, int kind, StrVec *out, size_t *start);

/* The longest start shared by all of `v`, ignoring case, in bytes of v[0]. */
size_t search_common_prefix(const StrVec *v);

#define FUZZY_NONE INT_MIN

/* Fuzzy subsequence score of `cand` against `query` (spaces in the query are
 * ignored). Higher is better; FUZZY_NONE if it does not match. */
int fuzzy_score(const char *cand, const char *query);

/* Notes ranked for a quick switcher: best of title, path and aliases.
 * An empty query lists every note in title order. */
void search_fuzzy(const Vault *v, const char *query, IdxVec *out);

#endif
