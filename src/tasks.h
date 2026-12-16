#ifndef TASKS_H
#define TASKS_H

#include <stddef.h>
#include <time.h>

#include "recur.h"
#include "util.h"
#include "vault.h"

/*
 * Tasks are Markdown checkbox lines anywhere in the vault:
 *     - [ ] Call the plumber 📅 2026-12-01
 *     - [ ] Renew registration [due:: 2026-12-03]
 *     - [x] Buy paint
 * Any list marker works (-, *, +, 1.). A due date is "📅 YYYY-MM-DD" (the
 * Obsidian Tasks plugin's format) or "[due:: YYYY-MM-DD]" (easier to type;
 * Tasks reads it too). "[remind:: HH:MM]" adds a reminder time on the due
 * date; Obsidian ignores the field, so the date stays valid there. A time
 * without a due date is kept but never fires, unless the task repeats.
 *
 * "[repeat:: RULE]" or "🔁 RULE" (see recur.h) makes it repeat:
 *   - with a due date it is a repeating task: completing it marks it done
 *     with "✅ date" and adds the next occurrence above it, as Obsidian does;
 *   - without one it is a routine: a reminder at [remind:: HH:MM] on every
 *     day the rule hits, never ticked off. [x] and [X] are done, [-] is cancelled; any other
 * status character counts as open. Checkboxes inside code blocks, the
 * frontmatter and the template folder are not tasks.
 */
enum { TASK_PLAIN, TASK_REPEATING, TASK_ROUTINE };

typedef struct {
    size_t note;        /* vault index */
    size_t line;        /* 1-based line number in the file */
    size_t off;         /* byte offset of the status character in the text */
    char status;        /* the character between [ and ] */
    int closed;         /* done or cancelled */
    int due;            /* due date as YYYYMMDD, 0 if none */
    int remind;         /* reminder time, minutes after midnight; -1 if none */
    char *text;         /* the task's words, without checkbox or due date */
    int kind;           /* TASK_* */
    Rule rule;          /* when kind is not TASK_PLAIN */
    char *repeat;       /* the rule as written, or NULL */
    size_t line_off;    /* the line in the note text: [line_off, line_end) */
    size_t line_end;
    size_t due_off;     /* offset of the due date's digits, or (size_t)-1 */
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

/* Formats minutes after midnight as "HH:MM" into buf (at least 6 bytes). */
void tasks_fmt_time(int minutes, char *buf);

/* Parses "H:MM" or "HH:MM" (00:00-23:59) at p; returns minutes after
 * midnight, or -1. *len gets the characters used. */
int tasks_parse_time(const char *p, size_t *len);

/* The time_t of local date YYYYMMDD at `minutes` after midnight. */
time_t tasks_local_time(int ymd, int minutes);

/*
 * Ticks a task off (done = 1: "[x]") or reopens it (done = 0: "[ ]") in its
 * file. Refuses if the file changed on disk since the vault was loaded, so a
 * stale view never overwrites newer edits. Reload the vault afterwards.
 */
int tasks_set_done(const Vault *v, const Task *t, int done, char *err, size_t errlen);

/*
 * Completes a task. A plain one becomes "[x]". A repeating one is marked
 * "[x]" with "✅ today" appended, and a copy due on its next date is added
 * above it; *next gets that date (else 0). The next date is the first one
 * after the due date, or after today if that is later (missed occurrences
 * are skipped); with "when done" it is counted from today. A routine cannot
 * be completed: returns -2 with a message. Reload the vault afterwards.
 */
int tasks_complete(const Vault *v, const Task *t, int today, int *next,
                   char *err, size_t errlen);

/*
 * What a due date typed into a prompt means: "today", "tomorrow", "+3"
 * (days from today), a weekday ("fri": the next one, never today),
 * "YYYY-MM-DD", or "MM-DD" (this year; next year if it has passed). Returns
 * YYYYMMDD, 0 for "" or "none" (no date), -1 for anything else.
 */
int tasks_parse_due(const char *s, int today);

/* A new task's line: "- [ ] text [due:: YYYY-MM-DD]" (no date if due is 0). */
void tasks_new_line(Buf *out, const char *text, int due);

/*
 * Rewrites t's line with new words and due date (0: none), keeping its
 * indent, list marker, status, reminder and repeat rule, and the due date's
 * style (📅 or [due::]). Refuses, as tasks_set_done does, if the file
 * changed since the vault was loaded. Reload the vault afterwards.
 */
int tasks_edit(const Vault *v, const Task *t, const char *text, int due, char *err, size_t errlen);

/* Deletes t's line from its note (same refusal). Reload afterwards. */
int tasks_delete(const Vault *v, const Task *t, char *err, size_t errlen);

#endif
