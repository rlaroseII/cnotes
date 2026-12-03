#ifndef MDTABLE_H
#define MDTABLE_H
/* Markdown tables, laid out for the preview: boxes with columns that fit
 * the width, cells wrapped where they must be. */
#include "util.h"

/* Marks at the start of a line of a laid-out table, in the preview text
 * (they take no column): a header row, and every other line. */
#define MDT_HEAD '\x05'
#define MDT_ROW '\x04'

/* The columns `s` takes on a terminal (wide characters 2). */
int mdt_cells(const char *s, size_t n);

/*
 * Lays out the tables in `disp` (the preview text) for `width` columns.
 * `map` holds pairs (note offset, disp offset), ascending, one at the
 * start of each of the note's own lines (embedded lines have none); a
 * table's lines get one at each row's first line and at each cell, and
 * its borders and wrapped lines none. Lines inside ``` or ~~~ fences are
 * left alone, and so is a table that cannot fit (it stays as written).
 * Returns how many tables there are (laid out or not: a wider preview
 * may fit one that does not fit now).
 */
int mdtable_layout(Buf *disp, IdxVec *map, int width);

#endif
