/*
 * The host inventory: importing host notes, choosing hosts, checking that
 * they answer, and keeping configuration backups (inventory.h).
 */
#define _POSIX_C_SOURCE 200809L
#include "inventory.h"
#include "hosts.h"
#include "meta.h"
#include "props.h"
#include "tasks.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

/* ------------------------------------------------------------- the basics */

int inv_name_ok(const char *name)
{
    size_t n = strlen(name);
    if (n == 0 || n > 200 || name[0] == '.' || name[0] == '-' || name[0] == ' ' ||
        name[n - 1] == ' ')
        return 0;
    for (const char *p = name; *p; p++)
        if (!isalnum((unsigned char)*p) && !strchr("._-@ ", *p))
            return 0;
    return 1;
}

int inv_folder_ok(const char *folder)
{
    if (!*folder)
        return 1;
    char *f = xstrdup(folder);
    int ok = 1;
    for (char *save = NULL, *t = strtok_r(f, "/", &save); t; t = strtok_r(NULL, "/", &save))
        if (!inv_name_ok(t))
            ok = 0;
    if (folder[0] == '/' || folder[strlen(folder) - 1] == '/' || strstr(folder, "//"))
        ok = 0;
    free(f);
    return ok;
}

/* A value as one clean line: control characters dropped, spaces around it
 * trimmed. */
static char *clean_value(const char *s, size_t n)
{
    Buf b = {0};
    buf_add(&b, "", 0);
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\t')
            c = ' ';
        if (c >= 0x20 && c != 0x7f)
            buf_add(&b, (const char *)&c, 1);
    }
    char *v = buf_take(&b);
    char *st = v;
    while (*st == ' ')
        st++;
    size_t l = strlen(st);
    while (l && st[l - 1] == ' ')
        l--;
    memmove(v, st, l);
    v[l] = '\0';
    return v;
}

/* A property name from a column heading: lowercase, spaces and other
 * characters as _, letters first. "" if nothing is left. */
static void key_of(const char *h, char *out, size_t n)
{
    size_t k = 0;
    for (const char *p = h; *p && k + 1 < n; p++) {
        unsigned char c = (unsigned char)*p;
        if (isalnum(c))
            out[k++] = (char)tolower(c);
        else if (k && out[k - 1] != '_')
            out[k++] = '_';
    }
    while (k && out[k - 1] == '_')
        k--;
    out[k] = '\0';
    while (out[0] && !isalpha((unsigned char)out[0]))
        memmove(out, out + 1, strlen(out));
}

static ImportHost *find_host(ImportSet *s, const char *name)
{
    for (size_t i = 0; i < s->len; i++)
        if (str_ieq(s->items[i].name, name))
            return &s->items[i];
    return NULL;
}

static ImportHost *add_host(ImportSet *s, const char *name)
{
    ImportHost *h = find_host(s, name);
    if (h)
        return h;
    if (s->len == s->cap || !s->items) {
        s->cap = s->cap ? s->cap * 2 : 16;
        s->items = xrealloc(s->items, s->cap * sizeof *s->items);
    }
    h = &s->items[s->len++];
    memset(h, 0, sizeof *h);
    snprintf(h->name, sizeof h->name, "%s", name);
    return h;
}

/* Sets a property (replacing one by that name). Empty values are skipped. */
static void set_kv(ImportHost *h, const char *key, const char *val)
{
    if (!key[0] || !val[0])
        return;
    for (size_t i = 0; i < h->keys.len; i++)
        if (!strcmp(h->keys.items[i], key)) {
            free(h->vals.items[i]);
            h->vals.items[i] = xstrdup(val);
            return;
        }
    sv_push(&h->keys, xstrdup(key));
    sv_push(&h->vals, xstrdup(val));
}

static void name_of(const char *in, char *out, size_t n);

void inv_name_of(const char *in, char *out, size_t n)
{
    name_of(in, out, n);
}

ImportHost *inv_add_host(ImportSet *s, const char *name)
{
    return add_host(s, name);
}

void inv_set(ImportHost *h, const char *key, const char *val)
{
    set_kv(h, key, val);
}

static const char *get_kv(const ImportHost *h, const char *key)
{
    for (size_t i = 0; i < h->keys.len; i++)
        if (!strcmp(h->keys.items[i], key))
            return h->vals.items[i];
    return NULL;
}

static void add_tag(ImportHost *h, const char *tag)
{
    char t[120];
    size_t k = 0;
    for (const char *p = tag; *p && k + 1 < sizeof t; p++) {
        unsigned char c = (unsigned char)*p;
        if (isalnum(c) || c == '-' || c == '_' || c == '/')
            t[k++] = (char)tolower(c);
        else if (c == ' ' && k)
            t[k++] = '-';
    }
    t[k] = '\0';
    if (t[0] && !sv_has_i(&h->tags, t))
        sv_push(&h->tags, xstrdup(t));
}

/* A line it skipped: before, what (if any), after. */
static void problem(ImportSet *s, size_t line, const char *before, const char *what,
                    const char *after)
{
    char msg[400];
    char m2[300];
    snprintf(m2, sizeof m2, "%s%s%s", before, what ? what : "", after ? after : "");
    if (line)
        snprintf(msg, sizeof msg, "line %zu: %s", line, m2);
    else
        snprintf(msg, sizeof msg, "%s", m2);
    sv_push(&s->problems, xstrdup(msg));
}

/* A name made usable: characters other than letters, digits and . _ - @
 * become -. "" if nothing is left. */
static void name_of(const char *in, char *out, size_t n)
{
    size_t k = 0;
    for (const char *p = in; *p && k + 1 < n && k < 200; p++) {
        unsigned char c = (unsigned char)*p;
        out[k++] = (char)(isalnum(c) || strchr("._-@", c) ? c : '-');
    }
    out[k] = '\0';
    while (out[0] == '.' || out[0] == '-')
        memmove(out, out + 1, strlen(out));
    k = strlen(out);
    while (k && out[k - 1] == '-')
        out[--k] = '\0';
}

