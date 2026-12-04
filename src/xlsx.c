/* Excel workbooks with no library (see xlsx.h). The parts: a zip of
 * [Content_Types].xml, the relationships, the workbook, the styles and a
 * worksheet per sheet. Strings are written in the cells themselves
 * (inlineStr), so there is no shared-strings table to keep. */
#include "xlsx.h"
#include "util.h"

#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#define MAX_COLS 16384      /* Excel's limits */
#define MAX_ROWS 1048576
#define MAX_CELL 32767      /* characters in a cell */
#define MAX_WIDTH 60        /* the widest a column is made by itself */

typedef struct {
    int col, rows;
    char *items;
} XList;

typedef struct {
    char name[32 * 4];      /* 31 characters (UTF-8) */
    Buf rows;               /* <row>s written so far */
    Buf cur;                /* the row being written */
    int nrows;              /* rows begun */
    int col;                /* the next cell's column in the row */
    int maxcol;             /* columns used */
    int *width;             /* per column: the widest cell, in characters */
    int *fixed;             /* per column: a width set with xlsx_width, or 0 */
    int ncap;
    int header;
    int full;               /* Excel's last row reached: no more cells */
    XList *lists;
    size_t nlists;
} XSheet;

struct Xlsx {
    XSheet *sheets;
    int n, cap;
    int at;                 /* the sheet cells go into */
};

/* ---------------------------------------------------------------- text */

/* Characters in UTF-8 `s` (for column widths). */
static int chars(const char *s)
{
    int n = 0;
    for (; *s; s++)
        n += ((unsigned char)*s & 0xC0) != 0x80;
    return n;
}

/* The next character of `s` (UTF-8), or -1 for a byte that does not start
 * a well-formed one; *len: how many bytes it took (1 for a bad one). */
static long next_char(const unsigned char *s, size_t *len)
{
    unsigned char c = s[0];
    *len = 1;
    if (c < 0x80)
        return c;
    int n = c >= 0xF0 && c <= 0xF4 ? 4 : c >= 0xE0 ? 3 : c >= 0xC2 && c < 0xE0 ? 2 : 0;
    if (!n)
        return -1;
    long v = c & (0x3F >> (n - 1));
    for (int i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80)
            return -1;
        v = (v << 6) | (s[i] & 0x3F);
    }
    if ((n == 3 && v < 0x800) || (n == 4 && (v < 0x10000 || v > 0x10FFFF)) ||
        (v >= 0xD800 && v <= 0xDFFF))
        return -1;
    *len = (size_t)n;
    return v;
}

/* `s` as XML text: & < > " escaped, characters XML does not allow (control
 * characters other than tab and newline, U+FFFE, U+FFFF) left out, bad
 * UTF-8 as U+FFFD; at most `max` characters. */
static void put_xml(Buf *b, const char *s, size_t max)
{
    const unsigned char *p = (const unsigned char *)s;
    size_t n = 0;
    while (*p && n < max) {
        size_t len;
        long c = next_char(p, &len);
        if (c < 0) {
            buf_adds(b, "\xEF\xBF\xBD");
        } else if (c == '&') {
            buf_adds(b, "&amp;");
        } else if (c == '<') {
            buf_adds(b, "&lt;");
        } else if (c == '>') {
            buf_adds(b, "&gt;");
        } else if (c == '"') {
            buf_adds(b, "&quot;");
        } else if ((c < 0x20 && c != '\t' && c != '\n') || c == 0xFFFE || c == 0xFFFF) {
            p += len;                       /* (not allowed in XML: left out) */
            continue;
        } else {
            buf_add(b, (const char *)p, len);
        }
        p += len;
        n++;
    }
}

/* ---------------------------------------------------------------- dates */

