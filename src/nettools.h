/*
 * The network checks and packet captures: what they run and what they
 * keep. cnotes runs tools that already do this well (ping, mtr, dig,
 * curl, tcpdump) and keeps their answers in notes; the one check of its
 * own is whether a TCP port answers.
 */
#ifndef CNOTES_NETTOOLS_H
#define CNOTES_NETTOOLS_H

#include "util.h"

#include <stddef.h>

enum { NT_PING, NT_TRACE, NT_DNS, NT_PORT, NT_HTTP, NT_COUNT };

/* "ping" -> NT_PING (trace, dns, port, http), or -1. */
int nettool_kind(const char *name);
const char *nettool_name(int kind);

/* A word for sh: as it is when only letters, digits and . _ : / @ % + , = -
 * are in it, else in single quotes. */
void nettool_word(Buf *b, const char *w);

/* Is `w` a host or address cnotes passes on: no space, no control
 * character, not starting with '-' (an option), at most 255 bytes? */
int nettool_target_ok(const char *w);

/*
 * The shell lines that do check `kind` with `words` (the target first;
 * dns: then a record type and @server, in any order; port: then the
 * ports). `exe` is cnotes itself (port runs `cnotes net port`); `have`
 * says whether a program is installed (trace: mtr, else traceroute, else
 * tracepath; dns: dig, else host, else nslookup). 0, or -1 with why.
 */
int nettool_lines(int kind, const StrVec *words, const char *exe, int (*have)(const char *),
                  StrVec *out, char *err, size_t en);

/* Does TCP port `port` on `host` answer within timeout_ms? Each address
 * the name has is tried. 0 open, 1 refused, 2 no answer, 3 no such
 * host; `said` gets a line for people ("open, 12 ms (10.0.0.5)"). */
int nettool_port(const char *host, int port, int timeout_ms, char *said, size_t n);

/* tcpdump's words for a capture written to its output: -i IFACE ("any"
 * when empty) -nn -U -w - [-c COUNT] [FILTER]. The interface is letters,
 * digits and . _ : @ -, the filter one line not starting with '-'. 0, or
 * -1 with why. */
int capture_args(const char *iface, const char *filter, int count, StrVec *out,
                 char *err, size_t en);

/* What a capture holds, from `tcpdump -nn -r FILE`'s lines: in `out`, a
 * list of the packets and how long, the kinds (DNS, HTTPS, ARP...) and
 * the conversations with the most packets; in `head`, the first `first`
 * packets' lines. *packets gets the count. */
void capture_summary(const char *lines, size_t first, Buf *out, Buf *head, long *packets);

/* "Capture 20261218-143000 web01.pcap" ("" host: this computer's). */
void capture_name(long long now, const char *host, char *out, size_t n);

/* Is `name` a packet capture (.pcap, .pcapng, .cap)? */
int capture_is_file(const char *name);

#endif
