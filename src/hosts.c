#include "hosts.h"
#include "secrets.h"
#include "props.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

void hosts_name(const char *dest, char *out, size_t n)
{
    const char *at = strrchr(dest, '@');
    snprintf(out, n, "%s", at ? at + 1 : dest);
}

static int name_cmp(const void *x, const void *y)
{
    return str_icmp(*(char *const *)x, *(char *const *)y);
}

/* A note path in `folder` or a subfolder of it, but not in folder/logs/. */
static int in_hosts(const char *rel, const char *folder)
{
    size_t fl = strlen(folder);
    if (fl && (strncmp(rel, folder, fl) != 0 || rel[fl] != '/'))
        return 0;
    const char *in = fl ? rel + fl + 1 : rel;
    return strncmp(in, "logs/", 5) != 0;
}

int hosts_is_session(const Note *n, const char *folder)
{
    return in_hosts(n->rel, folder) && (props_get(&n->props, "host") ||
           props_get(&n->props, "device") || props_get(&n->props, "protocol"));
}

long hosts_find(const Vault *v, const char *folder, const char *name)
{
    long found = -1;
    for (size_t i = 0; i < v->count; i++)
        if (in_hosts(v->notes[i].rel, folder) && str_ieq(v->notes[i].title, name)) {
            if (hosts_is_session(&v->notes[i], folder))
                return (long)i;             /* one with settings first */
            if (found < 0)
                found = (long)i;
        }
    return found;
}

static const char *const PROTO_NAMES[PROTO_COUNT] = { "ssh", "telnet", "serial", "rdp", "vnc",
    "postgres", "mysql", "mssql", "mongo", "redis", "sqlite" };

int hosts_proto_is_db(int proto)
{
    return proto >= PROTO_POSTGRES && proto <= PROTO_SQLITE;
}

int hosts_proto_is_sql(int proto)
{
    return proto == PROTO_POSTGRES || proto == PROTO_MYSQL || proto == PROTO_MSSQL ||
           proto == PROTO_SQLITE;
}

int hosts_default_port(int proto)
{
    static const int ports[PROTO_COUNT] = { 22, 23, 0, 3389, 5900, 5432, 3306, 1433, 27017,
                                            6379, 0 };
    return proto >= 0 && proto < PROTO_COUNT ? ports[proto] : 22;
}

const char *hosts_proto_list(void)
{
    return "ssh, telnet, serial, rdp, vnc, postgres, mysql, mssql, mongo, redis, sqlite";
}

const char *hosts_proto_name(int proto)
{
    return proto >= 0 && proto < PROTO_COUNT ? PROTO_NAMES[proto] : "?";
}

int hosts_proto_parse(const char *s)
{
    for (int i = 0; i < PROTO_COUNT; i++)
        if (str_ieq(s, PROTO_NAMES[i]))
            return i;
    static const struct { const char *name; int proto; } alias[] = {
        { "postgresql", PROTO_POSTGRES }, { "pg", PROTO_POSTGRES },
        { "mariadb", PROTO_MYSQL }, { "sqlserver", PROTO_MSSQL },
        { "mongodb", PROTO_MONGO }, { "sqlite3", PROTO_SQLITE },
    };
    for (size_t i = 0; i < sizeof alias / sizeof alias[0]; i++)
        if (str_ieq(s, alias[i].name))
            return alias[i].proto;
    return -1;
}

/* Letters, digits and . _ - (and, for hosts, : [ ] for IPv6), not starting
 * with '-' or '.', at most `max` bytes. */
static int name_ok(const char *s, size_t len, size_t max, int host)
{
    if (len == 0 || len > max || s[0] == '-' || s[0] == '.')
        return 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (!isalnum(c) && c != '.' && c != '_' && c != '-' &&
            !(host && (c == ':' || c == '[' || c == ']')))
            return 0;
    }
    return 1;
}

int hosts_target_ok(const char *t)
{
    const char *at = strchr(t, '@');
    if (at && !name_ok(t, (size_t)(at - t), 64, 0))
        return 0;
    const char *h = at ? at + 1 : t;
    return name_ok(h, strlen(h), 253, 1);
}

/* A port: digits only, 1-65535. Writes it without leading zeros. */
static int port_ok(const char *p, char *out, size_t n)
{
    size_t l = strlen(p);
    if (!l || l > 5 || strspn(p, "0123456789") != l)
        return 0;
    long v = atol(p);
    if (v < 1 || v > 65535)
        return 0;
    snprintf(out, n, "%ld", v);
    return 1;
}

/* A serial device: /dev/ then letters, digits and . _ - / : + (so
 * /dev/ttyUSB0, /dev/serial/by-id/usb-FTDI_...-if00-port0, /dev/cu.usbserial),
 * with no empty, "." or ".." parts. */
static int device_ok(const char *d)
{
    size_t l = strlen(d);
    if (l < 6 || l >= 256 || strncmp(d, "/dev/", 5) != 0)
        return 0;
    for (const char *p = d + 5; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (!isalnum(c) && !strchr("._-/:+", c))
            return 0;
    }
    for (const char *p = d + 4; *p; ) {     /* each part after a '/' */
        const char *e = strchr(p + 1, '/');
        size_t n = e ? (size_t)(e - p - 1) : strlen(p + 1);
        if (n == 0 || (n == 1 && p[1] == '.') || (n == 2 && p[1] == '.' && p[2] == '.') ||
            p[1] == '-')
            return 0;
        if (!e)
            break;
        p = e;
    }
    return 1;
}

/* A baud rate: digits, 50 to 4000000. */
static int baud_ok(const char *b)
{
    size_t l = strlen(b);
    if (!l || l > 7 || strspn(b, "0123456789") != l)
        return 0;
    long v = atol(b);
    return v >= 50 && v <= 4000000;
}

/* A jump list: [user@]host[:port] items, comma-separated. */
static int jump_ok(const char *j)
{
    for (const char *p = j; ; ) {
        const char *e = strchr(p, ',');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        char item[300], port[8];
        if (n == 0 || n >= sizeof item)
            return 0;
        memcpy(item, p, n);
        item[n] = '\0';
        char *colon = strrchr(item, ':');   /* a port, if digits follow it */
        if (colon && colon[1] && strspn(colon + 1, "0123456789") == strlen(colon + 1)) {
            if (!port_ok(colon + 1, port, sizeof port))
                return 0;
            *colon = '\0';
        }
        if (!hosts_target_ok(item))
            return 0;
        if (!e)
            return 1;
        p = e + 1;
    }
}