static long days_from_civil(long y, long m, long d)
{
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    long yoe = y - era * 400;
    long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static int days_in(int y, int m)
{
    static const int dm[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    return m == 2 && ((y % 4 == 0 && y % 100) || y % 400 == 0) ? 29 : dm[m - 1];
}

double xlsx_serial(const char *iso)
{
    if (!iso)
        return -1;
    int y, mo, d, h = 0, mi = 0, s = 0, used = 0;
    if (sscanf(iso, "%4d-%2d-%2d%n", &y, &mo, &d, &used) != 3 || used != 10)
        return -1;
    const char *t = iso + 10;
    if (*t == ' ' || *t == 'T') {
        int u2 = 0;
        if (sscanf(t + 1, "%2d:%2d%n", &h, &mi, &u2) != 2 || u2 != 5)
            return -1;
        t += 1 + u2;
        if (*t == ':') {
            int u3 = 0;
            if (sscanf(t + 1, "%2d%n", &s, &u3) != 1 || u3 != 2)
                return -1;
            t += 3;
        }
    }
    if (*t || y < 1900 || y > 9999 || mo < 1 || mo > 12 || d < 1 || d > days_in(y, mo) ||
        h > 23 || mi > 59 || s > 59 || h < 0 || mi < 0 || s < 0)
        return -1;
    return (double)(days_from_civil(y, mo, d) - days_from_civil(1899, 12, 30)) +
           (h * 3600 + mi * 60 + s) / 86400.0;
}

/* ---------------------------------------------------------------- sheets */

Xlsx *xlsx_new(void)
{
    Xlsx *x = xmalloc(sizeof *x);
    memset(x, 0, sizeof *x);
    x->at = -1;
    return x;
}

void xlsx_free(Xlsx *x)
{
    if (!x)
        return;
    for (int i = 0; i < x->n; i++) {
        XSheet *s = &x->sheets[i];
        buf_free(&s->rows);
        buf_free(&s->cur);
        free(s->width);
        free(s->fixed);
        for (size_t k = 0; k < s->nlists; k++)
            free(s->lists[k].items);
        free(s->lists);
    }
    free(x->sheets);
    free(x);
}

int xlsx_sheets(const Xlsx *x)
{
    return x->n;
}

int xlsx_rows(const Xlsx *x, int i)
{
    return i >= 0 && i < x->n ? x->sheets[i].nrows : 0;
}

const char *xlsx_sheet_name(const Xlsx *x, int i)
{
    return i >= 0 && i < x->n ? x->sheets[i].name : "";
}

static int name_used(const Xlsx *x, const char *name)
{
    for (int i = 0; i < x->n; i++)
        if (!strcasecmp(x->sheets[i].name, name))
            return 1;
    return 0;
}

int xlsx_sheet(Xlsx *x, const char *name)
{
    if (x->n == x->cap) {
        x->cap = x->cap ? x->cap * 2 : 4;
        x->sheets = xrealloc(x->sheets, (size_t)x->cap * sizeof *x->sheets);
    }
    XSheet *s = &x->sheets[x->n];
    memset(s, 0, sizeof *s);
    /* Excel's rules: 1 to 31 characters, none of []:*?/\, not starting or
     * ending with ', and no two the same (whatever their case) */
    char base[32 * 4];
    size_t bl = 0;
    int nch = 0;
    const unsigned char *p = (const unsigned char *)(name ? name : "");
    while (*p && nch < 31) {
        size_t len;
        long c = next_char(p, &len);
        if (c < 0x20 || (c < 0x80 && strchr("[]:*?/\\", (int)c)) || c == 0xFFFE ||
            c == 0xFFFF) {
            if (c >= 0x20 || c < 0) {       /* (one we cannot use: a -) */
                base[bl++] = '-';
                nch++;
            }
            p += len;
            continue;
        }
        memcpy(base + bl, p, len);
        bl += len;
        nch++;
        p += len;
    }
    base[bl] = '\0';
    while (bl && base[bl - 1] == '\'')
        base[--bl] = '\0';
    char *start = base;
    while (*start == '\'')
        start++;
    if (!*start) {
        snprintf(base, sizeof base, "Sheet%d", x->n + 1);
        start = base;
    }
    snprintf(s->name, sizeof s->name, "%s", start);
    for (int k = 2; name_used(x, s->name) && k < 10000; k++) {
        char tail[16];
        snprintf(tail, sizeof tail, " (%d)", k);
        /* keep it to 31 characters: cut the name, by whole characters */
        int keep = 31 - (int)strlen(tail);
        size_t cut = 0;
        int got = 0;
        for (const char *q = start; *q && got < keep; ) {
            size_t len = 1;
            while (q[len] && ((unsigned char)q[len] & 0xC0) == 0x80)
                len++;
            cut += len;
            q += len;
            got++;
        }
        snprintf(s->name, sizeof s->name, "%.*s%s", (int)cut, start, tail);
    }
    x->at = x->n++;
    return x->at;
}

void xlsx_use(Xlsx *x, int i)
{
    if (i >= 0 && i < x->n)
        x->at = i;
}

static XSheet *cur(Xlsx *x)
{
    if (x->at < 0)
        xlsx_sheet(x, "Sheet1");
    return &x->sheets[x->at];
}

static void end_row(XSheet *s)
{
    if (!s->cur.len)
        return;
    buf_adds(&s->rows, s->cur.s);
    buf_adds(&s->rows, "</row>");
    s->cur.len = 0;
    s->cur.s[0] = '\0';
}

void xlsx_row(Xlsx *x)
{
    XSheet *s = cur(x);
    end_row(s);
    if (s->nrows >= MAX_ROWS) {
        s->full = 1;
        return;
    }
    s->nrows++;
    s->col = 0;
    char head[40];
    snprintf(head, sizeof head, "<row r=\"%d\">", s->nrows);
    buf_adds(&s->cur, head);
}

void xlsx_header_row(Xlsx *x)
{
    cur(x)->header = 1;
}

void xlsx_col_name(int col, char *out, size_t n)
{
    char tmp[8];
    int k = 0;
    for (col++; col > 0 && k < 7; col = (col - 1) / 26)
        tmp[k++] = (char)('A' + (col - 1) % 26);
    size_t j = 0;
    while (k > 0 && j + 1 < n)
        out[j++] = tmp[--k];
    out[j] = '\0';
}

static void grow_cols(XSheet *s, int col)
{
    if (col < s->ncap)
        return;
    int nc = s->ncap ? s->ncap : 8;
    while (nc <= col)
        nc *= 2;
    s->width = xrealloc(s->width, (size_t)nc * sizeof *s->width);
    s->fixed = xrealloc(s->fixed, (size_t)nc * sizeof *s->fixed);
    for (int i = s->ncap; i < nc; i++)
        s->width[i] = s->fixed[i] = 0;
    s->ncap = nc;
}

/* The cell's opening: <c r="B3" s="2"; 0 if there is no room for it. */
static int open_cell(Xlsx *x, int style, int width)
{
    XSheet *s = cur(x);
    if (!s->nrows)
        xlsx_row(x);
    if (s->col >= MAX_COLS || s->full)
        return 0;
    grow_cols(s, s->col);
    if (width > s->width[s->col])
        s->width[s->col] = width;
    char ref[12], head[64];
    xlsx_col_name(s->col, ref, sizeof ref);
    snprintf(head, sizeof head, "<c r=\"%s%d\" s=\"%d\"", ref, s->nrows,
             style >= 0 && style < XS_COUNT ? style : XS_TEXT);
    buf_adds(&s->cur, head);
    if (s->col + 1 > s->maxcol)
        s->maxcol = s->col + 1;
    s->col++;
    return 1;
}

void xlsx_skip(Xlsx *x)
{
    XSheet *s = cur(x);
    if (!s->nrows)
        xlsx_row(x);
    s->col++;
}

void xlsx_text(Xlsx *x, const char *t, int style)
{
    if (!t || !*t) {
        xlsx_skip(x);
        return;
    }
    int w = 0;                              /* the longest line, for the width */
    for (const char *p = t; *p; ) {
        size_t l = strcspn(p, "\n");
        char *line = xstrndup(p, l);
        int c = chars(line);
        free(line);
        if (c > w)
            w = c;
        p += l + (p[l] == '\n');
    }
    if (!open_cell(x, style, w))
        return;
    XSheet *s = cur(x);
    buf_adds(&s->cur, " t=\"inlineStr\"><is><t xml:space=\"preserve\">");
    put_xml(&s->cur, t, MAX_CELL);
    buf_adds(&s->cur, "</t></is></c>");
}

void xlsx_number(Xlsx *x, double v, int style)
{
    if (!isfinite(v)) {
        xlsx_text(x, "", style);
        return;
    }
    char num[40];
    snprintf(num, sizeof num, "%.15g", v);
    if (!open_cell(x, style, chars(num) + (style == XS_HOURS || style == XS_TOTAL_HOURS)))
        return;
    XSheet *s = cur(x);
    buf_adds(&s->cur, "><v>");
    buf_adds(&s->cur, num);
    buf_adds(&s->cur, "</v></c>");
}

void xlsx_date(Xlsx *x, const char *iso, int style)
{
    double v = xlsx_serial(iso);
    if (v < 0) {
        xlsx_text(x, iso, style == XS_DATE_RED ? XS_RED : style == XS_DATE_AMBER ? XS_AMBER
                  : XS_TEXT);
        return;
    }
    int timed = v != (double)(long)v || (iso && strlen(iso) > 10);
    if (style == XS_TEXT || style == XS_DATE || style == XS_TIME)
        style = timed ? XS_TIME : XS_DATE;
    char num[40];
    snprintf(num, sizeof num, "%.15g", v);
    if (!open_cell(x, style, timed ? 16 : 10))
        return;
    XSheet *s = cur(x);
    buf_adds(&s->cur, "><v>");
    buf_adds(&s->cur, num);
    buf_adds(&s->cur, "</v></c>");
}

void xlsx_formula(Xlsx *x, const char *f, double value, int style)
{
    char num[40];
    snprintf(num, sizeof num, "%.15g", isfinite(value) ? value : 0);
    if (!open_cell(x, style, chars(num) + 1))
        return;
    XSheet *s = cur(x);
    buf_adds(&s->cur, "><f>");
    put_xml(&s->cur, f, 8000);
    buf_adds(&s->cur, "</f><v>");
    buf_adds(&s->cur, num);
    buf_adds(&s->cur, "</v></c>");
}

/* `s` inside a formula's "...": " doubled. */
static void put_quoted(Buf *b, const char *s)
{
    for (; *s; s++) {
        if (*s == '"')
            buf_adds(b, "\"\"");
        else
            buf_add(b, s, 1);
    }
}

void xlsx_link(Xlsx *x, const char *text, const char *url)
{
    /* HYPERLINK's arguments are at most 255 characters each */
    if (!url || !*url || chars(url) > 255 || !text || chars(text) > 255 ||
        strpbrk(url, "\n\r") || strpbrk(text, "\n\r")) {
        xlsx_text(x, text, XS_TEXT);
        return;
    }
    if (!open_cell(x, XS_LINK, chars(text)))
        return;
    Buf f = {0};
    buf_adds(&f, "HYPERLINK(\"");
    put_quoted(&f, url);
    buf_adds(&f, "\",\"");
    put_quoted(&f, text);
    buf_adds(&f, "\")");
    XSheet *s = cur(x);
    buf_adds(&s->cur, " t=\"str\"><f>");
    put_xml(&s->cur, f.s, 8000);
    buf_adds(&s->cur, "</f><v>");
    put_xml(&s->cur, text, MAX_CELL);
    buf_adds(&s->cur, "</v></c>");
    buf_free(&f);
}

void xlsx_list(Xlsx *x, int col, int rows, const char *items)
{
    XSheet *s = cur(x);
    if (col < 0 || col >= MAX_COLS || rows < 1 || !items || !*items || strlen(items) > 250 ||
        strpbrk(items, "\"<>&\n\r"))
        return;                             /* (a list's items: plain words) */
    s->lists = xrealloc(s->lists, (s->nlists + 1) * sizeof *s->lists);
    s->lists[s->nlists].col = col;
    s->lists[s->nlists].rows = rows > MAX_ROWS - 1 ? MAX_ROWS - 1 : rows;
    s->lists[s->nlists].items = xstrdup(items);
    s->nlists++;
}

void xlsx_width(Xlsx *x, int col, int width)
{
    XSheet *s = cur(x);
    if (col < 0 || col >= MAX_COLS)
        return;
    grow_cols(s, col);
    s->fixed[col] = width < 1 ? 1 : width > 255 ? 255 : width;
}

/* ---------------------------------------------------------------- the parts */

#define XML_HEAD "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
#define NS_MAIN "http://schemas.openxmlformats.org/spreadsheetml/2006/main"
#define NS_REL "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
#define NS_PKG "http://schemas.openxmlformats.org/package/2006/relationships"

static void sheet_xml(XSheet *s, Buf *b)
{
    end_row(s);
    buf_adds(b, XML_HEAD "<worksheet xmlns=\"" NS_MAIN "\" xmlns:r=\"" NS_REL "\">");
    char ref[12], tmp[160];
    xlsx_col_name(s->maxcol > 0 ? s->maxcol - 1 : 0, ref, sizeof ref);
    snprintf(tmp, sizeof tmp, "<dimension ref=\"A1:%s%d\"/>", ref, s->nrows > 0 ? s->nrows : 1);
    buf_adds(b, tmp);
    buf_adds(b, "<sheetViews><sheetView workbookViewId=\"0\"");
    if (s->header && s->nrows > 0)
        buf_adds(b, "><pane ySplit=\"1\" topLeftCell=\"A2\" activePane=\"bottomLeft\" "
                    "state=\"frozen\"/><selection pane=\"bottomLeft\"/></sheetView>");
    else
        buf_adds(b, "/>");
    buf_adds(b, "</sheetViews><sheetFormatPr defaultRowHeight=\"15\"/>");
    int ncols = s->maxcol;
    for (size_t k = 0; k < s->nlists; k++)
        if (s->lists[k].col + 1 > ncols)
            ncols = s->lists[k].col + 1;
    if (ncols > 0) {
        buf_adds(b, "<cols>");
        for (int c = 0; c < ncols && c < MAX_COLS; c++) {
            int w = c < s->ncap && s->fixed[c] ? s->fixed[c]
                  : (c < s->ncap ? s->width[c] : 0) + 2;
            if (!(c < s->ncap && s->fixed[c])) {
                if (w < 8)
                    w = 8;
                if (w > MAX_WIDTH)
                    w = MAX_WIDTH;
            }
            snprintf(tmp, sizeof tmp, "<col min=\"%d\" max=\"%d\" width=\"%d\" "
                     "customWidth=\"1\"/>", c + 1, c + 1, w);
            buf_adds(b, tmp);
        }
        buf_adds(b, "</cols>");
    }
    buf_adds(b, "<sheetData>");
    if (s->rows.s)
        buf_adds(b, s->rows.s);
    buf_adds(b, "</sheetData>");
    if (s->header && s->nrows > 0 && s->maxcol > 0) {
        snprintf(tmp, sizeof tmp, "<autoFilter ref=\"A1:%s%d\"/>", ref, s->nrows);
        buf_adds(b, tmp);
    }
    if (s->nlists) {
        snprintf(tmp, sizeof tmp, "<dataValidations count=\"%zu\">", s->nlists);
        buf_adds(b, tmp);
        for (size_t k = 0; k < s->nlists; k++) {
            char cn[12];
            xlsx_col_name(s->lists[k].col, cn, sizeof cn);
            snprintf(tmp, sizeof tmp, "<dataValidation type=\"list\" allowBlank=\"1\" "
                     "showErrorMessage=\"1\" sqref=\"%s2:%s%d\"><formula1>&quot;", cn, cn,
                     s->lists[k].rows + 1);
            buf_adds(b, tmp);
            Buf q = {0};
            buf_adds(&q, "");
            put_quoted(&q, s->lists[k].items);
            put_xml(b, q.s, 255);
            buf_free(&q);
            buf_adds(b, "&quot;</formula1></dataValidation>");
        }
        buf_adds(b, "</dataValidations>");
    }
    buf_adds(b, "<pageMargins left=\"0.7\" right=\"0.7\" top=\"0.75\" bottom=\"0.75\" "
                "header=\"0.3\" footer=\"0.3\"/></worksheet>");
}

static const char STYLES[] =
    XML_HEAD "<styleSheet xmlns=\"" NS_MAIN "\">"
    "<numFmts count=\"3\">"
    "<numFmt numFmtId=\"164\" formatCode=\"yyyy\\-mm\\-dd\"/>"
    "<numFmt numFmtId=\"165\" formatCode=\"yyyy\\-mm\\-dd\\ hh:mm\"/>"
    "<numFmt numFmtId=\"166\" formatCode=\"0.00\"/></numFmts>"
    "<fonts count=\"3\">"
    "<font><sz val=\"11\"/><name val=\"Calibri\"/><family val=\"2\"/></font>"
    "<font><b/><sz val=\"11\"/><name val=\"Calibri\"/><family val=\"2\"/></font>"
    "<font><u/><sz val=\"11\"/><color rgb=\"FF0563C1\"/><name val=\"Calibri\"/>"
    "<family val=\"2\"/></font></fonts>"
    "<fills count=\"6\">"
    "<fill><patternFill patternType=\"none\"/></fill>"
    "<fill><patternFill patternType=\"gray125\"/></fill>"
    "<fill><patternFill patternType=\"solid\"><fgColor rgb=\"FFD9D9D9\"/>"
    "<bgColor indexed=\"64\"/></patternFill></fill>"
    "<fill><patternFill patternType=\"solid\"><fgColor rgb=\"FFFFC7CE\"/>"
    "<bgColor indexed=\"64\"/></patternFill></fill>"
    "<fill><patternFill patternType=\"solid\"><fgColor rgb=\"FFFFEB9C\"/>"
    "<bgColor indexed=\"64\"/></patternFill></fill>"
    "<fill><patternFill patternType=\"solid\"><fgColor rgb=\"FFC6EFCE\"/>"
    "<bgColor indexed=\"64\"/></patternFill></fill></fills>"
    "<borders count=\"2\">"
    "<border><left/><right/><top/><bottom/><diagonal/></border>"
    "<border><left/><right/><top style=\"thin\"><color auto=\"1\"/></top><bottom/>"
    "<diagonal/></border></borders>"
    "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/>"
    "</cellStyleXfs>"
    "<cellXfs count=\"14\">"
    /* XS_TEXT */
    "<xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/>"
    /* XS_HEAD */
    "<xf numFmtId=\"0\" fontId=\"1\" fillId=\"2\" borderId=\"0\" xfId=\"0\" applyFont=\"1\" "
    "applyFill=\"1\"/>"
    /* XS_DATE, XS_TIME */
    "<xf numFmtId=\"164\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" "
    "applyNumberFormat=\"1\"/>"
    "<xf numFmtId=\"165\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" "
    "applyNumberFormat=\"1\"/>"
    /* XS_RED, XS_AMBER, XS_GREEN */
    "<xf numFmtId=\"0\" fontId=\"0\" fillId=\"3\" borderId=\"0\" xfId=\"0\" applyFill=\"1\"/>"
    "<xf numFmtId=\"0\" fontId=\"0\" fillId=\"4\" borderId=\"0\" xfId=\"0\" applyFill=\"1\"/>"
    "<xf numFmtId=\"0\" fontId=\"0\" fillId=\"5\" borderId=\"0\" xfId=\"0\" applyFill=\"1\"/>"
    /* XS_DATE_RED, XS_DATE_AMBER */
    "<xf numFmtId=\"164\" fontId=\"0\" fillId=\"3\" borderId=\"0\" xfId=\"0\" "
    "applyNumberFormat=\"1\" applyFill=\"1\"/>"
    "<xf numFmtId=\"164\" fontId=\"0\" fillId=\"4\" borderId=\"0\" xfId=\"0\" "
    "applyNumberFormat=\"1\" applyFill=\"1\"/>"
    /* XS_HOURS */
    "<xf numFmtId=\"166\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" "
    "applyNumberFormat=\"1\"/>"
    /* XS_TOTAL, XS_TOTAL_HOURS */
    "<xf numFmtId=\"0\" fontId=\"1\" fillId=\"0\" borderId=\"1\" xfId=\"0\" applyFont=\"1\" "
    "applyBorder=\"1\"/>"
    "<xf numFmtId=\"166\" fontId=\"1\" fillId=\"0\" borderId=\"1\" xfId=\"0\" "
    "applyNumberFormat=\"1\" applyFont=\"1\" applyBorder=\"1\"/>"
    /* XS_LINK */
    "<xf numFmtId=\"0\" fontId=\"2\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyFont=\"1\"/>"
    /* XS_WRAP */
    "<xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" "
    "applyAlignment=\"1\"><alignment vertical=\"top\" wrapText=\"1\"/></xf>"
    "</cellXfs>"
    "<cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/>"
    "</cellStyles></styleSheet>";

/* The sheet's name as a formula reference: 'it''s'. */
static void sheet_ref(Buf *b, const char *name)
{
    buf_adds(b, "'");
    for (const char *p = name; *p; p++) {
        if (*p == '\'')
            buf_adds(b, "''");
        else
            buf_add(b, p, 1);
    }
    buf_adds(b, "'");
}

static void workbook_xml(Xlsx *x, Buf *b)
{
    buf_adds(b, XML_HEAD "<workbook xmlns=\"" NS_MAIN "\" xmlns:r=\"" NS_REL "\">"
                "<bookViews><workbookView/></bookViews><sheets>");
    char tmp[80];
    for (int i = 0; i < x->n; i++) {
        buf_adds(b, "<sheet name=\"");
        put_xml(b, x->sheets[i].name, 31);
        snprintf(tmp, sizeof tmp, "\" sheetId=\"%d\" r:id=\"rId%d\"/>", i + 1, i + 1);
        buf_adds(b, tmp);
    }
    buf_adds(b, "</sheets>");
    char def[120];
    int any = 0;
    for (int i = 0; i < x->n; i++) {
        XSheet *s = &x->sheets[i];
        if (!(s->header && s->nrows > 0 && s->maxcol > 0))
            continue;
        if (!any)
            buf_adds(b, "<definedNames>");
        any = 1;
        snprintf(def, sizeof def, "<definedName name=\"_xlnm._FilterDatabase\" "
                 "localSheetId=\"%d\" hidden=\"1\">", i);
        buf_adds(b, def);
        Buf r = {0};
        sheet_ref(&r, s->name);
        char cn[12];
        xlsx_col_name(s->maxcol - 1, cn, sizeof cn);
        snprintf(tmp, sizeof tmp, "!$A$1:$%s$%d", cn, s->nrows);
        buf_adds(&r, tmp);
        put_xml(b, r.s, 400);
        buf_free(&r);
        buf_adds(b, "</definedName>");
    }
    if (any)
        buf_adds(b, "</definedNames>");
    buf_adds(b, "<calcPr calcId=\"191029\" fullCalcOnLoad=\"1\"/></workbook>");
}

/* ---------------------------------------------------------------- the zip */

static uint32_t crc_table[256];

static void crc_init(void)
{
    if (crc_table[1])
        return;
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++)
            c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crc_table[i] = c;
    }
}

