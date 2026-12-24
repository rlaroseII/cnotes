#ifndef CLI_FINDING_H
#define CLI_FINDING_H
/* What cli_finding.c and cli_findreport.c share. */
#include "cli.h"
#include "findings.h"

typedef struct {
    Finding *items;
    size_t len, cap;
} FdList;
/* Every finding of the vault, the worst first. */
void fdl_load(const Vault *v, FdList *out);
void fdl_free(FdList *l);
/* cnotes finding report [NOTE] [--html FILE] [--docx FILE] */
int finding_report(const Ctx *c, const Vault *v, int argc, char **argv);
/* "3 findings", "1 finding" */
void fd_count(char *out, size_t n, size_t k, const char *one);

#endif
