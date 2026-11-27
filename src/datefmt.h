#ifndef DATEFMT_H
#define DATEFMT_H

#include <time.h>

#include "util.h"

/*
 * Formats `tm` with a moment.js pattern, the syntax Obsidian uses for daily
 * note names and {{date:...}}. Supported tokens (English names):
 *   YYYY YY Y   Q   MMMM MMM MM M   DDDD DDD DD Do D   dddd ddd dd d
 *   HH H hh h   mm m   ss s   A a   ww w (locale week, Sunday start)
 *   WW W GGGG gggg (ISO week / week-year; gggg is the locale week-year)
 *   [text] is copied literally; any other character is copied as is.
 */
void datefmt(Buf *b, const char *fmt, const struct tm *tm);

/* Same, returning a malloc'd string. */
char *datefmt_str(const char *fmt, const struct tm *tm);

#endif
