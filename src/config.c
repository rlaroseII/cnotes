#include "config.h"
#include "baseline.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "hosts.h"
#include "json.h"
#include "tasks.h"
#include "util.h"

#define COPY(dst, src) snprintf((dst), sizeof(dst), "%s", (src))

#ifndef CNOTES_SYSCONFDIR                   /* make sets it from SYSCONFDIR */
#define CNOTES_SYSCONFDIR "/etc"
#endif

/* Copies src only if it fits whole: a cut-off folder name would be worse
 * than ignoring the value. Returns 0 on success. */
static int fit(char *dst, size_t cap, const char *src)
{
    size_t n = strlen(src);
    if (n >= cap)
        return -1;
    memcpy(dst, src, n + 1);
    return 0;
}

void settings_defaults(Settings *s)
{
    memset(s, 0, sizeof *s);
    s->line_numbers = -1;               /* not chosen: Vim keeps its own */
    s->mouse = 1;
    s->auto_reload = 1;
    COPY(s->ssh_folder, "hosts");
    COPY(s->evidence_folder, "evidence");
    COPY(s->ssh_command, "ssh");
    s->protocols = PROTO_ALL;               /* ssh, telnet, ..., the databases' */
    COPY(s->daily_format, "YYYY-MM-DD");
    COPY(s->template_folder, "templates");
    COPY(s->ticket_folder, "tickets");
    COPY(s->change_folder, "changes");
    COPY(s->snippet_folder, "snippets");
    COPY(s->date_format, "YYYY-MM-DD");
    COPY(s->time_format, "HH:mm");
    s->new_location = NEW_ROOT;
    s->remind_at = 8 * 60;
    s->ssh_runbooks = 1;
    s->ssh_capture = 1;
    s->ssh_redact_builtin = 1;
    s->install_offers = 1;
    s->backup_redact = 1;
    s->host_status = 1;
    s->local_run = 1;
}

void settings_norm_folder(char *f)
{
    char *p = f;
    for (;;) {
        if (*p == '/')
            p++;
        else if (p[0] == '.' && p[1] == '/')
            p += 2;
        else
            break;
    }
    if (p[0] == '.' && p[1] == '\0')
        p++;
    memmove(f, p, strlen(p) + 1);
    size_t n = strlen(f);
    while (n && f[n - 1] == '/')
        f[--n] = '\0';
}

static int parse_location(const char *v, int *out)
{
    if (!strcmp(v, "root"))
        *out = NEW_ROOT;
    else if (!strcmp(v, "folder"))
        *out = NEW_FOLDER;
    else if (!strcmp(v, "current"))
        *out = NEW_CURRENT;
    else
        return -1;
    return 0;
}

/* ------------------------------------------------------------ config file */

static int config_path(char *out, size_t n, int *named)
{
    const char *e = getenv("CNOTES_CONFIG");
    *named = 0;
    if (e && *e) {
        *named = 1;
        snprintf(out, n, "%s", e);
        return 1;
    }
    const char *x = getenv("XDG_CONFIG_HOME");
    if (x && *x) {
        snprintf(out, n, "%s/cnotes/config", x);
        return 1;
    }
    const char *h = getenv("HOME");
    if (h && *h) {
        snprintf(out, n, "%s/.config/cnotes/config", h);
        return 1;
    }
    return 0;
}

static char *trim(char *s)
{
    while (isspace((unsigned char)*s))
        s++;
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n - 1]))
        s[--n] = '\0';
    return s;
}

typedef struct {
    const char *name;
    char *dst;
    size_t cap;
    int folder;
} Key;

/* on/off (also true/false, yes/no) into *out; -7 if neither. */
static int set_bool(int *out, const char *v)
{
    if (!strcmp(v, "on") || !strcmp(v, "true") || !strcmp(v, "yes"))
        *out = 1;
    else if (!strcmp(v, "off") || !strcmp(v, "false") || !strcmp(v, "no"))
        *out = 0;
    else
        return -7;
    return 0;
}

