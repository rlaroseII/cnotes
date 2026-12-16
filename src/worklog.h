#ifndef WORKLOG_H
#define WORKLOG_H
/* The help desk's day: a work log (timestamped lines, in the daily note
 * or a ticket's note), tickets, and snippets (canned replies with blanks
 * to fill in). The text work only; the commands are in cli_work.c. */
#include "config.h"
#include "util.h"

#include <time.h>

#define WL_HEADING "Log"            /* the section the lines go under: ## Log */

/* A ticket's id: letters, digits, . _ - (1 to 64 of them, not starting
 * with . or -), as ticketing systems number them (4521, INC0012345). */
int wl_ticket_id_ok(const char *id);

/* "20m", "1h", "1h30m", "90" (minutes), "1.5h": minutes, or -1. */
int wl_duration(const char *s);

/* "1 h 30 min", "20 min". */
void wl_duration_str(int minutes, char *out, size_t n);

/* `text` with `line` added at the end of its "## Log" section (made at
 * the end if there is none). Caller frees. */
char *wl_add_line(const char *text, const char *line);

/* The same under any heading ("Tasks": ## Tasks). Caller frees. */
char *wl_add_under(const char *text, const char *heading, const char *line);

/* A list item under `heading`: in place of an empty "- [ ]" there (a
 * template's placeholder), else after the section's last list item, else
 * straight under the heading; the heading is made if there is none. Caller
 * frees. */
char *wl_add_item(const char *text, const char *heading, const char *line);

/* A log line: "- 14:02 text" (or "- 2026-12-03 14:02" with the date),
 * "(20 min)" after the time if `minutes` > 0. */
void wl_line(Buf *out, time_t when, int with_date, int minutes, const char *text);

/* The new ticket note. Caller frees. */
char *wl_ticket_note(const char *id, const char *title, time_t opened);

typedef struct {
    char when[20];          /* "2026-12-03 14:02" or "14:02", as written */
    int minutes;            /* the (N min) on it, or 0 */
    char *text;
} WlEntry;

typedef struct {
    WlEntry *items;
    size_t len, cap;
} WlEntries;

/* The lines of the "## Log" section. */
void wl_entries(const char *text, WlEntries *out);
void wl_entries_free(WlEntries *e);

/* --- snippets --- */

/* The blanks a snippet asks for: {{name}} other than title, date and
 * time (which fill themselves), each once, in order. */
void snip_blanks(const char *tpl, StrVec *out);

/* The snippet with its blanks filled from names[i] = values[i], then the
 * date and time; a blank with no value stays, and is listed in `missing`
 * (if not NULL). `title`: the snippet's name. Caller frees. */
char *snip_fill(const char *tpl, const StrVec *names, const StrVec *values, const char *title,
                time_t now, const Settings *s, StrVec *missing);

#endif
