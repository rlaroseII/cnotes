/*
 * The inventory's commands: import, status, inventory, fanout, backup,
 * backups, backup-diff (inventory.h has the parts they share with the UI).
 */
#define _POSIX_C_SOURCE 200809L
#include "cli.h"
#include "clip.h"
#include "hosts.h"
#include "inventory.h"
#include "evidence.h"
#include "json.h"
#include "machine.h"
#include "netcalc.h"
#include "ops.h"
#include "props.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* -------------------------------------------------------------- helpers */

static const char *prop1(const Note *n, const char *name)
{
    const Property *p = props_get(&n->props, name);
    return p && p->values.len ? p->values.items[0] : "";
}

/* The host's folder under the hosts folder ("" at its top). */
static void host_folder(const Note *n, const char *folder, char *out, size_t len)
{
    size_t fl = strlen(folder);
    const char *in = fl ? n->rel + fl + 1 : n->rel, *slash = strrchr(in, '/');
    snprintf(out, len, "%.*s", slash ? (int)(slash - in) : 0, in);
}

/* Where a host's backups are kept: its path under the hosts folder
 * ("lab/r1"), so two r1s in different folders keep apart. */
static void backup_key(const Note *n, const char *folder, char *out, size_t len)
{
    size_t fl = strlen(folder);
    snprintf(out, len, "%s", fl ? n->rel + fl + 1 : n->rel);
}

/* The hosts the arguments (argv[0..n)) pick, "all" when none; says which
 * picked nothing. */
static void pick(const Ctx *c, const Vault *v, int n, IdxVec *out)
{
    static char all_word[] = "all";
    char *all[] = { all_word };
    StrVec none = {0};
    if (n <= 0)
        inv_select(v, c->set->ssh_folder, all, 1, out, &none);
    else
        inv_select(v, c->set->ssh_folder, c->argv, (size_t)n, out, &none);
    for (size_t i = 0; i < none.len; i++)
        fprintf(stderr, "cnotes: '%s' is not a host, folder or #tag in %s/\n",
                none.items[i], c->set->ssh_folder);
    sv_free(&none);
}

static void now_stamp(char *iso, size_t n1, char *file, size_t n2)
{
    time_t now = cn_now();
    struct tm tm;
    localtime_r(&now, &tm);
    if (iso)
        strftime(iso, n1, "%Y-%m-%d %H:%M", &tm);
    if (file)
        strftime(file, n2, "%Y-%m-%d_%H%M%S", &tm);
}

/* dir/STAMP.txt; a second one in the same second (run twice at once, or from
 * a script) is STAMP_02.txt, and so on, so neither is lost and the newest
 * still sorts last. `old`: the versions there now. */
static void stamp_name(char *rel, size_t n, const char *dir, const char *file,
                       const StrVec *old)
{
    snprintf(rel, n, "%s/%s.txt", dir, file);
    for (int k = 2; k < 100; k++) {
        int taken = 0;
        for (size_t i = 0; i < old->len && !taken; i++) {
            const char *b = strrchr(old->items[i], '/');
            b = b ? b + 1 : old->items[i];
            taken = !strcmp(b, strrchr(rel, '/') + 1);
        }
        if (!taken)
            return;
        snprintf(rel, n, "%s/%s_%02d.txt", dir, file, k);
    }
}

static int write_note(const Vault *v, const char *rel, const char *text)
{
    char *path = ops_note_path(v->root, rel);
    int rc = write_file_atomic(path, text, strlen(text));
    if (rc)
        fprintf(stderr, "cnotes: cannot write %s\n", path);
    free(path);
    return rc;
}

/* The note as it is on disk now (not as loaded). */
static char *note_now(const Vault *v, size_t idx)
{
    char *path = ops_note_path(v->root, v->notes[idx].rel);
    char *t = read_file(path);
    free(path);
    return t ? t : xstrdup(v->notes[idx].text);
}

/* ------------------------------------------------------------------ import */

static int write_imports(const Ctx *c, const Vault *v, const ImportSet *set);

int cmd_import(const Ctx *c, const Vault *v)
{
    if (c->argc >= 1 && !strcmp(c->argv[0], "schema"))
        return cmd_import_schema(c, v);     /* a database's tables, as notes */
    int kind = c->argc >= 1 ? inv_import_kind(c->argv[0]) : -1;
    if (kind == IMPORT_NMAP && c->argc >= 2)     /* every fact, notes by address (cli_nmap.c) */
        return cmd_import_nmap(c, v, c->argc - 1, c->argv + 1);
    static const char *const TOOLS[] = { "masscan", "rustscan", "naabu", "nuclei", "httpx",
        "ffuf", "feroxbuster", "gobuster", "testssl", "nessus", "burp", "nikto", NULL };
    if (c->argc >= 2)
        for (size_t t = 0; TOOLS[t]; t++)
            if (!strcmp(c->argv[0], TOOLS[t]))
                return cmd_import_tool(c, v, TOOLS[t], c->argc - 1, c->argv + 1);
    if (kind < 0 || c->argc > 2 || (kind != IMPORT_SSH_CONFIG && c->argc != 2)) {
        fprintf(stderr, "usage: cnotes import ssh-config [FILE]\n"
                        "       cnotes import csv|ansible FILE\n"
                        "       cnotes import nmap|masscan|rustscan|naabu FILE...  (into the services)\n"
                        "       cnotes import nuclei|httpx|ffuf|testssl|nessus|burp|nikto FILE...\n"
                        "       cnotes import schema HOST\n"
                        "  (FILE - reads standard input)\n");
        return 2;
    }
    if (c->folder && !inv_folder_ok(c->folder)) {
        fprintf(stderr, "cnotes: --folder '%s' is not a folder name like lab or site1/core\n",
                c->folder);
        return 2;
    }
    char path[1024];
    if (c->argc == 2) {
        snprintf(path, sizeof path, "%s", c->argv[1]);
    } else {
        const char *home = getenv("HOME");
        snprintf(path, sizeof path, "%s/.ssh/config", home ? home : "");
    }
    char *text = NULL;
    if (!strcmp(path, "-")) {
        Buf in = {0};
        char chunk[4096];
        size_t got;
        while ((got = fread(chunk, 1, sizeof chunk, stdin)) > 0)
            buf_add(&in, chunk, got);
        text = in.s ? buf_take(&in) : xstrdup("");
    } else {
        text = read_file(path);
        if (!text && path[0] != '/') {      /* a file kept in the vault */
            int e = errno;
            Buf in = {0};
            buf_adds(&in, v->root);
            buf_adds(&in, "/");
            buf_adds(&in, path);
            text = read_file(in.s);
            buf_free(&in);
            if (!text)
                errno = e;
        }
    }
    if (!text) {
        fprintf(stderr, "cnotes: cannot read %s: %s\n", path, strerror(errno));
        return 1;
    }
    ImportSet set = {0};
    int bad = inv_import(kind, text, &set);
    free(text);
    for (size_t i = 0; i < set.problems.len; i++)
        fprintf(stderr, "cnotes: %s: %s\n", path, set.problems.items[i]);
    if (bad) {
        inv_import_free(&set);
        return 1;
    }
    int failed = write_imports(c, v, &set);
    inv_import_free(&set);
    return failed ? 1 : 0;
}

/* The set's hosts into notes: made, or with --update added to. Prints
 * what it did; returns how many failed. */
static int write_imports(const Ctx *c, const Vault *v, const ImportSet *set_in)
{
    const Settings *s = c->set;
    ImportSet set = *set_in;
    int made = 0, updated = 0, kept = 0, failed = 0;
    for (size_t i = 0; i < set.len; i++) {
        ImportHost *h = &set.items[i];
        const char *sub = c->folder ? c->folder : h->folder;
        char rel[800];
        snprintf(rel, sizeof rel, "%s%s%s%s%s", s->ssh_folder, s->ssh_folder[0] ? "/" : "",
                 sub, sub[0] ? "/" : "", h->name);
        if (!inv_name_ok(h->name)) {
            fprintf(stderr, "cnotes: '%s' is not usable as a note's name: skipped\n", h->name);
            failed++;
            continue;
        }
        long have = hosts_find(v, s->ssh_folder, h->name);
        if (have >= 0 && !c->update) {
            printf("kept     %s (it is there; --update adds what it lacks, --replace "
                   "changes what differs)\n",
                   v->notes[have].rel);
            kept++;
            continue;
        }
        if (have >= 0) {
            char *now = note_now(v, (size_t)have);
            StrVec changes = {0};
            if (c->replace) {               /* the values that differ, changed */
                char *r = inv_note_replace(now, h, &changes);
                free(now);
                now = r;
            }
            int added = 0;
            char *merged = inv_note_merge(now, h, &added);
            free(now);
            Buf what = {0};                 /* "model: a -> b; 1 added" */
            buf_add(&what, "", 0);
            for (size_t k = 0; k < changes.len; k++) {
                buf_adds(&what, k ? "; " : "");
                buf_adds(&what, changes.items[k]);
            }
            if (added) {
                char n[40];
                snprintf(n, sizeof n, "%s%d added", what.len ? "; " : "", added);
                buf_adds(&what, n);
            }
            if (!what.len) {
                printf("kept     %s (nothing new)\n", v->notes[have].rel);
                kept++;
            } else if (c->dry) {
                printf("would update %s (%s)\n", v->notes[have].rel, what.s);
                updated++;
            } else if (write_note(v, v->notes[have].rel, merged) == 0) {
                printf("updated  %s (%s)\n", v->notes[have].rel, what.s);
                updated++;
            } else {
                failed++;
            }
            buf_free(&what);
            sv_free(&changes);
            free(merged);
            continue;
        }
        char *note = inv_note_text(h);
        if (c->dry) {
            printf("would make %s\n", rel);
            made++;
        } else {
            char err[400];
            if (ops_create_note(v->root, rel, note, err, sizeof err) == 0) {
                printf("made     %s\n", rel);
                made++;
            } else {
                fprintf(stderr, "cnotes: %s\n", err);
                failed++;
            }
        }
        free(note);
    }
    printf("%s%d new, %d updated, %d already there%s%s\n", c->dry ? "(dry run) " : "", made,
           updated, kept, failed ? ", failed: " : "", failed ? "see above" : "");
    return failed;
}