/* Adds a line to a key that may be given more than once. */
static int add_line(char *dst, size_t cap, const char *v)
{
    size_t have = strlen(dst), vl = strlen(v);
    if (!*v)
        return 0;
    for (const char *l = dst; *l; ) {       /* already there (a policy read twice) */
        const char *e = strchr(l, '\n');
        size_t n = e ? (size_t)(e - l) : strlen(l);
        if (n == vl && !memcmp(l, v, n))
            return 0;
        l = e ? e + 1 : l + n;
    }
    if (have + strlen(v) + 2 >= cap)
        return -3;
    snprintf(dst + have, cap - have, "%s%s", have ? "\n" : "", v);
    return 0;
}

static int set_key(Settings *s, const char *k, const char *v)
{
    Key keys[] = {
        { "vault",             s->vault,             sizeof s->vault, 0 },
        { "editor",            s->editor,            sizeof s->editor, 0 },
        { "clipboard",         s->clipboard,         sizeof s->clipboard, 0 },
        { "daily_folder",      s->daily_folder,      sizeof s->daily_folder, 1 },
        { "daily_format",      s->daily_format,      sizeof s->daily_format, 0 },
        { "daily_template",    s->daily_template,    sizeof s->daily_template, 1 },
        { "template_folder",   s->template_folder,   sizeof s->template_folder, 1 },
        { "ticket_folder",     s->ticket_folder,     sizeof s->ticket_folder, 1 },
        { "change_folder",     s->change_folder,     sizeof s->change_folder, 1 },
        { "snippet_folder",    s->snippet_folder,    sizeof s->snippet_folder, 1 },
        { "attachment_folder", s->attachment_folder, sizeof s->attachment_folder, 0 },
        { "date_format",       s->date_format,       sizeof s->date_format, 0 },
        { "time_format",       s->time_format,       sizeof s->time_format, 0 },
        { "new_note_template", s->new_note_template, sizeof s->new_note_template, 1 },
        { "new_note_folder",   s->new_folder,        sizeof s->new_folder, 1 },
        { "ssh_folder",        s->ssh_folder,        sizeof s->ssh_folder, 1 },
        { "evidence_folder",   s->evidence_folder,   sizeof s->evidence_folder, 1 },
        { "engagement",        s->engagement,        sizeof s->engagement, 0 },
        { "credentials",       s->credentials,       sizeof s->credentials, 0 },
        { "age_identity",      s->age_identity,      sizeof s->age_identity, 0 },
        { "ssh_command",       s->ssh_command,       sizeof s->ssh_command, 0 },
        { "telnet_command",    s->telnet_command,    sizeof s->telnet_command, 0 },
        { "serial_command",    s->serial_command,    sizeof s->serial_command, 0 },
        { "rdp_command",       s->rdp_command,       sizeof s->rdp_command, 0 },
        { "vnc_command",       s->vnc_command,       sizeof s->vnc_command, 0 },
        { "opener",            s->opener,            sizeof s->opener, 0 },
        { "keepassxc_database", s->keepassxc_database, sizeof s->keepassxc_database, 0 },
        { "spell_lang",        s->spell_lang,        sizeof s->spell_lang, 0 },
    };
    if (!strcmp(k, "protocols")) {          /* "ssh, serial": only those */
        int mask = 0;
        char *words = xstrdup(v);
        for (char *t = strtok(words, " ,\t"); t; t = strtok(NULL, " ,\t")) {
            int found = hosts_proto_parse(t);
            if (found < 0) {
                free(words);
                return -12;
            }
            mask |= 1 << found;
        }
        free(words);
        s->protocols = mask;
        return 0;
    }
    if (!strcmp(k, "new_note_location"))
        return parse_location(v, &s->new_location) == 0 ? 0 : -2;
    if (!strcmp(k, "remind_at")) {
        size_t n;
        int t = tasks_parse_time(v, &n);
        if (t < 0 || v[n])
            return -5;
        s->remind_at = t;
        return 0;
    }
    if (!strcmp(k, "exclude")) {            /* may be given more than once */
        add_line(s->exclude, sizeof s->exclude, v);
        return 0;
    }
    if (!strcmp(k, "theme")) {
        if (!strcmp(v, "default"))
            s->theme = THEME_DEFAULT;
        else if (!strcmp(v, "colorblind"))
            s->theme = THEME_COLORBLIND;
        else if (!strcmp(v, "mono"))
            s->theme = THEME_MONO;
        else
            return -10;
        s->theme_chosen = 1;
        return 0;
    }
    if (!strcmp(k, "key")) {                /* "FROM TO", may be given more than once */
        const char *sp = strpbrk(v, " \t");
        const char *to = sp ? sp + strspn(sp, " \t") : NULL;
        if (!sp || sp == v || !*to || strpbrk(to, " \t"))
            return -11;
        return add_line(s->keys, sizeof s->keys, v);
    }
    if (!strcmp(k, "ssh_redact"))           /* may be given more than once */
        return add_line(s->ssh_redact, sizeof s->ssh_redact, v);
    if (!strcmp(k, "backup_profile")) {     /* may be given more than once */
        const char *colon = strchr(v, ':');
        if (!colon || colon == v || !colon[1])
            return -10;
        return add_line(s->backup_profiles, sizeof s->backup_profiles, v);
    }
    if (!strcmp(k, "snapshot_profile")) {   /* may be given more than once */
        const char *colon = strchr(v, ':');
        if (!colon || colon == v || !colon[1])
            return -10;
        return add_line(s->snapshot_profiles, sizeof s->snapshot_profiles, v);
    }
    if (!strcmp(k, "nmap_profile")) {       /* may be given more than once */
        const char *colon = strchr(v, ':');
        if (!colon || colon == v || !colon[1])
            return -10;
        return add_line(s->nmap_profiles, sizeof s->nmap_profiles, v);
    }
    if (!strcmp(k, "drift_ignore"))         /* may be given more than once */
        return *v == '/' || bl_kind_ok(v, strcspn(v, " "))
               ? add_line(s->drift_ignore, sizeof s->drift_ignore, v) : -10;
    if (!strcmp(k, "backup_redact"))
        return set_bool(&s->backup_redact, v);
    if (!strcmp(k, "host_status"))
        return set_bool(&s->host_status, v);
    if (!strcmp(k, "local_run"))
        return set_bool(&s->local_run, v);
    if (!strcmp(k, "ssh_runbooks"))
        return set_bool(&s->ssh_runbooks, v);
    if (!strcmp(k, "ssh_capture"))
        return set_bool(&s->ssh_capture, v);
    if (!strcmp(k, "ssh_redact_builtin"))
        return set_bool(&s->ssh_redact_builtin, v);
    if (!strcmp(k, "install_offers"))
        return set_bool(&s->install_offers, v);
    if (!strcmp(k, "link_style")) {
        if (!strcmp(v, "markdown"))
            s->markdown_links = 1;
        else if (!strcmp(v, "wiki"))
            s->markdown_links = 0;
        else
            return -9;
        return 0;
    }
    if (!strcmp(k, "sync")) {
        if (!strcmp(v, "on") || !strcmp(v, "true") || !strcmp(v, "yes"))
            s->sync = 1;
        else if (!strcmp(v, "off") || !strcmp(v, "false") || !strcmp(v, "no"))
            s->sync = 0;
        else
            return -7;
        return 0;
    }
    if (!strcmp(k, "auto_reload")) {
        if (!strcmp(v, "on") || !strcmp(v, "true") || !strcmp(v, "yes"))
            s->auto_reload = 1;
        else if (!strcmp(v, "off") || !strcmp(v, "false") || !strcmp(v, "no"))
            s->auto_reload = 0;
        else
            return -7;
        return 0;
    }
    if (!strcmp(k, "mouse")) {
        if (!strcmp(v, "on") || !strcmp(v, "true") || !strcmp(v, "yes"))
            s->mouse = 1;
        else if (!strcmp(v, "off") || !strcmp(v, "false") || !strcmp(v, "no"))
            s->mouse = 0;
        else
            return -7;
        return 0;
    }
    if (!strcmp(k, "ssh_side")) {
        if (!strcmp(v, "left"))
            s->ssh_left = 1;
        else if (!strcmp(v, "right"))
            s->ssh_left = 0;
        else
            return -8;
        return 0;
    }
    if (!strcmp(k, "ssh_record")) {
        if (!strcmp(v, "on") || !strcmp(v, "true") || !strcmp(v, "yes"))
            s->ssh_record = 1;
        else if (!strcmp(v, "off") || !strcmp(v, "false") || !strcmp(v, "no"))
            s->ssh_record = 0;
        else
            return -7;
        return 0;
    }
    if (!strcmp(k, "line_numbers")) {
        if (!strcmp(v, "on") || !strcmp(v, "true") || !strcmp(v, "yes"))
            s->line_numbers = 1;
        else if (!strcmp(v, "off") || !strcmp(v, "false") || !strcmp(v, "no"))
            s->line_numbers = 0;
        else
            return -7;
        return 0;
    }
    if (!strcmp(k, "properties")) {
        if (!strcmp(v, "visible"))
            s->props_mode = PROPS_VISIBLE;
        else if (!strcmp(v, "hidden"))
            s->props_mode = PROPS_HIDDEN;
        else if (!strcmp(v, "source"))
            s->props_mode = PROPS_SOURCE;
        else
            return -6;
        return 0;
    }
    if (!strcmp(k, "delete_mode")) {
        if (!strcmp(v, "trash"))
            s->delete_permanent = 0;
        else if (!strcmp(v, "permanent"))
            s->delete_permanent = 1;
        else
            return -4;
        return 0;
    }

    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
        if (strcmp(k, keys[i].name) != 0)
            continue;
        const char *home = getenv("HOME");
        int r;
        if (!strcmp(k, "vault") && v[0] == '~' && (v[1] == '/' || !v[1]) && home) {
            Buf b = {0};
            buf_adds(&b, home);
            buf_adds(&b, v + 1);
            r = fit(keys[i].dst, keys[i].cap, b.s);
            buf_free(&b);
        } else {
            r = fit(keys[i].dst, keys[i].cap, v);
        }
        if (r != 0)
            return -3;
        if (keys[i].folder)
            settings_norm_folder(keys[i].dst);
        return 0;
    }
    return -1;
}