/* A property's single value, or "" (lists and empty values count as none). */
static const char *one_value(const Note *n, const char *key)
{
    const Property *p = props_get(&n->props, key);
    return p && p->values.len == 1 ? p->values.items[0] : "";
}

int hosts_session(const Note *n, const char *name, HostSession *s, char *err, size_t errlen)
{
    memset(s, 0, sizeof *s);
    const char *proto = one_value(n, "protocol");
    s->proto = *proto ? hosts_proto_parse(proto) : PROTO_SSH;
    if (s->proto < 0) {
        snprintf(err, errlen, "%s: protocol '%s' is not one of %s", n->rel, proto,
                 hosts_proto_list());
        return -1;
    }
    const char *secret = one_value(n, "secret");
    if (*secret) {                          /* (checked here; asked for when needed) */
        StrVec probe = {0};
        char why[200];
        if (strlen(secret) >= sizeof s->secret ||
            secret_argv(secret, "x", &probe, why, sizeof why) != 0) {
            sv_free(&probe);
            snprintf(err, errlen, "%s: %s", n->rel,
                     strlen(secret) >= sizeof s->secret ? "secret is too long" : why);
            return -1;
        }
        sv_free(&probe);
        snprintf(s->secret, sizeof s->secret, "%s", secret);
    }
    if (hosts_proto_is_db(s->proto)) {      /* read-only unless the note says not */
        const char *ro = one_value(n, "readonly"), *db = one_value(n, "database");
        s->readonly = 1;
        if (*ro && (str_ieq(ro, "no") || str_ieq(ro, "false") || str_ieq(ro, "off")))
            s->readonly = 0;
        else if (*ro && !str_ieq(ro, "yes") && !str_ieq(ro, "true") && !str_ieq(ro, "on")) {
            snprintf(err, errlen, "%s: readonly '%s' is not on or off", n->rel, ro);
            return -1;
        }
        if (*db && (strlen(db) >= sizeof s->database || !name_ok(db, strlen(db), 127, 0) ||
                    strchr(db, '$'))) {
            snprintf(err, errlen, "%s: database '%s' is not a database's name (letters, "
                     "digits, . _ -)", n->rel, db);
            return -1;
        }
        snprintf(s->database, sizeof s->database, "%s", db);
    }
    if (s->proto == PROTO_SQLITE) {         /* a file, not a host */
        const char *f = *one_value(n, "file") ? one_value(n, "file") : one_value(n, "host");
        int bad = !*f || *f == '-' || strlen(f) >= sizeof s->file;
        for (const unsigned char *k = (const unsigned char *)f; *k && !bad; k++)
            bad = *k < 0x20 || *k == 0x7f;
        if (bad) {
            snprintf(err, errlen, "%s: a sqlite session needs file: (the database file, as "
                     "files/shop.db or /var/lib/app/app.db)", n->rel);
            return -1;
        }
        snprintf(s->file, sizeof s->file, "%s", f);
        return 0;
    }
    if (s->proto == PROTO_SERIAL) {
        const char *dev = one_value(n, "device"), *baud = one_value(n, "baud");
        if (!device_ok(dev)) {
            snprintf(err, errlen, "%s: device '%s' is not a serial device (/dev/ttyUSB0, "
                     "/dev/serial/by-id/...)", n->rel, dev);
            return -1;
        }
        if (*baud && !baud_ok(baud)) {
            snprintf(err, errlen, "%s: baud '%s' is not a baud rate (such as 9600 or 115200)",
                     n->rel, baud);
            return -1;
        }
        snprintf(s->device, sizeof s->device, "%s", dev);
        snprintf(s->baud, sizeof s->baud, "%s", *baud ? baud : "9600");
        return 0;
    }
    const char *host = one_value(n, "host"), *user = one_value(n, "user");
    const char *port = one_value(n, "port"), *key = one_value(n, "identity");
    const char *jump = one_value(n, "jump"), *x11 = one_value(n, "x11");
    if (!*host)
        host = name;
    if (*user && !strchr(host, '@'))
        snprintf(s->target, sizeof s->target, "%s@%s", user, host);
    else
        snprintf(s->target, sizeof s->target, "%s", host);
    if (!hosts_target_ok(s->target)) {
        snprintf(err, errlen, "%s: host '%s' is not a host name (letters, digits, . _ -)",
                 n->rel, s->target);
        return -1;
    }
    const char *at = strchr(s->target, '@');
    snprintf(s->host, sizeof s->host, "%.255s", at ? at + 1 : s->target);
    if (at)
        snprintf(s->user, sizeof s->user, "%.*s", (int)(at - s->target), s->target);
    if (*port && !port_ok(port, s->port, sizeof s->port)) {
        snprintf(err, errlen, "%s: port '%s' is not a port number (1-65535)", n->rel, port);
        return -1;
    }
    if (s->proto != PROTO_SSH) {            /* the rest are ssh's */
        if (s->proto == PROTO_VNC)
            s->user[0] = '\0';                /* (VNC has no user) */
        if (s->proto == PROTO_REDIS && s->database[0] &&
            strspn(s->database, "0123456789") != strlen(s->database)) {
            snprintf(err, errlen, "%s: a redis database is a number (database: 0)", n->rel);
            return -1;
        }
        snprintf(s->target, sizeof s->target, "%s", s->host);
        return 0;
    }
    if (*key) {
        int bad = *key == '-' || strlen(key) >= sizeof s->identity;
        for (const unsigned char *k = (const unsigned char *)key; *k && !bad; k++)
            bad = *k < 0x20 || *k == 0x7f;
        if (bad) {
            snprintf(err, errlen, "%s: identity is not a key file name", n->rel);
            return -1;
        }
        snprintf(s->identity, sizeof s->identity, "%s", key);
    }
    if (*jump) {
        if (strlen(jump) >= sizeof s->jump || !jump_ok(jump)) {
            snprintf(err, errlen, "%s: jump '%s' is not [user@]host[:port] (commas between)",
                     n->rel, jump);
            return -1;
        }
        snprintf(s->jump, sizeof s->jump, "%s", jump);
    }
    if (*x11) {
        if (str_ieq(x11, "yes") || str_ieq(x11, "true") || str_ieq(x11, "on"))
            s->x11 = 1;
        else if (!str_ieq(x11, "no") && !str_ieq(x11, "false") && !str_ieq(x11, "off")) {
            snprintf(err, errlen, "%s: x11 '%s' is not yes or no", n->rel, x11);
            return -1;
        }
    }
    return 0;
}

