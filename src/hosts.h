#ifndef HOSTS_H
#define HOSTS_H

#include <regex.h>

#include "util.h"
#include "vault.h"

/*
 * cnotes ssh: a note per host, a dated entry per visit, the SSH session's
 * screen captured into it, command blocks run in the session, and an
 * optional recording of the whole session. The session runs in tmux, next
 * to cnotes; this file has the parts that need no ncurses.
 */

/* The note name for an ssh destination: "ann@web01" -> "web01". */
void hosts_name(const char *dest, char *out, size_t n);

/* Host names from an ssh config file (Host lines, without patterns) and
 * from the host notes in `folder` and its subfolders (not logs/), sorted,
 * no repeats. */
void hosts_list(const char *ssh_config, const Vault *v, const char *folder, StrVec *out);

/* A saved session: how to reach a host, from its note's properties
 * (host: [user@]host, user:, port:, identity:, jump:). A vault may come
 * from someone else, so every value is checked: host and user names of
 * letters, digits and . _ - (and : [ ] for IPv6), a port number, a key file
 * without control characters; none may start with '-', and they reach ssh
 * as separate arguments, never through a shell, so a note cannot add an
 * ssh option (such as ProxyCommand) or a command. */
typedef struct {
    char target[300];       /* [user@]host, as ssh takes it */
    char port[8];           /* "" for ssh's default */
    char identity[1024];    /* a key file, or "" */
    char jump[600];         /* ProxyJump: [user@]host[:port],... or "" */
} HostSession;

/* Is `n` a host note: in `folder` or a subfolder (other than logs/, where
 * recordings go), with a host property? */
int hosts_is_session(const Note *n, const char *folder);
/* The host note called `name` in `folder` or its subfolders, or -1. */
long hosts_find(const Vault *v, const char *folder, const char *name);
/* `n`'s session (`name` is the host when the note has no host property).
 * 0, or -1 with a message saying which value is not allowed. */
int hosts_session(const Note *n, const char *name, HostSession *s, char *err, size_t errlen);
/* ssh's arguments for it: -p, -i, -J as set, then the target. */
void hosts_session_args(const HostSession *s, StrVec *out);
/* Is "[user@]host" allowed as a target? */
int hosts_target_ok(const char *t);
/* Splits what someone types for a new session, "[folder/][user@]host[:port]",
 * into the note's folder (under the hosts folder; may be ""), the host's
 * name, the target and the port. 0, or -1 with a message. */
int hosts_parse_new(const char *in, char *folder, size_t fn, char *name, size_t nn,
                    char *target, size_t tn, char *port, size_t pn, char *err, size_t errlen);

/* `text` with the frontmatter property `name` set to `value` (replacing
 * it, or adding it, or adding frontmatter). Caller frees. */
char *hosts_set_prop(const char *text, const char *name, const char *value);

/* `text` with "## heading" (and `body`, if any) added at the end. */
char *hosts_add_visit(const char *text, const char *heading, const char *body);

/* `text` with `content` added at the end as a fenced code block, without
 * trailing blank lines; the fence is longer than any ``` in it. */
char *hosts_add_block(const char *text, const char *content);

/* The fenced code block around file line `line` (1-based; the fence lines
 * count as in it): its first and last lines inside the fences. Returns 0,
 * or -1 if the line is not in a code block. */
int hosts_code_block(const char *text, size_t line, size_t *first, size_t *last);

/* The commands on lines first..last: without a leading "$ " prompt,
 * skipping blank lines and # comments, and any fence lines. */
void hosts_commands(const char *text, size_t first, size_t last, StrVec *out);

/* What cnotes ssh shows while ssh connects: HOSTS_CONNECTING host
 * HOSTS_CONNECTING_END. */
#define HOSTS_CONNECTING "Connecting to "
#define HOSTS_CONNECTING_END "... (Ctrl-C gives up)"
/* Is s (n bytes, one line) that message? It is cnotes's, not the session's,
 * so the log and c leave it out. */
int hosts_is_connecting(const char *s, size_t n);

/* Turns a terminal's output into plain text: escape sequences dropped,
 * backspaces and carriage returns applied as the screen would show them.
 * A first line that is cnotes ssh's own "Connecting to ..." is dropped. */
typedef struct {
    Buf line;
    int state, cr;
    size_t lines;           /* lines written so far */
} LogClean;
void logclean_feed(LogClean *c, const char *s, size_t n, Buf *out);  /* whole lines */
void logclean_end(LogClean *c, Buf *out);                            /* the rest */

/* Runs argv (no shell). Its output goes to `out` if given, else is
 * discarded; stderr is discarded. Returns its exit status, -1 if it could
 * not run. */
int hosts_run(char *const argv[], Buf *out);
/* hosts_run that also collects what the program writes to stderr. */
int hosts_run_all(char *const argv[], Buf *out);

/* Quotes `s` for sh: 'it'\''s'. */
void hosts_shell_quote(Buf *b, const char *s);

/* Hiding secrets in what cnotes ssh keeps (recordings, c): passwords and
 * tokens after "password:" and the like, private key blocks, AWS access
 * keys, bearer tokens, GitHub tokens, JWTs, credentials in URLs (the
 * defaults), and the user's own patterns (POSIX extended regular
 * expressions, one per line). What a pattern matches becomes [redacted];
 * text matched by its first group in parentheses is kept before that, and
 * by its second group after it, so "(password: )[^ ]+" keeps the label. */
typedef struct {
    regex_t *re;
    size_t n;
    int in_key;             /* inside a private key block */
    int keys;               /* the defaults: key blocks too */
} Redactor;

/* Returns 0, or -1 with a message naming the pattern that is not valid (or
 * uses a back-reference like \1, which can take exponential time). */
int redactor_init(Redactor *r, int defaults, const char *patterns, char *err, size_t errlen);
/* Hides secrets in `text` (whole lines; the last may lack its newline);
 * returns a new string. Remembers an open key block for the next call. */
char *redact(Redactor *r, const char *text, size_t len, size_t *out_len);
void redactor_free(Redactor *r);

#endif