/* ------------------------------------------------------------------ status */

static int default_port(int proto)
{
    return hosts_default_port(proto);
}

int cmd_status(const Ctx *c, const Vault *v)
{
    const Settings *s = c->set;
    IdxVec hosts = {0};
    pick(c, v, c->argc, &hosts);
    if (!hosts.len) {
        fprintf(stderr, "cnotes: no host notes to check (in %s/)\n", s->ssh_folder);
        iv_free(&hosts);
        return c->argc ? 1 : 0;
    }
    Probe *p = xmalloc(hosts.len * sizeof *p);
    for (size_t i = 0; i < hosts.len; i++) {
        const Note *n = &v->notes[hosts.items[i]];
        memset(&p[i], 0, sizeof p[i]);
        snprintf(p[i].name, sizeof p[i].name, "%s", n->title);
        HostSession hs;
        char err[400];
        if (hosts_session(n, n->title, &hs, err, sizeof err) != 0) {
            p[i].state = PROBE_NONAME;
            snprintf(p[i].why, sizeof p[i].why, "%.110s", err);
            continue;
        }
        if (hs.proto == PROTO_SERIAL || hs.proto == PROTO_SQLITE)
            continue;                       /* port 0: local */
        snprintf(p[i].host, sizeof p[i].host, "%s", hs.host);
        p[i].port = hs.port[0] ? atoi(hs.port) : default_port(hs.proto);
    }
    inv_probe(p, hosts.len, (c->timeout ? c->timeout : 3) * 1000);

    StrVec sn = {0}, st = {0};
    inv_seen_load(v->root, &sn, &st);
    long long now = (long long)cn_now();
    int down = 0;
    for (size_t i = 0; i < hosts.len; i++) {
        if (p[i].state == PROBE_UP || p[i].state == PROBE_CLOSED)
            inv_seen_set(&sn, &st, p[i].name, now);
        else if (p[i].state == PROBE_DOWN || p[i].state == PROBE_NONAME)
            down++;
    }
    inv_seen_save(v->root, &sn, &st);

    if (c->json)
        printf("[");
    for (size_t i = 0; i < hosts.len; i++) {
        const Probe *q = &p[i];
        long long seen = inv_seen_get(&sn, &st, q->name);
        if (c->json) {
            printf("%s{\"name\":", i ? "," : "");
            json_put_str(stdout, q->name);
            printf(",\"state\":\"%s\",\"ms\":%d,\"host\":", inv_probe_word(q->state), q->ms);
            json_put_str(stdout, q->host);
            printf(",\"port\":%d,\"seen\":%lld,\"why\":", q->port, seen);
            json_put_str(stdout, q->why);
            printf("}");
        } else if (c->tsv) {
            printf("%s\t%s\t%d\t%lld\t%s\n", q->name, inv_probe_word(q->state), q->ms, seen,
                   q->why);
        } else {
            char where[300] = "";
            if (q->port)
                snprintf(where, sizeof where, "%s:%d", q->host, q->port);
            char last[64] = "";
            if ((q->state == PROBE_DOWN || q->state == PROBE_NONAME) && seen) {
                time_t t = (time_t)seen;
                struct tm tm;
                localtime_r(&t, &tm);
                strftime(last, sizeof last, "last answered %Y-%m-%d %H:%M", &tm);
            }
            char ms[16] = "";
            if (q->state == PROBE_UP || q->state == PROBE_CLOSED)
                snprintf(ms, sizeof ms, "%d ms", q->ms);
            printf("%-8s %-24s %-28s %-8s %s%s%s\n", inv_probe_word(q->state), q->name, where,
                   ms, q->state == PROBE_CLOSED ? "(the host answers; the port is closed)"
                   : q->why, q->why[0] && last[0] ? "; " : "", last);
        }
    }
    if (c->json)
        printf("]\n");
    else if (!c->tsv) {
        size_t up = 0, local = 0;
        for (size_t i = 0; i < hosts.len; i++) {
            up += p[i].state == PROBE_UP || p[i].state == PROBE_CLOSED;
            local += p[i].state == PROBE_LOCAL;
        }
        printf("%zu of %zu answering", up, hosts.len - local);
        if (local)
            printf(" (and %zu local: serial consoles and database files, not checked)", local);
        printf("\n");
    }
    sv_free(&sn);
    sv_free(&st);
    free(p);
    iv_free(&hosts);
    return down ? 1 : 0;
}

/* --------------------------------------------------------------- inventory */

static const char *const COLS[] = { "name", "folder", "protocol", "host", "user", "port",
    "model", "vendor", "serial", "os", "site", "rack", "warranty", "backup", "snapshot", "cert",
    "tags", "last_connected", NULL };

/* A CSV field. One a spreadsheet would take for a formula (=, +, -, @ at
 * the start, and not a number) gets a ' first, which keeps it text; import
 * csv takes the ' off again. */
static void csv_field(const char *s)
{
    int guard = (s[0] == '=' || s[0] == '+' || s[0] == '-' || s[0] == '@') &&
                strspn(s, "0123456789.-") != strlen(s);
    if (guard || strpbrk(s, ",\"\n\r")) {
        putchar('"');
        if (guard)
            putchar('\'');
        for (const char *p = s; *p; p++) {
            if (*p == '"')
                putchar('"');
            putchar(*p);
        }
        putchar('"');
    } else {
        fputs(s, stdout);
    }
}

static void host_value(const Ctx *c, const Note *n, const char *col, char *out, size_t len)
{
    out[0] = '\0';
    if (!strcmp(col, "name")) {
        snprintf(out, len, "%s", n->title);
    } else if (!strcmp(col, "folder")) {
        host_folder(n, c->set->ssh_folder, out, len);
    } else if (!strcmp(col, "tags")) {
        size_t k = 0;
        for (size_t i = 0; i < n->tags.len && k + 1 < len; i++)
            k += (size_t)snprintf(out + k, len - k, "%s%s", i ? " " : "", n->tags.items[i]);
    } else if (!strcmp(col, "protocol")) {
        const char *pv = prop1(n, "protocol");
        snprintf(out, len, "%s", pv[0] ? pv : (prop1(n, "device")[0] ? "serial" : "ssh"));
    } else if (!strcmp(col, "host")) {
        const char *h = prop1(n, "host");
        snprintf(out, len, "%s", h[0] ? h : prop1(n, "device")[0] ? prop1(n, "device")
                 : prop1(n, "file"));
    } else {
        snprintf(out, len, "%s", prop1(n, col));
    }
}

int cmd_inventory(const Ctx *c, const Vault *v)
{
    IdxVec hosts = {0};
    pick(c, v, c->argc, &hosts);
    char val[600];
    if (c->csv) {
        for (size_t k = 0; COLS[k]; k++)
            printf("%s%s", k ? "," : "", COLS[k]);
        printf("\n");
        for (size_t i = 0; i < hosts.len; i++) {
            for (size_t k = 0; COLS[k]; k++) {
                if (k)
                    putchar(',');
                host_value(c, &v->notes[hosts.items[i]], COLS[k], val, sizeof val);
                csv_field(val);
            }
            putchar('\n');
        }
    } else if (c->json) {
        printf("[");
        for (size_t i = 0; i < hosts.len; i++) {
            printf("%s{", i ? "," : "");
            const Note *n = &v->notes[hosts.items[i]];
            for (size_t k = 0; COLS[k]; k++) {
                printf("%s\"%s\":", k ? "," : "", COLS[k]);
                if (!strcmp(COLS[k], "tags")) {     /* a list, as in --json elsewhere */
                    printf("[");
                    for (size_t t = 0; t < n->tags.len; t++) {
                        printf("%s", t ? "," : "");
                        json_put_str(stdout, n->tags.items[t]);
                    }
                    printf("]");
                    continue;
                }
                host_value(c, n, COLS[k], val, sizeof val);
                json_put_str(stdout, val);
            }
            printf(",\"note\":");
            json_put_str(stdout, v->notes[hosts.items[i]].rel);
            printf("}");
        }
        printf("]\n");
    } else {
        static const char *const show[] = { "name", "protocol", "host", "model", "os", "site",
                                            "serial", "warranty", NULL };
        static const int width[] = { 20, 7, 22, 18, 14, 12, 14, 10 };
        for (size_t k = 0; show[k]; k++)
            printf("%-*s ", width[k], show[k]);
        printf("\n");
        for (size_t i = 0; i < hosts.len; i++) {
            for (size_t k = 0; show[k]; k++) {
                host_value(c, &v->notes[hosts.items[i]], show[k], val, sizeof val);
                printf("%-*.*s ", width[k], width[k], val[0] ? val : "-");
            }
            printf("\n");
        }
        printf("%zu host%s\n", hosts.len, hosts.len == 1 ? "" : "s");
    }
    iv_free(&hosts);
    return 0;
}

/* ------------------------------------------------- running on many hosts */

typedef struct {
    size_t note;            /* vault index */
    StrVec argv;            /* what runs: ssh ... host command */
    Buf out;                /* stdout and stderr, as they came */
    int status;             /* exit status; -1 if it could not run, -2 timed out */
    double secs;
    pid_t pid;
    int fd;
    long long t0;
    int skip;               /* not run: why is in `out` */
    const Buf *script;      /* for its standard input, or NULL */
    size_t max;             /* bytes of output kept (0: 4 MB) */
} Job;

static long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int start_job(Job *j)
{
    int fd[2];
    if (pipe(fd) != 0)
        return -1;
    sv_push(&j->argv, NULL);
    pid_t pid = fork();
    if (pid == 0) {
        setpgid(0, 0);                      /* its own group: a timeout ends all of it */
        int null = j->script ? machine_script_fd(j->script) : open("/dev/null", O_RDONLY);
        if (null >= 0)
            dup2(null, 0);
        else
            close(0);
        dup2(fd[1], 1);
        dup2(fd[1], 2);
        close(fd[0]);
        close(fd[1]);
        execvp(j->argv.items[0], j->argv.items);
        fprintf(stderr, "could not run %s: %s\n", j->argv.items[0], strerror(errno));
        _exit(127);
    }
    j->argv.len--;
    close(fd[1]);
    if (pid < 0) {
        close(fd[0]);
        return -1;
    }
    fcntl(fd[0], F_SETFL, fcntl(fd[0], F_GETFL) | O_NONBLOCK);
    fcntl(fd[0], F_SETFD, FD_CLOEXEC);
    j->pid = pid;
    j->fd = fd[0];
    j->t0 = now_ms();
    return 0;
}