/* "2027-05-01", "05/01/2027" or "2027/05/01" as YYYY-MM-DD, or "". */
static void iso_date(const char *s, char out[11])
{
    int y = 0, m = 0, d = 0;
    out[0] = '\0';
    size_t lead = strspn(s, "0123456789");
    int used = 0;
    if (lead == 4 && (s[4] == '-' || s[4] == '/')) {
        char sep = s[4];
        if (sscanf(s, sep == '-' ? "%4d-%2d-%2d%n" : "%4d/%2d/%2d%n", &y, &m, &d, &used) != 3)
            return;
    } else if ((lead == 1 || lead == 2) && s[lead] == '/') {     /* US: month first */
        if (sscanf(s, "%2d/%2d/%4d%n", &m, &d, &y, &used) != 3)
            return;
    } else if ((lead == 1 || lead == 2) && s[lead] == '.') {     /* Europe: 20.12.2026 */
        if (sscanf(s, "%2d.%2d.%4d%n", &d, &m, &y, &used) != 3)
            return;
    } else {
        return;
    }
    /* a time after it, as spreadsheets write dates back: " 00:00" or " 00:00:00" */
    int hh, mm, ss, u2 = 0;
    if ((s[used] == ' ' || s[used] == 'T') &&
        (sscanf(s + used + 1, "%2d:%2d:%2d%n", &hh, &mm, &ss, &u2) == 3 ||
         sscanf(s + used + 1, "%2d:%2d%n", &hh, &mm, &u2) == 2) && !s[used + 1 + u2])
        used += 1 + u2;
    static const int days[] = { 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (s[used] || y < 1970 || y > 2200 || m < 1 || m > 12 || d < 1 || d > days[m - 1] ||
        (m == 2 && d == 29 && (y % 4 || (y % 100 == 0 && y % 400))))
        return;
    char tmp[32];                           /* (y, m, d are in range: it fits) */
    snprintf(tmp, sizeof tmp, "%04d-%02d-%02d", y % 10000, m % 100, d % 100);
    memcpy(out, tmp, 11);
}

/* ------------------------------------------------------- ~/.ssh/config */

static int import_ssh_config(const char *text, ImportSet *out)
{
    StrVec block = {0};                     /* the Host line's names */
    size_t lineno = 0;
    for (const char *p = text; *p; ) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        lineno++;
        char line[1024];
        snprintf(line, sizeof line, "%.*s", (int)(len < 1023 ? len : 1023), p);
        p += len + (e != NULL);
        char *s = line;
        while (*s == ' ' || *s == '\t')
            s++;
        if (!*s || *s == '#')
            continue;
        char *key = s;
        while (*s && *s != ' ' && *s != '\t' && *s != '=')
            s++;
        if (*s)
            *s++ = '\0';
        while (*s == ' ' || *s == '\t' || *s == '=')
            s++;
        char *val = s;
        size_t vl = strlen(val);
        while (vl && (val[vl - 1] == ' ' || val[vl - 1] == '\r' || val[vl - 1] == '\t'))
            val[--vl] = '\0';
        if (vl >= 2 && val[0] == '"' && val[vl - 1] == '"') {
            val[vl - 1] = '\0';
            val++;
        }
        if (str_ieq(key, "Host")) {
            sv_free(&block);
            char *save = NULL;
            for (char *t = strtok_r(val, " \t", &save); t; t = strtok_r(NULL, " \t", &save)) {
                if (strpbrk(t, "*?!"))
                    continue;               /* a pattern, not a host */
                if (!inv_name_ok(t)) {
                    problem(out, lineno, "'", t, "' is not a usable name");
                    continue;
                }
                ImportHost *h = add_host(out, t);
                set_kv(h, "host", t);
                sv_push(&block, xstrdup(t));
            }
            continue;
        }
        if (str_ieq(key, "Match")) {
            sv_free(&block);
            continue;
        }
        if (str_ieq(key, "Include")) {
            problem(out, lineno, "Include ", val, ": not followed (import that file too)");
            continue;
        }
        const char *prop = str_ieq(key, "HostName") ? "host"
                         : str_ieq(key, "User") ? "user"
                         : str_ieq(key, "Port") ? "port"
                         : str_ieq(key, "IdentityFile") ? "identity"
                         : str_ieq(key, "ProxyJump") ? "jump"
                         : str_ieq(key, "ForwardX11") ? "x11" : NULL;
        if (!prop)
            continue;
        for (size_t i = 0; i < block.len; i++) {
            ImportHost *h = find_host(out, block.items[i]);
            if (!h)
                continue;
            if (!strcmp(prop, "x11"))
                set_kv(h, prop, str_ieq(val, "yes") ? "yes" : "");
            else if (!strcmp(prop, "jump") && str_ieq(val, "none"))
                continue;
            else if (!get_kv(h, prop) || !strcmp(prop, "host"))
                set_kv(h, prop, val);       /* ssh takes the first value but HostName */
        }
    }
    sv_free(&block);
    return 0;
}

/* ------------------------------------------------------------------- CSV */

/* One record's fields; *p moves past it. Quotes ("a, b" and "" for ")
 * may hold delimiters and newlines. */
static int csv_record(const char **p, char delim, StrVec *fields)
{
    const char *s = *p;
    if (!*s)
        return 0;
    Buf f = {0};
    buf_add(&f, "", 0);
    int quoted = 0;
    for (;;) {
        char c = *s;
        if (quoted) {
            if (!c) {
                break;
            } else if (c == '"' && s[1] == '"') {
                buf_add(&f, "\"", 1);
                s += 2;
            } else if (c == '"') {
                quoted = 0;
                s++;
            } else {
                buf_add(&f, s++, 1);
            }
            continue;
        }
        if (c == '"') {
            quoted = 1;
            s++;
        } else if (c == delim) {
            sv_push(fields, buf_take(&f));
            buf_add(&f, "", 0);
            s++;
        } else if (c == '\n' || c == '\r' || !c) {
            sv_push(fields, buf_take(&f));
            if (c == '\r')
                s++;
            if (*s == '\n')
                s++;
            break;
        } else {
            buf_add(&f, s++, 1);
        }
    }
    buf_free(&f);
    *p = s;
    return 1;
}

/* What a column heading means. */
static const char *csv_role(const char *heading)
{
    char k[120];
    key_of(heading, k, sizeof k);
    static const char *const map[][2] = {
        { "name", "name" }, { "hostname", "name" }, { "host_name", "name" },
        { "device", "name" }, { "device_name", "name" }, { "asset", "name" },
        { "asset_name", "name" }, { "computer_name", "name" }, { "system_name", "name" },
        { "host", "host" }, { "ip", "host" }, { "ip_address", "host" }, { "address", "host" },
        { "mgmt_ip", "host" }, { "management_ip", "host" }, { "fqdn", "host" },
        { "ipv4", "host" }, { "ipv4_address", "host" },
        { "folder", "folder" }, { "group", "folder" },
        { "tags", "tags" }, { "tag", "tags" },
        { "protocol", "protocol" }, { "user", "user" }, { "username", "user" },
        { "port", "port" }, { "model", "model" }, { "serial", "serial" },
        { "serial_number", "serial" }, { "sn", "serial" }, { "service_tag", "serial" },
        { "os", "os" }, { "os_version", "os" }, { "firmware", "os" }, { "version", "os" },
        { "site", "site" }, { "location", "site" }, { "rack", "rack" },
        { "warranty", "warranty" }, { "warranty_end", "warranty" },
        { "warranty_expires", "warranty" }, { "warranty_expiration", "warranty" },
        { "backup", "backup" }, { "vendor", "vendor" }, { "manufacturer", "vendor" },
        /* what cnotes inventory writes but does not read back (worked out) */
        { "note", "-note" }, { "path", "-" }, { "last_connected", "-" }, { "state", "-" },
        { "seen", "-" }, { "ms", "-" }, { "why", "-" },
    };
    for (size_t i = 0; i < sizeof map / sizeof map[0]; i++)
        if (!strcmp(k, map[i][0]))
            return map[i][1];
    return NULL;
}

static int import_csv(const char *text, ImportSet *out)
{
    if (!strncmp(text, "\xEF\xBB\xBF", 3))
        text += 3;                          /* Excel's byte order mark */
    size_t hl = strcspn(text, "\n");
    size_t commas = 0, semis = 0, tabs = 0;
    for (size_t i = 0; i < hl; i++) {
        commas += text[i] == ',';
        semis += text[i] == ';';
        tabs += text[i] == '\t';
    }
    char delim = tabs > commas && tabs > semis ? '\t' : semis > commas ? ';' : ',';
    const char *p = text;
    StrVec head = {0};
    if (!csv_record(&p, delim, &head) || head.len == 0) {
        problem(out, 0, "the file is empty", NULL, NULL);
        sv_free(&head);
        return -1;
    }
    int ni = -1, hi = -1;
    for (size_t i = 0; i < head.len; i++) {
        const char *r = csv_role(head.items[i]);
        if (r && !strcmp(r, "name") && ni < 0)
            ni = (int)i;
        if (r && !strcmp(r, "host") && hi < 0)
            hi = (int)i;
    }
    if (ni < 0 && hi < 0) {
        problem(out, 1, "no column names the host (name, hostname, ip or address)", NULL, NULL);
        sv_free(&head);
        return -1;
    }
    size_t lineno = 1;
    for (;;) {
        StrVec f = {0};
        if (!csv_record(&p, delim, &f)) {
            sv_free(&f);
            break;
        }
        lineno++;
        int blank = 1;
        for (size_t i = 0; i < f.len; i++)
            if (f.items[i][0])
                blank = 0;
        if (blank) {
            sv_free(&f);
            continue;
        }
        const char *nm = ni >= 0 && (size_t)ni < f.len ? f.items[ni] : "";
        if (!nm[0] && hi >= 0 && (size_t)hi < f.len)
            nm = f.items[hi];               /* no name: the address is the name */
        char *rawname = clean_value(nm, strlen(nm));
        char name[256];
        name_of(rawname, name, sizeof name);
        free(rawname);
        if (!name[0]) {
            problem(out, lineno, "no name for this row", NULL, NULL);
            sv_free(&f);
            continue;
        }
        ImportHost *h = add_host(out, name);
        for (size_t i = 0; i < f.len && i < head.len; i++) {
            char *v = clean_value(f.items[i], strlen(f.items[i]));
            if (v[0] == '\'' && v[1] && strchr("=+-@", v[1]))
                memmove(v, v + 1, strlen(v));   /* (the ' that kept it from being a formula) */
            const char *role = csv_role(head.items[i]);
            char key[120];
            if (role && (!strcmp(role, "-") ||   /* (a note's path, as inventory wrote it; */
                         (!strcmp(role, "-note") && strchr(v, '/') && !strchr(v, ' ')))) {
                free(v);                    /* a note column of words of one's own stays) */
                continue;
            }
            if (role && !strcmp(role, "-note"))
                role = NULL;
            if (!role || !strcmp(role, "name")) {
                if (!role) {
                    key_of(head.items[i], key, sizeof key);
                    set_kv(h, key, v);
                }
            } else if (!strcmp(role, "folder")) {
                if (inv_folder_ok(v))
                    snprintf(h->folder, sizeof h->folder, "%s", v);
                else if (v[0])
                    problem(out, lineno, "folder '", v, "' is not usable");
            } else if (!strcmp(role, "tags")) {
                char *save = NULL;
                for (char *t = strtok_r(v, " ,;", &save); t; t = strtok_r(NULL, " ,;", &save))
                    add_tag(h, t[0] == '#' ? t + 1 : t);
            } else if (!strcmp(role, "warranty")) {
                char d[11];
                iso_date(v, d);
                set_kv(h, "warranty", d[0] ? d : v);
            } else if (!strcmp(role, "protocol")) {
                char *lo = str_lower(v);
                if (hosts_proto_parse(lo) >= 0)
                    set_kv(h, "protocol", lo);
                else if (v[0])
                    problem(out, lineno, "protocol '", v, "' is not a protocol cnotes knows");
                free(lo);
            } else {
                set_kv(h, role, v);
            }
            free(v);
        }
        if (!get_kv(h, "host"))
            set_kv(h, "host", h->name);
        sv_free(&f);
    }
    sv_free(&head);
    return 0;
}

