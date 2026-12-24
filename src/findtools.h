#ifndef FINDTOOLS_H
#define FINDTOOLS_H

/*
 * What each tool found, as findings (findings.h): cnotes's own checks from
 * the parts they keep in a host's note, and the scanners' files as they
 * wrote them. Text in, findings out: no files here.
 *
 * What a scanner says of a secret (a password that worked, a community
 * name) stays in its file: the finding says that it is there.
 */

#include "findings.h"
#include "patches.h"

/* The host whose note it is: its name, and a link to it. */
typedef struct {
    const char *name, *link;
} FdHost;

/* cnotes harden's part of the note. */
void fd_from_harden(const char *part, const FdHost *h, FdFounds *out);
/* What cnotes patches keeps for it, read (patches.h). */
void fd_from_patches(const Patches *p, const FdHost *h, FdFounds *out);
/* The newest "evidence collected" (ir) and "drift" of the whole note: what
 * is still to be looked at. */
void fd_from_looks(const char *text, const FdHost *h, FdFounds *out);
/* The services nmap found, from its part of the note: passwords in the
 * clear, databases and admin ports the network can reach. */
void fd_from_services(const char *part, const FdHost *h, FdFounds *out);

/* A scanner's file: "nuclei", "nessus", "burp", "nikto", "testssl", "nmap"
 * (its vuln scripts). `when`: the file's own time, for what has none.
 * `file`: its line under the table. Hosts are as the scanner names them.
 * How many it told of, or -1 if it is not such a file. */
int fd_from_scan(const char *tool, const char *text, size_t n, const char *when, const char *file, FdFounds *out);
int fd_scan_known(const char *tool);

/* The problem's name and why it matters, for one of harden's checks; 0 if
 * there is none by that name. */
int fd_harden_words(const char *id, const char **title, const char **about);
/* A page's HTML as Markdown words. Caller frees. */
char *fd_html_words(const char *html);

#endif