/* Runs the jobs, `jobs` at a time, each for up to `timeout` seconds. */
static void run_jobs(Job *js, size_t n, int jobs, int timeout)
{
    size_t next = 0, running = 0;
    for (;;) {
        while (running < (size_t)jobs && next < n) {
            Job *j = &js[next++];
            if (j->skip)
                continue;
            if (start_job(j) != 0) {
                j->status = -1;
                buf_adds(&j->out, "could not start\n");
                continue;
            }
            running++;
        }
        if (!running && next >= n)
            break;
        struct pollfd pf[64];
        size_t who[64], np = 0;
        for (size_t i = 0; i < n && np < 64; i++)
            if (js[i].pid > 0 && js[i].fd >= 0) {
                pf[np].fd = js[i].fd;
                pf[np].events = POLLIN;
                who[np++] = i;
            }
        int r = poll(pf, np, 200);
        if (r < 0 && errno != EINTR)
            break;
        long long t = now_ms();
        for (size_t k = 0; k < np; k++) {
            Job *j = &js[who[k]];
            if (pf[k].revents) {
                char chunk[8192];
                ssize_t got;
                while ((got = read(j->fd, chunk, sizeof chunk)) > 0)
                    if (j->out.len < (j->max ? j->max : 4 * 1024 * 1024))
                        buf_add(&j->out, chunk, (size_t)got);
                if (got == 0) {             /* its end: wait for it */
                    close(j->fd);
                    j->fd = -1;
                    int st = 0;
                    cn_waitpid(j->pid, &st);
                    j->status = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
                    j->secs = (double)(t - j->t0) / 1000.0;
                    j->pid = 0;
                    running--;
                    continue;
                }
            }
            if (t - j->t0 > (long long)timeout * 1000) {
                kill(-j->pid, SIGKILL);
                kill(j->pid, SIGKILL);
                int st;
                cn_waitpid(j->pid, &st);
                close(j->fd);
                j->fd = -1;
                j->pid = 0;
                j->status = -2;
                j->secs = timeout;
                running--;
            }
        }
    }
}

/* The ssh command for running `cmd` on a host, not interactively. NULL
 * with the reason in `why` if it is not an ssh host. */
void hosts_script(const Ctx *c, const Vault *v, HostScript *hs, size_t n, const Buf *script,
                  int jobs, int timeout)
{
    Job *js = xmalloc((n ? n : 1) * sizeof *js);
    memset(js, 0, (n ? n : 1) * sizeof *js);
    for (size_t i = 0; i < n; i++) {
        const Note *hn = &v->notes[hs[i].note];
        Machine m;
        char why[600];
        memset(&m, 0, sizeof m);
        js[i].fd = -1;
        js[i].script = script;
        js[i].max = (size_t)96 << 20;
        if (hosts_session(hn, hn->title, &m.hs, why, sizeof why) != 0) {
            js[i].skip = 1;
        } else if (m.hs.proto != PROTO_SSH || !(c->set->protocols & (1 << PROTO_SSH))) {
            snprintf(why, sizeof why, m.hs.proto != PROTO_SSH ? "a %s session: this needs ssh"
                                                              : "%s is turned off (protocols)",
                     hosts_proto_name(m.hs.proto));
            js[i].skip = 1;
        } else {
            m.hs.x11 = 0;
            machine_argv(c, &m, hs[i].sudo, 1, &js[i].argv);
        }
        if (js[i].skip)
            buf_adds(&js[i].out, why);
    }
    run_jobs(js, n, jobs, timeout);
    for (size_t i = 0; i < n; i++) {
        hs[i].out = js[i].out;
        hs[i].status = js[i].skip ? -1 : js[i].status;
        sv_free(&js[i].argv);
    }
    free(js);
}

static int job_argv(const Ctx *c, const Note *n, const char *cmd, StrVec *out, char *why,
                    size_t wl)
{
    HostSession hs;
    if (hosts_session(n, n->title, &hs, why, wl) != 0)
        return -1;
    if (hs.proto != PROTO_SSH) {
        snprintf(why, wl, "a %s session: fanout and backup use ssh",
                 hosts_proto_name(hs.proto));
        return -1;
    }
    if (!(c->set->protocols & (1 << PROTO_SSH))) {
        snprintf(why, wl, "ssh is turned off (protocols)");
        return -1;
    }
    hs.x11 = 0;
    StrVec args = {0};
    const char *prog = strrchr(c->set->ssh_command, '/');
    prog = prog ? prog + 1 : c->set->ssh_command;
    if (!strncmp(prog, "ssh", 3) && (!prog[3] || prog[3] == ' ')) {
        sv_push(&args, xstrdup("-o"));      /* never wait for a password */
        sv_push(&args, xstrdup("BatchMode=yes"));
        sv_push(&args, xstrdup("-T"));
    }
    hosts_session_args(&hs, &args);
    sv_push(&args, xstrdup(cmd));
    ssh_argv(c, &args, out);
    sv_free(&args);
    return 0;
}

/* Redacts per the settings; a copy either way. */
static char *redacted(const Settings *s, const char *text, int on)
{
    if (!on)
        return xstrdup(text);
    Redactor rd;
    char err[400];
    if (redactor_init(&rd, s->ssh_redact_builtin, s->ssh_redact, err, sizeof err) != 0)
        return xstrdup(text);
    size_t ol;
    char *r = redact(&rd, text, strlen(text), &ol);
    redactor_free(&rd);
    return r;
}

/* At most `max` lines of `s` (a copy), and how many more there were. */
static char *first_lines(const char *s, size_t max, size_t *more)
{
    size_t lines = 0;
    const char *p = s;
    *more = 0;
    while (*p && lines < max) {
        p += strcspn(p, "\n");
        if (*p)
            p++;
        lines++;
    }
    for (const char *q = p; *q; q++)
        *more += *q == '\n';
    if (*p && p[strlen(p) - 1] != '\n')
        (*more)++;
    return xstrndup(s, (size_t)(p - s));
}

int cmd_fanout(const Ctx *c, const Vault *v)
{
    int nsel = c->dashdash >= 0 ? c->dashdash : c->argc;
    Buf cmd = {0};
    if (c->command)
        buf_adds(&cmd, c->command);
    for (int i = nsel; c->dashdash >= 0 && i < c->argc; i++) {
        if (cmd.len)
            buf_adds(&cmd, " ");
        buf_adds(&cmd, c->argv[i]);
    }
    if (!cmd.len || nsel == 0) {
        fprintf(stderr, "usage: cnotes fanout HOSTS -- COMMAND\n"
                        "  HOSTS: all, a folder under %s/, #tag or names\n"
                        "  e.g.   cnotes fanout lab #web -- uptime\n", c->set->ssh_folder);
        buf_free(&cmd);
        return 2;
    }
    IdxVec hosts = {0};
    pick(c, v, nsel, &hosts);
    Job *js = xmalloc((hosts.len + 1) * sizeof *js);
    memset(js, 0, (hosts.len + 1) * sizeof *js);
    for (size_t i = 0; i < hosts.len; i++) {
        Job *j = &js[i];
        j->note = hosts.items[i];
        j->fd = -1;
        char why[400];
        if (job_argv(c, &v->notes[j->note], cmd.s, &j->argv, why, sizeof why) != 0) {
            j->skip = 1;
            buf_adds(&j->out, why);
        }
    }
    if (c->dry) {
        for (size_t i = 0; i < hosts.len; i++) {
            printf("%s:", v->notes[js[i].note].title);
            if (js[i].skip) {
                printf(" skipped: %s\n", js[i].out.s);
                continue;
            }
            for (size_t k = 0; k < js[i].argv.len; k++) {
                Buf q = {0};
                hosts_shell_quote(&q, js[i].argv.items[k]);
                printf(" %s", q.s);
                buf_free(&q);
            }
            printf("\n");
        }
    } else {
        run_jobs(js, hosts.len, c->jobs > 0 ? c->jobs : 8, c->timeout ? c->timeout : 60);
    }
    char when[32];
    now_stamp(when, sizeof when, NULL, 0);
    int bad = 0, ok = 0;
    for (size_t i = 0; i < hosts.len && !c->dry; i++) {
        Job *j = &js[i];
        const Note *n = &v->notes[j->note];
        char state[64];
        if (j->skip)
            snprintf(state, sizeof state, "skipped");
        else if (j->status == -2)
            snprintf(state, sizeof state, "timed out after %d s", c->timeout ? c->timeout : 60);
        else if (j->status == 255)
            snprintf(state, sizeof state, "ssh failed (255)");
        else
            snprintf(state, sizeof state, "exit %d, %.1f s", j->status, j->secs);
        int good = !j->skip && j->status == 0;
        ok += good;
        bad += !good;
        printf("== %s (%s)\n", n->title, state);
        const char *o = j->out.s ? j->out.s : "";
        fputs(o, stdout);
        if (*o && o[strlen(o) - 1] != '\n')
            putchar('\n');
        if (c->no_note || j->skip)
            continue;
        char *clean = redacted(c->set, o, 1);
        size_t more;
        char *shown = first_lines(clean, 400, &more);
        Buf body = {0};
        buf_adds(&body, shown[0] ? shown : "(no output)\n");
        if (more) {
            char m[64];
            snprintf(m, sizeof m, "(%zu more lines)\n", more);
            buf_adds(&body, m);
        }
        Buf head = {0};
        buf_adds(&head, when);
        buf_adds(&head, ": ran `");
        buf_adds(&head, cmd.s);
        buf_adds(&head, "` (");
        buf_adds(&head, state);
        buf_adds(&head, ")");
        char *now = note_now(v, j->note);
        char *with = hosts_add_visit(now, head.s, NULL);
        char *done = hosts_add_block(with, body.s);
        write_note(v, n->rel, done);
        free(now);
        free(with);
        free(done);
        buf_free(&head);
        buf_free(&body);
        free(shown);
        free(clean);
    }
    if (!c->dry)
        printf("%d of %zu ran cleanly%s\n", ok, hosts.len,
               c->no_note ? "" : "; the output is in each host's note");
    for (size_t i = 0; i < hosts.len; i++) {
        sv_free(&js[i].argv);
        buf_free(&js[i].out);
    }
    free(js);
    iv_free(&hosts);
    buf_free(&cmd);
    return bad ? 1 : 0;
}

