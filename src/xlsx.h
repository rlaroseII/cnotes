#ifndef XLSX_H
#define XLSX_H
/* Excel workbooks (.xlsx), written with no library: a zip (stored, not
 * compressed) of the few XML files Excel, LibreOffice and Google Sheets
 * need. Sheets of rows of cells; a bold header that stays in view with a
 * filter on it, columns as wide as what is in them, dates as dates, a few
 * fills (red, amber), formulas with their value worked out, drop-down
 * lists. Text is always text: a cell that starts with = is not a formula
 * unless xlsx_formula wrote it. */

#include <stddef.h>

enum {
    XS_TEXT,                /* plain */
    XS_HEAD,                /* bold, on grey: the header row */
    XS_DATE,                /* 2026-12-03 */
    XS_TIME,                /* 2026-12-03 14:02 */
    XS_RED,                 /* text on red: expired, down */
    XS_AMBER,               /* text on amber: soon */
    XS_GREEN,               /* text on green: fine */
    XS_DATE_RED,
    XS_DATE_AMBER,
    XS_HOURS,               /* 1.50 */
    XS_TOTAL,               /* bold, a line above: totals */
    XS_TOTAL_HOURS,
    XS_LINK,                /* blue, underlined */
    XS_WRAP,                /* text that wraps (notes, explanations) */
    XS_COUNT
};

typedef struct Xlsx Xlsx;

Xlsx *xlsx_new(void);
void xlsx_free(Xlsx *x);

/* A new sheet, and the one cells go into now. Its name is made fit for
 * Excel (31 characters, none of []:*?/\, not used already). Returns its
 * number, from 0. */
int xlsx_sheet(Xlsx *x, const char *name);

/* Cells go into sheet `i` again (rows are added after its last). */
void xlsx_use(Xlsx *x, int i);

/* The sheet's first row is its header: it stays in view and has a filter
 * (call after writing it). */
void xlsx_header_row(Xlsx *x);

/* Cells go into a new row, left to right. */
void xlsx_row(Xlsx *x);
void xlsx_text(Xlsx *x, const char *s, int style);
void xlsx_number(Xlsx *x, double v, int style);
/* "2026-12-03" or "2026-12-03 14:02" (or with a T, or :ss): a date cell;
 * anything else is written as text. */
void xlsx_date(Xlsx *x, const char *iso, int style);
/* A formula ("SUM(C2:C9)", no =) and what it comes to, for programs that
 * show the file without working it out. */
void xlsx_formula(Xlsx *x, const char *f, double value, int style);
/* A link: HYPERLINK(url, text); just the text if the url will not fit. */
void xlsx_link(Xlsx *x, const char *text, const char *url);
/* An empty cell (to skip a column). */
void xlsx_skip(Xlsx *x);

/* Column `col` (from 0) of the current sheet, rows 2 to `rows` + 1, takes
 * only the comma-separated `items` (a drop-down list). */
void xlsx_list(Xlsx *x, int col, int rows, const char *items);
/* Column `col` is this wide (characters), not as wide as its cells. */
void xlsx_width(Xlsx *x, int col, int width);

/* The column letters for `col` (0 -> A, 27 -> AB). */
void xlsx_col_name(int col, char *out, size_t n);
/* Days since 1899-12-30 (Excel's dates) for a date, with the time as a
 * fraction; -1 if `iso` is not one. */
double xlsx_serial(const char *iso);

/* Writes the workbook to `path` (a new file, then renamed over it).
 * 0, or -1 with errno. */
int xlsx_save(Xlsx *x, const char *path);
/* The workbook as bytes (for tests). Caller frees. */
unsigned char *xlsx_bytes(Xlsx *x, size_t *len);

/* How many sheets, and rows on sheet `i` (header included). */
int xlsx_sheets(const Xlsx *x);
int xlsx_rows(const Xlsx *x, int i);
const char *xlsx_sheet_name(const Xlsx *x, int i);

#endif
