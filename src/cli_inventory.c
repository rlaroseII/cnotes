/*
 * The inventory's commands: import, status, inventory, fanout, backup,
 * backups, backup-diff (inventory.h has the parts they share with the UI).
 */
#define _POSIX_C_SOURCE 200809L
#include "cli.h"
#include "hosts.h"
#include "inventory.h"
#include "json.h"
#include "ops.h"
#include "props.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

int cmd_import(const Ctx *c, const Vault *v)
{
    const Settings *s = c->set;
    int kind = c->argc >= 1 ? inv_import_kind(c->argv[0]) : -1;
    if (kind < 0 || c->argc > 2 || (kind != IMPORT_SSH_CONFIG && c->argc != 2)) {
        fprintf(stderr, "usage: cnotes import ssh-config [FILE]\n"
                        "       cnotes import csv|ansible|nmap FILE\n"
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
            printf("kept     %s (it is there; --update adds what it lacks)\n",
                   v->notes[have].rel);
            kept++;
            continue;
        }
        if (have >= 0) {
            char *now = note_now(v, (size_t)have);
            int added = 0;
            char *merged = inv_note_merge(now, h, &added);
            free(now);
            if (!added) {
                printf("kept     %s (nothing new)\n", v->notes[have].rel);
                kept++;
            } else if (c->dry) {
                printf("would add %d to %s\n", added, v->notes[have].rel);
                updated++;
            } else if (write_note(v, v->notes[have].rel, merged) == 0) {
                printf("updated  %s (%d added)\n", v->notes[have].rel, added);
                updated++;
            } else {
                failed++;
            }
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
    inv_import_free(&set);
    return failed ? 1 : 0;
}

/* ------------------------------------------------------------------ status */

static int default_port(int proto)
{
    static const int ports[PROTO_COUNT] = { 22, 23, 0, 3389, 5900 };
    return proto >= 0 && proto < PROTO_COUNT ? ports[proto] : 22;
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
        if (hs.proto == PROTO_SERIAL)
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
            printf(" (and %zu serial console%s, not checked)", local, local == 1 ? "" : "s");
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
    "model", "vendor", "serial", "os", "site", "rack", "warranty", "backup", "tags",
    "last_connected", NULL };

static void csv_field(const char *s)
{
    if (strpbrk(s, ",\"\n\r")) {
        putchar('"');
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
        snprintf(out, len, "%s", h[0] ? h : prop1(n, "device"));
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
        int null = open("/dev/null", O_RDONLY);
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
    const size_t cap = 4 * 1024 * 1024;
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
                    if (j->out.len < cap)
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

/* "- 2026-12-03 14:00: +3 -1, [[path|2026-12-03_140000]]" under "## Config
 * backups", newest first. */
static char *note_backup_line(const char *text, const char *line)
{
    const char *h = strstr(text, "\n## Config backups\n");
    Buf b = {0};
    if (h) {
        const char *after = h + strlen("\n## Config backups\n");
        while (*after == '\n')
            after++;
        buf_add(&b, text, (size_t)(h - text));
        buf_adds(&b, "\n## Config backups\n\n");
        buf_adds(&b, line);
        buf_adds(&b, after);
    } else {
        buf_adds(&b, text);
        if (b.len && b.s[b.len - 1] != '\n')
            buf_adds(&b, "\n");
        buf_adds(&b, "\n## Config backups\n\n");
        buf_adds(&b, line);
    }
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
            snprintf(rel, sizeof rel, "%s/%s.txt", dir, file);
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
                char *with = note_backup_line(now, line.s);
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

int cmd_backups(const Ctx *c, const Vault *v)
{
    long idx = host_or_fail(c, v, "usage: cnotes backups HOST\n");
    if (idx < 0)
        return 2;
    StrVec b = {0};
    char key[600];
    backup_key(&v->notes[idx], c->set->ssh_folder, key, sizeof key);
    inv_backups(v->root, c->set->ssh_folder, key, &b);
    if (!b.len)
        printf("no backups of %s yet (cnotes backup %s)\n", v->notes[idx].title,
               v->notes[idx].title);
    for (size_t i = b.len; i > 0; i--) {
        Buf path = {0};
        buf_adds(&path, v->root);
        buf_adds(&path, "/");
        buf_adds(&path, b.items[i - 1]);
        struct stat st;
        long long size = stat(path.s, &st) == 0 ? (long long)st.st_size : 0;
        printf("%2zu  %s  %lld bytes\n", b.len - i + 1, b.items[i - 1], size);
        buf_free(&path);
    }
    sv_free(&b);
    return 0;
}

/* "1" is the newest, "2" the one before; or a file's date part. */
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
    if (b.len < 2 && c->argc < 3) {
        printf("%s has %zu backup%s: nothing to compare yet\n", v->notes[idx].title, b.len,
               b.len == 1 ? "" : "s");
        sv_free(&b);
        return 0;
    }
    long oi = c->argc >= 2 ? which_backup(&b, c->argv[1]) : (long)b.len - 2;
    long ni = c->argc >= 3 ? which_backup(&b, c->argv[2]) : (long)b.len - 1;
    if (oi < 0 || ni < 0) {
        fprintf(stderr, "cnotes: no such backup (cnotes backups %s lists them)\n",
                v->notes[idx].title);
        sv_free(&b);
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
    sv_free(&b);
    return 0;
}