/* -------------------------------------------------- Ansible INI inventory */

/* web[01:03] -> web01 web02 web03; a[a:c] -> aa ab ac. Up to 1000. */
static void expand_range(const char *pat, StrVec *out)
{
    const char *lb = strchr(pat, '['), *colon = lb ? strchr(lb, ':') : NULL,
               *rb = colon ? strchr(colon, ']') : NULL;
    if (!lb || !colon || !rb) {
        sv_push(out, xstrdup(pat));
        return;
    }
    char from[32], to[32];
    snprintf(from, sizeof from, "%.*s", (int)(colon - lb - 1), lb + 1);
    snprintf(to, sizeof to, "%.*s", (int)(rb - colon - 1), colon + 1);
    int width = (int)strlen(from);
    if (isdigit((unsigned char)from[0]) && isdigit((unsigned char)to[0])) {
        long a = strtol(from, NULL, 10), b = strtol(to, NULL, 10);
        for (long i = a; i <= b && i - a < 1000; i++) {
            char item[300];
            snprintf(item, sizeof item, "%.*s%0*ld%s", (int)(lb - pat), pat,
                     from[0] == '0' ? width : 1, i, rb + 1);
            expand_range(item, out);
        }
    } else if (isalpha((unsigned char)from[0]) && isalpha((unsigned char)to[0]) &&
               !from[1] && !to[1]) {
        for (char ch = from[0]; ch <= to[0]; ch++) {
            char item[300];
            snprintf(item, sizeof item, "%.*s%c%s", (int)(lb - pat), pat, ch, rb + 1);
            expand_range(item, out);
        }
    } else {
        sv_push(out, xstrdup(pat));
    }
}

static int import_ansible(const char *text, ImportSet *out)
{
    char group[200] = "";
    int skip = 0;
    size_t lineno = 0;
    if (!strncmp(text, "---", 3) || strstr(text, "\nall:") || !strncmp(text, "all:", 4)) {
        problem(out, 0, "this looks like a YAML inventory: only the INI kind is read "
                "(ansible-inventory -i FILE --list | ... or save it as INI)", NULL, NULL);
        return -1;
    }
    for (const char *p = text; *p; ) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        lineno++;
        char line[2048];
        snprintf(line, sizeof line, "%.*s", (int)(len < 2047 ? len : 2047), p);
        p += len + (e != NULL);
        char *s = line;
        while (*s == ' ' || *s == '\t')
            s++;
        size_t l = strlen(s);
        while (l && (s[l - 1] == '\r' || s[l - 1] == ' '))
            s[--l] = '\0';
        if (!*s || *s == '#' || *s == ';')
            continue;
        if (*s == '[') {
            char *rb = strchr(s, ']');
            if (!rb) {
                problem(out, lineno, "a [group] heading without ]", NULL, NULL);
                continue;
            }
            *rb = '\0';
            skip = strchr(s + 1, ':') != NULL;  /* [g:vars], [g:children] */
            snprintf(group, sizeof group, "%s", s + 1);
            continue;
        }
        if (skip)
            continue;
        StrVec words = {0};                 /* key="two words" stays one */
        for (const char *q = s; *q; ) {
            while (*q == ' ' || *q == '\t')
                q++;
            if (!*q)
                break;
            Buf w = {0};
            buf_add(&w, "", 0);
            char quote = 0;
            for (; *q && (quote || (*q != ' ' && *q != '\t')); q++) {
                if (!quote && (*q == '"' || *q == '\'')) {
                    quote = *q;
                } else if (quote && *q == quote) {
                    quote = 0;
                } else {
                    buf_add(&w, q, 1);
                }
            }
            sv_push(&words, buf_take(&w));
        }
        if (!words.len)
            continue;
        StrVec names = {0};
        expand_range(words.items[0], &names);
        StrVec kv = {0};
        for (size_t k = 1; k < words.len; k++)
            sv_push(&kv, xstrdup(words.items[k]));
        sv_free(&words);
        for (size_t i = 0; i < names.len; i++) {
            if (!inv_name_ok(names.items[i])) {
                problem(out, lineno, "'", names.items[i], "' is not a usable name");
                continue;
            }
            ImportHost *h = add_host(out, names.items[i]);
            if (!get_kv(h, "host"))
                set_kv(h, "host", names.items[i]);
            if (group[0] && strcmp(group, "ungrouped") && strcmp(group, "all"))
                add_tag(h, group);
            for (size_t k = 0; k < kv.len; k++) {
                char *eq = strchr(kv.items[k], '=');
                if (!eq)
                    continue;
                *eq = '\0';
                const char *key = kv.items[k], *val = eq + 1;
                char *v = clean_value(val, strlen(val));
                if (!strcmp(key, "ansible_host") || !strcmp(key, "ansible_ssh_host"))
                    set_kv(h, "host", v);
                else if (!strcmp(key, "ansible_user") || !strcmp(key, "ansible_ssh_user"))
                    set_kv(h, "user", v);
                else if (!strcmp(key, "ansible_port") || !strcmp(key, "ansible_ssh_port"))
                    set_kv(h, "port", v);
                else if (!strcmp(key, "ansible_ssh_private_key_file"))
                    set_kv(h, "identity", v);
                else if (!strcmp(key, "ansible_network_os")) {
                    const char *os = strrchr(v, '.');
                    os = os ? os + 1 : v;   /* cisco.ios.ios -> ios */
                    set_kv(h, "backup", os);
                } else if (strncmp(key, "ansible_", 8) != 0) {
                    char k2[120];
                    key_of(key, k2, sizeof k2);
                    set_kv(h, k2, v);
                }
                *eq = '=';
                free(v);
            }
        }
        sv_free(&names);
        sv_free(&kv);
    }
    return 0;
}

/* -------------------------------------------------------------- nmap XML */

/* The value of attribute `name` in the tag from `tag` to `end`. */
static int xml_attr(const char *tag, const char *end, const char *name, char *out, size_t n)
{
    size_t nl = strlen(name);
    for (const char *p = tag; p && p < end; p++) {
        if ((p[-1] == ' ' || p[-1] == '\t' || p[-1] == '\n') && !strncmp(p, name, nl) &&
            p[nl] == '=' && (p[nl + 1] == '"' || p[nl + 1] == '\'')) {
            char q = p[nl + 1];
            const char *v = p + nl + 2, *ve = strchr(v, q);
            if (!ve || ve > end)
                return 0;
            size_t k = 0;
            for (const char *s = v; s < ve && k + 1 < n; s++) {
                if (*s == '&') {            /* the five entities nmap writes */
                    static const char *const ent[][2] = { { "&amp;", "&" }, { "&lt;", "<" },
                        { "&gt;", ">" }, { "&quot;", "\"" }, { "&apos;", "'" } };
                    int done = 0;
                    for (size_t j = 0; j < 5 && !done; j++)
                        if (!strncmp(s, ent[j][0], strlen(ent[j][0]))) {
                            out[k++] = ent[j][1][0];
                            s += strlen(ent[j][0]) - 1;
                            done = 1;
                        }
                    if (done)
                        continue;
                }
                out[k++] = *s;
            }
            out[k] = '\0';
            return 1;
        }
    }
    return 0;
}

