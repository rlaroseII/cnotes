#ifndef NMAPXML_H
#define NMAPXML_H

/*
 * nmap's XML output (-oX, -oA), read whole: every host, address, name,
 * port (with its protocol), state and reason, service fingerprint, CPE,
 * NSE script result, OS guess, uptime, distance and traceroute hop, and
 * the run's own facts (its command line, version, times, what it scanned).
 * A run cut short (Ctrl-C, a crash) is read as far as it goes.
 *
 * Then a host's ports across several runs (each port as the latest run
 * that looked at it saw it), and what changed between two such views.
 * No files, no notes here: cli_nmap.c does those.
 */

#include <stddef.h>

#include "util.h"

typedef struct {
    char *id, *output;
} NmScript;

typedef struct {
    NmScript *items;
    size_t len, cap;
} NmScripts;

typedef struct {
    char proto[8];          /* tcp, udp, sctp, ip */
    int portid;
    char *state, *reason;   /* open, filtered, ...; syn-ack, no-response, ... */
    int ttl;                /* reason_ttl, or -1 */
    char *name, *product, *version, *extrainfo, *tunnel, *method;
    int conf;               /* the service guess's confidence (0-10), or -1 */
    StrVec cpes;
    NmScripts scripts;
} NmPort;

typedef struct {
    char *state, *reason;   /* up / down / unknown, and why */
    char ipv4[64], ipv6[64], mac[40];
    char *vendor;
    StrVec names, name_types;       /* hostnames, and "user" / "PTR" */
    StrVec os;                      /* "Linux 5.0 - 5.14 (95%)", best first */
    long uptime;                    /* seconds, or -1 */
    char *lastboot;
    int distance;                   /* hops, or -1 */
    StrVec hops;                    /* "1 10.0.0.1 0.52ms gw.example.com" */
    StrVec extraports;              /* "997 closed tcp ports (reset)" */
    NmScripts scripts;              /* host scripts */
    NmPort *ports;
    size_t nports, capports;
    long start, end;                /* this host's scan times, or 0 */
} NmHost;

typedef struct {
    char *args, *version, *startstr;
    long start, end;                /* epoch seconds; end 0 if it never finished */
    int complete;                   /* </nmaprun> seen */
    char *summary, *exit;           /* <finished summary=... exit=...> */
    int up, down, total;            /* <hosts>, or -1 each */
    char *scanned[4];               /* services="1-1000,..." for tcp, udp, sctp, ip */
    NmScripts pre, post;            /* prescript and postscript results */
    NmHost *hosts;
    size_t nhosts, caphosts;
} NmRun;

/* Reads `text` (n bytes). 0, or -1 if it is not nmap's XML at all (`err`
 * says so). Everything is copied: `text` may be freed after. */
int nm_parse(const char *text, size_t n, NmRun *out, char *err, size_t en);
void nm_free(NmRun *r);

/* Did the run look at this port: is it in that protocol's scanned list?
 * A run with no list (a ping scan, a cut-short run) looked at no port. */
int nm_scanned(const NmRun *r, const char *proto, int port);

/* A host's best address (IPv4, else IPv6, else MAC), or "". */
const char *nm_addr(const NmHost *h);
/* The run's time as "2026-12-20 15:02" (local time), or "". */
void nm_when(long t, char *out, size_t n);
/* "OpenSSH 9.6p1 Ubuntu 3 (Ubuntu Linux; protocol 2.0)", or "" */
void nm_version(const NmPort *p, char *out, size_t n);

/* --- a host across runs ---------------------------------------------- */

typedef struct {
    NmPort port;            /* a copy, as last seen */
    long seen;              /* when that run was */
    long first_open;        /* when it was first seen open, or 0 */
} NmSeen;

typedef struct {
    NmSeen *items;
    size_t len, cap;
} NmView;

/* What `run` adds to `view` for `host` (a host of that run): every port
 * the run saw replaces what the view had for it; a port the view had open
 * that the run scanned but did not list is closed (state "closed", reason
 * "not seen"). */
void nm_view_apply(NmView *view, const NmRun *run, const NmHost *host);
void nm_view_free(NmView *view);
/* The port in the view, or NULL. */
const NmSeen *nm_view_get(const NmView *view, const char *proto, int port);
/* The open ports, as "22/tcp, 80/tcp, 53/udp" (port order, tcp first). */
void nm_view_open(const NmView *view, Buf *out);
/* For -p: "T:22,80,U:53", or "" if nothing is open. */
void nm_view_open_spec(const NmView *view, Buf *out);
/* Sorts it: tcp, udp, sctp, ip, each by port. */
void nm_view_sort(NmView *view);

/* What changed from `before` to `after`, as phrases into `out`:
 * "new 3389/tcp ms-wbt-server", "gone 23/tcp", "22/tcp OpenSSH 8.7 -> OpenSSH 9.6",
 * "new script ssl-cert on 443/tcp". `opened` gets the newly open ports'
 * phrases alone (for review tasks). */
void nm_view_diff(const NmView *before, const NmView *after, StrVec *out, StrVec *opened);

/* "1-1000,1024" style list: is `port` in it? */
int nm_in_list(const char *list, int port);

#endif