/* ----------------------------------------------------------------- backup */

/* `line` first under "## HEADING" (made at the end if there is none):
 * "- 2026-12-03 14:00: +3 -1, [[path|2026-12-03_140000]]", newest first. */
static char *note_section_line(const char *text, const char *heading, const char *line)
{
    Buf hd = {0};
    buf_adds(&hd, "\n## ");
    buf_adds(&hd, heading);
    buf_adds(&hd, "\n");
    const char *h = strstr(text, hd.s);
    Buf b = {0};
    if (h) {
        const char *after = h + hd.len;
        while (*after == '\n')
            after++;
        buf_add(&b, text, (size_t)(h - text));
        buf_adds(&b, hd.s);
        buf_adds(&b, "\n");
        buf_adds(&b, line);
        buf_adds(&b, after);
    } else {
        buf_adds(&b, text);
        if (b.len && b.s[b.len - 1] != '\n')
            buf_adds(&b, "\n");
        buf_adds(&b, hd.s);
        buf_adds(&b, "\n");
        buf_adds(&b, line);
    }
    buf_free(&hd);
    return buf_take(&b);
}

int cmd_backup(const Ctx *c, const Vault *v)
{
    const Settings *s = c->set;
    IdxVec hosts = {0};
    pick(c, v, c->argc, &hosts);
    Job *js = xmalloc((hosts.len + 1) * sizeof *js);
    memset(js, 0, (hosts.len + 1) * sizeof *js);
    size_t usable = 0;
    for (size_t i = 0; i < hosts.len; i++) {
        Job *j = &js[i];
        j->note = hosts.items[i];
        j->fd = -1;
        const Note *n = &v->notes[j->note];
        Buf scratch = {0};
        const char *prof = prop1(n, "backup");
        const char *cmd = c->command ? c->command : inv_profile_command(s->backup_profiles,
                                                                         prof, &scratch);
        char why[400];
        if (!cmd) {
            j->skip = 1;
            if (prof[0])
                snprintf(why, sizeof why, "no backup profile '%s' (built in: ios, iosxe, "
                         "nxos, eos, asa, aruba, junos, fortios, mikrotik; or backup_profile "
                         "in the settings)", prof);
            else
                snprintf(why, sizeof why, "no backup profile: add backup: ios (or another) "
                         "to its note");
            buf_adds(&j->out, why);
        } else if (job_argv(c, n, cmd, &j->argv, why, sizeof why) != 0) {
            j->skip = 1;
            buf_adds(&j->out, why);
        } else {
            usable++;
        }
        buf_free(&scratch);
    }
    if (!hosts.len)
        fprintf(stderr, "cnotes: no host notes to back up (in %s/)\n", s->ssh_folder);
    if (c->dry) {
        for (size_t i = 0; i < hosts.len; i++) {
            printf("%s:", v->notes[js[i].note].title);
            if (js[i].skip)
                printf(" skipped: %s", js[i].out.s);
            for (size_t k = 0; k < js[i].argv.len; k++) {
                Buf q = {0};
                hosts_shell_quote(&q, js[i].argv.items[k]);
                printf(" %s", q.s);
                buf_free(&q);
            }
            printf("\n");
        }
    } else {
        run_jobs(js, hosts.len, c->jobs > 0 ? c->jobs : 8, c->timeout ? c->timeout : 120);
    }
    char when[32], file[32];
    now_stamp(when, sizeof when, file, sizeof file);
    int changed = 0, same = 0, failed = 0, skipped = 0;
    for (size_t i = 0; i < hosts.len && !c->dry; i++) {
        Job *j = &js[i];
        const Note *n = &v->notes[j->note];
        if (j->skip) {
            int everything = !c->argc;
            for (int a = 0; a < c->argc; a++)
                everything |= !strcmp(c->argv[a], "all");
            if (!everything)                /* chosen: say why; "all": quietly */
                printf("skipped  %s: %s\n", n->title, j->out.s);
            skipped++;
            continue;
        }
        if (j->status != 0 || !j->out.len) {
            const char *o = j->out.s ? j->out.s : "";
            printf("failed   %s: %s%.*s\n", n->title,
                   j->status == -2 ? "timed out; " :
                   j->status == 255 && strncmp(o, "ssh:", 4) ? "ssh: " : "",
                   (int)strcspn(o, "\n"), o[0] ? o : "no output");
            failed++;
            continue;
        }
        char *clean = inv_backup_clean(j->out.s);
        char *keep = redacted(s, clean, s->backup_redact);
        free(clean);
        StrVec old = {0};
        char key[600];
        backup_key(n, s->ssh_folder, key, sizeof key);
        inv_backups(v->root, s->ssh_folder, key, &old);
        char *prev = NULL;
        if (old.len) {
            Buf pp = {0};
            buf_adds(&pp, v->root);
            buf_adds(&pp, "/");
            buf_adds(&pp, old.items[old.len - 1]);
            prev = read_file(pp.s);
            buf_free(&pp);
        }
        if (prev && !strcmp(prev, keep)) {
            printf("same     %s\n", n->title);
            same++;
        } else {
            char dir[700], rel[800];
            inv_backup_dir(s->ssh_folder, key, dir, sizeof dir);
            stamp_name(rel, sizeof rel, dir, file, &old);
            Buf path = {0};
            buf_adds(&path, v->root);
            buf_adds(&path, "/");
            buf_adds(&path, rel);
            cn_mkdir_parents(path.s);
            if (write_file_atomic(path.s, keep, strlen(keep)) != 0) {
                printf("failed   %s: cannot write %s\n", n->title, path.s);
                failed++;
            } else {
                int add = 0, rem = 0;
                char *d = prev ? inv_diff(prev, keep, "a", "b", 0, &add, &rem) : NULL;
                free(d);
                char what[80];
                if (prev)
                    snprintf(what, sizeof what, "changed: +%d -%d lines", add, rem);
                else
                    snprintf(what, sizeof what, "first backup");
                printf("%-8s %s (%s)\n", prev ? "changed" : "kept", n->title, what);
                Buf line = {0};
                buf_adds(&line, "- ");
                buf_adds(&line, when);
                buf_adds(&line, ": ");
                buf_adds(&line, what);
                buf_adds(&line, ", [[");
                buf_adds(&line, rel);
                buf_adds(&line, "|");
                buf_adds(&line, file);
                buf_adds(&line, "]]\n");
                char *now = note_now(v, j->note);
                char *with = note_section_line(now, "Config backups", line.s);
                write_note(v, n->rel, with);
                free(now);
                free(with);
                buf_free(&line);
                changed++;
            }
            buf_free(&path);
        }
        free(prev);
        free(keep);
        sv_free(&old);
    }
    if (!c->dry)
        printf("%d changed or new, %d the same, %d failed%s\n", changed, same, failed,
               skipped ? "; hosts without a backup profile left out" : "");
    for (size_t i = 0; i < hosts.len; i++) {
        sv_free(&js[i].argv);
        buf_free(&js[i].out);
    }
    free(js);
    iv_free(&hosts);
    (void)usable;
    return failed ? 1 : 0;
}

static long host_or_fail(const Ctx *c, const Vault *v, const char *usage)
{
    if (c->argc < 1) {
        fprintf(stderr, "%s", usage);
        return -1;
    }
    long idx = -1;
    if (strchr(c->argv[0], '/')) {          /* lab/r1: that one, of two r1s */
        char rel[700];
        snprintf(rel, sizeof rel, "%s%s%s", c->set->ssh_folder,
                 c->set->ssh_folder[0] ? "/" : "", c->argv[0]);
        idx = vault_find_rel(v, rel);
    } else {
        idx = hosts_find(v, c->set->ssh_folder, c->argv[0]);
    }
    if (idx < 0) {
        fprintf(stderr, "cnotes: no host note '%s' in %s/\n", c->argv[0], c->set->ssh_folder);
        return -1;
    }
    return idx;
}

/* A kept version's date and time, from its file name ("..._2026-12-03_221502.txt"):
 * "2026-12-03 22:15", or "" if it has none. */
static void version_when(const char *path, char *out, size_t n)
{
    const char *b = strrchr(path, '/');
    b = b ? b + 1 : path;
    int y, mo, d, h, mi, sec;
    out[0] = '\0';
    if (sscanf(b, "%4d-%2d-%2d_%2d%2d%2d", &y, &mo, &d, &h, &mi, &sec) == 6) {
        char tmp[64];
        snprintf(tmp, sizeof tmp, "%04d-%02d-%02d %02d:%02d", y % 10000, mo % 100, d % 100,
                 h % 100, mi % 100);
        if (strlen(tmp) < n)
            memcpy(out, tmp, strlen(tmp) + 1);
    }
}

/* backups HOSTS: for each host with a backup profile, how many versions
 * are kept, the first and the latest. */
static int backups_summary(const Ctx *c, const Vault *v)
{
    IdxVec hosts = {0};
    pick(c, v, c->argc, &hosts);
    if (c->json)
        printf("[");
    size_t shown = 0;
    for (size_t i = 0; i < hosts.len; i++) {
        const Note *n = &v->notes[hosts.items[i]];
        const char *prof = prop1(n, "backup");
        if (!prof[0])
            continue;
        StrVec b = {0};
        char key[600], first[20] = "", last[20] = "";
        backup_key(n, c->set->ssh_folder, key, sizeof key);
        inv_backups(v->root, c->set->ssh_folder, key, &b);
        if (b.len) {
            version_when(b.items[0], first, sizeof first);
            version_when(b.items[b.len - 1], last, sizeof last);
        }
        if (c->json) {
            printf("%s{\"name\":", shown ? "," : "");
            json_put_str(stdout, n->title);
            printf(",\"profile\":");
            json_put_str(stdout, prof);
            printf(",\"versions\":%zu,\"first\":", b.len);
            if (first[0])
                json_put_str(stdout, first);
            else
                printf("null");
            printf(",\"latest\":");
            if (last[0])
                json_put_str(stdout, last);
            else
                printf("null");
            printf(",\"note\":");
            json_put_str(stdout, n->rel);
            printf("}");
        } else {
            if (!shown)
                printf("%-20s %-10s %8s  %-16s  %s\n", "name", "profile", "versions", "latest",
                       "first");
            printf("%-20s %-10s %8zu  %-16s  %s\n", n->title, prof, b.len,
                   last[0] ? last : "(none yet)", first);
        }
        shown++;
        sv_free(&b);
    }
    if (c->json)
        printf("]\n");
    else if (!shown)
        printf("no hosts with a backup profile there (add backup: ios, or another, to a "
               "host's note)\n");
    iv_free(&hosts);
    return 0;
}