static void push2(StrVec *v, const char *a, const char *b)
{
    sv_push(v, xstrdup(a));
    sv_push(v, xstrdup(b));
}

void hosts_session_root(HostSession *s, const char *root)
{
    if (s->proto != PROTO_SQLITE || !s->file[0] || s->file[0] == '/' || !root)
        return;
    char full[sizeof s->file];
    if (snprintf(full, sizeof full, "%s/%s", root, s->file) < (int)sizeof full)
        memcpy(s->file, full, sizeof full);
}

void hosts_session_args(const HostSession *s, StrVec *out)
{
    if (s->port[0])
        push2(out, "-p", s->port);
    if (s->identity[0])
        push2(out, "-i", s->identity);
    if (s->jump[0])
        push2(out, "-J", s->jump);
    if (s->x11)
        sv_push(out, xstrdup("-X"));
    sv_push(out, xstrdup(s->target));
}

void hosts_sftp_args(const HostSession *s, StrVec *out)
{
    if (s->port[0])
        push2(out, "-P", s->port);          /* (sftp's port is -P) */
    if (s->identity[0])
        push2(out, "-i", s->identity);
    if (s->jump[0])
        push2(out, "-J", s->jump);
    sv_push(out, xstrdup(s->target));
}

/* Is `prog` (a name, or a path) a program that can be run? */
int hosts_installed(const char *prog)
{
    if (strchr(prog, '/'))
        return access(prog, X_OK) == 0;
    const char *path = getenv("PATH");
    for (const char *p = path ? path : "/usr/bin:/bin"; *p; ) {
        const char *e = strchr(p, ':');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        char full[1100];
        snprintf(full, sizeof full, "%.*s/%s", (int)n, n ? p : ".", prog);
        if (access(full, X_OK) == 0)
            return 1;
        if (!e)
            break;
        p = e + 1;
    }
    return 0;
}

/* The programs tried, in order, when a *_command setting is empty. */
static const char *const TOOLS[PROTO_COUNT][7] = {
    [PROTO_TELNET] = { "telnet", NULL },
    [PROTO_SERIAL] = { "picocom", "tio", "minicom", "screen", NULL },
    [PROTO_RDP] = { "xfreerdp3", "xfreerdp", "sdl-freerdp3", "wlfreerdp3", "wlfreerdp",
                    "remmina", NULL },
    [PROTO_VNC] = { "vncviewer", "remmina", NULL },
    [PROTO_POSTGRES] = { "psql", NULL },
    [PROTO_MYSQL] = { "mysql", "mariadb", NULL },
    [PROTO_MSSQL] = { "sqlcmd", NULL },
    [PROTO_MONGO] = { "mongosh", "mongo", NULL },
    [PROTO_REDIS] = { "redis-cli", "valkey-cli", NULL },
    [PROTO_SQLITE] = { "sqlite3", NULL },
};
static const char *const INSTALL[PROTO_COUNT] = {
    [PROTO_TELNET] = "telnet (sudo dnf install telnet, or apt install telnet)",
    [PROTO_SERIAL] = "picocom (sudo dnf install picocom, or apt install picocom)",
    [PROTO_RDP] = "FreeRDP (sudo dnf install freerdp, or apt install freerdp3-x11)",
    [PROTO_VNC] = "a VNC viewer (sudo dnf install tigervnc, or apt install tigervnc-viewer)",
    [PROTO_POSTGRES] = "psql (sudo dnf install postgresql, or apt install postgresql-client)",
    [PROTO_MYSQL] = "mysql (sudo dnf install mariadb, or apt install mariadb-client)",
    [PROTO_MSSQL] = "sqlcmd (Microsoft's mssql-tools18 package)",
    [PROTO_MONGO] = "mongosh (MongoDB's mongodb-mongosh package)",
    [PROTO_REDIS] = "redis-cli (sudo dnf install redis, or apt install redis-tools)",
    [PROTO_SQLITE] = "sqlite3 (sudo dnf install sqlite, or apt install sqlite3)",
};

int hosts_session_command(const HostSession *s, const char *tool, StrVec *out,
                          char *err, size_t errlen)
{
    if (s->proto <= PROTO_SSH || s->proto >= PROTO_COUNT) {
        snprintf(err, errlen, "not a session cnotes runs by itself (ssh is)");
        return -1;
    }
    size_t start = out->len;
    if (tool && *tool) {                    /* the setting: a program and its own words */
        char *words = xstrdup(tool);
        for (char *t = strtok(words, " \t"); t; t = strtok(NULL, " \t"))
            sv_push(out, xstrdup(t));
        free(words);
    }
    if (out->len == start) {
        for (int i = 0; TOOLS[s->proto][i]; i++)
            if (hosts_installed(TOOLS[s->proto][i])) {
                sv_push(out, xstrdup(TOOLS[s->proto][i]));
                break;
            }
        if (out->len == start) {
            snprintf(err, errlen, "no %s program is installed: install %s",
                     hosts_proto_name(s->proto), INSTALL[s->proto]);
            return -1;
        }
    }
    const char *prog = strrchr(out->items[start], '/');
    prog = prog ? prog + 1 : out->items[start];
    char hp[300];                           /* host[:port], IPv6 in brackets */
    int v6 = strchr(s->host, ':') && s->host[0] != '[';
    snprintf(hp, sizeof hp, "%s%s%s%s%s", v6 ? "[" : "", s->host, v6 ? "]" : "",
             s->port[0] ? ":" : "", s->port);
    char buf[700];
    switch (s->proto) {
    case PROTO_TELNET:
        if (s->user[0])
            push2(out, "-l", s->user);
        sv_push(out, xstrdup(s->host));
        if (s->port[0])
            sv_push(out, xstrdup(s->port));
        break;
    case PROTO_SERIAL:
        if (!strcmp(prog, "minicom")) {
            push2(out, "-D", s->device);
            push2(out, "-b", s->baud);
        } else if (!strcmp(prog, "screen")) {
            push2(out, s->device, s->baud);
        } else {                            /* picocom, tio, and the like */
            push2(out, "-b", s->baud);
            sv_push(out, xstrdup(s->device));
        }
        break;
    case PROTO_RDP:
        if (!strcmp(prog, "remmina")) {
            snprintf(buf, sizeof buf, "rdp://%s%s%s", s->user, s->user[0] ? "@" : "", hp);
            push2(out, "-c", buf);
        } else {                            /* FreeRDP: /v:host:port /u:user */
            snprintf(buf, sizeof buf, "/v:%s", hp);
            sv_push(out, xstrdup(buf));
            if (s->user[0]) {
                snprintf(buf, sizeof buf, "/u:%s", s->user);
                sv_push(out, xstrdup(buf));
            }
        }
        break;
    case PROTO_VNC:
        if (!strcmp(prog, "remmina")) {
            snprintf(buf, sizeof buf, "vnc://%s", hp);
            push2(out, "-c", buf);
        } else {                            /* TigerVNC and RealVNC: host::port */
            snprintf(buf, sizeof buf, "%s%s%s", s->host, s->port[0] ? "::" : "", s->port);
            sv_push(out, xstrdup(buf));
        }
        break;
    default:                                /* a database's client */
        hosts_db_args(s, out);
        break;
    }
    return 0;
}

