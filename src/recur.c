#include "recur.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ dates */

/* Days from 1970-01-01 to y-m-d in the proleptic Gregorian calendar
 * (H. Hinnant's algorithm; exact for all years). */
static long days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    long yoe = y - era * 400;
    long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

long ymd_to_days(int ymd)
{
    return days_from_civil(ymd / 10000, (ymd / 100) % 100, ymd % 100);
}

int days_to_ymd(long z)
{
    z += 719468;
    long era = (z >= 0 ? z : z - 146096) / 146097;
    long doe = z - era * 146097;
    long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long y = yoe + era * 400;
    long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long mp = (5 * doy + 2) / 153;
    long d = doy - (153 * mp + 2) / 5 + 1;
    long m = mp + (mp < 10 ? 3 : -9);
    y += m <= 2;
    return (int)(y * 10000 + m * 100 + d);
}

int ymd_add_days(int ymd, long n)
{
    return days_to_ymd(ymd_to_days(ymd) + n);
}

int ymd_weekday(int ymd)
{
    long w = (ymd_to_days(ymd) + 3) % 7;    /* 1970-01-01 was a Thursday */
    return (int)(w < 0 ? w + 7 : w);
}

static int days_in_month(int y, int m)
{
    static const int dm[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    return m == 2 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0) ? 29 : dm[m - 1];
}

static long floor_mod(long a, long b)
{
    long r = a % b;
    return r < 0 ? r + b : r;
}

/* ------------------------------------------------------------------ parse */

static int weekday_word(const char *w)
{
    static const char *const names[7][4] = {
        { "mon", "monday", NULL, NULL },
        { "tue", "tues", "tuesday", NULL },
        { "wed", "weds", "wednesday", NULL },
        { "thu", "thur", "thurs", "thursday" },
        { "fri", "friday", NULL, NULL },
        { "sat", "saturday", NULL, NULL },
        { "sun", "sunday", NULL, NULL },
    };
    char t[16];
    size_t n = strlen(w);
    if (n == 0 || n >= sizeof t)
        return -1;
    memcpy(t, w, n + 1);
    if (n > 3 && t[n - 1] == 's' && strcmp(t, "tues") && strcmp(t, "thurs") &&
        strcmp(t, "weds"))
        t[n - 1] = '\0';                    /* mondays -> monday */
    for (int d = 0; d < 7; d++)
        for (int k = 0; k < 4 && names[d][k]; k++)
            if (!strcmp(t, names[d][k]))
                return d;
    return -1;
}

/* "1st", "2nd", "15th", "31", "last" -> 1..31 or -1; 0 if not a day. */
static int ordinal_word(const char *w)
{
    if (!strcmp(w, "last"))
        return -1;
    if (!isdigit((unsigned char)w[0]))
        return 0;
    char *end;
    long n = strtol(w, &end, 10);
    if (*end && strcmp(end, "st") && strcmp(end, "nd") && strcmp(end, "rd") &&
        strcmp(end, "th"))
        return 0;
    return n >= 1 && n <= 31 ? (int)n : 0;
}