int cmd_backups(const Ctx *c, const Vault *v)
{
    long idx = -1;                          /* one host: its versions; else a summary */
    if (c->argc == 1 && c->argv[0][0] != '#' && strcmp(c->argv[0], "all")) {
        if (strchr(c->argv[0], '/')) {
            char rel[700];
            snprintf(rel, sizeof rel, "%s%s%s", c->set->ssh_folder,
                     c->set->ssh_folder[0] ? "/" : "", c->argv[0]);
            idx = vault_find_rel(v, rel);
        } else {
            idx = hosts_find(v, c->set->ssh_folder, c->argv[0]);
        }
    }
    if (idx < 0)
        return backups_summary(c, v);
    StrVec b = {0};
    char key[600];
    backup_key(&v->notes[idx], c->set->ssh_folder, key, sizeof key);
    inv_backups(v->root, c->set->ssh_folder, key, &b);
    if (!b.len && !c->json)
        printf("no backups of %s yet (cnotes backup %s)\n", v->notes[idx].title,
               v->notes[idx].title);
    if (c->json)
        printf("[");
    for (size_t i = b.len; i > 0; i--) {
        Buf path = {0};
        buf_adds(&path, v->root);
        buf_adds(&path, "/");
        buf_adds(&path, b.items[i - 1]);
        struct stat st;
        long long size = stat(path.s, &st) == 0 ? (long long)st.st_size : 0;
        if (c->json) {
            char when[20];
            version_when(b.items[i - 1], when, sizeof when);
            printf("%s{\"n\":%zu,\"when\":", i < b.len ? "," : "", b.len - i + 1);
            json_put_str(stdout, when);
            printf(",\"file\":");
            json_put_str(stdout, b.items[i - 1]);
            printf(",\"bytes\":%lld}", size);
        } else {
            printf("%2zu  %s  %lld bytes\n", b.len - i + 1, b.items[i - 1], size);
        }
        buf_free(&path);
    }
    if (c->json)
        printf("]\n");
    sv_free(&b);
    return 0;
}

/* "1" is the newest, "2" the one before; or a file's date part. */
static int diff_versions(const Ctx *c, const Vault *v, long idx, const StrVec *bv, int at,
                         const char *what, const char *lister);

static long which_backup(const StrVec *b, const char *arg)
{
    char *end = NULL;
    long n = strtol(arg, &end, 10);
    if (end && !*end && n >= 1 && (size_t)n <= b->len)
        return (long)b->len - n;
    for (size_t i = 0; i < b->len; i++)
        if (strstr(b->items[i], arg))
            return (long)i;
    return -1;
}

int cmd_backup_diff(const Ctx *c, const Vault *v)
{
    long idx = host_or_fail(c, v, "usage: cnotes backup-diff HOST [OLD [NEW]]\n"
                                  "  OLD, NEW: 1 the newest, 2 the one before, ... or a date\n");
    if (idx < 0)
        return 2;
    StrVec b = {0};
    char key[600];
    backup_key(&v->notes[idx], c->set->ssh_folder, key, sizeof key);
    inv_backups(v->root, c->set->ssh_folder, key, &b);
    int rc = diff_versions(c, v, idx, &b, 1, "backup", "backups");
    sv_free(&b);
    return rc;
}

/* The diff between two kept versions: argv[at] and argv[at + 1] if given
 * (1 the newest, 2 the one before, or part of a date), else the last two. */
static int diff_versions(const Ctx *c, const Vault *v, long idx, const StrVec *bv, int at,
                         const char *what, const char *lister)
{
    const StrVec b = *bv;
    if (b.len < 2 && c->argc < at + 2) {
        printf("%s has %zu %s%s: nothing to compare yet\n", v->notes[idx].title, b.len, what,
               b.len == 1 ? "" : "s");
        return 0;
    }
    long oi = c->argc > at ? which_backup(&b, c->argv[at]) : (long)b.len - 2;
    long ni = c->argc > at + 1 ? which_backup(&b, c->argv[at + 1]) : (long)b.len - 1;
    if (oi < 0 || ni < 0) {
        fprintf(stderr, "cnotes: no such %s (cnotes %s %s lists them)\n", what, lister,
                v->notes[idx].title);
        return 2;
    }
    char *texts[2] = { NULL, NULL };
    for (int k = 0; k < 2; k++) {
        Buf p = {0};
        buf_adds(&p, v->root);
        buf_adds(&p, "/");
        buf_adds(&p, b.items[k ? ni : oi]);
        texts[k] = read_file(p.s);
        if (!texts[k])
            texts[k] = xstrdup("");
        buf_free(&p);
    }
    int add = 0, rem = 0;
    char *d = inv_diff(texts[0], texts[1], b.items[oi], b.items[ni], 3, &add, &rem);
    if (!d[0])
        printf("no difference between %s and %s\n", b.items[oi], b.items[ni]);
    else
        fputs(d, stdout);
    free(d);
    free(texts[0]);
    free(texts[1]);
    return 0;
}

/* -------------------------------------------------------------------- scan */

#define SCAN_MAX 65536      /* addresses: a /16 at most */
#define SCAN_PORTS 32
#define SCAN_BATCH 2048     /* probes at a time */

static const char *port_service(int port)
{
    switch (port) {
    case 21: return "ftp";
    case 22: return "ssh";
    case 23: return "telnet";
    case 25: return "smtp";
    case 53: return "dns";
    case 80: return "http";
    case 443: return "https";
    case 445: return "smb";
    case 1433: return "mssql";
    case 3306: return "mysql";
    case 3389: return "rdp";
    case 5432: return "postgres";
    case 6379: return "redis";
    case 27017: return "mongo";
    case 8080: return "http-alt";
    case 8443: return "https-alt";
    }
    return port >= 5900 && port <= 5909 ? "vnc" : "";
}

/* The session a port means, for --add: ssh, telnet, rdp, vnc, a database's,
 * or NULL. */
static const char *port_session(int port)
{
    const char *s = port_service(port);
    int p = *s ? hosts_proto_parse(s) : -1;
    return p >= 0 && p != PROTO_SERIAL && p != PROTO_SQLITE ? s : NULL;
}

static int parse_ports(const char *list, int *ports)
{
    int n = 0;
    for (const char *p = list; *p; ) {
        char *end;
        long v = strtol(p, &end, 10);
        if (end == p || v < 1 || v > 65535 || n >= SCAN_PORTS)
            return -1;
        int dup = 0;
        for (int k = 0; k < n; k++)
            dup |= ports[k] == (int)v;
        if (!dup)
            ports[n++] = (int)v;
        p = end;
        if (*p == ',')
            p++;
        else if (*p)
            return -1;
    }
    return n;
}

typedef struct {
    char addr[48];
    char name[256];
    int alive;
    int open[SCAN_PORTS];
    int nopen;
} ScanHost;