static uint32_t crc32_of(const unsigned char *p, size_t n)
{
    crc_init();
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++)
        c = crc_table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

static void le16(Buf *b, unsigned v)
{
    char c[2] = { (char)(v & 0xFF), (char)((v >> 8) & 0xFF) };
    buf_add(b, c, 2);
}

static void le32(Buf *b, uint32_t v)
{
    char c[4] = { (char)(v & 0xFF), (char)((v >> 8) & 0xFF), (char)((v >> 16) & 0xFF),
                  (char)((v >> 24) & 0xFF) };
    buf_add(b, c, 4);
}

typedef struct {
    const char *name;
    uint32_t crc, size, at;
} ZipEntry;

static void zip_add(Buf *z, Buf *dir, size_t *count, const char *name, const char *data,
                    size_t len, unsigned dtime, unsigned ddate)
{
    uint32_t crc = crc32_of((const unsigned char *)data, len), at = (uint32_t)z->len;
    size_t nl = strlen(name);
    le32(z, 0x04034b50);                    /* a file's header */
    le16(z, 20);
    le16(z, 0x0800);                        /* (names in UTF-8) */
    le16(z, 0);                             /* stored */
    le16(z, dtime);
    le16(z, ddate);
    le32(z, crc);
    le32(z, (uint32_t)len);
    le32(z, (uint32_t)len);
    le16(z, (unsigned)nl);
    le16(z, 0);
    buf_add(z, name, nl);
    buf_add(z, data, len);
    le32(dir, 0x02014b50);                  /* and its line in the directory */
    le16(dir, 20);
    le16(dir, 20);
    le16(dir, 0x0800);
    le16(dir, 0);
    le16(dir, dtime);
    le16(dir, ddate);
    le32(dir, crc);
    le32(dir, (uint32_t)len);
    le32(dir, (uint32_t)len);
    le16(dir, (unsigned)nl);
    le16(dir, 0);
    le16(dir, 0);
    le16(dir, 0);
    le16(dir, 0);
    le32(dir, 0);
    le32(dir, at);
    buf_add(dir, name, nl);
    (*count)++;
}