void hosts_db_args(const HostSession *s, StrVec *out)
{
    char buf[700];
    switch (s->proto) {
    case PROTO_POSTGRES:                    /* one conninfo: psql "host=... dbname=..." */
        snprintf(buf, sizeof buf, "host=%s%s%s%s%s%s%s%s", s->host, s->port[0] ? " port=" : "",
                 s->port, s->user[0] ? " user=" : "", s->user, s->database[0] ? " dbname=" : "",
                 s->database, s->readonly ? " options='-c default_transaction_read_only=on'"
                 : "");
        sv_push(out, xstrdup(buf));
        break;
    case PROTO_MYSQL:
        push2(out, "-h", s->host);
        if (s->port[0])
            push2(out, "-P", s->port);
        if (s->user[0])
            push2(out, "-u", s->user);
        if (s->readonly) {                  /* (a transaction that cannot write) */
            sv_push(out, xstrdup("--init-command=SET SESSION TRANSACTION READ ONLY"));
            sv_push(out, xstrdup("--safe-updates"));
        }
        if (s->database[0])
            sv_push(out, xstrdup(s->database));
        break;
    case PROTO_MSSQL:
        snprintf(buf, sizeof buf, "%s%s%s", s->host, s->port[0] ? "," : "", s->port);
        push2(out, "-S", buf);
        if (s->user[0])
            push2(out, "-U", s->user);
        if (s->database[0])
            push2(out, "-d", s->database);
        if (s->readonly)
            push2(out, "-K", "ReadOnly");   /* (to a readable replica; a login decides) */
        break;
    case PROTO_MONGO:
        push2(out, "--host", s->host);
        if (s->port[0])
            push2(out, "--port", s->port);
        if (s->user[0])
            push2(out, "--username", s->user);
        if (s->database[0])
            sv_push(out, xstrdup(s->database));
        break;
    case PROTO_REDIS:
        push2(out, "-h", s->host);
        if (s->port[0])
            push2(out, "-p", s->port);
        if (s->user[0])
            push2(out, "--user", s->user);
        if (s->database[0])
            push2(out, "-n", s->database);
        break;
    case PROTO_SQLITE:
        if (s->readonly)
            sv_push(out, xstrdup("-readonly"));
        sv_push(out, xstrdup(s->file));
        break;
    }
}

void hosts_session_where(const HostSession *s, char *out, size_t n)
{
    switch (s->proto) {
    case PROTO_SERIAL:
        snprintf(out, n, "%s at %s", s->device, s->baud);
        break;
    case PROTO_SSH:
        snprintf(out, n, "%s%s%s%s%s%s", s->target, s->port[0] ? ":" : "", s->port,
                 s->jump[0] ? " via " : "", s->jump, s->x11 ? " (X11)" : "");
        break;
    case PROTO_SQLITE:
        snprintf(out, n, "%s by sqlite%s", s->file, s->readonly ? " (read-only)" : "");
        break;
    default:
        snprintf(out, n, "%s%s%s%s%s%s%s by %s%s%s", s->user, s->user[0] ? "@" : "", s->host,
                 s->port[0] ? ":" : "", s->port, s->database[0] ? "/" : "", s->database,
                 hosts_proto_name(s->proto), s->proto == PROTO_TELNET ? " (unencrypted)" : "",
                 hosts_proto_is_db(s->proto) && s->readonly ? " (read-only)" : "");
    }
}

