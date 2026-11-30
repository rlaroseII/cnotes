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

/* A parsed JSON document (json_parse). Numbers keep their text. */
enum { JSON_NULL, JSON_BOOL, JSON_NUMBER, JSON_STRING, JSON_ARRAY, JSON_OBJECT };
typedef struct JsonValue {
    int type;
    char *str;                  /* JSON_STRING, or JSON_NUMBER as written */
    int boolean;                /* JSON_BOOL */
    struct JsonValue *items;    /* JSON_ARRAY and JSON_OBJECT values */
    char **keys;                /* JSON_OBJECT: keys, parallel to items */
    size_t len;
} JsonValue;

/* Parses a whole document. Returns 0 (free with json_value_free) or -1. */
int json_parse(const char *text, JsonValue *out);
void json_value_free(JsonValue *v);

/* The value of `key` in an object, or NULL. */
const JsonValue *json_object_get(const JsonValue *obj, const char *key);

/* Writes `s` as a JSON string literal. Invalid UTF-8 bytes become U+FFFD. */
void json_put_str(FILE *f, const char *s);

#endif