/* Reads one settings file into s. Missing: 1 (an error only if `must`).
 * With `keys`, the names it set are added there (" a b "). */
static int read_settings_file(Settings *s, const char *path, int must, char *keys,
                              size_t keycap, char *err, size_t errlen)
{
    char *text = read_file(path);
    if (!text) {
        if (must) {
            snprintf(err, errlen, "cannot read config file %s", path);
            return -1;
        }
        return 1;
    }

    int line = 0, rc = 0;
    for (char *p = text; *p && rc == 0; ) {
        char *eol = strchr(p, '\n');
        if (eol)
            *eol = '\0';
        line++;
        char *l = trim(p);
        p = eol ? eol + 1 : p + strlen(p);
        if (!*l || *l == '#')
            continue;

        char *eq = strchr(l, '=');
        if (!eq) {
            snprintf(err, errlen, "%s:%d: expected key = value", path, line);
            rc = -1;
            break;
        }
        *eq = '\0';
        char *k = trim(l), *v = trim(eq + 1);
        if (v[0] == '"' || v[0] == '\'') {
            /* quoted: the value may contain '#'; a comment may follow */
            char *close = strchr(v + 1, v[0]);
            char *rest = close ? trim(close + 1) : NULL;
            if (!close || (*rest && *rest != '#')) {
                snprintf(err, errlen, "%s:%d: unmatched quote or text after "
                         "the closing quote", path, line);
                rc = -1;
                break;
            }
            *close = '\0';
            v++;
        } else {
            /* unquoted: '#' after a space or tab starts a comment */
            for (char *c = v; *c; c++)
                if (*c == '#' && c > v && (c[-1] == ' ' || c[-1] == '\t')) {
                    *c = '\0';
                    v = trim(v);
                    break;
                }
        }
        int r = set_key(s, k, v);
        if (r == 0 && keys) {
            char want[80];
            snprintf(want, sizeof want, " %s ", k);
            size_t kl = strlen(keys);
            if (!strstr(keys, want) && kl + strlen(want) < keycap)
                snprintf(keys + kl, keycap - kl, "%s", kl ? want + 1 : want);
        }
        if (r == -1) {
            snprintf(err, errlen, "%s:%d: unknown key '%s'", path, line, k);
            rc = -1;
        } else if (r == -3) {
            snprintf(err, errlen, "%s:%d: value for '%s' is too long", path, line, k);
            rc = -1;
        } else if (r == -5) {
            snprintf(err, errlen, "%s:%d: %s must be a time like 08:00", path, line, k);
            rc = -1;
        } else if (r == -7) {
            snprintf(err, errlen, "%s:%d: %s must be on or off", path, line, k);
            rc = -1;
        } else if (r == -9) {
            snprintf(err, errlen, "%s:%d: %s must be wiki or markdown", path, line, k);
            rc = -1;
        } else if (r == -8) {
            snprintf(err, errlen, "%s:%d: %s must be left or right", path, line, k);
            rc = -1;
        } else if (r == -6) {
            snprintf(err, errlen, "%s:%d: %s must be visible, hidden or source", path, line, k);
            rc = -1;
        } else if (r == -4) {
            snprintf(err, errlen, "%s:%d: %s must be trash or permanent", path, line, k);
            rc = -1;
        } else if (r == -12) {
            snprintf(err, errlen, "%s:%d: protocols lists some of: %s", path, line,
                     hosts_proto_list());
            rc = -1;
        } else if (r == -10 && !strcmp(k, "backup_profile")) {
            snprintf(err, errlen, "%s:%d: backup_profile is NAME: COMMAND "
                     "(backup_profile = ios: show running-config)", path, line);
            rc = -1;
        } else if (r == -10 && !strcmp(k, "snapshot_profile")) {
            snprintf(err, errlen, "%s:%d: snapshot_profile is NAME: COMMAND "
                     "(snapshot_profile = ntp: chronyc sources)", path, line);
            rc = -1;
        } else if (r == -10 && !strcmp(k, "nmap_profile")) {
            snprintf(err, errlen, "%s:%d: nmap_profile is NAME: NMAP ARGUMENTS "
                     "(nmap_profile = quick: -sS -T4 --top-ports 200)", path, line);
            rc = -1;
        } else if (r == -10 && !strcmp(k, "drift_ignore")) {
            snprintf(err, errlen, "%s:%d: drift_ignore is a file's path or a kind and a pattern "
                     "(drift_ignore = /etc/resolv.conf, drift_ignore = listening udp *)", path, line);
            rc = -1;
        } else if (r == -10) {
            snprintf(err, errlen, "%s:%d: %s must be default, colorblind or mono", path, line, k);
            rc = -1;
        } else if (r == -11) {
            snprintf(err, errlen, "%s:%d: key needs two key names: the one you press, then "
                     "the cnotes key it means (key = J j)", path, line);
            rc = -1;
        } else if (r == -2) {
            snprintf(err, errlen, "%s:%d: %s must be root, folder or current",
                     path, line, k);
            rc = -1;
        }
    }
    free(text);
    return rc;
}