int hosts_parse_new(const char *in, NewSession *ns, char *err, size_t errlen)
{
    memset(ns, 0, sizeof *ns);
    while (*in == ' ')
        in++;
    char buf[600];
    snprintf(buf, sizeof buf, "%s", in);
    size_t bl = strlen(buf);
    while (bl && buf[bl - 1] == ' ')
        buf[--bl] = '\0';
    /* where the session part starts: serial:..., scheme://..., or after the
     * last '/' (what comes before is the folder) */
    char *spec = strstr(buf, "serial:"), *scheme_end = strstr(buf, "://");
    if (!spec && !scheme_end)
        spec = strstr(buf, "sqlite:");
    if (!spec && scheme_end) {
        spec = scheme_end;
        while (spec > buf && isalpha((unsigned char)spec[-1]))
            spec--;
    }
    if (!spec) {
        char *slash = strrchr(buf, '/');
        spec = slash ? slash + 1 : buf;
    }
    if (spec > buf) {                       /* work/...: a folder for it */
        if (spec[-1] != '/') {
            snprintf(err, errlen, "'%s': put a / between the folder and the session", buf);
            return -1;
        }
        spec[-1] = '\0';
        for (char *seg = buf; *seg; ) {
            char *e = strchr(seg, '/');
            size_t l = e ? (size_t)(e - seg) : strlen(seg);
            if (!name_ok(seg, l, 100, 0) || (l == 4 && !strncmp(seg, "logs", 4))) {
                snprintf(err, errlen, "'%s' cannot be a folder for sessions", buf);
                return -1;
            }
            seg = e ? e + 1 : seg + l;
        }
        if (strlen(buf) >= sizeof ns->folder) {
            snprintf(err, errlen, "the folder is too long");
            return -1;
        }
        snprintf(ns->folder, sizeof ns->folder, "%.199s", buf);
    }
    if (!strncmp(spec, "serial:", 7)) {
        ns->proto = PROTO_SERIAL;
        char *dev = spec + 7, *at = strrchr(dev, '@');
        if (at) {
            *at = '\0';
            if (!baud_ok(at + 1)) {
                snprintf(err, errlen, "'%s' is not a baud rate (such as 9600)", at + 1);
                return -1;
            }
            snprintf(ns->baud, sizeof ns->baud, "%s", at + 1);
        }
        if (!device_ok(dev)) {
            snprintf(err, errlen, "'%s' is not a serial device (/dev/ttyUSB0)", dev);
            return -1;
        }
        snprintf(ns->device, sizeof ns->device, "%s", dev);
        const char *base = strrchr(dev, '/');
        snprintf(ns->name, sizeof ns->name, "%s", base + 1);
        return 0;
    }
    if (!strncmp(spec, "sqlite:", 7)) {     /* a database file */
        ns->proto = PROTO_SQLITE;
        const char *f = spec + 7;
        if (!strncmp(f, "//", 2))
            f += 2;                         /* sqlite:///var/db/app.db, as a URL */
        int bad = !*f || *f == '-' || strlen(f) >= sizeof ns->file;
        for (const unsigned char *k = (const unsigned char *)f; *k && !bad; k++)
            bad = *k < 0x20 || *k == 0x7f || *k == '"' || *k == '\\';
        if (bad) {
            snprintf(err, errlen, "'%s' is not a database file (sqlite:files/shop.db)", f);
            return -1;
        }
        snprintf(ns->file, sizeof ns->file, "%s", f);
        const char *base = strrchr(f, '/');
        base = base ? base + 1 : f;
        size_t l = strcspn(base, ".");
        if (!name_ok(base, l, 200, 0)) {
            snprintf(err, errlen, "'%s': its name cannot be a note's (letters, digits, . _ -)",
                     base);
            return -1;
        }
        snprintf(ns->name, sizeof ns->name, "%.*s", (int)l, base);
        return 0;
    }
    char *t = spec, *se = strstr(spec, "://");
    ns->proto = PROTO_SSH;
    if (se) {
        *se = '\0';
        ns->proto = hosts_proto_parse(spec);
        if (ns->proto < 0 || ns->proto == PROTO_SERIAL || ns->proto == PROTO_SQLITE) {
            snprintf(err, errlen, "'%s' is not ssh, telnet, rdp, vnc, postgres, mysql, mssql, "
                     "mongodb or redis", spec);
            return -1;
        }
        t = se + 3;
        char *db = hosts_proto_is_db(ns->proto) ? strchr(t, '/') : NULL;
        if (db) {                           /* postgres://db01/shop: the database */
            *db++ = '\0';
            if (*db && (!name_ok(db, strlen(db), 127, 0) || strlen(db) >= sizeof ns->database)) {
                snprintf(err, errlen, "'%s' is not a database's name", db);
                return -1;
            }
            snprintf(ns->database, sizeof ns->database, "%s", db);
        }
    }
    char *colon = strrchr(t, ':');          /* host:2222 (not an IPv6 address) */
    if (colon && colon[1] && strspn(colon + 1, "0123456789") == strlen(colon + 1) &&
        strchr(t, ':') == colon) {
        if (!port_ok(colon + 1, ns->port, sizeof ns->port)) {
            snprintf(err, errlen, "port %s is not 1-65535", colon + 1);
            return -1;
        }
        *colon = '\0';
    }
    if (!hosts_target_ok(t)) {
        snprintf(err, errlen, "'%s' is not [user@]host (letters, digits, . _ -)", t);
        return -1;
    }
    if (strlen(t) >= sizeof ns->target) {
        snprintf(err, errlen, "the host is too long");
        return -1;
    }
    snprintf(ns->target, sizeof ns->target, "%.299s", t);
    hosts_name(t, ns->name, sizeof ns->name);
    return 0;
}

void hosts_list(const char *ssh_config, const Vault *v, const char *folder, StrVec *out)
{
    StrVec all = {0};
    char *conf = ssh_config ? read_file(ssh_config) : NULL;
    for (const char *p = conf; p && *p; ) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        char *line = xstrndup(p, n);
        char *s = line;
        while (*s == ' ' || *s == '\t')
            s++;
        size_t kl;
        if (str_istarts(s, "host", &kl) && (s[kl] == ' ' || s[kl] == '\t' || s[kl] == '=')) {
            for (char *t = strtok(s + kl + 1, " \t=\r"); t; t = strtok(NULL, " \t=\r"))
                if (!strpbrk(t, "*?!\"#"))
                    sv_push(&all, xstrdup(t));
                else if (*t == '#')
                    break;
        }
        free(line);
        p = e ? e + 1 : p + n;
    }
    free(conf);
    for (size_t i = 0; v && i < v->count; i++)
        if (in_hosts(v->notes[i].rel, folder))
            sv_push(&all, xstrdup(v->notes[i].title));
    if (all.len)
        qsort(all.items, all.len, sizeof *all.items, name_cmp);
    for (size_t i = 0; i < all.len; i++) {
        if (out->len && str_ieq(out->items[out->len - 1], all.items[i]))
            free(all.items[i]);
        else
            sv_push(out, all.items[i]);
    }
    free(all.items);
}

/* Where the frontmatter's lines start and its closing line starts, if the
 * text has frontmatter. */
static int frontmatter(const char *text, const char **lo, const char **close)
{
    if (strncmp(text, "---\n", 4) && strncmp(text, "---\r\n", 5))
        return 0;
    const char *p = strchr(text, '\n') + 1;
    *lo = p;
    while (*p) {
        if ((!strncmp(p, "---", 3) || !strncmp(p, "...", 3)) &&
            (p[3] == '\n' || p[3] == '\r' || !p[3])) {
            *close = p;
            return 1;
        }
        const char *e = strchr(p, '\n');
        if (!e)
            break;
        p = e + 1;
    }
    return 0;
}

char *hosts_get_part(const char *text, const char *name)
{
    char begin[80], end[80];
    snprintf(begin, sizeof begin, "<!-- cnotes:%.40s -->", name);
    snprintf(end, sizeof end, "<!-- /cnotes:%.40s -->", name);
    const char *b = strstr(text, begin);
    if (!b)
        return NULL;
    b += strlen(begin);
    const char *e = strstr(b, end);
    return e ? xstrndup(b, (size_t)(e - b)) : xstrdup(b);
}