unsigned char *xlsx_bytes(Xlsx *x, size_t *len)
{
    if (!x->n)
        xlsx_sheet(x, "Sheet1");
    time_t now = cn_now();
    struct tm tm;
    localtime_r(&now, &tm);
    unsigned dtime = (unsigned)((tm.tm_hour << 11) | (tm.tm_min << 5) | (tm.tm_sec / 2));
    unsigned ddate = (unsigned)(((tm.tm_year - 80 < 0 ? 0 : tm.tm_year - 80) << 9) |
                                ((tm.tm_mon + 1) << 5) | tm.tm_mday);
    char iso[32];
    strftime(iso, sizeof iso, "%Y-%m-%dT%H:%M:%SZ", gmtime_r(&now, &tm));

    Buf z = {0}, dir = {0}, b = {0};
    size_t count = 0;
    buf_add(&z, "", 0);
    buf_add(&dir, "", 0);
    char tmp[200];

    buf_adds(&b, XML_HEAD "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/"
                 "content-types\"><Default Extension=\"rels\" ContentType=\"application/"
                 "vnd.openxmlformats-package.relationships+xml\"/><Default Extension=\"xml\" "
                 "ContentType=\"application/xml\"/><Override PartName=\"/xl/workbook.xml\" "
                 "ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml."
                 "sheet.main+xml\"/><Override PartName=\"/xl/styles.xml\" ContentType=\""
                 "application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/>"
                 "<Override PartName=\"/docProps/core.xml\" ContentType=\"application/"
                 "vnd.openxmlformats-package.core-properties+xml\"/><Override PartName=\""
                 "/docProps/app.xml\" ContentType=\"application/vnd.openxmlformats-"
                 "officedocument.extended-properties+xml\"/>");
    for (int i = 0; i < x->n; i++) {
        snprintf(tmp, sizeof tmp, "<Override PartName=\"/xl/worksheets/sheet%d.xml\" "
                 "ContentType=\"application/vnd.openxmlformats-officedocument."
                 "spreadsheetml.worksheet+xml\"/>", i + 1);
        buf_adds(&b, tmp);
    }
    buf_adds(&b, "</Types>");
    zip_add(&z, &dir, &count, "[Content_Types].xml", b.s, b.len, dtime, ddate);

    b.len = 0;
    buf_adds(&b, XML_HEAD "<Relationships xmlns=\"" NS_PKG "\"><Relationship Id=\"rId1\" "
                 "Type=\"" NS_REL "/officeDocument\" Target=\"xl/workbook.xml\"/>"
                 "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/package/"
                 "2006/relationships/metadata/core-properties\" Target=\"docProps/core.xml\"/>"
                 "<Relationship Id=\"rId3\" Type=\"" NS_REL "/extended-properties\" "
                 "Target=\"docProps/app.xml\"/></Relationships>");
    zip_add(&z, &dir, &count, "_rels/.rels", b.s, b.len, dtime, ddate);

    b.len = 0;
    buf_adds(&b, XML_HEAD "<cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/"
                 "package/2006/metadata/core-properties\" xmlns:dc=\"http://purl.org/dc/"
                 "elements/1.1/\" xmlns:dcterms=\"http://purl.org/dc/terms/\" xmlns:xsi=\""
                 "http://www.w3.org/2001/XMLSchema-instance\"><dc:creator>cnotes</dc:creator>"
                 "<dcterms:created xsi:type=\"dcterms:W3CDTF\">");
    buf_adds(&b, iso);
    buf_adds(&b, "</dcterms:created></cp:coreProperties>");
    zip_add(&z, &dir, &count, "docProps/core.xml", b.s, b.len, dtime, ddate);

    b.len = 0;
    buf_adds(&b, XML_HEAD "<Properties xmlns=\"http://schemas.openxmlformats.org/"
                 "officeDocument/2006/extended-properties\"><Application>cnotes</Application>"
                 "</Properties>");
    zip_add(&z, &dir, &count, "docProps/app.xml", b.s, b.len, dtime, ddate);

    b.len = 0;
    workbook_xml(x, &b);
    zip_add(&z, &dir, &count, "xl/workbook.xml", b.s, b.len, dtime, ddate);

    b.len = 0;
    buf_adds(&b, XML_HEAD "<Relationships xmlns=\"" NS_PKG "\">");
    for (int i = 0; i < x->n; i++) {
        snprintf(tmp, sizeof tmp, "<Relationship Id=\"rId%d\" Type=\"" NS_REL "/worksheet\" "
                 "Target=\"worksheets/sheet%d.xml\"/>", i + 1, i + 1);
        buf_adds(&b, tmp);
    }
    snprintf(tmp, sizeof tmp, "<Relationship Id=\"rId%d\" Type=\"" NS_REL "/styles\" "
             "Target=\"styles.xml\"/>", x->n + 1);
    buf_adds(&b, tmp);
    buf_adds(&b, "</Relationships>");
    zip_add(&z, &dir, &count, "xl/_rels/workbook.xml.rels", b.s, b.len, dtime, ddate);

    zip_add(&z, &dir, &count, "xl/styles.xml", STYLES, sizeof STYLES - 1, dtime, ddate);

    for (int i = 0; i < x->n; i++) {
        b.len = 0;
        buf_add(&b, "", 0);
        sheet_xml(&x->sheets[i], &b);
        char name[48];
        snprintf(name, sizeof name, "xl/worksheets/sheet%d.xml", i + 1);
        zip_add(&z, &dir, &count, name, b.s, b.len, dtime, ddate);
    }
    buf_free(&b);

    uint32_t dir_at = (uint32_t)z.len;
    buf_add(&z, dir.s, dir.len);
    le32(&z, 0x06054b50);                   /* the end */
    le16(&z, 0);
    le16(&z, 0);
    le16(&z, (unsigned)count);
    le16(&z, (unsigned)count);
    le32(&z, (uint32_t)dir.len);
    le32(&z, dir_at);
    le16(&z, 0);
    buf_free(&dir);
    *len = z.len;
    return (unsigned char *)buf_take(&z);
}

int xlsx_save(Xlsx *x, const char *path)
{
    size_t len;
    unsigned char *data = xlsx_bytes(x, &len);
    if (len > 0xFFFFFFFFu - 1024) {         /* (a zip without ZIP64: under 4 GB) */
        free(data);
        errno = EFBIG;
        return -1;
    }
    int rc = write_file_atomic(path, (const char *)data, len);
    int e = errno;
    free(data);
    errno = e;
    return rc;
}
