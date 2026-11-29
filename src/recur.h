#ifndef RECUR_H
#define RECUR_H

#include <stddef.h>

/*
 * Repeat rules, in the words the Obsidian Tasks plugin uses (case and the
 * leading "every" are optional; commas and "and" separate days):
 *     every day            every 3 days         daily
 *     every weekday        weekends
 *     every week           every 2 weeks        every week on mon, wed, fri
 *     mon, wed, fri        tuesday and thursday
 *     every month          every month on the 1st / 15th / last
 *     every 3 months on the 1st
 *     every year           yearly
 * "... when done" counts the next date from the day the task is done instead
 * of from its due date.
 *
 * Dates are integers YYYYMMDD. Weekdays are bits: bit 0 = Monday ... 6 = Sunday.
 */
enum { RULE_DAY = 1, RULE_WEEK, RULE_MONTH, RULE_YEAR };

typedef struct {
    int unit;           /* RULE_* */
    int every;          /* interval, 1..999 */
    int weekdays;       /* RULE_WEEK: days given, 0 = the due date's weekday */
    int monthday;       /* RULE_MONTH: 1..31, -1 = last day, 0 = the due date's */
    int when_done;
} Rule;

/* Parses s[0..len). Returns 0 on success, -1 if it is not a rule. */
int rule_parse(const char *s, size_t len, Rule *r);

/* True if the rule needs no due date to know its days: every day, given
 * weekdays, or a given day of the month, with an interval of 1. Only such
 * rules work as repeating reminders without a date. */
int rule_standalone(const Rule *r);

/* First date after `after` that the rule hits. `anchor` (a date the rule is
 * counted from, normally the due date) fixes intervals and defaults; pass 0
 * for a standalone rule. Returns 0 if none is found (cannot happen for a
 * valid rule). */
int rule_next(const Rule *r, int after, int anchor);

/* Does a standalone rule hit `ymd`? */
int rule_on(const Rule *r, int ymd);

/* Date arithmetic on YYYYMMDD. */
long ymd_to_days(int ymd);          /* days since 1970-01-01 */
int days_to_ymd(long days);
int ymd_add_days(int ymd, long n);
int ymd_weekday(int ymd);           /* 0 = Monday ... 6 = Sunday */

#endif
