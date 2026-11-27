#ifndef JSON_H
#define JSON_H

#include <stddef.h>
#include <stdio.h>

/*
 * Looks up `key` in the top-level object of the JSON document `text`.
 * Returns 1 and copies the string value (UTF-8, cut at a character boundary
 * to fit) into `out`; 0 if the key is absent or its value is not a string;
 * -1 if the document is malformed before the key is found.
 */
int json_get_string(const char *text, const char *key, char *out, size_t outlen);

/* Writes `s` as a JSON string literal. Invalid UTF-8 bytes become U+FFFD. */
void json_put_str(FILE *f, const char *s);

#endif