int settings_user_path(char *out, size_t n)
{
    int named;
    return config_path(out, n, &named);
}

int settings_read_config(Settings *s, char *err, size_t errlen)
{
    char path[1024];
    int named;
    if (!config_path(path, sizeof path, &named))
        return 0;
    int r = read_settings_file(s, path, named, NULL, 0, err, errlen);
    if (r == 0)
        COPY(s->config_path, path);
    return r < 0 ? -1 : 0;
}

/* The system's files can name programs every user runs (editor,
 * ssh_command, clipboard), so like sudo and sshd cnotes reads them only if
 * neither they nor their folder can be changed by anyone but root (or the
 * user, who can run what they like anyway). 0 if safe, or -1 with a
 * message; a missing file is safe (nothing to read). */
static int system_file_safe(const char *path, char *err, size_t errlen)
{
    struct stat st;
    if (lstat(path, &st) != 0)
        return 0;
    char *dir = xstrdup(path), *s = strrchr(dir, '/');
    if (s)
        *s = '\0';
    struct stat ds;
    int dir_ok = stat(dir, &ds) == 0 && (ds.st_uid == 0 || ds.st_uid == geteuid()) &&
                 !(ds.st_mode & 022);
    free(dir);
    int file_ok = S_ISREG(st.st_mode) && (st.st_uid == 0 || st.st_uid == geteuid()) &&
                  !(st.st_mode & 022);
    if (file_ok && dir_ok)
        return 0;
    snprintf(err, errlen, "%s %s (it must belong to root and be writable only by root: "
             "chown root %s && chmod 644 %s)", path,
             !S_ISREG(st.st_mode) ? "is not a plain file"
             : !file_ok ? "can be changed by other users" : "is in a folder others can change",
             path, path);
    return -1;
}

