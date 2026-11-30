#ifndef VAULT_H
#define VAULT_H

#include <stddef.h>

#include "props.h"
#include "util.h"

struct NameIndex;

/* Values of Note.link_idx that are not note indices. */
#define LINK_MISSING    (-1L)   /* nothing by that name: shown in red */
#define LINK_ATTACHMENT (-2L)   /* a non-markdown file in the vault */

/* One distinct link as the Links pane shows it: a target and the heading or
 * block it points to. link is an index into Note.links, or LINKREF_SELF for
 * [[#Heading]] links within the note. */
#define LINKREF_SELF ((size_t)-1)
typedef struct {
    size_t link;
    char *anchor;    /* "Plan", "^q1", or NULL */
    int embed;       /* written as ![[...]] somewhere */
    int date;        /* a date property's link to that day's note: YYYYMMDD */
} LinkRef;

typedef struct {
    char *path;      /* "vault/projects/Ideas.md" */
    char *rel;       /* "projects/Ideas": location inside the vault, no ".md" */
    char *title;     /* file name without ".md": "Ideas" */
    char *text;      /* full file contents */
    size_t body_off; /* offset where the text starts, after any frontmatter */
    StrVec links;    /* distinct [[link]] targets as written (folder kept) */
    long *link_idx;  /* parallel to links: note index or LINK_* */
    LinkRef *refs;   /* each distinct target + anchor, in order of appearance */
    size_t nrefs;
    StrVec tags;     /* lowercase, no '#': frontmatter and inline tags */
    StrVec aliases;  /* from frontmatter */
    PropVec props;   /* every frontmatter property (props.h) */
    int dup_title;   /* another note has the same title */
} Note;

typedef struct {
    char *root;
    Note *notes;     /* sorted by title, then path */
    size_t count, cap;
    StrVec attachments;          /* vault-relative paths of other files */
    struct NameIndex *index;     /* titles, path suffixes, aliases -> note */
    struct NameIndex *att_index; /* file names, path suffixes -> attachment */
    StrVec ptype_names;          /* property types set in Obsidian (types.json) */
    IdxVec ptype_kinds;          /* PROP_* for each */
} Vault;

/* Recursively loads every .md file under `root`, skipping hidden entries
 * (.obsidian, .git, .trash) and symlinks. Returns 0 on success. */
int vault_load(Vault *v, const char *root);
void vault_free(Vault *v);

/*
 * Resolves a link target to a note index, or -1.
 *   "Ideas"           matches by title, ignoring case
 *   "projects/Ideas"  matches the end of the note's path
 *   an alias          matches only if no title or path matches
 * With several candidates the shortest path wins (as in Obsidian).
 */
long vault_resolve(const Vault *v, const char *target);

/* The type Obsidian gives property `name` (.obsidian/types.json) as a
 * PROP_* kind, or -1 if none is set. */
int vault_prop_type(const Vault *v, const char *name);

/* Every property name in the vault (spelled as first seen; names ignore
 * case), sorted, with how many notes have it and its type: Obsidian's if
 * set, else the kind most of its values are written as. */
void vault_props(const Vault *v, StrVec *names, IdxVec *counts, IdxVec *kinds);

/* The type of property `name` as vault_props() reports it. */
int vault_prop_kind(const Vault *v, const char *name);

/* Resolves "image.png" or "assets/image.png" to an attachment index, or -1. */
long vault_resolve_attachment(const Vault *v, const char *target);

/* Finds the note whose vault-relative path is exactly `rel` (case-
 * insensitive, ".md" optional). Returns -1 if there is none. */
long vault_find_rel(const Vault *v, const char *rel);

/* Distinct tags with the number of notes carrying each, sorted by name. */
void vault_tags(const Vault *v, StrVec *names, IdxVec *counts);

#endif