static int import_nmap(const char *text, ImportSet *out)
{
    if (!strstr(text, "<nmaprun")) {
        problem(out, 0, "not an nmap XML file (nmap -oX FILE makes one)", NULL, NULL);
        return -1;
    }
    for (const char *h = strstr(text, "<host"); h; h = strstr(h, "<host")) {
        if (h[5] != ' ' && h[5] != '>') {   /* <hostname>, <hosthint> */
            h += 5;
            continue;
        }
        const char *he = strstr(h, "</host>");
        if (!he)
            break;
        char state[16] = "", ip[64] = "", mac[64] = "", vendor[120] = "", hn[256] = "",
             os[200] = "";
        const char *t, *te;
        if ((t = strstr(h, "<status ")) && t < he && (te = strchr(t, '>')))
            xml_attr(t, te, "state", state, sizeof state);
        for (t = strstr(h, "<address "); t && t < he; t = strstr(t + 1, "<address ")) {
            te = strchr(t, '>');
            char type[16] = "", addr[64] = "";
            xml_attr(t, te, "addrtype", type, sizeof type);
            xml_attr(t, te, "addr", addr, sizeof addr);
            if (!strcmp(type, "mac")) {
                snprintf(mac, sizeof mac, "%s", addr);
                xml_attr(t, te, "vendor", vendor, sizeof vendor);
            } else if (!ip[0] || !strcmp(type, "ipv4")) {
                snprintf(ip, sizeof ip, "%s", addr);
            }
        }
        if ((t = strstr(h, "<hostname ")) && t < he && (te = strchr(t, '>')))
            xml_attr(t, te, "name", hn, sizeof hn);
        if ((t = strstr(h, "<osmatch ")) && t < he && (te = strchr(t, '>')))
            xml_attr(t, te, "name", os, sizeof os);
        Buf ports = {0};
        int proto = -1, pport = 0;
        static const struct { int port, proto; } known[] = {
            { 22, PROTO_SSH }, { 23, PROTO_TELNET }, { 3389, PROTO_RDP }, { 5900, PROTO_VNC },
            { 5901, PROTO_VNC }, { 5902, PROTO_VNC }, { 5432, PROTO_POSTGRES },
            { 3306, PROTO_MYSQL }, { 1433, PROTO_MSSQL }, { 27017, PROTO_MONGO },
            { 6379, PROTO_REDIS },
        };
        for (t = strstr(h, "<port "); t && t < he; t = strstr(t + 1, "<port ")) {
            te = strchr(t, '>');
            char pid[12] = "", pst[16] = "";
            xml_attr(t, te, "portid", pid, sizeof pid);
            const char *st = strstr(t, "<state ");
            const char *pe = strstr(t, "</port>");
            if (st && pe && st < pe)
                xml_attr(st, strchr(st, '>'), "state", pst, sizeof pst);
            if (strcmp(pst, "open") != 0)
                continue;
            if (ports.len)
                buf_adds(&ports, ", ");
            buf_adds(&ports, pid);
            int pn = atoi(pid);
            for (size_t k = 0; k < sizeof known / sizeof known[0]; k++)
                if (known[k].port == pn && (proto < 0 || known[k].proto < proto)) {
                    proto = known[k].proto;
                    pport = pn;
                }
        }
        if (strcmp(state, "up") == 0 && ip[0]) {
            char name[256];
            if (hn[0]) {
                char first[256];            /* web01.example.com -> web01 */
                snprintf(first, sizeof first, "%.*s", (int)strcspn(hn, "."), hn);
                name_of(first, name, sizeof name);
            } else {
                name_of(ip, name, sizeof name);
            }
            if (name[0]) {
                ImportHost *ih = add_host(out, name);
                set_kv(ih, "host", ip);
                if (proto >= 0 && proto != PROTO_SSH)
                    set_kv(ih, "protocol", hosts_proto_name(proto));
                if (proto >= 0 && pport != hosts_default_port(proto)) {
                    char ps[12];
                    snprintf(ps, sizeof ps, "%d", pport);
                    set_kv(ih, "port", ps);
                }
                if (hn[0])
                    set_kv(ih, "dns_name", hn);
                set_kv(ih, "mac", mac);
                set_kv(ih, "vendor", vendor);
                set_kv(ih, "os", os);
                if (ports.s)
                    set_kv(ih, "open_ports", ports.s);
                add_tag(ih, "scanned");
            }
        }
        buf_free(&ports);
        h = he;
    }
    return 0;
}

int inv_import_kind(const char *name)
{
    return !strcmp(name, "ssh-config") ? IMPORT_SSH_CONFIG
         : !strcmp(name, "csv") ? IMPORT_CSV
         : !strcmp(name, "ansible") ? IMPORT_ANSIBLE
         : !strcmp(name, "nmap") ? IMPORT_NMAP : -1;
}

int inv_import(int kind, const char *text, ImportSet *out)
{
    switch (kind) {
    case IMPORT_SSH_CONFIG: return import_ssh_config(text, out);
    case IMPORT_CSV:        return import_csv(text, out);
    case IMPORT_ANSIBLE:    return import_ansible(text, out);
    case IMPORT_NMAP:       return import_nmap(text, out);
    }
    return -1;
}

void inv_import_free(ImportSet *s)
{
    for (size_t i = 0; i < s->len; i++) {
        sv_free(&s->items[i].keys);
        sv_free(&s->items[i].vals);
        sv_free(&s->items[i].tags);
        sv_free(&s->items[i].aliases);
    }
    free(s->items);
    sv_free(&s->problems);
    memset(s, 0, sizeof *s);
}

/* ------------------------------------------------------------- the note */

/* A value as YAML reads it back as the same string. */
static void yaml_value(Buf *b, const char *v)
{
    int plain = v[0] && !strchr("-?:,[]{}#&*!|>'\"%@` ", v[0]) &&
                v[strlen(v) - 1] != ' ' && !strstr(v, ": ") && !strstr(v, " #") &&
                strcmp(v, "true") &&
                strcmp(v, "false") && strcmp(v, "null") && strcmp(v, "~");
    if (plain) {
        buf_adds(b, v);
        return;
    }
    buf_adds(b, "\"");
    for (const char *p = v; *p; p++) {
        if (*p == '"' || *p == '\\')
            buf_adds(b, "\\");
        buf_add(b, p, 1);
    }
    buf_adds(b, "\"");
}

/* Properties in the order a reader wants them: how to connect, then the
 * device, then the rest. */
static const char *const ORDER[] = { "protocol", "host", "user", "port", "identity", "jump",
    "x11", "device", "baud", "model", "vendor", "serial", "os", "site", "rack", "warranty",
    "backup", NULL };

static void add_props(Buf *b, const ImportHost *h, const char *existing)
{
    StrVec done = {0};
    for (int pass = 0; pass < 2; pass++)
        for (size_t i = 0; i < h->keys.len; i++) {
            const char *k = h->keys.items[i];
            int ordered = 0;
            size_t rank = 0;
            for (size_t j = 0; ORDER[j]; j++)
                if (!strcmp(ORDER[j], k)) {
                    ordered = 1;
                    rank = j;
                }
            (void)rank;
            if ((pass == 0) != ordered || sv_has_i(&done, k))
                continue;
            const char *pv = get_kv(h, k);
            if (existing && !strcmp(k, "protocol") && pv && !strcmp(pv, "ssh"))
                continue;                   /* (ssh is what no protocol means) */
            if (existing) {                 /* only what the note lacks */
                Buf want = {0};
                buf_adds(&want, "\n");
                buf_adds(&want, k);
                buf_adds(&want, ":");
                int has = strstr(existing, want.s) != NULL;
                buf_free(&want);
                if (has)
                    continue;
            }
            sv_push(&done, xstrdup(k));
        }
    /* the ones chosen, ordered: first ORDER's, then the rest as given */
    for (size_t j = 0; ORDER[j]; j++)
        for (size_t i = 0; i < done.len; i++)
            if (!strcmp(done.items[i], ORDER[j])) {
                buf_adds(b, ORDER[j]);
                buf_adds(b, ": ");
                yaml_value(b, get_kv(h, ORDER[j]));
                buf_adds(b, "\n");
            }
    for (size_t i = 0; i < done.len; i++) {
        int ordered = 0;
        for (size_t j = 0; ORDER[j]; j++)
            if (!strcmp(ORDER[j], done.items[i]))
                ordered = 1;
        if (ordered)
            continue;
        buf_adds(b, done.items[i]);
        buf_adds(b, ": ");
        yaml_value(b, get_kv(h, done.items[i]));
        buf_adds(b, "\n");
    }
    sv_free(&done);
}

