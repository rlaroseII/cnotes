#include "datefmt.h"

#include <stdio.h>
#include <string.h>

static const char *const MONTHS[12] = {
    "January", "February", "March", "April", "May", "June", "July",
    "August", "September", "October", "November", "December"
};
static const char *const DAYS[7] = {
    "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"
};

static int days_in_year(int y)
{
    return (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)) ? 366 : 365;
}

/* moment's en locale: weeks start on Sunday; week 1 contains January 1. */
static void locale_week(const struct tm *tm, int *week, int *year)
{
    int y = tm->tm_year + 1900;
    int left = days_in_year(y) - 1 - tm->tm_yday;   /* days after this one */
    if (left < 6 - tm->tm_wday) {   /* this week holds next year's Jan 1 */
        *week = 1;
        *year = y + 1;
        return;
    }
    int jan1 = ((tm->tm_wday - tm->tm_yday) % 7 + 7) % 7;
    *week = (tm->tm_yday + jan1) / 7 + 1;
    *year = y;
}

static void add_num(Buf *b, int v, int width)
{
    char t[16];
    snprintf(t, sizeof t, "%0*d", width, v);
    buf_adds(b, t);
}

static void add_ordinal(Buf *b, int v)
{
    const char *suf = "th";
    if (v % 100 < 11 || v % 100 > 13) {
        if (v % 10 == 1)
            suf = "st";
        else if (v % 10 == 2)
            suf = "nd";
        else if (v % 10 == 3)
            suf = "rd";
    }
    add_num(b, v, 1);
    buf_adds(b, suf);
}

/* Longest tokens first within each letter, so "MMMM" wins over "MM". */
static const char *const TOKENS[] = {
    "YYYY", "YY", "Y", "Q", "MMMM", "MMM", "MM", "M", "DDDD", "DDD", "DD", "Do",
    "D", "dddd", "ddd", "dd", "d", "HH", "H", "hh", "h", "mm", "m", "ss", "s",
    "A", "a", "WW", "W", "ww", "w", "GGGG", "gggg", NULL
};

static void emit(Buf *b, const char *tok, const struct tm *tm)
{
    char t[16];
    int y = tm->tm_year + 1900, h12 = tm->tm_hour % 12 ? tm->tm_hour % 12 : 12;
    int wk, wy;

    if (!strcmp(tok, "YYYY"))      add_num(b, y, 4);
    else if (!strcmp(tok, "YY"))   add_num(b, ((y % 100) + 100) % 100, 2);
    else if (!strcmp(tok, "Y"))    add_num(b, y, 1);
    else if (!strcmp(tok, "Q"))    add_num(b, tm->tm_mon / 3 + 1, 1);
    else if (!strcmp(tok, "MMMM")) buf_adds(b, MONTHS[tm->tm_mon]);
    else if (!strcmp(tok, "MMM"))  buf_add(b, MONTHS[tm->tm_mon], 3);
    else if (!strcmp(tok, "MM"))   add_num(b, tm->tm_mon + 1, 2);
    else if (!strcmp(tok, "M"))    add_num(b, tm->tm_mon + 1, 1);
    else if (!strcmp(tok, "DDDD")) add_num(b, tm->tm_yday + 1, 3);
    else if (!strcmp(tok, "DDD"))  add_num(b, tm->tm_yday + 1, 1);
    else if (!strcmp(tok, "DD"))   add_num(b, tm->tm_mday, 2);
    else if (!strcmp(tok, "Do"))   add_ordinal(b, tm->tm_mday);
    else if (!strcmp(tok, "D"))    add_num(b, tm->tm_mday, 1);
    else if (!strcmp(tok, "dddd")) buf_adds(b, DAYS[tm->tm_wday]);
    else if (!strcmp(tok, "ddd"))  buf_add(b, DAYS[tm->tm_wday], 3);
    else if (!strcmp(tok, "dd"))   buf_add(b, DAYS[tm->tm_wday], 2);
    else if (!strcmp(tok, "d"))    add_num(b, tm->tm_wday, 1);
    else if (!strcmp(tok, "HH"))   add_num(b, tm->tm_hour, 2);
    else if (!strcmp(tok, "H"))    add_num(b, tm->tm_hour, 1);
    else if (!strcmp(tok, "hh"))   add_num(b, h12, 2);
    else if (!strcmp(tok, "h"))    add_num(b, h12, 1);
    else if (!strcmp(tok, "mm"))   add_num(b, tm->tm_min, 2);
    else if (!strcmp(tok, "m"))    add_num(b, tm->tm_min, 1);
    else if (!strcmp(tok, "ss"))   add_num(b, tm->tm_sec, 2);
    else if (!strcmp(tok, "s"))    add_num(b, tm->tm_sec, 1);
    else if (!strcmp(tok, "A"))    buf_adds(b, tm->tm_hour < 12 ? "AM" : "PM");
    else if (!strcmp(tok, "a"))    buf_adds(b, tm->tm_hour < 12 ? "am" : "pm");
    else if (!strcmp(tok, "WW") || !strcmp(tok, "W") || !strcmp(tok, "GGGG")) {
        strftime(t, sizeof t, tok[0] == 'G' ? "%G" : "%V", tm);   /* ISO 8601 */
        if (!strcmp(tok, "W") && t[0] == '0')
            buf_adds(b, t + 1);
        else
            buf_adds(b, t);
    } else {                                    /* ww, w, gggg */
        locale_week(tm, &wk, &wy);
        if (!strcmp(tok, "gggg"))
            add_num(b, wy, 4);
        else
            add_num(b, wk, tok[1] ? 2 : 1);
    }
}

void datefmt(Buf *b, const char *fmt, const struct tm *tm)
{
    const char *p = fmt;
    while (*p) {
        if (*p == '[') {
            const char *e = strchr(p + 1, ']');
            if (e) {
                buf_add(b, p + 1, (size_t)(e - p - 1));
                p = e + 1;
                continue;
            }
        }
        const char *tok = NULL;
        for (size_t i = 0; TOKENS[i]; i++) {
            size_t n = strlen(TOKENS[i]);
            if (strncmp(p, TOKENS[i], n) == 0) {
                tok = TOKENS[i];
                break;
            }
        }
        if (tok) {
            emit(b, tok, tm);
            p += strlen(tok);
        } else {
            buf_add(b, p, 1);
            p++;
        }
    }
    buf_add(b, "", 0);
}

char *datefmt_str(const char *fmt, const struct tm *tm)
{
    Buf b = {0};
    datefmt(&b, fmt, tm);
    return buf_take(&b);
}
