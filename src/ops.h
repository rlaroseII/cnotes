#ifndef OPS_H
#define OPS_H

#include <stddef.h>
#include <time.h>

#include "config.h"
#include "links.h"
#include "vault.h"

/*
 * Vault operations. None of them touch the UI; reload the vault afterwards.
 * Functions returning int give 0 on success, -1 on failure with a message in
 * err. A success can still leave a warning in err (clear it before calling).
 */

/* Full path of a note: root/rel.md. Caller frees. */
char *ops_note_path(const char *root, const char *rel);

/* Creates root/rel.md, making folders as needed. `content` NULL means
 * "# <title>". Refuses to overwrite and rejects hidden or ".." path parts. */
int ops_create_note(const char *root, const char *rel, const char *content,
                    char *err, size_t errlen);

/* Expands {{title}}, {{date}}, {{time}}, {{date:FORMAT}} and
 * {{time:FORMAT}} (moment.js patterns) as Obsidian's Templates plugin does. */
char *ops_template_expand(const char *tpl, const char *title, time_t now,
                          const Settings *s);

/* Template names (paths inside the template folder) appended to `out`. */
void ops_template_names(const Vault *v, const Settings *s, StrVec *out);

/*
 * Vault-relative name for a new note called `name`. A name containing '/' is
 * taken as a path from the vault root; otherwise the new-note location
 * setting decides (root, a fixed folder, or the folder of `current_rel`).
 */
int ops_new_note_rel(const Settings *s, const char *current_rel,
                      const char *name, char *out, size_t outlen);

/* Creates `rel` from template `tpl_name` (NULL: the new_note_template
 * setting, if any). A template that does not exist is an error. */
int ops_new_note(const Vault *v, const Settings *s, const char *rel,
                 const char *tpl_name, char *err, size_t errlen);

/* Today's daily note per the settings (folder, format, template). Puts its
 * vault-relative name in rel_out and sets *created when it was made now. */
int ops_daily_note(const Vault *v, const Settings *s, time_t now,
                   char *rel_out, size_t rel_len, int *created,
                   char *err, size_t errlen);

/* Adds `line` (a task's) under "## Tasks" in today's daily note, made
 * if need be (filling the template's empty "- [ ]" if it has one); its
 * name goes in rel_out. */
int ops_add_task(const Vault *v, const Settings *s, time_t now, const char *line,
                 char *rel_out, size_t rel_len, char *err, size_t errlen);

typedef struct {
    size_t notes_changed;   /* notes whose text was (or would be) rewritten */
    size_t links_changed;
    int dry_run;
    char new_rel[512];      /* vault-relative name after the rename */
} RenameReport;

/*
 * Renames notes[idx] to `new_name` (a bare title, same folder) and rewrites
 * every [[link]] that points at it, keeping folders, |aliases and #headings.
 * Links inside code and links that reach the note through an alias are left
 * alone. Files are written atomically one by one. With dry_run nothing is
 * touched.
 */
int ops_rename(const Vault *v, size_t idx, const char *new_name, int dry_run,
               RenameReport *rep, char *err, size_t errlen);

/*
 * Moves notes[idx] into `folder` (a vault path; "" or "/" is the top),
 * keeping its name, made if need be. Links to it that name a folder, and
 * plain [[Title]] links when another note has the same title, are
 * rewritten to its new path; its own links written relative to its folder
 * are rewritten to point at the same notes and files from the new one.
 * All or nothing, under the same journal as ops_rename. Reload the vault
 * afterwards. rep->new_rel gets where it went.
 */
int ops_move(const Vault *v, size_t idx, const char *folder, int dry_run,
             RenameReport *rep, char *err, size_t errlen);

typedef struct {
    size_t backlinks;       /* notes that link to it: those links will break */
    int permanent;          /* removed for good rather than moved to .trash */
    char moved_to[608];     /* path inside the vault, e.g. ".trash/Ideas.md" */
} DeleteReport;

/*
 * Deletes notes[idx]. By default (delete_mode = trash) the file moves to
 * <vault>/.trash/<same path>, getting a " 2", " 3"... suffix if a deleted
 * note of that name is already there; `.trash` is hidden, so it disappears
 * from the vault but can be moved back. With delete_mode = permanent it is
 * removed. With dry_run nothing is touched. Reload the vault afterwards.
 */
int ops_delete(const Vault *v, const Settings *s, size_t idx, int dry_run,
               DeleteReport *rep, char *err, size_t errlen);

/*
 * Turns an unlinked mention into a link to notes[target]: "[[Text]]" when the
 * mentioned text is the note's title (in any case), else "[[Title|Text]]", as
 * Obsidian links an alias (the path replaces the title if it is shared).
 * With `markdown`, a Markdown link instead: "[Text](Title.md)", the address
 * %-encoded. Refuses if the file changed since it was loaded. Reload the
 * vault afterwards. Returns 0 on success.
 */
/* A link to note `target`, as cnotes writes links: [[Title]] (its path if
 * the title alone would find another note), or with `markdown`
 * [Title](Title.md). Appended to `out`. */
void ops_link_text(const Vault *v, size_t target, int markdown, Buf *out);

int ops_link_mention(const Vault *v, const Mention *m, size_t target, int markdown,
                     char *err, size_t errlen);

/*
 * Renames property `old` to `new_name` in every note that has it (names
 * ignore case), as Obsidian's All properties view does, and carries its
 * type in .obsidian/types.json along. Notes that already have `new_name`, or
 * whose frontmatter is JSON, are left alone and counted in *skipped. With
 * dry_run nothing is written. Returns 0, or -1 with a message.
 */
int ops_rename_property(const Vault *v, const char *old, const char *new_name, int dry_run,
                        size_t *changed, size_t *skipped, char *err, size_t errlen);

/* ------------------------------------------------------------- the trash */

/* A note in <vault>/.trash. */
typedef struct {
    char *rel;          /* inside .trash, without .md: "projects/Ideas 2" */
    char *restore_as;   /* where it came from, as a vault path: "projects/Ideas" */
    long long deleted;  /* when it was moved there (seconds since 1970) */
} TrashItem;

typedef struct {
    TrashItem *items;
    size_t len, cap;
} TrashVec;

/*
 * The notes in the vault's .trash, newest first. restore_as is the path the
 * note had: its place inside .trash, less the " 2", " 3"... that cnotes adds
 * when a deleted note of that name was already there.
 */
void ops_trash_list(const char *root, TrashVec *out);
void trash_free(TrashVec *t);

/*
 * Moves .trash/<trash_rel>.md back into the vault as <as>.md (a vault path
 * without .md; folders are made as needed) and removes folders left empty
 * in .trash. Refuses if a note is already there. Reload the vault after.
 */
int ops_restore(const char *root, const char *trash_rel, const char *as,
                char *err, size_t errlen);

/* Deletes .trash/<trash_rel>.md for good, and folders it leaves empty. */
int ops_trash_purge(const char *root, const char *trash_rel, char *err, size_t errlen);

#endif
