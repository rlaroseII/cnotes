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

/* How a saved session connects. The databases' clients (psql, mysql,
 * sqlcmd, mongosh, redis-cli, sqlite3) run in the terminal as telnet does. */
enum { PROTO_SSH, PROTO_TELNET, PROTO_SERIAL, PROTO_RDP, PROTO_VNC,
       PROTO_POSTGRES, PROTO_MYSQL, PROTO_MSSQL, PROTO_MONGO, PROTO_REDIS, PROTO_SQLITE,
       PROTO_COUNT };
#define PROTO_ALL ((1 << PROTO_COUNT) - 1)
const char *hosts_proto_name(int proto);         /* "ssh", "telnet", ... */
int hosts_proto_parse(const char *s);             /* PROTO_*, or -1 (postgresql, mariadb,
                                                     sqlserver, mongodb too) */
int hosts_proto_is_db(int proto);                 /* a database's */
int hosts_proto_is_sql(int proto);                /* one that takes SQL */
int hosts_default_port(int proto);                /* 22, 5432...; 0: none (serial, sqlite) */
/* Every protocol's name, ", " between: for messages. */
const char *hosts_proto_list(void);

/* A saved session: how to reach a host, from its note's properties:
 * protocol (ssh, the default; telnet; serial; rdp; vnc), host
 * ([user@]host), user, port, and for ssh identity (a key file), jump
 * ([user@]host[:port], commas between) and x11 (yes: forward X); for serial
 * device (/dev/...) and baud. A vault may come from someone else, so every
 * value is checked: host and user names of letters, digits and . _ - (and
 * : [ ] for IPv6), a port number, a device under /dev/ of the same
 * characters plus / : +, a baud rate, a key file without control
 * characters; none may start with '-', and they reach the program as
 * separate arguments, never through a shell, so a note cannot add an
 * option (such as ssh's ProxyCommand) or a command. */
typedef struct {
    int proto;
    char target[300];       /* ssh: [user@]host, as ssh takes it; others: host */
    char user[80];          /* telnet, rdp: the user, if any */
    char host[256];         /* the host alone (not for serial) */
    char port[8];           /* "" for the protocol's default */
    char identity[1024];    /* ssh: a key file, or "" */
    char jump[600];         /* ssh: ProxyJump, or "" */
    int x11;                /* ssh: forward X (-X) */
    char device[256];       /* serial: /dev/ttyUSB0 */
    char baud[12];          /* serial: 9600 unless set */
    char database[128];     /* a database's: which one (redis: its number) */
    char file[1024];        /* sqlite: the database file (hosts_session_root makes
                               one relative to the vault whole) */
    int readonly;           /* a database's: read-only (the default; readonly: off) */
    char secret[300];       /* where its password is kept (secret: pass:network/sw01),
                               never the password */
} HostSession;

/* Is `n` a host note: in `folder` or a subfolder (other than logs/, where
 * recordings go), with a host, device or protocol property? */
int hosts_is_session(const Note *n, const char *folder);
/* The host note called `name` in `folder` or its subfolders, or -1. */
long hosts_find(const Vault *v, const char *folder, const char *name);
/* `n`'s session (`name` is the host when the note has no host property).
 * 0, or -1 with a message saying which value is not allowed. */
int hosts_session(const Note *n, const char *name, HostSession *s, char *err, size_t errlen);
/* A sqlite session's file, when relative, made relative to `root` (the
 * vault). */
void hosts_session_root(HostSession *s, const char *root);
/* ssh's arguments for an ssh session: -p, -i, -J, -X as set, then the target. */
void hosts_session_args(const HostSession *s, StrVec *out);
/* sftp's arguments for an ssh session: -P, -i, -J as set, then the target. */
void hosts_sftp_args(const HostSession *s, StrVec *out);
/* The whole command for a telnet, serial, rdp or vnc session: `tool` (a
 * program and any arguments of its own, as in the settings; "" picks the
 * first installed of the usual ones), then the session's arguments in that
 * program's own form. 0, or -1 with a message (none installed). */
int hosts_session_command(const HostSession *s, const char *tool, StrVec *out,
                          char *err, size_t errlen);
/* Is `prog` (a name, or a path) a program that can be run? */
int hosts_installed(const char *prog);
/* A database client's arguments for the session (after the program). */
void hosts_db_args(const HostSession *s, StrVec *out);
/* Where a session goes, for people: "admin@web01:2222 via gw",
 * "/dev/ttyUSB0 at 9600", "consrv01:7003 by telnet (unencrypted)". */
void hosts_session_where(const HostSession *s, char *out, size_t n);
/* Is "[user@]host" allowed as a target? */
int hosts_target_ok(const char *t);

/* What someone types for a new session: [folder/][scheme://][user@]host[:port]
 * (scheme ssh, telnet, rdp or vnc; ssh if none), a database's
 * [folder/]postgres://[user@]host[:port][/database] (mysql, mssql, mongodb,
 * redis too), [folder/]serial:/dev/x[@baud] or [folder/]sqlite:FILE. */
typedef struct {
    char folder[200];       /* under the hosts folder; may be "" */
    char name[256];         /* the note's name: the host, or the device's name */
    int proto;
    char target[300];       /* [user@]host (not serial) */
    char port[8];
    char device[256];       /* serial */
    char baud[12];          /* serial, if given */
    char database[128];     /* postgres://host/DB and the like, if given */
    char file[1024];        /* sqlite:FILE */
} NewSession;
int hosts_parse_new(const char *in, NewSession *ns, char *err, size_t errlen);

/* `text` with the frontmatter property `name` set to `value` (replacing
 * it, or adding it, or adding frontmatter). Caller frees. */
char *hosts_set_prop(const char *text, const char *name, const char *value);

/* `text` with "## heading" (and `body`, if any) added at the end. */
char *hosts_add_visit(const char *text, const char *heading, const char *body);

/* A part of a note that a tool writes again each time, between the lines
 * <!-- cnotes:NAME --> and <!-- /cnotes:NAME -->: `text` with it replaced
 * where it is, or added at the end; what is outside stays as it is. */
char *hosts_put_part(const char *text, const char *name, const char *title, const char *body);
/* What is between those lines now, or NULL. Caller frees both. */
char *hosts_get_part(const char *text, const char *name);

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
/* hosts_run with `data` on the child's standard input (small data only). */
int hosts_run_in(char *const argv[], const char *data, size_t n, Buf *out);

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