int cmd_scan(const Ctx *c, const Vault *v)
{
    if (c->argc != 1) {
        fprintf(stderr, "cnotes scan NET/PREFIX [--ports 22,23,3389,5900] [--names] [--add "
                        "[--folder F]]\n  cnotes scan 10.20.0.0/24\n");
        return 2;
    }
    NetRange r;
    char err[300];
    if (net_parse(c->argv[0], NULL, &r, err, sizeof err) != 0) {
        fprintf(stderr, "cnotes scan: %s\n", err);
        return 2;
    }
    if (r.v6) {
        fprintf(stderr, "cnotes scan: an IPv6 network is too big to sweep; give a host's "
                        "address to cnotes status instead\n");
        return 2;
    }
    if (32 - r.prefix > 16) {
        fprintf(stderr, "cnotes scan: /%d is %llu addresses; a /16 (65536) at most\n", r.prefix,
                1ULL << (32 - r.prefix));
        return 2;
    }
    if (c->folder && !inv_folder_ok(c->folder)) {
        fprintf(stderr, "cnotes: --folder '%s' is not a folder name like lab or site1/core\n",
                c->folder);
        return 2;
    }
    int ports[SCAN_PORTS];
    int np = parse_ports(c->ports ? c->ports : "22,23,80,443,3389,5900", ports);
    if (np < 1) {
        fprintf(stderr, "cnotes scan: --ports is a list of up to %d port numbers: 22,443,3389\n",
                SCAN_PORTS);
        return 2;
    }
    uint32_t first = (uint32_t)r.net[0] << 24 | (uint32_t)r.net[1] << 16 |
                     (uint32_t)r.net[2] << 8 | r.net[3];
    uint32_t count = 1u << (32 - r.prefix);
    if (r.prefix <= 30) {                   /* not the network or the broadcast */
        first++;
        count -= 2;
    }
    ScanHost *hs = xmalloc(count * sizeof *hs);
    memset(hs, 0, count * sizeof *hs);
    for (uint32_t i = 0; i < count; i++) {
        uint32_t a = first + i;
        snprintf(hs[i].addr, sizeof hs[i].addr, "%u.%u.%u.%u", a >> 24, a >> 16 & 255,
                 a >> 8 & 255, a & 255);
    }
    int timeout = c->timeout ? c->timeout * 1000 : 1000;
    if (!c->json)
        fprintf(stderr, "checking %u address%s on %d port%s...\n", count, count == 1 ? "" : "es",
                np, np == 1 ? "" : "s");
    size_t total = (size_t)count * (size_t)np;
    Probe *pr = xmalloc(SCAN_BATCH * sizeof *pr);
    for (size_t at = 0; at < total; at += SCAN_BATCH) {
        size_t n = total - at < SCAN_BATCH ? total - at : SCAN_BATCH;
        memset(pr, 0, n * sizeof *pr);
        for (size_t k = 0; k < n; k++) {
            size_t idx = at + k;
            ScanHost *h = &hs[idx / (size_t)np];
            snprintf(pr[k].name, sizeof pr[k].name, "%s", h->addr);
            snprintf(pr[k].host, sizeof pr[k].host, "%s", h->addr);
            pr[k].port = ports[idx % (size_t)np];
        }
        inv_probe(pr, n, timeout);
        for (size_t k = 0; k < n; k++) {
            ScanHost *h = &hs[(at + k) / (size_t)np];
            if (pr[k].state == PROBE_UP || pr[k].state == PROBE_CLOSED)
                h->alive = 1;               /* (refused: something is there) */
            if (pr[k].state == PROBE_UP && h->nopen < SCAN_PORTS)
                h->open[h->nopen++] = pr[k].port;
        }
    }
    free(pr);
    int alive = 0, withopen = 0;
    ImportSet set = {0};
    if (c->json)
        printf("[");
    for (uint32_t i = 0; i < count; i++) {
        ScanHost *h = &hs[i];
        if (!h->alive)
            continue;
        if (c->names) {                     /* its name, if the DNS knows it */
            struct sockaddr_in sa;
            memset(&sa, 0, sizeof sa);
            sa.sin_family = AF_INET;
            inet_pton(AF_INET, h->addr, &sa.sin_addr);
            if (getnameinfo((struct sockaddr *)&sa, sizeof sa, h->name, sizeof h->name, NULL,
                            0, NI_NAMEREQD) != 0)
                h->name[0] = '\0';
            for (char *q = h->name; *q; q++)    /* (printable, whatever the DNS says) */
                if ((unsigned char)*q < 0x21 || *q == 0x7f)
                    *q = '?';
        }
        if (c->json) {
            printf("%s{\"address\":", alive ? "," : "");
            json_put_str(stdout, h->addr);
            printf(",\"name\":");
            if (h->name[0])
                json_put_str(stdout, h->name);
            else
                printf("null");
            printf(",\"open\":[");
            for (int k = 0; k < h->nopen; k++)
                printf("%s{\"port\":%d,\"service\":\"%s\"}", k ? "," : "", h->open[k],
                       port_service(h->open[k]));
            printf("]}");
        } else {
            Buf line = {0};
            for (int k = 0; k < h->nopen; k++) {
                char one[40];
                const char *sv = port_service(h->open[k]);
                snprintf(one, sizeof one, "%s%s%s%d", k ? ", " : "", sv, sv[0] ? " " : "",
                         h->open[k]);
                buf_adds(&line, one);
            }
            printf("%-16s %-28s %s\n", h->addr, h->name[0] ? h->name : "",
                   line.s ? line.s : "(answers; none of those ports open)");
            buf_free(&line);
        }
        alive++;
        withopen += h->nopen > 0;
        const char *proto = NULL;
        int pport = 0;
        for (int k = 0; k < h->nopen; k++) {  /* (a way in before a database) */
            const char *ps = port_session(h->open[k]);
            if (ps && (!proto || hosts_proto_parse(ps) < hosts_proto_parse(proto))) {
                proto = ps;
                pport = h->open[k];
            }
        }
        if (c->add && proto) {
            const char *nm = h->name[0] && inv_name_ok(h->name) ? h->name : h->addr;
            ImportHost *ih = inv_add_host(&set, nm);
            snprintf(ih->folder, sizeof ih->folder, "%s", c->folder ? c->folder : "scan");
            inv_set(ih, "protocol", proto);
            inv_set(ih, "host", h->addr);
            int dflt = hosts_default_port(hosts_proto_parse(proto));
            if (pport != dflt) {
                char pp[12];
                snprintf(pp, sizeof pp, "%d", pport);
                inv_set(ih, "port", pp);
            }
        }
    }
    if (c->json) {
        printf("]\n");
    } else {
        printf("%d of %u answer, %d with one of those ports open\n", alive, count, withopen);
        if (alive && !c->add)
            printf("(--add makes a host note for each with ssh, telnet, rdp or vnc open)\n");
    }
    int failed = 0;
    if (c->add && !c->json) {
        if (set.len)
            failed = write_imports(c, v, &set);
        else
            printf("nothing to add: no ssh, telnet, rdp or vnc open\n");
    }
    inv_import_free(&set);
    free(hs);
    if (!c->json) {
        char logcmd[200];
        snprintf(logcmd, sizeof logcmd, "scan %.100s", c->argv[0]);
        ev_log(c->root, logcmd, 0, -1, "");
    }
    return failed ? 1 : 0;
}

/* --------------------------------------------------------------- snapshot */

/* The snapshot names a host's note gives (snapshot: disk, routes). */
static void snapshot_names(const Note *n, StrVec *out)
{
    const Property *p = props_get(&n->props, "snapshot");
    if (!p)
        p = props_get(&n->props, "snapshots");
    for (size_t i = 0; p && i < p->values.len; i++) {
        const char *s = p->values.items[i];
        while (*s) {
            size_t l = strcspn(s, ", ");
            if (l) {
                char *w = xstrndup(s, l);
                int dup = 0;
                for (size_t k = 0; k < out->len; k++)
                    dup |= !strcmp(out->items[k], w);
                if (!dup)
                    sv_push(out, w);
                else
                    free(w);
            }
            s += l;
            while (*s == ',' || *s == ' ')
                s++;
        }
    }
}

int cmd_snapshot(const Ctx *c, const Vault *v)
{
    const Settings *s = c->set;
    IdxVec hosts = {0};
    pick(c, v, c->argc, &hosts);
    int everything = !c->argc;
    for (int a = 0; a < c->argc; a++)
        everything |= !strcmp(c->argv[a], "all");
    size_t cap = 16, nj = 0;
    Job *js = xmalloc(cap * sizeof *js);
    StrVec jname = {0};
    int skipped = 0;
    for (size_t i = 0; i < hosts.len; i++) {
        const Note *n = &v->notes[hosts.items[i]];
        StrVec names = {0};
        snapshot_names(n, &names);
        if (!names.len) {
            if (!everything)
                printf("skipped  %s: no snapshots: add snapshot: disk, routes (or another) "
                       "to its note\n", n->title);
            skipped++;
        }
        for (size_t k = 0; k < names.len; k++) {
            if (nj == cap) {
                cap *= 2;
                js = xrealloc(js, cap * sizeof *js);
            }
            Job *j = &js[nj++];
            memset(j, 0, sizeof *j);
            j->note = hosts.items[i];
            j->fd = -1;
            sv_push(&jname, xstrdup(names.items[k]));
            Buf scratch = {0};
            char why[400];
            int dbr = inv_snapshot_name_ok(names.items[k])
                      ? db_snapshot_argv(n, names.items[k], v->root, &j->argv, why, sizeof why)
                      : 1;
            if (dbr <= 0) {                 /* a database's: its client, here */
                if (dbr < 0) {
                    j->skip = 1;
                    buf_adds(&j->out, why);
                }
                continue;
            }
            const char *cmd = inv_snapshot_name_ok(names.items[k])
                              ? inv_snapshot_command(s->snapshot_profiles, names.items[k],
                                                     &scratch) : NULL;
            if (!cmd) {
                j->skip = 1;
                snprintf(why, sizeof why, "no snapshot '%s' (built in: disk, routes, listening, "
                         "mounts, packages-rpm, packages-deb, ios-routes, ios-interfaces, "
                         "ios-neighbors; or snapshot_profile in the settings)", names.items[k]);
                buf_adds(&j->out, why);
            } else if (job_argv(c, n, cmd, &j->argv, why, sizeof why) != 0) {
                j->skip = 1;
                buf_adds(&j->out, why);
            }
            buf_free(&scratch);
        }
        sv_free(&names);
    }
    if (!hosts.len)
        fprintf(stderr, "cnotes: no host notes to take snapshots of (in %s/)\n", s->ssh_folder);
    if (c->dry) {
        for (size_t i = 0; i < nj; i++) {
            printf("%s %s:", v->notes[js[i].note].title, jname.items[i]);
            if (js[i].skip)
                printf(" skipped: %s", js[i].out.s);
            for (size_t k = 0; k < js[i].argv.len; k++) {
                Buf q = {0};
                hosts_shell_quote(&q, js[i].argv.items[k]);
                printf(" %s", q.s);
                buf_free(&q);
            }
            printf("\n");
        }
    } else if (nj) {
        run_jobs(js, nj, c->jobs > 0 ? c->jobs : 8, c->timeout ? c->timeout : 60);
    }
    char when[32], file[32];
    now_stamp(when, sizeof when, file, sizeof file);
    int changed = 0, same = 0, failed = 0;
    for (size_t i = 0; i < nj && !c->dry; i++) {
        Job *j = &js[i];
        const Note *n = &v->notes[j->note];
        const char *name = jname.items[i];
        if (j->skip) {
            printf("skipped  %s %s: %s\n", n->title, name, j->out.s);
            failed++;
            continue;
        }
        if (j->status != 0) {
            const char *o = j->out.s ? j->out.s : "";
            printf("failed   %s %s: %s%.*s\n", n->title, name,
                   j->status == -2 ? "timed out; " : "", (int)strcspn(o, "\n"),
                   o[0] ? o : "no output");
            failed++;
            continue;
        }
        char *clean = inv_backup_clean(j->out.s ? j->out.s : "");
        char *keep = redacted(s, clean, s->backup_redact);
        free(clean);
        char key[600], dir[900], rel[1000];
        backup_key(n, s->ssh_folder, key, sizeof key);
        inv_snapshot_dir(s->ssh_folder, key, name, dir, sizeof dir);
        StrVec old = {0};
        inv_versions(v->root, dir, &old);
        char *prev = NULL;
        if (old.len) {
            Buf pp = {0};
            buf_adds(&pp, v->root);
            buf_adds(&pp, "/");
            buf_adds(&pp, old.items[old.len - 1]);
            prev = read_file(pp.s);
            buf_free(&pp);
        }
        if (prev && !strcmp(prev, keep)) {
            printf("same     %s %s\n", n->title, name);
            same++;
        } else {
            stamp_name(rel, sizeof rel, dir, file, &old);
            Buf path = {0};
            buf_adds(&path, v->root);
            buf_adds(&path, "/");
            buf_adds(&path, rel);
            cn_mkdir_parents(path.s);
            if (write_file_atomic(path.s, keep, strlen(keep)) != 0) {
                printf("failed   %s %s: cannot write %s\n", n->title, name, path.s);
                failed++;
            } else {
                int add = 0, rem = 0;
                char *d = prev ? inv_diff(prev, keep, "a", "b", 0, &add, &rem) : NULL;
                free(d);
                char what[120];
                if (prev)
                    snprintf(what, sizeof what, "%s changed: +%d -%d lines", name, add, rem);
                else
                    snprintf(what, sizeof what, "%s: the first", name);
                printf("%-8s %s %s\n", prev ? "changed" : "kept", n->title, what);
                Buf line = {0};
                buf_adds(&line, "- ");
                buf_adds(&line, when);
                buf_adds(&line, ": ");
                buf_adds(&line, what);
                buf_adds(&line, ", [[");
                buf_adds(&line, rel);
                buf_adds(&line, "|");
                buf_adds(&line, file);
                buf_adds(&line, "]]\n");
                char *now = note_now(v, j->note);
                char *with = note_section_line(now, "Snapshots", line.s);
                write_note(v, n->rel, with);
                free(now);
                free(with);
                buf_free(&line);
                changed++;
            }
            buf_free(&path);
        }
        free(prev);
        free(keep);
        sv_free(&old);
    }
    if (!c->dry)
        printf("%d changed or new, %d the same, %d failed%s\n", changed, same, failed,
               skipped ? "; hosts without snapshots left out" : "");
    for (size_t i = 0; i < nj; i++) {
        sv_free(&js[i].argv);
        buf_free(&js[i].out);
    }
    free(js);
    sv_free(&jname);
    iv_free(&hosts);
    return failed ? 1 : 0;
}