/* "- [ ] Renew or replace NAME: its warranty ends DATE 📅 DATE-30" */
static void warranty_task(Buf *b, const ImportHost *h)
{
    const char *w = get_kv(h, "warranty");
    int y, m, d;
    if (!w || sscanf(w, "%4d-%2d-%2d", &y, &m, &d) != 3)
        return;
    struct tm tm = { .tm_year = y - 1900, .tm_mon = m - 1, .tm_mday = d - 30, .tm_hour = 12 };
    if (mktime(&tm) == (time_t)-1)
        return;
    char due[16];
    strftime(due, sizeof due, "%Y-%m-%d", &tm);
    buf_adds(b, "\n## Warranty\n\n- [ ] Renew or replace ");
    buf_adds(b, h->name);
    buf_adds(b, ": its warranty ends ");
    buf_adds(b, w);
    buf_adds(b, " \xF0\x9F\x93\x85 ");      /* 📅 */
    buf_adds(b, due);
    buf_adds(b, "\n");
}

char *inv_note_text(const ImportHost *h)
{
    Buf b = {0};
    buf_adds(&b, "---\n");
    add_props(&b, h, NULL);
    if (h->tags.len) {
        buf_adds(&b, "tags: [");
        for (size_t i = 0; i < h->tags.len; i++) {
            if (i)
                buf_adds(&b, ", ");
            buf_adds(&b, h->tags.items[i]);
        }
        buf_adds(&b, "]\n");
    }
    if (h->aliases.len) {
        buf_adds(&b, "aliases: [");
        for (size_t i = 0; i < h->aliases.len; i++) {
            if (i)
                buf_adds(&b, ", ");
            buf_adds(&b, h->aliases.items[i]);
        }
        buf_adds(&b, "]\n");
    }
    buf_adds(&b, "---\n# ");
    buf_adds(&b, h->name);
    buf_adds(&b, "\n");
    warranty_task(&b, h);
    return buf_take(&b);
}

char *inv_note_merge(const char *text, const ImportHost *h, int *added)
{
    *added = 0;
    const char *close = NULL;
    if (!strncmp(text, "---\n", 4)) {
        close = strstr(text + 3, "\n---\n");
        if (!close && strlen(text) >= 4 && !strcmp(text + strlen(text) - 4, "\n---"))
            close = text + strlen(text) - 4;
    }
    Buf head = {0};
    if (close)
        buf_add(&head, text + 3, (size_t)(close - text - 3) + 1);   /* "\n...\n" */
    else
        buf_adds(&head, "\n");
    Buf more = {0};
    add_props(&more, h, head.s);
    buf_free(&head);
    Buf out = {0};
    if (!more.len) {
        buf_adds(&out, text);
    } else {
        for (const char *p = more.s; *p; p++)
            *added += *p == '\n';
        if (close) {
            buf_add(&out, text, (size_t)(close - text) + 1);
            buf_adds(&out, more.s);
            buf_adds(&out, close + 1);
        } else {
            buf_adds(&out, "---\n");
            buf_adds(&out, more.s);
            buf_adds(&out, "---\n");
            buf_adds(&out, text);
        }
    }
    buf_free(&more);
    return buf_take(&out);
}

/* A frontmatter line's value as written: quotes and a trailing comment off. */
static void line_value(const char *s, size_t n, char *out, size_t on)
{
    while (n && (*s == ' ' || *s == '\t')) {
        s++;
        n--;
    }
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r'))
        n--;
    Buf b = {0};
    buf_add(&b, "", 0);
    if (n >= 2 && (s[0] == '"' || s[0] == '\'') && s[n - 1] == s[0]) {
        for (size_t i = 1; i + 1 < n; i++) {
            if (s[0] == '"' && s[i] == '\\' && i + 2 < n)
                i++;
            buf_add(&b, s + i, 1);
        }
    } else {
        buf_add(&b, s, n);
    }
    snprintf(out, on, "%s", b.s);
    buf_free(&b);
}

char *inv_note_replace(const char *text, const ImportHost *h, StrVec *changes)
{
    const char *close = NULL;
    if (!strncmp(text, "---\n", 4))
        close = strstr(text + 3, "\n---");
    if (!close)
        return xstrdup(text);
    Buf out = {0};
    buf_add(&out, text, 4);
    const char *p = text + 4;
    while (p < close + 1) {                 /* (each line up to the closing ---) */
        size_t l = strcspn(p, "\n");
        const char *colon = memchr(p, ':', l);
        int done = 0;
        if (colon && p[0] != ' ' && p[0] != '-' && p[0] != '#') {
            char key[120];
            snprintf(key, sizeof key, "%.*s", (int)(colon - p < 119 ? colon - p : 119), p);
            const char *want = strcmp(key, "tags") && strcmp(key, "aliases") ? get_kv(h, key)
                             : NULL;
            const char *next = p + l + (p[l] == '\n');
            int list = colon + 1 == p + l && (next[0] == ' ' || next[0] == '-');
            char now[600];
            line_value(colon + 1, (size_t)(p + l - colon - 1), now, sizeof now);
            if (want && want[0] && !list && strcmp(now, want) &&
                !(!strcmp(key, "protocol") && !now[0] && !strcmp(want, "ssh"))) {
                buf_adds(&out, key);
                buf_adds(&out, ": ");
                yaml_value(&out, want);
                buf_adds(&out, "\n");
                Buf ch = {0};
                buf_adds(&ch, key);
                buf_adds(&ch, ": ");
                buf_adds(&ch, now[0] ? now : "(empty)");
                buf_adds(&ch, " -> ");
                buf_adds(&ch, want);
                sv_push(changes, buf_take(&ch));
                done = 1;
            }
        }
        if (!done) {
            buf_add(&out, p, l);
            buf_adds(&out, "\n");
        }
        p += l + 1;                         /* (close is a newline: there is one) */
    }
    buf_adds(&out, close + 1);
    /* the warranty changed: its open renewal task follows */
    const char *w = get_kv(h, "warranty");
    Buf old = {0};
    buf_adds(&old, "- [ ] Renew or replace ");
    buf_adds(&old, h->name);
    buf_adds(&old, ": its warranty ends ");
    char *at = w && w[0] ? strstr(out.s, old.s) : NULL;
    if (at && strncmp(at + old.len, w, strlen(w))) {
        Buf task = {0};
        warranty_task(&task, h);            /* "\n## Warranty\n\n- [ ] ...\n" */
        const char *line = task.s ? strstr(task.s, "- [ ]") : NULL;
        if (line) {
            size_t ol = strcspn(at, "\n");
            Buf nb = {0};
            buf_add(&nb, out.s, (size_t)(at - out.s));
            buf_add(&nb, line, strcspn(line, "\n"));
            buf_adds(&nb, at + ol);
            buf_free(&out);
            out = nb;
        }
        buf_free(&task);
    }
    buf_free(&old);
    return buf_take(&out);
}

/* ------------------------------------------------------- choosing hosts */

