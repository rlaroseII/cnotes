#ifndef XML_H
#define XML_H

/*
 * XML as security tools write it (nmap, Nessus, Burp), read tag by tag
 * without building a tree. Control characters other than newline and tab
 * are dropped from every text: what a scanned machine sent must not reach a
 * terminal as escape sequences. A file cut short is read as far as it goes.
 */

#include <stddef.h>

#include "util.h"

typedef struct {
    const char *name;       /* the tag's name, nlen bytes */
    size_t nlen;
    const char *attrs, *aend;
    int close, self;        /* </x>, <x/> */
    const char *after;      /* just past '>' */
} XmlTag;

/* The next tag at or after p, or 0 at the end. Comments, CDATA, <?...?> and
 * <!...> are passed over. */
int xml_next(const char *p, const char *end, XmlTag *t);
int xml_is(const XmlTag *t, const char *name);
/* Attribute `key`'s decoded value, or NULL. Caller frees. */
char *xml_attr(const XmlTag *t, const char *key);
/* The same into `out`, "" if there is none; and as a number. */
void xml_attr_into(const XmlTag *t, const char *key, char *out, size_t n);
long xml_attr_long(const XmlTag *t, const char *key, long def);
/* The text s..e with its entities decoded. Caller frees. */
char *xml_text(const char *s, const char *e);
/* The text of the element `name` whose open tag ended at p, to its close
 * tag: CDATA as it is, tags inside left out. `after` (may be NULL): past
 * it. Caller frees. */
char *xml_body(const char *p, const char *end, const char *name, const char **after);

#endif
