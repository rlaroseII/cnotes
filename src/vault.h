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
    StrVec links;    /* distinct link targets as written (folder kept); a Markdown
                      * link found relative to the note's folder: its full path */
    IdxVec link_md;  /* parallel to links: 1 if written as a Markdown link */
    int excluded;    /* matches an excluded-files pattern (vault_exclude) */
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
    unsigned long long stamp;    /* vault_fingerprint when loaded */
    size_t recovered;            /* steps of an interrupted change finished on load */
} Vault;

/* Recursively loads every .md file under `root`, skipping hidden entries
 * (.obsidian, .git, .trash) and symlinks. Returns 0 on success. */
int vault_load(Vault *v, const char *root);

/* vault_load, but reads no note: each Note has its path, rel and title and
 * empty text, so no links, tags or aliases. For commands that only need
 * names (cnotes list), which then skip reading every file. */
int vault_load_names(Vault *v, const char *root);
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

/*
 * Marks the notes that Obsidian's "Excluded files" (the `exclude` setting)
 * cover: `patterns` holds one per line, either the start of a path
 * ("Archive/", "Old notes") or a regular expression between slashes
 * ("/\\.draft\\.md$/"), matched against the path with ".md". Excluded notes
 * stay in the vault and their links work, but search, the quick switcher
 * and unlinked mentions leave them out or put them last, as in Obsidian.
 * Returns how many patterns were bad regular expressions (and skipped).
 */
int vault_exclude(Vault *v, const char *patterns);

/*
 * A number that changes when any file or folder in the vault (as
 * vault_load sees it, plus .obsidian/types.json) is added, removed,
 * renamed or modified: it adds up each one's path, size and modification
 * time, so it costs a stat per file and reads nothing. The terminal UI
 * compares it with Vault.stamp to notice edits made elsewhere.
 */
unsigned long long vault_fingerprint(const char *root);

/* Resolves "image.png" or "assets/image.png" to an attachment index, or -1. */
long vault_resolve_attachment(const Vault *v, const char *target);

/*
 * Resolves a link's target (links_span_target) written in the note at
 * `from_rel`: a note index, LINK_ATTACHMENT or LINK_MISSING. A wikilink is
 * found as vault_resolve() finds it. A Markdown link is tried relative to
 * the note's folder first, as Obsidian does, then as vault_resolve() finds
 * it (by name, or from the vault's top); one starting "./" or "../" only
 * relative. If `shown` is given, it gets the vault path the link
 * was found at relative to the note, or NULL (caller frees).
 */
long vault_resolve_link(const Vault *v, const char *from_rel, const char *target, int md,
                        char **shown);

/* Finds the note whose vault-relative path is exactly `rel` (case-
 * insensitive, ".md" optional). Returns -1 if there is none. */
long vault_find_rel(const Vault *v, const char *rel);

/* Distinct tags with the number of notes carrying each, sorted by name. */
void vault_tags(const Vault *v, StrVec *names, IdxVec *counts);

#endif