void inv_select(const Vault *v, const char *folder, char *const *sel, size_t nsel,
                IdxVec *out, StrVec *unmatched)
{
    size_t fl = strlen(folder);
    char *hit = xmalloc(nsel + 1);
    memset(hit, 0, nsel + 1);
    for (size_t i = 0; i < v->count; i++) {
        const Note *n = &v->notes[i];
        if (!hosts_is_session(n, folder))
            continue;
        const char *in = fl ? n->rel + fl + 1 : n->rel;
        int take = 0;
        for (size_t s = 0; s < nsel; s++) {
            const char *q = sel[s];
            int m = 0;
            if (!strcmp(q, "all")) {
                m = 1;
            } else if (q[0] == '#') {
                m = q[1] && note_has_tag(n, q + 1);
            } else {
                char qq[300];
                snprintf(qq, sizeof qq, "%s", q);
                size_t ql = strlen(qq);
                while (ql && qq[ql - 1] == '/')
                    qq[--ql] = '\0';
                if (ql && strlen(in) > ql && str_ieq_n(in, ql, qq) && in[ql] == '/')
                    m = 1;                  /* a folder (or one above it) */
                else if (str_ieq(n->title, qq) || str_ieq(in, qq))
                    m = 1;                  /* a host, by name or as lab/r1 */
            }
            if (m) {
                take = 1;
                hit[s] = 1;
            }
        }
        if (take)
            iv_push(out, i);
    }
    for (size_t s = 0; s < nsel; s++)
        if (!hit[s] && unmatched)
            sv_push(unmatched, xstrdup(sel[s]));
    free(hit);
}

/* ---------------------------------------------------------------- status */

const char *inv_probe_word(int state)
{
    switch (state) {
    case PROBE_UP:     return "up";
    case PROBE_CLOSED: return "closed";
    case PROBE_DOWN:   return "down";
    case PROBE_NONAME: return "no-name";
    case PROBE_LOCAL:  return "local";
    }
    return "unknown";
}

static long long ms_now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* Up to 256 at a time. */
static void probe_batch(Probe *p, size_t n, int timeout_ms)
{
    struct pollfd *pf = xmalloc((n + 1) * sizeof *pf);
    size_t *who = xmalloc((n + 1) * sizeof *who);
    long long *t0 = xmalloc((n + 1) * sizeof *t0);
    size_t np = 0;
    for (size_t i = 0; i < n; i++) {
        if (p[i].port <= 0)
            continue;
        struct addrinfo hints, *res = NULL;
        memset(&hints, 0, sizeof hints);
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_family = AF_UNSPEC;
        char port[12];
        snprintf(port, sizeof port, "%d", p[i].port);
        long long start = ms_now();
        int g = getaddrinfo(p[i].host, port, &hints, &res);
        if (g != 0 || !res) {
            p[i].state = PROBE_NONAME;
            snprintf(p[i].why, sizeof p[i].why, "%s", gai_strerror(g));
            if (res)
                freeaddrinfo(res);
            continue;
        }
        int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
        if (fd < 0) {
            p[i].state = PROBE_DOWN;
            snprintf(p[i].why, sizeof p[i].why, "%s", strerror(errno));
            freeaddrinfo(res);
            continue;
        }
        fcntl(fd, F_SETFD, FD_CLOEXEC);
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
        int r = connect(fd, res->ai_addr, res->ai_addrlen);
        int e = errno;
        freeaddrinfo(res);
        if (r == 0) {
            p[i].state = PROBE_UP;
            p[i].ms = (int)(ms_now() - start);
            close(fd);
        } else if (e == EINPROGRESS) {
            pf[np].fd = fd;
            pf[np].events = POLLOUT;
            who[np] = i;
            t0[np] = start;
            np++;
        } else {
            p[i].state = e == ECONNREFUSED ? PROBE_CLOSED : PROBE_DOWN;
            p[i].ms = (int)(ms_now() - start);
            snprintf(p[i].why, sizeof p[i].why, "%s", strerror(e));
            close(fd);
        }
    }
    long long deadline = ms_now() + timeout_ms;
    size_t left = np;
    while (left) {
        long long now = ms_now();
        if (now >= deadline)
            break;
        int r = poll(pf, np, (int)(deadline - now));
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            break;
        for (size_t k = 0; k < np; k++) {
            if (pf[k].fd < 0 || !pf[k].revents)
                continue;
            Probe *q = &p[who[k]];
            int err = 0;
            socklen_t el = sizeof err;
            getsockopt(pf[k].fd, SOL_SOCKET, SO_ERROR, &err, &el);
            q->ms = (int)(ms_now() - t0[k]);
            if (err == 0) {
                q->state = PROBE_UP;
            } else {
                q->state = err == ECONNREFUSED ? PROBE_CLOSED : PROBE_DOWN;
                snprintf(q->why, sizeof q->why, "%s", strerror(err));
            }
            close(pf[k].fd);
            pf[k].fd = -1;
            left--;
        }
    }
    for (size_t k = 0; k < np; k++)
        if (pf[k].fd >= 0) {
            Probe *q = &p[who[k]];
            q->state = PROBE_DOWN;
            q->ms = timeout_ms;
            snprintf(q->why, sizeof q->why, "no answer in %d s", (timeout_ms + 999) / 1000);
            close(pf[k].fd);
        }
    free(pf);
    free(who);
    free(t0);
}

void inv_probe(Probe *p, size_t n, int timeout_ms)
{
    for (size_t i = 0; i < n; i++)
        if (p[i].port <= 0 && p[i].state == PROBE_UNKNOWN)
            p[i].state = PROBE_LOCAL;
    for (size_t i = 0; i < n; i += 256)
        probe_batch(p + i, n - i < 256 ? n - i : 256, timeout_ms);
}

void inv_seen_load(const char *root, StrVec *names, StrVec *times)
{
    char *path = cn_state_path(root, "seen");
    char *text = path ? read_file(path) : NULL;
    for (const char *p = text; p && *p; ) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        const char *sp = memchr(p, ' ', len);
        if (sp && sp > p) {
            sv_push(times, xstrndup(p, (size_t)(sp - p)));
            sv_push(names, xstrndup(sp + 1, len - (size_t)(sp - p) - 1));
        }
        p += len + (e != NULL);
    }
    free(text);
    free(path);
}

void inv_seen_save(const char *root, const StrVec *names, const StrVec *times)
{
    char *path = cn_state_path(root, "seen");
    if (!path)
        return;
    Buf b = {0};
    buf_add(&b, "", 0);
    for (size_t i = 0; i < names->len; i++) {
        buf_adds(&b, times->items[i]);
        buf_adds(&b, " ");
        buf_adds(&b, names->items[i]);
        buf_adds(&b, "\n");
    }
    cn_mkdir_parents(path);
    write_file_atomic(path, b.s, b.len);
    buf_free(&b);
    free(path);
}

long long inv_seen_get(const StrVec *names, const StrVec *times, const char *name)
{
    for (size_t i = 0; i < names->len; i++)
        if (!strcmp(names->items[i], name))
            return atoll(times->items[i]);
    return 0;
}

void inv_seen_set(StrVec *names, StrVec *times, const char *name, long long t)
{
    char ts[32];
    snprintf(ts, sizeof ts, "%lld", t);
    for (size_t i = 0; i < names->len; i++)
        if (!strcmp(names->items[i], name)) {
            free(times->items[i]);
            times->items[i] = xstrdup(ts);
            return;
        }
    sv_push(names, xstrdup(name));
    sv_push(times, xstrdup(ts));
}

/* --------------------------------------------------------------- backups */

const char *const INV_PROFILES[] = {
    "ios: show running-config",
    "iosxe: show running-config",
    "nxos: show running-config",
    "eos: show running-config",
    "asa: show running-config",
    "aruba: show running-config",
    "junos: show configuration | display set",
    "fortios: show",
    "mikrotik: /export",
    NULL
};

const char *const INV_SNAPSHOTS[] = {
    "disk: df -hP",
    "routes: ip route",
    "listening: ss -tlnH",
    "mounts: findmnt -rn -o TARGET,SOURCE,FSTYPE",
    "packages-rpm: rpm -qa | sort",
    "packages-deb: dpkg-query -W",
    "ios-routes: show ip route",
    "ios-interfaces: show ip interface brief",
    "ios-neighbors: show cdp neighbors",
    NULL
};

/* The command for `name` in "name: command" lines, or NULL. */
static const char *profile_in(const char *lines, const char *name, Buf *scratch)
{
    size_t nl = strlen(name);
    for (const char *p = lines; p && *p; ) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        while (len && (*p == ' ' || *p == '\t')) {
            p++;
            len--;
        }
        if (len > nl && str_ieq_n(p, nl, name) && (p[nl] == ':' || p[nl] == ' ')) {
            const char *c = p + nl;
            while (c < p + len && (*c == ' ' || *c == ':'))
                c++;
            scratch->len = 0;
            buf_add(scratch, c, (size_t)(p + len - c));
            while (scratch->len && (scratch->s[scratch->len - 1] == ' ' ||
                                    scratch->s[scratch->len - 1] == '\r'))
                scratch->s[--scratch->len] = '\0';
            return scratch->len ? scratch->s : NULL;
        }
        p += len + (e != NULL);
    }
    return NULL;
}

