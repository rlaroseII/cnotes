#ifndef META_H
#define META_H

#include "vault.h"

/*
 * Fills n->body_off, n->props, n->tags and n->aliases from n->text.
 *
 * Frontmatter is a "---" block at the very start of the file; every key in
 * it is a property (props.h). Tags and aliases come from these, as in
 * Obsidian (whose old names tag: and alias: no longer count since 1.9):
 *     tags: [a, b]      tags: a, b      tags:
 *                                         - a
 *                                         - b
 *     aliases: ...      same three forms; commas separate aliases
 * Inline tags are #word, #nested/word. They need a preceding space or line
 * start, at least one non-digit, and are ignored in code spans and fences.
 */
void meta_parse(Note *n);

/* True if the note has `tag` (lowercase) or a nested child like "tag/sub". */
int note_has_tag(const Note *n, const char *tag);

#endif