const char *settings_sysdir(void)
{
#ifdef CNOTES_TEST_HOOKS                    /* test builds only: never a way */
    const char *e = getenv("CNOTES_SYSCONFDIR");   /* around a real policy */
    if (e && *e)
        return e;
#endif
    return CNOTES_SYSCONFDIR "/cnotes";
}

int settings_read_system(Settings *s, char *err, size_t errlen)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/config", settings_sysdir());
    if (system_file_safe(path, err, errlen) != 0)
        return -1;
    int r = read_settings_file(s, path, 0, NULL, 0, err, errlen);
    if (r == 0)
        COPY(s->system_path, path);
    return r < 0 ? -1 : 0;
}

int settings_apply_policy(Settings *s, char *err, size_t errlen)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/policy", settings_sysdir());
    s->locked[0] = '\0';
    int r = system_file_safe(path, err, errlen) != 0 ? -1
          : read_settings_file(s, path, 0, s->locked, sizeof s->locked, err, errlen);
    if (r == 0)
        COPY(s->policy_path, path);
    if (r < 0) {                            /* say whose file it is */
        size_t el = strlen(err);
        snprintf(err + el, errlen - el, " (the policy: ask whoever looks after this system)");
    }
    return r < 0 ? -1 : 0;
}

int settings_locked(const Settings *s, const char *key)
{
    char want[80];
    snprintf(want, sizeof want, " %s ", key);
    return strstr(s->locked, want) != NULL;
}

