#ifndef CVSS_H
#define CVSS_H

/*
 * CVSS vectors, 3.0, 3.1 and 4.0: the score and the severity they mean, by
 * the specifications' own arithmetic (FIRST's; 4.0's by its table of
 * MacroVectors). Nothing is guessed: a vector that lacks a base metric, has
 * one twice or a value there is not has no score, and says why.
 */

#include <stddef.h>

typedef struct {
    int version;            /* 30, 31 or 40 */
    int score;              /* in tenths: 98 is 9.8 */
    int base;               /* v3: the base score, which `score` is unless the
                             * vector has temporal or environmental metrics */
} CvssScore;

/* 0, or -1 with why in `err`. `v` may be lower case, and without its
 * "CVSS:3.1/" (then 3.1, or 4.0 if it has 4.0's own metrics). */
int cvss_score(const char *v, CvssScore *out, char *err, size_t n);
/* "critical", "high", "medium", "low" or "none", for a score in tenths. */
const char *cvss_severity(int tenths);
/* "9.8" */
void cvss_text(int tenths, char *out, size_t n);

/* The metrics of a version (30, 31, 40), in the vector's order; the base
 * ones first. Ends with a NULL id. */
typedef struct {
    const char *id;         /* "AV" */
    const char *name;       /* "Attack vector" */
    const char *values;     /* "NALP": a letter each */
    const char *words[5];   /* what each means */
    int base;               /* must be there */
} CvssMetric;
const CvssMetric *cvss_metrics(int version);
/* The value of metric `id` in vector `v` (its letter), or 0. */
char cvss_value(const char *v, const char *id);

#endif
