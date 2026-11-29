#ifndef TASKS_H
#define TASKS_H

#include <stddef.h>
#include <time.h>

#include "vault.h"

/*
 * Tasks are Markdown checkbox lines anywhere in the vault:
 *     - [ ] Call the plumber 📅 2026-12-01
 *     - [ ] Renew registration [due:: 2026-12-03]
 *     - [x] Buy paint
 * Any list marker works (-, *, +, 1.). A due date is "📅 YYYY-MM-DD" (the
 * Obsidian Tasks plugin's format) or "[due:: YYYY-MM-DD]" (easier to type;
 * Tasks reads it too). [x] and [X] are done, [-] is cancelled; any other
 * status character counts as open. Checkboxes inside code blocks, the
 * frontmatter and the template folder are not tasks.
 */
typedef struct {
    size_t note;        /* vault index */
    size_t line;        /* 1-based line number in the file */
    size_t off;         /* byte offset of the status character in the text */
    char status;        /* the character between [ and ] */
    int closed;         /* done or cancelled */
    int due;            /* due date as YYYYMMDD, 0 if none */
    char *text;         /* the task's words, without checkbox or due date */
} Task;

typedef struct {
    Task *items;
    size_t len, cap;
} TaskVec;

/* Appends the vault's tasks, sorted: dated tasks by date, then undated, each
 * by note title and line. Closed tasks only with include_closed. Notes inside
 * `skip_folder` (the template folder; may be "") are left out. */
void tasks_collect(const Vault *v, const char *skip_folder, int include_closed,
                   TaskVec *out);
void tasks_free(TaskVec *t);

/* Today's local date as YYYYMMDD. */
int tasks_today(time_t now);

/* Formats YYYYMMDD as "YYYY-MM-DD" into buf (at least 11 bytes). */
void tasks_fmt_date(int ymd, char *buf);

/*
 * Ticks a task off (done = 1: "[x]") or reopens it (done = 0: "[ ]") in its
 * file. Refuses if the file changed on disk since the vault was loaded, so a
 * stale view never overwrites newer edits. Reload the vault afterwards.
 */
int tasks_set_done(const Vault *v, const Task *t, int done, char *err, size_t errlen);

#endif