int cmd_snapshots(const Ctx *c, const Vault *v)
{
    long idx = host_or_fail(c, v, "usage: cnotes snapshots HOST [NAME]\n");
    if (idx < 0)
        return 2;
    const Note *n = &v->notes[idx];
    char key[600], dir[900];
    backup_key(n, c->set->ssh_folder, key, sizeof key);
    StrVec names = {0};
    if (c->argc >= 2)
        sv_push(&names, xstrdup(c->argv[1]));
    else
        snapshot_names(n, &names);
    if (!names.len)
        printf("%s has no snapshots: add snapshot: disk, routes (or another) to its note\n",
               n->title);
    for (size_t k = 0; k < names.len; k++) {
        if (!inv_snapshot_name_ok(names.items[k])) {
            fprintf(stderr, "cnotes: '%s' is not a snapshot name\n", names.items[k]);
            continue;
        }
        inv_snapshot_dir(c->set->ssh_folder, key, names.items[k], dir, sizeof dir);
        StrVec b = {0};
        inv_versions(v->root, dir, &b);
        printf("%s (%zu kept)\n", names.items[k], b.len);
        for (size_t i = b.len; i > 0; i--)
            printf("  %2zu  %s\n", b.len - i + 1, b.items[i - 1]);
        sv_free(&b);
    }
    sv_free(&names);
    return 0;
}

int cmd_snapshot_diff(const Ctx *c, const Vault *v)
{
    if (c->argc < 2) {
        fprintf(stderr, "usage: cnotes snapshot-diff HOST NAME [OLD [NEW]]\n"
                        "  OLD, NEW: 1 the newest, 2 the one before, ... or a date\n");
        return 2;
    }
    long idx = host_or_fail(c, v, "");
    if (idx < 0)
        return 2;
    if (!inv_snapshot_name_ok(c->argv[1])) {
        fprintf(stderr, "cnotes: '%s' is not a snapshot name\n", c->argv[1]);
        return 2;
    }
    char key[600], dir[900];
    backup_key(&v->notes[idx], c->set->ssh_folder, key, sizeof key);
    inv_snapshot_dir(c->set->ssh_folder, key, c->argv[1], dir, sizeof dir);
    StrVec b = {0};
    inv_versions(v->root, dir, &b);
    char what[80];
    snprintf(what, sizeof what, "%s snapshot", c->argv[1]);
    if (c->with) {                          /* --with: this host's newest against another's */
        Ctx o = *c;
        char wname[512];
        snprintf(wname, sizeof wname, "%s", c->with);
        char *arg[] = { wname };
        o.argc = 1;
        o.argv = arg;
        long oi = host_or_fail(&o, v, "");
        if (oi < 0) {
            sv_free(&b);
            return 2;
        }
        char okey[600], odir[900];
        backup_key(&v->notes[oi], c->set->ssh_folder, okey, sizeof okey);
        inv_snapshot_dir(c->set->ssh_folder, okey, c->argv[1], odir, sizeof odir);
        StrVec ob = {0};
        inv_versions(v->root, odir, &ob);
        int rc = 0;
        if (!b.len || !ob.len) {
            fprintf(stderr, "cnotes: no %s of %s yet (cnotes snapshot %s)\n", what,
                    !b.len ? v->notes[idx].title : v->notes[oi].title,
                    !b.len ? v->notes[idx].title : v->notes[oi].title);
            rc = 1;
        } else {
            Buf pa = {0}, pb = {0};
            buf_adds(&pa, v->root);
            buf_adds(&pa, "/");
            buf_adds(&pa, b.items[b.len - 1]);
            buf_adds(&pb, v->root);
            buf_adds(&pb, "/");
            buf_adds(&pb, ob.items[ob.len - 1]);
            char *ta = read_file(pa.s), *tb = read_file(pb.s);
            int add = 0, rem = 0;
            char *d = inv_diff(ta ? ta : "", tb ? tb : "", b.items[b.len - 1],
                               ob.items[ob.len - 1], 3, &add, &rem);
            if (!add && !rem)
                printf("%s: the same on %s and %s\n", what, v->notes[idx].title,
                       v->notes[oi].title);
            else
                fputs(d, stdout);
            free(d);
            free(ta);
            free(tb);
            buf_free(&pa);
            buf_free(&pb);
        }
        sv_free(&ob);
        sv_free(&b);
        return rc;
    }
    int rc = diff_versions(c, v, idx, &b, 2, what, "snapshots");
    sv_free(&b);
    return rc;
}

/* ------------------------------------------------------------------ certs */

/* Runs argv with `in` on its standard input; what it printed into out.
 * Returns its exit status, or -1. */
static int run_input(char *const argv[], const char *in, Buf *out)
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
    if (pid < 0) {
        close(ip[1]);
        close(op[0]);
        return -1;
    }
    signal(SIGPIPE, SIG_IGN);
    size_t n = strlen(in), w = 0;
    while (w < n) {                         /* (a certificate: well under a pipe's room) */
        ssize_t k = write(ip[1], in + w, n - w);
        if (k <= 0)
            break;
        w += (size_t)k;
    }
    close(ip[1]);
    char chunk[4096];
    ssize_t got;
    while ((got = read(op[0], chunk, sizeof chunk)) > 0)
        if (out->len < 65536)
            buf_add(out, chunk, (size_t)got);
    close(op[0]);
    int st = 0;
    cn_waitpid(pid, &st);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* What a note's cert: property names: 443, 8443, or host:port. */
static void cert_targets(const Note *n, const char *host, const char *ports, StrVec *out)
{
    StrVec words = {0};
    if (ports) {
        sv_push(&words, xstrdup(ports));
    } else {
        const Property *p = props_get(&n->props, "cert");
        if (!p)
            p = props_get(&n->props, "certs");
        for (size_t i = 0; p && i < p->values.len; i++)
            sv_push(&words, xstrdup(p->values.items[i]));
    }
    for (size_t i = 0; i < words.len; i++) {
        for (const char *s = words.items[i]; *s; ) {
            size_t l = strcspn(s, ", ");
            if (l) {
                char w[300];
                snprintf(w, sizeof w, "%.*s", (int)l, s);
                char t[600];
                if (strspn(w, "0123456789") == strlen(w))
                    snprintf(t, sizeof t, "%s:%s", host, w);
                else if (!strcmp(w, "yes") || !strcmp(w, "true") || !strcmp(w, "https"))
                    snprintf(t, sizeof t, "%s:443", host);
                else if (strchr(w, ':'))
                    snprintf(t, sizeof t, "%s", w);
                else
                    snprintf(t, sizeof t, "%s:443", w);
                sv_push(out, xstrdup(t));
            }
            s += l;
            while (*s == ',' || *s == ' ')
                s++;
        }
    }
    sv_free(&words);
}

/* host:port, each part as a host and a port may be (nothing that is an
 * option, nothing a shell would see: it is an argument of its own). */
static int cert_target_ok(const char *t, char *host, size_t hn)
{
    const char *colon = strrchr(t, ':');
    if (!colon || colon == t || !colon[1] || strlen(colon + 1) > 5 ||
        strspn(colon + 1, "0123456789") != strlen(colon + 1) || atoi(colon + 1) < 1 ||
        atoi(colon + 1) > 65535)
        return 0;
    snprintf(host, hn, "%.*s", (int)(colon - t), t);
    if (host[0] == '[') {                   /* [::1]:443 */
        size_t l = strlen(host);
        if (l < 3 || host[l - 1] != ']')
            return 0;
        memmove(host, host + 1, l - 2);
        host[l - 2] = '\0';
    }
    if (!host[0] || host[0] == '-')
        return 0;
    for (const char *p = host; *p; p++)
        if (!isalnum((unsigned char)*p) && !strchr(".-_:", *p))
            return 0;
    return 1;
}

/* The renewal task in the host's note: added once per end date; an open
 * one for an older end date of the same certificate is ticked off. */