int settings_load(Settings *s, char *err, size_t errlen)
{
    settings_defaults(s);
    if (settings_read_system(s, err, errlen) != 0)
        return -1;
    return settings_read_config(s, err, errlen);
}

int settings_finish(Settings *s, const char *root, char *err, size_t errlen)
{
    if (root) {
        settings_read_obsidian(s, root);
        char vpath[1024];
        snprintf(vpath, sizeof vpath, "%s/.cnotes/config", root);
        struct stat vst;
        if (stat(vpath, &vst) == 0 &&
            read_settings_file(s, vpath, 1, NULL, 0, err, errlen) < 0)
            return -1;
    }
    return settings_apply_policy(s, err, errlen);
}

/* ------------------------------------------------------------- .obsidian */

static char *read_obsidian_file(const char *root, const char *name)
{
    size_t n = strlen(root) + strlen(name) + 16;
    char *path = xmalloc(n);
    snprintf(path, n, "%s/.obsidian/%s", root, name);
    char *text = read_file(path);
    free(path);
    return text;
}

/* Copies a string key if present. Formats are only taken when non-empty,
 * because Obsidian treats an empty format as "use the default". */
static void take(const char *json, const char *key, char *dst, size_t cap,
                 int folder, int nonempty)
{
    char v[512];
    if (json_get_string(json, key, v, sizeof v) != 1 || (nonempty && !v[0]))
        return;
    if (fit(dst, cap, v) != 0)
        return;
    if (folder)
        settings_norm_folder(dst);
}