const char *inv_profile_command(const char *profiles, const char *name, Buf *scratch)
{
    if (!name || !*name)
        return NULL;
    const char *c = profile_in(profiles, name, scratch);
    if (c)
        return c;
    Buf all = {0};
    for (size_t i = 0; INV_PROFILES[i]; i++) {
        buf_adds(&all, INV_PROFILES[i]);
        buf_adds(&all, "\n");
    }
    c = profile_in(all.s, name, scratch);
    buf_free(&all);
    return c;
}

const char *inv_snapshot_command(const char *custom, const char *name, Buf *scratch)
{
    if (!name || !*name)
        return NULL;
    const char *c = profile_in(custom, name, scratch);
    if (c)
        return c;
    Buf all = {0};
    for (size_t i = 0; INV_SNAPSHOTS[i]; i++) {
        buf_adds(&all, INV_SNAPSHOTS[i]);
        buf_adds(&all, "\n");
    }
    c = profile_in(all.s, name, scratch);
    buf_free(&all);
    return c;
}

int inv_snapshot_name_ok(const char *name)
{
    size_t n = strlen(name);
    if (n < 1 || n > 40 || name[0] == '-')
        return 0;
    for (const char *p = name; *p; p++)
        if (!islower((unsigned char)*p) && !isdigit((unsigned char)*p) && *p != '-' &&
            *p != '_')
            return 0;
    return 1;
}

void inv_snapshot_dir(const char *folder, const char *key, const char *name, char *out,
                      size_t n)
{
    snprintf(out, n, "%s%ssnapshots/%s/%s", folder, folder[0] ? "/" : "", key, name);
}

void inv_backup_dir(const char *folder, const char *name, char *out, size_t n)
{
    snprintf(out, n, "%s%sconfigs/%s", folder, folder[0] ? "/" : "", name);
}