char *hosts_put_part(const char *text, const char *name, const char *title, const char *body)
{
    char begin[80], end[80];
    snprintf(begin, sizeof begin, "<!-- cnotes:%.40s -->", name);
    snprintf(end, sizeof end, "<!-- /cnotes:%.40s -->", name);
    Buf out = {0};
    const char *b = strstr(text, begin), *e = b ? strstr(b, end) : NULL, *after = "\n";
    if (e) {                                /* in place */
        after = e[strlen(end)] ? e + strlen(end) : "\n";
        buf_add(&out, text, (size_t)(b - text));
    } else if (*text) {                     /* at the end */
        if (b) {
            /* its last line was deleted, so where it ends nobody knows: all of
             * it stays, as the note's own text, but for the line it began with */
            buf_add(&out, text, (size_t)(b - text));
            b += strlen(begin);
            buf_adds(&out, *b == '\n' ? b + 1 : b);
        } else {
            buf_adds(&out, text);
        }
        while (out.len && out.s[out.len - 1] == '\n')
            out.s[--out.len] = '\0';
        buf_adds(&out, "\n\n");
    }
    buf_adds(&out, begin);
    buf_adds(&out, "\n## ");
    buf_adds(&out, title);
    buf_adds(&out, "\n\n");
    for (const char *p = body; *p;) {       /* (a machine's own words must not end it) */
        const char *m = strstr(p, "<!--");
        buf_add(&out, p, m ? (size_t)(m - p) : strlen(p));
        if (m)
            buf_adds(&out, "<! --");
        p = m ? m + 4 : p + strlen(p);
    }
    buf_adds(&out, end);
    buf_adds(&out, after);
    return buf_take(&out);
}

char *hosts_set_prop(const char *text, const char *name, const char *value)
{
    Buf b = {0};
    const char *lo, *close;
    if (!frontmatter(text, &lo, &close)) {
        buf_adds(&b, "---\n");
        buf_adds(&b, name);
        buf_adds(&b, ": ");
        buf_adds(&b, value);
        buf_adds(&b, "\n---\n");
        buf_adds(&b, text);
        return buf_take(&b);
    }
    size_t nl = strlen(name);
    for (const char *p = lo; p < close; ) {
        const char *e = strchr(p, '\n') + 1;
        if (str_ieq_n(p, nl, name) && p[nl] == ':') {
            while (e < close && (*e == ' ' || *e == '\t' || *e == '-'))   /* a list under it */
                e = strchr(e, '\n') + 1;
            buf_add(&b, text, (size_t)(p - text));
            buf_add(&b, p, nl);
            buf_adds(&b, ": ");
            buf_adds(&b, value);
            buf_adds(&b, "\n");
            buf_adds(&b, e);
            return buf_take(&b);
        }
        p = e;
    }
    buf_add(&b, text, (size_t)(close - text));
    buf_adds(&b, name);
    buf_adds(&b, ": ");
    buf_adds(&b, value);
    buf_adds(&b, "\n");
    buf_adds(&b, close);
    return buf_take(&b);
}

/* Adds text, ending it with a newline and then one blank line. */
static void end_paragraph(Buf *b, const char *text)
{
    buf_adds(b, text);
    if (b->len && b->s[b->len - 1] != '\n')
        buf_adds(b, "\n");
    if (b->len && !(b->len >= 2 && b->s[b->len - 2] == '\n'))
        buf_adds(b, "\n");
}

char *hosts_add_visit(const char *text, const char *heading, const char *body)
{
    Buf b = {0};
    end_paragraph(&b, text);
    buf_adds(&b, "## ");
    buf_adds(&b, heading);
    buf_adds(&b, "\n");
    if (body && *body) {
        buf_adds(&b, "\n");
        buf_adds(&b, body);
        if (b.s[b.len - 1] != '\n')
            buf_adds(&b, "\n");
    }
    return buf_take(&b);
}

char *hosts_add_block(const char *text, const char *content)
{
    size_t n = strlen(content);
    while (n && isspace((unsigned char)content[n - 1]))
        n--;
    size_t longest = 0, run = 0;
    for (size_t i = 0; i < n; i++) {
        run = content[i] == '`' ? run + 1 : 0;
        if (run > longest)
            longest = run;
    }
    char fence[64];
    size_t fl = longest >= 3 ? longest + 1 : 3;
    if (fl >= sizeof fence)
        fl = sizeof fence - 1;
    memset(fence, '`', fl);
    fence[fl] = '\0';
    Buf b = {0};
    end_paragraph(&b, text);
    buf_adds(&b, fence);
    buf_adds(&b, "\n");
    buf_add(&b, content, n);
    buf_adds(&b, "\n");
    buf_adds(&b, fence);
    buf_adds(&b, "\n");
    return buf_take(&b);
}

/* A fence line: ``` or ~~~ (or longer), after up to three spaces. */
static size_t fence_len(const char *p, char *ch)
{
    int sp = 0;
    while (*p == ' ' && sp < 3)
        p++, sp++;
    if (*p != '`' && *p != '~')
        return 0;
    size_t n = 0;
    while (p[n] == *p)
        n++;
    if (n < 3)
        return 0;
    *ch = *p;
    return n;
}

int hosts_code_block(const char *text, size_t line, size_t *first, size_t *last)
{
    size_t ln = 1, open_at = 0, open_len = 0, seen = 0;
    char open_ch = 0;
    for (const char *p = text; *p; ln++) {
        char ch;
        seen = ln;
        size_t fl = fence_len(p, &ch);
        if (!open_at && fl) {
            open_at = ln;
            open_len = fl;
            open_ch = ch;
        } else if (open_at && fl >= open_len && ch == open_ch) {
            const char *q = p;          /* a closing fence has nothing after it */
            while (*q == ' ' || *q == open_ch)
                q++;
            if (*q == '\n' || *q == '\r' || !*q) {
                if (line >= open_at && line <= ln) {
                    *first = open_at + 1;
                    *last = ln - 1;
                    return 0;
                }
                open_at = 0;
            }
        }
        const char *e = strchr(p, '\n');
        if (!e)
            break;
        p = e + 1;
    }
    if (open_at && line >= open_at && line <= seen) {   /* never closed: to the end */
        *first = open_at + 1;
        *last = seen;
        return 0;
    }
    return -1;
}