void settings_read_obsidian(Settings *s, const char *root)
{
    size_t n = strlen(root) + 16;
    char *dir = xmalloc(n);
    snprintf(dir, n, "%s/.obsidian", root);
    struct stat st;
    s->obsidian = stat(dir, &st) == 0 && S_ISDIR(st.st_mode);
    free(dir);
    if (!s->obsidian)
        return;

    char *t;
    if ((t = read_obsidian_file(root, "daily-notes.json")) != NULL) {
        take(t, "folder", s->daily_folder, sizeof s->daily_folder, 1, 0);
        take(t, "format", s->daily_format, sizeof s->daily_format, 0, 1);
        take(t, "template", s->daily_template, sizeof s->daily_template, 1, 0);
        free(t);
    }
    if ((t = read_obsidian_file(root, "templates.json")) != NULL) {
        take(t, "folder", s->template_folder, sizeof s->template_folder, 1, 0);
        take(t, "dateFormat", s->date_format, sizeof s->date_format, 0, 1);
        take(t, "timeFormat", s->time_format, sizeof s->time_format, 0, 1);
        free(t);
    }
    if ((t = read_obsidian_file(root, "app.json")) != NULL) {
        char v[64];
        if (json_get_string(t, "newFileLocation", v, sizeof v) == 1)
            (void)parse_location(v, &s->new_location);
        take(t, "newFileFolderPath", s->new_folder, sizeof s->new_folder, 1, 0);
        take(t, "attachmentFolderPath", s->attachment_folder, sizeof s->attachment_folder, 0, 1);
        /* Obsidian's "Deleted files" option. "system" (the OS trash) is
         * treated like "local": the vault's .trash folder, which works on
         * every system and filesystem. */
        if (json_get_string(t, "trashOption", v, sizeof v) == 1)
            s->delete_permanent = strcmp(v, "none") == 0;
        if (json_get_string(t, "propertiesInDocument", v, sizeof v) == 1)
            s->props_mode = !strcmp(v, "hidden") ? PROPS_HIDDEN
                          : !strcmp(v, "source") ? PROPS_SOURCE : PROPS_VISIBLE;
        JsonValue doc;                  /* the editor's "Show line number" */
        if (json_parse(t, &doc) == 0) {
            const JsonValue *ln = json_object_get(&doc, "showLineNumber");
            if (ln && ln->type == JSON_BOOL)
                s->line_numbers = ln->boolean;
            const JsonValue *ig = json_object_get(&doc, "userIgnoreFilters");
            for (size_t k = 0; ig && ig->type == JSON_ARRAY && k < ig->len; k++)
                if (ig->items[k].type == JSON_STRING)   /* "Excluded files" */
                    set_key(s, "exclude", ig->items[k].str);
            const JsonValue *ml = json_object_get(&doc, "useMarkdownLinks");
            if (ml && ml->type == JSON_BOOL)   /* "Use [[Wikilinks]]" turned off */
                s->markdown_links = ml->boolean;
            json_value_free(&doc);
        }
        free(t);
    }
}