static char *cert_task(const char *text, const char *target, const char *ends,
                       const char *remind, int *added)
{
    Buf want = {0};
    buf_adds(&want, "Renew the certificate for ");
    buf_adds(&want, target);
    buf_adds(&want, ": it ends ");
    buf_adds(&want, ends);
    *added = 0;
    if (strstr(text, want.s)) {
        buf_free(&want);
        return xstrdup(text);
    }
    Buf b = {0};
    Buf old = {0};
    buf_adds(&old, "- [ ] Renew the certificate for ");
    buf_adds(&old, target);
    buf_adds(&old, ": it ends ");
    for (const char *p = text; *p; ) {      /* the old ones: done */
        const char *e = strchr(p, '\n');
        size_t l = e ? (size_t)(e - p) + 1 : strlen(p);
        const char *q = p;
        while (*q == ' ')
            q++;
        if (!strncmp(q, old.s, old.len)) {
            buf_add(&b, p, (size_t)(q - p));
            buf_adds(&b, "- [x]");
            buf_add(&b, q + 5, l - (size_t)(q - p) - 5);
        } else {
            buf_add(&b, p, l);
        }
        p += l;
    }
    if (b.len && b.s[b.len - 1] != '\n')
        buf_adds(&b, "\n");
    char *body = buf_take(&b);
    Buf line = {0};
    buf_adds(&line, "- [ ] ");
    buf_adds(&line, want.s);
    buf_adds(&line, " \xF0\x9F\x93\x85 ");    /* 📅: due then */
    buf_adds(&line, remind);
    buf_adds(&line, "\n");
    char *with = note_section_line(body, "Certificates", line.s);
    free(body);
    buf_free(&line);
    buf_free(&old);
    buf_free(&want);
    *added = 1;
    return with;
}

int cmd_certs(const Ctx *c, const Vault *v)
{
    if (!cn_on_path("openssl")) {
        fprintf(stderr, "cnotes: certs uses openssl, which is not installed\n");
        return 1;
    }
    int warn_days = c->days > 0 ? c->days : 30;
    IdxVec hosts = {0};
    pick(c, v, c->argc, &hosts);
    size_t cap = 16, nj = 0;
    Job *js = xmalloc(cap * sizeof *js);
    StrVec target = {0};
    int skipped = 0;
    for (size_t i = 0; i < hosts.len; i++) {
        const Note *n = &v->notes[hosts.items[i]];
        HostSession hs;
        char why[400];
        const char *host = n->title;
        if (hosts_session(n, n->title, &hs, why, sizeof why) == 0 && hs.host[0])
            host = hs.host;
        StrVec ts = {0};
        cert_targets(n, host, c->ports, &ts);
        if (!ts.len)
            skipped++;
        for (size_t k = 0; k < ts.len; k++) {
            if (nj == cap) {
                cap *= 2;
                js = xrealloc(js, cap * sizeof *js);
            }
            Job *j = &js[nj++];
            memset(j, 0, sizeof *j);
            j->note = hosts.items[i];
            j->fd = -1;
            sv_push(&target, xstrdup(ts.items[k]));
            char h[300];
            if (!cert_target_ok(ts.items[k], h, sizeof h)) {
                j->skip = 1;
                buf_adds(&j->out, "not host:port");
                continue;
            }
            sv_push(&j->argv, xstrdup("openssl"));
            sv_push(&j->argv, xstrdup("s_client"));
            sv_push(&j->argv, xstrdup("-connect"));
            sv_push(&j->argv, xstrdup(ts.items[k]));
            unsigned char tmp[16];
            if (inet_pton(AF_INET, h, tmp) != 1 && inet_pton(AF_INET6, h, tmp) != 1) {
                sv_push(&j->argv, xstrdup("-servername"));
                sv_push(&j->argv, xstrdup(h));
            }
        }
        sv_free(&ts);
    }
    if (!nj) {
        fprintf(stderr, "cnotes: no certificates to check: give a host's note cert: 443 (or "
                        "443, 8443, or mail.corp:993), or --ports 443\n");
        free(js);
        iv_free(&hosts);
        return hosts.len ? 1 : 2;
    }
    run_jobs(js, nj, c->jobs > 0 ? c->jobs : 8, c->timeout ? c->timeout : 15);
    long long now = (long long)cn_now();
    int bad = 0, ok = 0;
    if (c->json)
        printf("[");
    for (size_t i = 0; i < nj; i++) {
        Job *j = &js[i];
        const Note *n = &v->notes[j->note];
        char subject[300] = "", issuer[300] = "", ends[16] = "", state[40] = "";
        long long end = -1, days = 0;
        char *pem = j->skip ? NULL : inv_cert_pem(j->out.s ? j->out.s : "");
        if (j->skip) {
            snprintf(state, sizeof state, "not host:port");
        } else if (j->status == -2) {
            snprintf(state, sizeof state, "timed out");
        } else if (!pem) {
            snprintf(state, sizeof state, "no certificate (no TLS there?)");
        } else {
            char *argv[] = { (char[]){ "openssl" }, (char[]){ "x509" }, (char[]){ "-noout" },
                             (char[]){ "-enddate" }, (char[]){ "-subject" }, (char[]){ "-issuer" },
                             NULL };
            Buf x = {0};
            if (run_input(argv, pem, &x) == 0 && x.s &&
                inv_cert_parse(x.s, &end, subject, sizeof subject, issuer, sizeof issuer) == 0) {
                inv_epoch_date(end, ends, sizeof ends);
                days = (end - now) / 86400;
                snprintf(state, sizeof state, end < now ? "EXPIRED" : days < warn_days ? "soon"
                         : "ok");
            } else {
                snprintf(state, sizeof state, "unreadable certificate");
            }
            buf_free(&x);
        }
        free(pem);
        int good = !strcmp(state, "ok");
        bad += !good;
        ok += good;
        if (c->json) {
            printf("%s{\"host\":", i ? "," : "");
            json_put_str(stdout, n->title);
            printf(",\"target\":");
            json_put_str(stdout, target.items[i]);
            printf(",\"state\":");
            json_put_str(stdout, state);
            printf(",\"ends\":");
            if (ends[0])
                json_put_str(stdout, ends);
            else
                printf("null");
            printf(",\"days\":");
            if (ends[0])
                printf("%lld", days);
            else
                printf("null");
            printf(",\"subject\":");
            json_put_str(stdout, subject);
            printf(",\"issuer\":");
            json_put_str(stdout, issuer);
            printf("}");
        } else if (ends[0]) {
            printf("%-8s %-30s ends %s (%lld day%s)  %s\n", state, target.items[i], ends,
                   days, days == 1 || days == -1 ? "" : "s", subject);
        } else {
            printf("%-8s %-30s %s\n", "failed", target.items[i], state);
        }
        if (ends[0] && end >= now && !c->dry) {  /* a task to renew it, a month before */
            char remind[16];
            inv_epoch_date(end - (long long)warn_days * 86400, remind, sizeof remind);
            char *text = note_now(v, j->note);
            int added;
            char *with = cert_task(text, target.items[i], ends, remind, &added);
            if (added)
                write_note(v, n->rel, with);
            free(with);
            free(text);
        }
    }
    if (c->json)
        printf("]\n");
    else
        printf("%d fine, %d to see to (expired, ending within %d days, or not read)%s\n", ok,
               bad, warn_days, skipped ? "; hosts without cert: left out" : "");
    for (size_t i = 0; i < nj; i++) {
        sv_free(&js[i].argv);
        buf_free(&js[i].out);
    }
    free(js);
    sv_free(&target);
    iv_free(&hosts);
    return bad ? 1 : 0;
}

/* What of a host's kept configuration and snapshots changed after `since`
 * (YYYY-MM-DD_HHMMSS): a newer version than one already kept, so the first
 * one ever does not count. Pushes "configuration" and "snapshot NAME". */
void inv_changes_since(const Ctx *c, const Vault *v, const Note *n, const char *since,
                       StrVec *out)
{
    char key[600], dir[900];
    backup_key(n, c->set->ssh_folder, key, sizeof key);
    StrVec b = {0};
    inv_backups(v->root, c->set->ssh_folder, key, &b);
    if (b.len >= 2) {
        const char *last = strrchr(b.items[b.len - 1], '/');
        if (strcmp(last ? last + 1 : b.items[b.len - 1], since) > 0)
            sv_push(out, xstrdup("configuration"));
    }
    sv_free(&b);
    StrVec names = {0};
    snapshot_names(n, &names);
    for (size_t k = 0; k < names.len; k++) {
        if (!inv_snapshot_name_ok(names.items[k]))
            continue;
        inv_snapshot_dir(c->set->ssh_folder, key, names.items[k], dir, sizeof dir);
        StrVec s2 = {0};
        inv_versions(v->root, dir, &s2);
        if (s2.len >= 2) {
            const char *last = strrchr(s2.items[s2.len - 1], '/');
            if (strcmp(last ? last + 1 : s2.items[s2.len - 1], since) > 0) {
                Buf w = {0};
                buf_adds(&w, "snapshot ");
                buf_adds(&w, names.items[k]);
                sv_push(out, buf_take(&w));
            }
        }
        sv_free(&s2);
    }
    sv_free(&names);
}

void inv_kept_newest(const Ctx *c, const Vault *v, const Note *n, StrVec *kinds, StrVec *paths)
{
    char key[600], dir[900];
    backup_key(n, c->set->ssh_folder, key, sizeof key);
    StrVec b = {0};
    inv_backups(v->root, c->set->ssh_folder, key, &b);
    if (b.len) {
        sv_push(kinds, xstrdup("configuration"));
        sv_push(paths, xstrdup(b.items[b.len - 1]));
    }
    sv_free(&b);
    StrVec names = {0};
    snapshot_names(n, &names);
    for (size_t k = 0; k < names.len; k++) {
        if (!inv_snapshot_name_ok(names.items[k]))
            continue;
        inv_snapshot_dir(c->set->ssh_folder, key, names.items[k], dir, sizeof dir);
        StrVec s2 = {0};
        inv_versions(v->root, dir, &s2);
        if (s2.len) {
            Buf w = {0};
            buf_adds(&w, "snapshot ");
            buf_adds(&w, names.items[k]);
            sv_push(kinds, buf_take(&w));
            sv_push(paths, xstrdup(s2.items[s2.len - 1]));
        }
        sv_free(&s2);
    }
    sv_free(&names);
}