void hosts_commands(const char *text, size_t first, size_t last, StrVec *out)
{
    size_t ln = 1;
    for (const char *p = text; *p && ln <= last; ln++) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n && p[n - 1] == '\r')
            n--;
        char ch;
        if (ln >= first && !fence_len(p, &ch)) {
            const char *s = p, *end = p + n;
            while (s < end && (*s == ' ' || *s == '\t'))
                s++;
            if (end - s >= 2 && s[0] == '$' && s[1] == ' ')
                s += 2;
            while (end > s && (end[-1] == ' ' || end[-1] == '\t'))
                end--;
            if (s < end && *s != '#')
                sv_push(out, xstrndup(s, (size_t)(end - s)));
        }
        if (!e)
            break;
        p = e + 1;
    }
}

int hosts_is_connecting(const char *s, size_t n)
{
    size_t a = strlen(HOSTS_CONNECTING), z = strlen(HOSTS_CONNECTING_END);
    return s && n > a + z && memcmp(s, HOSTS_CONNECTING, a) == 0 &&
           memcmp(s + n - z, HOSTS_CONNECTING_END, z) == 0;
}

void logclean_feed(LogClean *c, const char *s, size_t n, Buf *out)
{
    for (size_t i = 0; i < n; i++) {
        unsigned char ch = (unsigned char)s[i];
        switch (c->state) {
        case 1:                                 /* after ESC */
            c->state = ch == '[' ? 2 : ch == ']' ? 3 : strchr("()*+#%", ch) && ch ? 5 : 0;
            continue;
        case 2:                                 /* CSI: up to its final byte */
            if (ch >= 0x40 && ch <= 0x7e)
                c->state = 0;
            continue;
        case 3:                                 /* OSC: up to BEL or ESC \ */
            if (ch == '\a')
                c->state = 0;
            else if (ch == 0x1b)
                c->state = 4;
            continue;
        case 4:
            c->state = ch == '\\' ? 0 : 3;
            continue;
        case 5:                                 /* ESC ( B and the like */
            c->state = 0;
            continue;
        }
        if (ch == 0x1b) {
            c->state = 1;
        } else if (ch == '\n') {
            if (!c->lines++ && hosts_is_connecting(c->line.s, c->line.len)) {
                c->line.len = 0;
                c->cr = 0;
                continue;
            }
            buf_add(out, c->line.s ? c->line.s : "", c->line.len);
            buf_adds(out, "\n");
            c->line.len = 0;
            c->cr = 0;
        } else if (ch == '\r') {
            c->cr = 1;
        } else if (ch == '\b') {
            while (c->line.len && ((unsigned char)c->line.s[c->line.len - 1] & 0xc0) == 0x80)
                c->line.len--;
            if (c->line.len)
                c->line.len--;
        } else if (ch < 0x20 && ch != '\t') {
            continue;                           /* bells and the like */
        } else {
            if (c->cr) {                        /* back at the start: rewritten */
                c->line.len = 0;
                c->cr = 0;
            }
            buf_add(&c->line, (const char *)&s[i], 1);
        }
    }
}

void logclean_end(LogClean *c, Buf *out)
{
    if (c->line.len) {
        buf_add(out, c->line.s, c->line.len);
        buf_adds(out, "\n");
    }
    buf_free(&c->line);
    c->state = c->cr = 0;
    c->lines = 0;
}

static int run(char *const argv[], Buf *out, int with_err);

int hosts_run(char *const argv[], Buf *out)
{
    return run(argv, out, 0);
}

int hosts_run_all(char *const argv[], Buf *out)
{
    return run(argv, out, 1);
}

/* Runs argv with `data` (n bytes) on its standard input; its output into
 * `out`. For small data (a credential store): writes then reads, which is
 * safe while the child's output stays well under a pipe's room. */
