#ifndef NETCALC_H
#define NETCALC_H
/* The subnet calculator (cnotes subnet): IPv4 and IPv6 networks, their
 * ranges, and splitting one into smaller ones. No vault, no network. */
#include "util.h"

#include <stddef.h>

typedef struct {
    int v6;                     /* 0: IPv4 (the first 4 bytes are used) */
    int prefix;                 /* 0..32 or 0..128 */
    unsigned char addr[16];     /* as given */
    unsigned char net[16];      /* the network address */
    unsigned char last[16];     /* the last address in it */
} NetRange;

/* "10.0.0.5/22", "10.0.0.5/255.255.252.0", "2001:db8::1/64", or a bare
 * address (a /32 or a /128). `mask`, if not NULL, is a netmask given as
 * a separate word ("255.255.252.0"), for an address without a /.
 * Returns 0, or -1 with the reason in err. */
int net_parse(const char *in, const char *mask, NetRange *r, char *err, size_t errlen);

/* Is `s` a dotted IPv4 netmask (contiguous ones)? Sets *prefix. */
int net_is_mask(const char *s, int *prefix);

/* What kind of addresses these are: "private (RFC 1918)", "public", ... */
const char *net_kind(const NetRange *r);

/* The report, as lines of "  name   value" (text), or one JSON object. */
void net_report(const NetRange *r, Buf *out);
void net_report_json(const NetRange *r, Buf *out);

/* The subnets of `r` with prefix `to`: at most `max` of them into out (as
 * "net/prefix", each with its range for IPv4), and how many there are in
 * all (saturating at SIZE_MAX). Returns -1 with err if `to` is not longer
 * than r's prefix or too long. */
int net_split(const NetRange *r, int to, size_t max, StrVec *out, size_t *total,
              char *err, size_t errlen);

/* An address as text (IPv4 dotted, IPv6 shortest form). */
void net_addr_str(int v6, const unsigned char *a, char *out, size_t n);

#endif