static int cmp_str(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

void inv_backups(const char *root, const char *folder, const char *name, StrVec *out)
{
    char rel[700];
    inv_backup_dir(folder, name, rel, sizeof rel);
    inv_versions(root, rel, out);
}

void inv_versions(const char *root, const char *rel, StrVec *out)
{
    Buf path = {0};
    buf_adds(&path, root);
    buf_adds(&path, "/");
    buf_adds(&path, rel);
    DIR *d = opendir(path.s);
    buf_free(&path);
    if (!d)
        return;
    size_t first = out->len;
    for (struct dirent *e; (e = readdir(d)) != NULL; ) {
        int y, mo, da, h, mi, s, k;
        char tail[8] = "";
        size_t l = strlen(e->d_name);       /* STAMP.txt, or STAMP_NN.txt: a second */
        if ((l == 21 && sscanf(e->d_name, "%4d-%2d-%2d_%2d%2d%2d.%3s", &y, &mo, &da, &h, &mi,
                               &s, tail) == 7) ||
            (l == 24 && sscanf(e->d_name, "%4d-%2d-%2d_%2d%2d%2d_%2d.%3s", &y, &mo, &da, &h,
                               &mi, &s, &k, tail) == 8)) {
            if (strcmp(tail, "txt"))
                continue;
            Buf r = {0};
            buf_adds(&r, rel);
            buf_adds(&r, "/");
            buf_adds(&r, e->d_name);
            sv_push(out, buf_take(&r));
        }
    }
    closedir(d);
    if (out->len - first > 1)
        qsort(out->items + first, out->len - first, sizeof *out->items, cmp_str);
}

static int has_text(const char *s, size_t n, const char *what)
{
    size_t wl = strlen(what);
    for (size_t i = 0; i + wl <= n; i++)
        if (!memcmp(s + i, what, wl))
            return 1;
    return 0;
}

/* Lines a device changes every time it shows its configuration, which
 * would make every backup look changed. */
static int volatile_line(const char *s, size_t n)
{
    static const char *const starts[] = {
        "Building configuration", "Current configuration :", "! Last configuration change",
        "! NVRAM config last updated", "! No configuration change since", "ntp clock-period",
        "## Last commit:", "# Generated at", "#config-version=", NULL
    };
    for (size_t i = 0; starts[i]; i++) {
        size_t l = strlen(starts[i]);
        if (n >= l && !strncmp(s, starts[i], l))
            return 1;
    }
    /* MikroTik: "# 2026-12-03 10:00:00 by RouterOS 7.16" */
    if (n > 16 && s[0] == '#' && s[1] == ' ' && isdigit((unsigned char)s[2]) &&
        has_text(s, n, " by RouterOS"))
        return 1;
    return 0;
}

char *inv_backup_clean(const char *text)
{
    Buf b = {0};
    buf_add(&b, "", 0);
    for (const char *p = text; *p; ) {
        size_t len = strcspn(p, "\n");
        const char *next = p + len + (p[len] == '\n');
        size_t l = len;
        while (l && (p[l - 1] == '\r' || p[l - 1] == ' ' || p[l - 1] == '\t'))
            l--;
        if (!volatile_line(p, l)) {
            buf_add(&b, p, l);
            buf_adds(&b, "\n");
        }
        p = next;
    }
    while (b.len && b.s[0] == '\n') {       /* blank lines at the start */
        memmove(b.s, b.s + 1, b.len);
        b.len--;
    }
    /* a prompt left at the end: "router#", "admin@fw01>" */
    char *last = b.len ? b.s + b.len - 1 : NULL;
    if (last) {
        while (last > b.s && last[-1] != '\n')
            last--;
        size_t ll = strlen(last) - (b.s[b.len - 1] == '\n');
        if (ll && ll < 64 && (last[ll - 1] == '#' || last[ll - 1] == '>') &&
            !memchr(last, ' ', ll)) {
            b.len = (size_t)(last - b.s);
            b.s[b.len] = '\0';
        }
    }
    while (b.len && b.s[b.len - 1] == '\n' && (b.len == 1 || b.s[b.len - 2] == '\n'))
        b.s[--b.len] = '\0';                /* and blank lines at the end */
    return buf_take(&b);
}

/* ------------------------------------------------------------------ diff */

typedef struct {
    const char **s;
    size_t *len;
    size_t n;
} Lines;

static void split_lines(const char *t, Lines *l)
{
    size_t cap = 16;
    l->s = xmalloc(cap * sizeof *l->s);
    l->len = xmalloc(cap * sizeof *l->len);
    l->n = 0;
    for (const char *p = t; *p; ) {
        size_t len = strcspn(p, "\n");
        if (l->n == cap) {
            cap *= 2;
            l->s = xrealloc(l->s, cap * sizeof *l->s);
            l->len = xrealloc(l->len, cap * sizeof *l->len);
        }
        l->s[l->n] = p;
        l->len[l->n++] = len;
        p += len + (p[len] == '\n');
    }
}

static int line_eq(const Lines *a, size_t i, const Lines *b, size_t j)
{
    return a->len[i] == b->len[j] && !memcmp(a->s[i], b->s[j], a->len[i]);
}

enum { OP_SAME, OP_DEL, OP_ADD };

/* The edit script between a[alo, ahi) and b[blo, bhi), appended to ops
 * (OP_* per line). Myers' algorithm, keeping each round's V; past `limit`
 * rounds it gives up and replaces the rest whole. */
static void myers(const Lines *a, size_t alo, size_t ahi, const Lines *b, size_t blo,
                  size_t bhi, IdxVec *ops)
{
    long n = (long)(ahi - alo), m = (long)(bhi - blo), max = n + m;
    const long limit = 4000;
    long dmax = max < limit ? max : limit;
    long off = dmax + 1, width = 2 * dmax + 3;
    long *v = xmalloc((size_t)width * sizeof *v);
    for (long i = 0; i < width; i++)
        v[i] = 0;
    long **trace = xmalloc((size_t)(dmax + 1) * sizeof *trace);
    long found = -1;
    for (long d = 0; d <= dmax && found < 0; d++) {
        trace[d] = xmalloc((size_t)width * sizeof **trace);
        for (long k = -d; k <= d; k += 2) {
            long x = (k == -d || (k != d && v[off + k - 1] < v[off + k + 1]))
                     ? v[off + k + 1] : v[off + k - 1] + 1;
            long y = x - k;
            while (x < n && y < m && line_eq(a, alo + (size_t)x, b, blo + (size_t)y)) {
                x++;
                y++;
            }
            v[off + k] = x;
            if (x >= n && y >= m) {
                found = d;
                break;
            }
        }
        memcpy(trace[d], v, (size_t)width * sizeof *v);
    }
    if (found < 0) {                        /* too different: all out, all in */
        for (long i = 0; i < n; i++)
            iv_push(ops, OP_DEL);
        for (long j = 0; j < m; j++)
            iv_push(ops, OP_ADD);
    } else {
        /* back from (n, m) to (0, 0), collecting moves in reverse */
        IdxVec rev = {0};
        long x = n, y = m;
        for (long d = found; d > 0; d--) {
            long *pv = trace[d - 1];
            long k = x - y;
            long pk = (k == -d || (k != d && pv[off + k - 1] < pv[off + k + 1])) ? k + 1 : k - 1;
            long px = pv[off + pk], py = px - pk;
            while (x > px && y > py) {
                iv_push(&rev, OP_SAME);
                x--;
                y--;
            }
            iv_push(&rev, pk == k + 1 ? OP_ADD : OP_DEL);
            if (pk == k + 1)
                y--;
            else
                x--;
        }
        while (x > 0 && y > 0) {
            iv_push(&rev, OP_SAME);
            x--;
            y--;
        }
        for (size_t i = rev.len; i > 0; i--)
            iv_push(ops, rev.items[i - 1]);
        iv_free(&rev);
    }
    for (long d = 0; d <= dmax && d <= (found < 0 ? dmax : found); d++)
        free(trace[d]);
    free(trace);
    free(v);
}

static void hunk_line(Buf *o, char mark, const Lines *l, size_t i)
{
    buf_add(o, &mark, 1);
    buf_add(o, l->s[i], l->len[i]);
    buf_adds(o, "\n");
}

char *inv_diff(const char *ta, const char *tb, const char *name_a, const char *name_b,
               int context, int *added, int *removed)
{
    Lines a, b;
    split_lines(ta, &a);
    split_lines(tb, &b);
    *added = *removed = 0;
    size_t pre = 0;                         /* the same at the start and end */
    while (pre < a.n && pre < b.n && line_eq(&a, pre, &b, pre))
        pre++;
    size_t suf = 0;
    while (suf < a.n - pre && suf < b.n - pre && line_eq(&a, a.n - 1 - suf, &b, b.n - 1 - suf))
        suf++;
    IdxVec ops = {0};
    for (size_t i = 0; i < pre; i++)
        iv_push(&ops, OP_SAME);
    myers(&a, pre, a.n - suf, &b, pre, b.n - suf, &ops);
    for (size_t i = 0; i < suf; i++)
        iv_push(&ops, OP_SAME);

    Buf o = {0};
    buf_add(&o, "", 0);
    size_t nops = ops.len, i = 0;
    /* where each op stands in a and b */
    size_t *ai = xmalloc((nops + 1) * sizeof *ai), *bi = xmalloc((nops + 1) * sizeof *bi);
    for (size_t k = 0, x = 0, y = 0; k <= nops; k++) {
        ai[k] = x;
        bi[k] = y;
        if (k < nops) {
            if (ops.items[k] != OP_ADD)
                x++;
            if (ops.items[k] != OP_DEL)
                y++;
        }
    }
    int any = 0;
    while (i < nops) {
        while (i < nops && ops.items[i] == OP_SAME)
            i++;
        if (i >= nops)
            break;
        size_t start = i > (size_t)context ? i - (size_t)context : 0, end = i;
        for (;;) {                          /* through changes less than 2*context apart */
            while (end < nops && ops.items[end] != OP_SAME)
                end++;
            size_t same = end;
            while (same < nops && ops.items[same] == OP_SAME && same - end < (size_t)(2 * context + 1))
                same++;
            if (same < nops && ops.items[same] != OP_SAME) {
                end = same;
                continue;
            }
            end = end + (size_t)context < nops ? end + (size_t)context : nops;
            break;
        }
        if (!any) {
            buf_adds(&o, "--- ");
            buf_adds(&o, name_a);
            buf_adds(&o, "\n+++ ");
            buf_adds(&o, name_b);
            buf_adds(&o, "\n");
            any = 1;
        }
        size_t acount = ai[end] - ai[start], bcount = bi[end] - bi[start];
        char h[96];
        snprintf(h, sizeof h, "@@ -%zu,%zu +%zu,%zu @@\n", acount ? ai[start] + 1 : ai[start],
                 acount, bcount ? bi[start] + 1 : bi[start], bcount);
        buf_adds(&o, h);
        for (size_t k = start; k < end; k++) {
            if (ops.items[k] == OP_SAME) {
                hunk_line(&o, ' ', &a, ai[k]);
            } else if (ops.items[k] == OP_DEL) {
                hunk_line(&o, '-', &a, ai[k]);
                (*removed)++;
            } else {
                hunk_line(&o, '+', &b, bi[k]);
                (*added)++;
            }
        }
        i = end;
    }
    free(ai);
    free(bi);
    iv_free(&ops);
    free(a.s);
    free(a.len);
    free(b.s);
    free(b.len);
    return buf_take(&o);
}

/* ------------------------------------------------------------ certificates */

/* Days since 1970-01-01 for a civil date (Howard Hinnant's algorithm). */
static long long days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    long long era = (y >= 0 ? y : y - 399) / 400;
    long long yoe = y - era * 400;
    long long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

char *inv_cert_pem(const char *s)
{
    const char *b = strstr(s, "-----BEGIN CERTIFICATE-----");
    if (!b)
        return NULL;
    const char *e = strstr(b, "-----END CERTIFICATE-----");
    if (!e)
        return NULL;
    e += strlen("-----END CERTIFICATE-----");
    Buf o = {0};
    buf_add(&o, b, (size_t)(e - b));
    buf_adds(&o, "\n");
    return buf_take(&o);
}

/* "Mar  5 12:00:00 2027 GMT": seconds since 1970, or -1. */
static long long cert_time(const char *s)
{
    static const char *const mon[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug",
                                       "Sep", "Oct", "Nov", "Dec" };
    char m[4];
    int d, h, mi, se, y;
    if (sscanf(s, "%3s %d %d:%d:%d %d", m, &d, &h, &mi, &se, &y) != 6)
        return -1;
    int mo = -1;
    for (int i = 0; i < 12; i++)
        if (!strcmp(m, mon[i]))
            mo = i + 1;
    if (mo < 0 || d < 1 || d > 31 || h > 23 || mi > 59 || se > 60 || y < 1970 || y > 9999)
        return -1;
    return days_from_civil(y, mo, d) * 86400LL + h * 3600 + mi * 60 + se;
}

/* A value after "key=" on its own line, made printable. */
static void cert_field(const char *s, const char *key, char *out, size_t n)
{
    out[0] = '\0';
    size_t kl = strlen(key);
    for (const char *p = s; *p; ) {
        const char *e = strchr(p, '\n');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        if (l > kl && !strncmp(p, key, kl) && p[kl] == '=') {
            size_t k = 0;
            for (const char *q = p + kl + 1; q < p + l && k + 1 < n; q++)
                out[k++] = (unsigned char)*q < 0x20 || *q == 0x7f ? '?' : *q;
            out[k] = '\0';
            return;
        }
        p += l + (e != NULL);
    }
}

int inv_cert_parse(const char *x509, long long *not_after, char *subject, size_t sn,
                   char *issuer, size_t in)
{
    char end[80];
    cert_field(x509, "notAfter", end, sizeof end);
    cert_field(x509, "subject", subject, sn);
    cert_field(x509, "issuer", issuer, in);
    *not_after = end[0] ? cert_time(end) : -1;
    return *not_after < 0 ? -1 : 0;
}

void inv_epoch_date(long long t, char *out, size_t n)
{
    long long z = (t >= 0 ? t : t - 86399) / 86400 + 719468;
    long long era = (z >= 0 ? z : z - 146096) / 146097;
    long long doe = z - era * 146097;
    long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long y = yoe + era * 400;
    long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long long mp = (5 * doy + 2) / 153;
    long long d = doy - (153 * mp + 2) / 5 + 1;
    long long m = mp + (mp < 10 ? 3 : -9);
    snprintf(out, n, "%04lld-%02lld-%02lld", y + (m <= 2), m, d);
}