int hosts_run_in(char *const argv[], const char *data, size_t n, Buf *out)
{
    int ip[2], op[2];
    if (pipe(ip) != 0)
        return -1;
    if (pipe(op) != 0) {
        close(ip[0]);
        close(ip[1]);
        return -1;
    }
    pid_t pid = fork();
    if (pid < 0) {
        close(ip[0]);
        close(ip[1]);
        close(op[0]);
        close(op[1]);
        return -1;
    }
    if (pid == 0) {
        dup2(ip[0], 0);
        dup2(op[1], 1);
        int null = open("/dev/null", O_WRONLY);
        if (null >= 0)
            dup2(null, 2);
        close(ip[0]);
        close(ip[1]);
        close(op[0]);
        close(op[1]);
        execvp(argv[0], argv);
        _exit(127);
    }
    close(ip[0]);
    close(op[1]);
    signal(SIGPIPE, SIG_IGN);
    size_t w = 0;
    while (w < n) {
        ssize_t k = write(ip[1], data + w, n - w);
        if (k <= 0)
            break;
        w += (size_t)k;
    }
    close(ip[1]);
    char tmp[4096];
    ssize_t r;
    while ((r = read(op[0], tmp, sizeof tmp)) > 0 || (r < 0 && errno == EINTR))
        if (out && r > 0)
            buf_add(out, tmp, (size_t)r);
    close(op[0]);
    int st;
    if (cn_waitpid(pid, &st) < 0)
        return -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int run(char *const argv[], Buf *out, int with_err)
{
    int fd[2];
    if (pipe(fd) != 0)
        return -1;
    pid_t pid = fork();
    if (pid < 0) {
        close(fd[0]);
        close(fd[1]);
        return -1;
    }
    if (pid == 0) {
        int null = open("/dev/null", O_RDWR);
        if (null < 0)
            _exit(127);
        dup2(null, 0);
        dup2(out ? fd[1] : null, 1);
        dup2(out && with_err ? fd[1] : null, 2);
        close(fd[0]);
        close(fd[1]);
        execvp(argv[0], argv);
        _exit(127);
    }
    close(fd[1]);
    char tmp[4096];
    ssize_t r;
    while ((r = read(fd[0], tmp, sizeof tmp)) > 0 || (r < 0 && errno == EINTR))
        if (out && r > 0)
            buf_add(out, tmp, (size_t)r);
    close(fd[0]);
    int st;
    if (cn_waitpid(pid, &st) < 0)
        return -1;
    if (out && !out->s)
        buf_add(out, "", 0);
    int rc = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    Buf cmd = {0};
    for (int i = 0; argv[i]; i++) {
        buf_adds(&cmd, i ? " " : "");
        buf_adds(&cmd, argv[i]);
    }
    cn_log("ran: %s -> %d", cmd.s, rc);
    buf_free(&cmd);
    return rc;
}

void hosts_shell_quote(Buf *b, const char *s)
{
    buf_adds(b, "'");
    for (; *s; s++)
        if (*s == '\'')
            buf_adds(b, "'\\''");
        else
            buf_add(b, s, 1);
    buf_adds(b, "'");
}

/* --------------------------------------------------------------- redact */

static const struct {
    const char *re;
    int icase;
} REDACT_DEFAULTS[] = {
    /* a label, then : or =, then the value (to the end of the word) */
    { "((pass(word|wd|phrase)?|pwd|secret|token|api[_-]?key|access[_-]?key|"
      "private[_-]?key|client[_-]?secret|auth)[\"']?[[:space:]]*[:=][[:space:]]*[\"']?)"
      "[^[:space:]\"',;]+", 1 },
    { "(authorization:[[:space:]]*(bearer|basic|token)[[:space:]]+)[^[:space:]]+", 1 },
    { "A[KS]IA[0-9A-Z]{16}", 0 },                            /* AWS access key ids */
    { "gh[pousr]_[A-Za-z0-9]{36,}", 0 },                    /* GitHub tokens */
    { "glpat-[A-Za-z0-9_-]{20,}", 0 },                      /* GitLab tokens */
    { "xox[abpr]-[A-Za-z0-9-]{10,}", 0 },                   /* Slack tokens */
    { "eyJ[A-Za-z0-9_-]{8,}\\.[A-Za-z0-9_-]{8,}\\.[A-Za-z0-9_-]{8,}", 0 },  /* JWTs */
    { "([a-z][a-z0-9+.-]*://[^/:@[:space:]]+:)[^/@[:space:]]+(@)", 1 },   /* user:pw@ */
    /* a network device's configuration (Cisco, Juniper, ...): the keyword at
     * the start of the line, its type number if any, then the secret */
    { "^([[:space:]]*(snmp-server community|enable (secret|password)|username [^[:space:]]+"
      "( privilege [0-9]+)? (secret|password)|(tacacs-server|radius-server) key|key-string|"
      "crypto isakmp key|ppp (chap|pap) password|pre-shared-key( ascii-text| hex)?|"
      "encrypted-password|authentication-key|wpa-psk ascii|(password|secret|key) [0-9])"
      "[[:space:]]+([0-9][[:space:]]+)?[\"']?)[^[:space:]\"';]+", 1 },
};

int redactor_init(Redactor *r, int defaults, const char *patterns, char *err, size_t errlen)
{
    memset(r, 0, sizeof *r);
    r->keys = defaults;
    size_t nd = defaults ? sizeof REDACT_DEFAULTS / sizeof REDACT_DEFAULTS[0] : 0, nu = 0;
    for (const char *p = patterns; p && *p; p++)
        nu += *p == '\n';
    r->re = xmalloc((nd + nu + 2) * sizeof *r->re);
    for (size_t i = 0; i < nd; i++) {
        if (regcomp(&r->re[r->n], REDACT_DEFAULTS[i].re,
                    REG_EXTENDED | (REDACT_DEFAULTS[i].icase ? REG_ICASE : 0)) != 0) {
            snprintf(err, errlen, "a built-in ssh_redact pattern did not compile");
            redactor_free(r);
            return -1;
        }
        r->n++;
    }
    for (const char *p = patterns; p && *p; ) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        char *pat = xstrndup(p, len);
        int backref = 0;
        for (size_t k = 0; k + 1 < len; k++)
            if (pat[k] == '\\' && isdigit((unsigned char)pat[k + 1]))
                backref = 1;
        if (len && (backref || regcomp(&r->re[r->n], pat, REG_EXTENDED) != 0)) {
            snprintf(err, errlen, "ssh_redact: '%s' is not a valid pattern%s", pat,
                     backref ? " (back-references like \\1 are not allowed)" : "");
            free(pat);
            redactor_free(r);
            return -1;
        }
        if (len)
            r->n++;
        free(pat);
        p = e ? e + 1 : p + len;
    }
    return 0;
}

void redactor_free(Redactor *r)
{
    for (size_t i = 0; i < r->n; i++)
        regfree(&r->re[i]);
    free(r->re);
    memset(r, 0, sizeof *r);
}

/* One line (no newline) into out, with secrets hidden. */
static void redact_line(Redactor *r, const char *s, size_t n, Buf *out)
{
    char *line = xstrndup(s, n);            /* regexec needs it to end */
    if (r->keys && strstr(line, "-----BEGIN ") && strstr(line, "PRIVATE KEY-----"))
        r->in_key = 1;
    if (r->in_key) {
        buf_adds(out, "[redacted]");
        if (strstr(line, "-----END ") && strstr(line, "PRIVATE KEY-----"))
            r->in_key = 0;
        free(line);
        return;
    }
    for (size_t i = 0; i < r->n; i++) {     /* each pattern over the line so far */
        Buf b = {0};
        const char *p = line;
        regmatch_t m[3];
        int flags = 0;
        while (*p && regexec(&r->re[i], p, 3, m, flags) == 0) {
            if (m[0].rm_eo == m[0].rm_so) { /* matched nothing: step on */
                buf_add(&b, p, 1);
                p++;
                flags = REG_NOTBOL;
                continue;
            }
            buf_add(&b, p, (size_t)m[0].rm_so);
            if (m[1].rm_so >= 0)
                buf_add(&b, p + m[1].rm_so, (size_t)(m[1].rm_eo - m[1].rm_so));
            buf_adds(&b, "[redacted]");
            if (r->re[i].re_nsub >= 2 && m[2].rm_so >= 0 &&
                m[2].rm_so >= (m[1].rm_so >= 0 ? m[1].rm_eo : m[0].rm_so))
                buf_add(&b, p + m[2].rm_so, (size_t)(m[2].rm_eo - m[2].rm_so));
            p += m[0].rm_eo;
            flags = REG_NOTBOL;
        }
        buf_adds(&b, p);
        free(line);
        line = b.s ? buf_take(&b) : xstrdup("");
    }
    buf_adds(out, line);
    free(line);
}

char *redact(Redactor *r, const char *text, size_t len, size_t *out_len)
{
    Buf out = {0};
    const char *p = text, *end = text + len;
    while (p < end) {
        const char *e = memchr(p, '\n', (size_t)(end - p));
        size_t n = e ? (size_t)(e - p) : (size_t)(end - p);
        redact_line(r, p, n, &out);
        if (e)
            buf_adds(&out, "\n");
        p += n + (e != NULL);
    }
    if (out_len)
        *out_len = out.len;
    return out.s ? buf_take(&out) : xstrdup("");
}
