/*
 * cnotes subnet: the subnet calculator on the command line. It needs no
 * vault and no settings, so main.c runs it before loading either.
 */
#include "cli.h"
#include "netcalc.h"

#include <stdio.h>
#include <string.h>

#define SPLIT_TEXT 1024     /* subnets listed as text before "... and N more" */
#define SPLIT_JSON 65536

/* How many subnets: exact, or 2^N when it is too many to count. */
static void count_str(int bits, size_t total, char *out, size_t n)
{
    if (bits >= (int)(sizeof(size_t) * 8) - 1)
        snprintf(out, n, "2^%d", bits);
    else
        snprintf(out, n, "%zu", total);
}

int cmd_subnet(int argc, char **argv, int json, int split)
{
    if (argc < 1) {
        fprintf(stderr, "cnotes subnet ADDRESS/PREFIX (or ADDRESS NETMASK) [--split N]\n"
                        "  cnotes subnet 10.20.1.5/22\n"
                        "  cnotes subnet 10.20.1.5 255.255.252.0\n"
                        "  cnotes subnet 10.0.0.0/22 --split 24\n"
                        "  cnotes subnet 2001:db8::/48 --split 64\n");
        return 2;
    }
    Buf out = {0};
    int rc = 0, shown = 0;
    if (json)
        buf_adds(&out, "[");
    for (int i = 0; i < argc; i++) {
        const char *mask = NULL;
        int pm;
        if (!strchr(argv[i], '/') && !strchr(argv[i], ':') && i + 1 < argc &&
            strchr(argv[i + 1], '.') &&
            (net_is_mask(argv[i + 1], &pm) || !strncmp(argv[i + 1], "255.", 4)))
            mask = argv[i + 1];
        NetRange r;
        char err[300];
        if (net_parse(argv[i], mask, &r, err, sizeof err) != 0) {
            fprintf(stderr, "cnotes subnet: %s\n", err);
            rc = 2;
            i += mask != NULL;
            continue;
        }
        StrVec subs = {0};
        size_t total = 0;
        if (split && net_split(&r, split, json ? SPLIT_JSON : SPLIT_TEXT, &subs, &total, err,
                               sizeof err) != 0) {
            fprintf(stderr, "cnotes subnet: %s\n", err);
            rc = 2;
            i += mask != NULL;
            continue;
        }
        if (json) {
            if (shown)
                buf_adds(&out, ",\n ");
            Buf one = {0};
            net_report_json(&r, &one);
            if (split) {
                one.len--;                  /* the } */
                char t[120], cs[40];
                count_str(split - r.prefix, total, cs, sizeof cs);
                snprintf(t, sizeof t, ", \"split\": %d, \"subnets_total\": \"%s\", "
                         "\"subnets\": [", split, cs);
                buf_adds(&one, t);
                for (size_t k = 0; k < subs.len; k++) {
                    buf_adds(&one, k ? ", \"" : "\"");
                    buf_adds(&one, subs.items[k]);
                    buf_adds(&one, "\"");
                }
                buf_adds(&one, "]}");
            }
            buf_add(&out, one.s, one.len);
            buf_free(&one);
        } else {
            if (shown)
                buf_adds(&out, "\n");
            buf_adds(&out, argv[i]);
            if (mask) {
                buf_adds(&out, " ");
                buf_adds(&out, mask);
            }
            buf_adds(&out, "\n");
            net_report(&r, &out);
            if (split) {
                char t[200], cs[40];
                count_str(split - r.prefix, total, cs, sizeof cs);
                snprintf(t, sizeof t, "\n  %s subnets of /%d:\n", cs, split);
                buf_adds(&out, t);
                for (size_t k = 0; k < subs.len; k++) {
                    NetRange s;
                    char e2[100];
                    buf_adds(&out, "    ");
                    if (!r.v6 && split <= 30 && net_parse(subs.items[k], NULL, &s, e2,
                                                          sizeof e2) == 0) {
                        unsigned char f[4], l[4];
                        memcpy(f, s.net, 4);
                        memcpy(l, s.last, 4);
                        f[3]++;
                        l[3]--;
                        char fs[20], ls[20];
                        net_addr_str(0, f, fs, sizeof fs);
                        net_addr_str(0, l, ls, sizeof ls);
                        snprintf(t, sizeof t, "%-20s %s - %s\n", subs.items[k], fs, ls);
                        buf_adds(&out, t);
                    } else {
                        buf_adds(&out, subs.items[k]);
                        buf_adds(&out, "\n");
                    }
                }
                if (total > subs.len) {
                    if (split - r.prefix >= (int)(sizeof(size_t) * 8) - 1)
                        snprintf(t, sizeof t, "    ... and the rest (a shorter --split "
                                 "lists fewer)\n");
                    else
                        snprintf(t, sizeof t, "    ... and %zu more (a shorter --split "
                                 "lists fewer)\n", total - subs.len);
                    buf_adds(&out, t);
                }
            }
        }
        sv_free(&subs);
        shown++;
        i += mask != NULL;
    }
    if (json)
        buf_adds(&out, "]\n");
    if (shown || json)
        fwrite(out.s ? out.s : "", 1, out.len, stdout);
    buf_free(&out);
    return rc;
}
