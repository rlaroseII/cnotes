#ifndef PROPS_H
#define PROPS_H

#include "util.h"

/*
 * Note properties: the frontmatter, as Obsidian reads it. Every top-level
 * key becomes a Property. The kinds are Obsidian's property types, worked
 * out from how a value is written (Obsidian's own type for a name, from
 * .obsidian/types.json, is kept separately on the vault):
 *   title: A New Hope       text        favorite: true     checkbox
 *   year: 1977              number      date: 2020-08-21   date
 *   cast: [a, b]  or "- a"  list        time: 2020-08-21T10:30:00  date & time
 *   last:                   empty (Obsidian's null)
 * Quoted values are text. A nested map is kept as written (PROP_OTHER), as
 * Obsidian does. Frontmatter written as JSON ({ "a": 1 }) works too.
 */
enum { PROP_NULL, PROP_TEXT, PROP_NUMBER, PROP_CHECKBOX, PROP_DATE, PROP_DATETIME,
       PROP_LIST, PROP_OTHER };

typedef struct {
    char *name;         /* as written */
    int kind;
    StrVec values;      /* one value, or the list's items; none when empty */
    char *raw;          /* the value as written in the file */
    size_t line;        /* 1-based line of the name */
} Property;

typedef struct {
    Property *items;
    size_t len, cap;
} PropVec;

/* Parses the frontmatter between lo and hi (without the --- lines);
 * first_line is the line number of lo. */
void props_parse(const char *lo, const char *hi, size_t first_line, PropVec *out);
void props_free(PropVec *p);

/* The property called `name` (ignoring case), or NULL. */
const Property *props_get(const PropVec *p, const char *name);

/* "text", "list", "number", "checkbox", "date", "datetime", "empty", "other" */
const char *props_kind_name(int kind);

/* Obsidian's type names in types.json ("multitext", "checkbox", ...) as a
 * kind; -1 if unknown. "tags" and "aliases" are lists. */
int props_kind_from_obsidian(const char *type);

/* Splits a text value into items: on commas, and for tags also on spaces. */
void props_split(const char *s, int on_spaces, StrVec *out);

#endif