int rule_parse(const char *s, size_t len, Rule *r)
{
    memset(r, 0, sizeof *r);
    r->every = 1;
    if (len == 0 || len > 200)
        return -1;

    /* lowercase words, split on spaces and commas */
    char buf[256], *words[48];
    size_t nw = 0;
    for (size_t i = 0; i < len; i++)
        buf[i] = (char)tolower((unsigned char)s[i]);
    buf[len] = '\0';
    for (char *p = strtok(buf, " ,\t"); p; p = strtok(NULL, " ,\t")) {
        if (nw == sizeof words / sizeof words[0])
            return -1;
        words[nw++] = p;
    }

    size_t i = 0;
    int every_word = 0;
    if (i < nw && !strcmp(words[i], "every")) {
        every_word = 1;
        i++;
    }
    if (i < nw && isdigit((unsigned char)words[i][0]) && every_word) {
        char *end;
        long n = strtol(words[i], &end, 10);
        if (*end || n < 1 || n > 999)
            return -1;
        r->every = (int)n;
        i++;
    }
    if (i >= nw)
        return -1;

    const char *u = words[i];
    int plural = r->every > 1;
    if ((!plural && (!strcmp(u, "day") || !strcmp(u, "daily"))) ||
        (plural && !strcmp(u, "days")) || (!every_word && !strcmp(u, "daily"))) {
        r->unit = RULE_DAY;
    } else if (!plural && (!strcmp(u, "weekday") || !strcmp(u, "weekdays"))) {
        r->unit = RULE_WEEK;
        r->weekdays = 0x1F;
    } else if (!plural && (!strcmp(u, "weekend") || !strcmp(u, "weekends"))) {
        r->unit = RULE_WEEK;
        r->weekdays = 0x60;
    } else if ((!plural && (!strcmp(u, "week") || !strcmp(u, "weekly"))) ||
               (plural && !strcmp(u, "weeks"))) {
        r->unit = RULE_WEEK;
    } else if ((!plural && (!strcmp(u, "month") || !strcmp(u, "monthly"))) ||
               (plural && !strcmp(u, "months"))) {
        r->unit = RULE_MONTH;
    } else if ((!plural && (!strcmp(u, "year") || !strcmp(u, "yearly") ||
                            !strcmp(u, "annually"))) ||
               (plural && !strcmp(u, "years"))) {
        r->unit = RULE_YEAR;
    } else if (!plural && weekday_word(u) >= 0) {
        r->unit = RULE_WEEK;                /* "mon, wed" = every week on those */
        i--;                                /* read it again below */
    } else {
        return -1;
    }
    i++;

    for (; i < nw; i++) {
        const char *w = words[i];
        int d, o;
        if (!strcmp(w, "on") || !strcmp(w, "the") || !strcmp(w, "and") ||
            (!strcmp(w, "day") && r->unit == RULE_MONTH && r->monthday)) {
            continue;
        } else if (!strcmp(w, "when") && i + 1 < nw && !strcmp(words[i + 1], "done")) {
            r->when_done = 1;
            i++;
        } else if (r->unit == RULE_WEEK && (d = weekday_word(w)) >= 0) {
            r->weekdays |= 1 << d;
        } else if (r->unit == RULE_MONTH && !r->monthday && (o = ordinal_word(w)) != 0) {
            r->monthday = o;
        } else {
            return -1;
        }
    }
    return 0;
}

int rule_standalone(const Rule *r)
{
    if (r->every != 1)
        return 0;
    return r->unit == RULE_DAY || (r->unit == RULE_WEEK && r->weekdays) ||
           (r->unit == RULE_MONTH && r->monthday);
}

/* ------------------------------------------------------------------ next */

int rule_next(const Rule *r, int after, int anchor)
{
    if (!anchor)
        anchor = after;
    long a = ymd_to_days(anchor), x = ymd_to_days(after) + 1;
    int ay = anchor / 10000, am = (anchor / 100) % 100, ad = anchor % 100;

    switch (r->unit) {
    case RULE_DAY: {
        long off = floor_mod(x - a, r->every);
        return days_to_ymd(off ? x + (r->every - off) : x);
    }
    case RULE_WEEK: {
        int mask = r->weekdays ? r->weekdays : 1 << ymd_weekday(anchor);
        long week_a = a - ymd_weekday(anchor);              /* Monday of anchor */
        for (long d = x; d < x + 7L * r->every + 7; d++) {
            int wd = (int)floor_mod(d + 3, 7);
            if (!(mask & (1 << wd)))
                continue;
            if (floor_mod((d - wd - week_a) / 7, r->every) == 0)
                return days_to_ymd(d);
        }
        return 0;
    }
    case RULE_MONTH: {
        int md = r->monthday ? r->monthday : ad;
        int y = after / 10000, m = (after / 100) % 100;
        for (int k = 0; k <= 12 * r->every + 1; k++) {
            int yy = y + (m - 1 + k) / 12, mm = (m - 1 + k) % 12 + 1;
            long months = (long)(yy - ay) * 12 + (mm - am);
            if (floor_mod(months, r->every) != 0)
                continue;
            int dim = days_in_month(yy, mm);
            int dd = md == -1 || md > dim ? dim : md;      /* 31st -> last day */
            int cand = yy * 10000 + mm * 100 + dd;
            if (cand > after)
                return cand;
        }
        return 0;
    }
    case RULE_YEAR: {
        int y = after / 10000;
        for (int k = 0; k <= r->every + 1; k++) {
            int yy = y + k;
            if (floor_mod(yy - ay, r->every) != 0)
                continue;
            int dd = ad > days_in_month(yy, am) ? days_in_month(yy, am) : ad;
            int cand = yy * 10000 + am * 100 + dd;          /* Feb 29 -> 28 */
            if (cand > after)
                return cand;
        }
        return 0;
    }
    }
    return 0;
}

int rule_on(const Rule *r, int ymd)
{
    return rule_next(r, ymd_add_days(ymd, -1), 0) == ymd;
}
