/*
 * Running cnotes's own scripts on a machine (machine.h says how).
 */
#define _XOPEN_SOURCE 700
#include "machine.h"
#include "inventory.h"
#include "ops.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

void machine_utc(time_t t, const char *fmt, char *out, size_t n)
{
    struct tm tmv;
    gmtime_r(&t, &tmv);
    strftime(out, n, fmt, &tmv);
}

char *machine_path(const char *root, const char *rel)
{
    Buf b = {0};
    buf_adds(&b, root);
    buf_adds(&b, "/");
    buf_adds(&b, rel);
    return buf_take(&b);
}

void machine_file_name(const char *name, char *out, size_t n)
{
    size_t l = 0;
    for (const char *p = name; *p && l + 1 < n; p++) {
        int ok = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                 (*p >= '0' && *p <= '9') || *p == '_' || (*p == '.' && l);
        out[l++] = ok ? *p : '-';
    }
    out[l] = '\0';
}

void machine_key(const Ctx *c, const Vault *v, const Machine *m, char *out, size_t n)
{
    const char *f = c->set->ssh_folder;
    if (m->here) {
        char host[256] = "", safe[200];
        if (gethostname(host, sizeof host - 1) != 0 || !host[0])
            snprintf(host, sizeof host, "unknown");
        machine_file_name(host, safe, sizeof safe);
        snprintf(out, n, "here-%s", safe);
    } else if (m->note >= 0) {
        const char *rel = v->notes[m->note].rel;
        snprintf(out, n, "%s", f[0] ? rel + strlen(f) + 1 : rel);
    } else {
        snprintf(out, n, "%s%s%s", m->ns.folder, m->ns.folder[0] ? "/" : "", m->ns.name);
    }
}

long machine_own_note(const Ctx *c, const Vault *v)
{
    char host[256] = "";
    if (gethostname(host, sizeof host - 1) != 0 || !host[0])
        return -1;
    long n = hosts_find(v, c->set->ssh_folder, host);
    if (n < 0) {
        host[strcspn(host, ".")] = '\0';
        n = host[0] ? hosts_find(v, c->set->ssh_folder, host) : -1;
    }
    return n;
}

/* --- where ---------------------------------------------------------------- */

int machine_find(const Ctx *c, const Vault *v, const char *word, const char *tool, Machine *m)
{
    char err[600] = "";
    memset(m, 0, sizeof *m);
    m->note = -1;
    if (!strcmp(word, "here")) {
        m->here = 1;
        snprintf(m->name, sizeof m->name, "this computer");
        return 0;
    }
    if (!(c->set->protocols & (1 << PROTO_SSH))) {
        fprintf(stderr, "cnotes: ssh is turned off (protocols)\n");
        return 1;
    }
    m->note = hosts_find(v, c->set->ssh_folder, word);
    if (m->note >= 0) {
        const Note *hn = &v->notes[m->note];
        if (hosts_session(hn, hn->title, &m->hs, err, sizeof err) != 0) {
            fprintf(stderr, "cnotes: %s\n", err);
            return 1;
        }
    } else {                                /* an address: a note is made once it answered */
        if (hosts_parse_new(word, &m->ns, err, sizeof err) != 0) {
            fprintf(stderr, "cnotes: no host note '%s', and as an address: %s\n", word, err);
            return 1;
        }
        m->hs.proto = m->ns.proto;
        snprintf(m->hs.target, sizeof m->hs.target, "%s", m->ns.target);
        snprintf(m->hs.port, sizeof m->hs.port, "%s", m->ns.port);
        m->note = hosts_find(v, c->set->ssh_folder, m->ns.name);
    }
    if (m->hs.proto != PROTO_SSH) {
        fprintf(stderr, "cnotes: %s is a %s session; %s needs ssh\n", word,
                hosts_proto_name(m->hs.proto), tool);
        return 1;
    }
    m->hs.x11 = 0;
    snprintf(m->name, sizeof m->name, "%s", m->note >= 0 ? v->notes[m->note].title : m->ns.name);
    return 0;
}

void machine_argv(const Ctx *c, const Machine *m, int sudo, int batch, StrVec *cmd)
{
    if (m->here) {
        if (sudo && geteuid() != 0)
            sv_push(cmd, xstrdup("sudo"));
        sv_push(cmd, xstrdup("sh"));
        sv_push(cmd, xstrdup("-s"));
        return;
    }
    StrVec args = {0};
    const char *prog = strrchr(c->set->ssh_command, '/');
    prog = prog ? prog + 1 : c->set->ssh_command;
    if (batch && !strncmp(prog, "ssh", 3) && (!prog[3] || prog[3] == ' ')) {
        sv_push(&args, xstrdup("-o"));
        sv_push(&args, xstrdup("BatchMode=yes"));
    }
    sv_push(&args, xstrdup("-T"));
    hosts_session_args(&m->hs, &args);
    sv_push(&args, xstrdup(sudo ? "sudo -n sh -s" : "sh -s"));
    ssh_argv(c, &args, cmd);
    sv_free(&args);
}

/* --- running -------------------------------------------------------------- */

int machine_token(char *out, size_t n)
{
    unsigned char r[12];
    FILE *f = fopen("/dev/urandom", "rb");
    size_t got = f ? fread(r, 1, sizeof r, f) : 0;
    if (f)
        fclose(f);
    if (got != sizeof r || n < 2 * sizeof r + 1) {
        fprintf(stderr, "cnotes: cannot read /dev/urandom\n");
        return -1;
    }
    for (size_t i = 0; i < sizeof r; i++)
        snprintf(out + 2 * i, 3, "%02x", r[i]);
    return 0;
}

int machine_script_fd(const Buf *script)
{
    char tmp[] = "/tmp/cnotes-script-XXXXXX";
    int in = mkstemp(tmp);
    if (in < 0)
        return -1;
    unlink(tmp);
    for (size_t w = 0; w < script->len;) {
        ssize_t k = write(in, script->s + w, script->len - w);
        if (k < 0 && errno == EINTR)
            continue;
        if (k <= 0) {
            close(in);
            return -1;
        }
        w += (size_t)k;
    }
    if (lseek(in, 0, SEEK_SET) != 0) {
        close(in);
        return -1;
    }
    return in;
}

int machine_run(StrVec *argv, const Buf *script, Buf *out, time_t *first)
{
    int in = machine_script_fd(script), fds[2];
    if (in < 0)
        return -1;
    if (pipe(fds) != 0) {
        close(in);
        return -1;
    }
    sv_push(argv, NULL);
    struct sigaction ign, old;
    memset(&ign, 0, sizeof ign);
    ign.sa_handler = SIG_IGN;
    sigemptyset(&ign.sa_mask);
    sigaction(SIGINT, &ign, &old);
    pid_t pid = fork();
    if (pid == 0) {
        struct sigaction dfl;
        memset(&dfl, 0, sizeof dfl);
        dfl.sa_handler = SIG_DFL;
        sigemptyset(&dfl.sa_mask);
        sigaction(SIGINT, &dfl, NULL);
        dup2(in, 0);
        dup2(fds[1], 1);
        close(in);
        close(fds[0]);
        close(fds[1]);
        execvp(argv->items[0], argv->items);
        fprintf(stderr, "cnotes: cannot run %s: %s\n", argv->items[0], strerror(errno));
        _exit(127);
    }
    argv->len--;
    close(in);
    close(fds[1]);
    int status = -1;
    if (pid > 0) {
        char chunk[65536];
        ssize_t got;
        while ((got = read(fds[0], chunk, sizeof chunk)) > 0 || (got < 0 && errno == EINTR)) {
            if (got <= 0)
                continue;
            if (!out->len)
                *first = cn_now();
            buf_add(out, chunk, (size_t)got);
        }
        if (cn_waitpid(pid, &status) < 0)
            status = -1;
    }
    close(fds[0]);
    sigaction(SIGINT, &old, NULL);
    if (status == -1)
        return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

void machine_why(const Machine *m, int code, int sudo)
{
    fprintf(stderr, "cnotes: nothing came back (exit %d).", code);
    if (!m->here && code == 255)
        fprintf(stderr, " ssh could not log in to %s (what it said is above).\n", m->name);
    else if (sudo && !m->here)
        fprintf(stderr, " --sudo needs a sudo that asks no password there (sudo -n); without "
                "--sudo it collects what that user may read, or log in as root.\n");
    else
        fprintf(stderr, " What went wrong is above.\n");
}

/* --- several -------------------------------------------------------------- */

static Machine *machines_add(Machines *t)
{
    if (t->len == t->cap) {
        t->cap = t->cap ? t->cap * 2 : 8;
        t->items = xrealloc(t->items, t->cap * sizeof *t->items);
    }
    Machine *n = &t->items[t->len++];
    memset(n, 0, sizeof *n);
    return n;
}

static int picked_already(const Machines *t, long note, int here)
{
    for (size_t i = 0; i < t->len; i++)
        if (here ? t->items[i].here : note >= 0 && t->items[i].note == note)
            return 1;
    return 0;
}

int machines_pick(const Ctx *c, const Vault *v, const StrVec *words, const char *tool, Machines *out)
{
    for (size_t i = 0; i < words->len; i++) {
        char *w = words->items[i];
        int many = !strcmp(w, "all") || w[0] == '#' || (w[0] && w[strlen(w) - 1] == '/');
        IdxVec hit = {0};
        StrVec none = {0};
        if (many || (strcmp(w, "here") != 0 && hosts_find(v, c->set->ssh_folder, w) < 0))
            inv_select(v, c->set->ssh_folder, &w, 1, &hit, &none);
        size_t picked = hit.len;
        for (size_t k = 0; k < hit.len; k++) {
            HostSession hs;                 /* (a switch's console is not one to run sh on) */
            char err[400];
            const Note *n = &v->notes[hit.items[k]];
            if (hosts_session(n, n->title, &hs, err, sizeof err) != 0 || hs.proto != PROTO_SSH ||
                picked_already(out, (long)hit.items[k], 0))
                continue;
            Machine *m = machines_add(out);
            m->note = (long)hit.items[k];
            m->among = hit.len > 1 || many;
            m->hs = hs;
            m->hs.x11 = 0;
            snprintf(m->name, sizeof m->name, "%s", n->title);
        }
        iv_free(&hit);
        sv_free(&none);
        if (many && !picked) {
            fprintf(stderr, "cnotes: '%s' picks no host in %s/\n", w, c->set->ssh_folder);
            return 2;
        }
        if (picked)
            continue;
        Machine m;
        int rc = machine_find(c, v, w, tool, &m);
        if (rc)
            return rc;
        if (!picked_already(out, m.note, m.here))
            *machines_add(out) = m;
    }
    return 0;
}

int machines_jobs(const char *val)
{
    char *e;
    long j = val ? strtol(val, &e, 10) : 0;
    if (!val || *e || j < 1 || j > 32) {
        fprintf(stderr, "cnotes: --jobs is 1 to 32\n");
        return -1;
    }
    return (int)j;
}

int machines_read(const Ctx *c, const Vault *v, Machine **ms, size_t n, const MachineScript *s,
                  int jobs, int quiet, int dry)
{
    char token[32];
    if (machine_token(token, sizeof token) != 0)
        return 1;
    int one = n == 1;
    Buf script = {0};
    ir_script_of(s->pieces, token, IR_SETUP, s->promise, s->max, s->secs, !one || quiet, &script);
    if (dry) {
        for (size_t i = 0; i < n; i++) {
            StrVec cmd = {0};
            machine_argv(c, ms[i], ms[i]->sudo, !one, &cmd);
            printf("would run:");
            for (size_t k = 0; k < cmd.len; k++)
                printf(" %s", cmd.items[k]);
            printf("\n");
            sv_free(&cmd);
        }
        printf("with this on its standard input:\n\n%s", script.s);
        buf_free(&script);
        return 0;
    }
    HostScript *hs = xmalloc((n ? n : 1) * sizeof *hs);
    size_t far = 0;
    for (size_t i = 0; i < n; i++) {
        Machine *m = ms[i];
        if (!one && !m->here) {
            memset(&hs[far], 0, sizeof hs[far]);
            hs[far].note = (size_t)m->note;
            hs[far++].sudo = m->sudo;
            continue;
        }
        if (!quiet)
            fprintf(stderr, "-- reading %s, at the lowest priority; it %s\n", m->name, s->promise);
        Buf raw = {0};
        StrVec cmd = {0};
        m->when = cn_now();
        machine_argv(c, m, m->sudo, 0, &cmd);
        int code = machine_run(&cmd, &script, &raw, &m->when);
        ir_parse(raw.s ? raw.s : "", raw.len, token, &m->parts);
        if (!m->parts.len)
            machine_why(m, code, m->sudo);
        sv_free(&cmd);
        buf_free(&raw);
    }
    if (far) {
        if (!quiet)
            fprintf(stderr, "-- reading %zu machines, %d at once, at the lowest priority\n", far,
                    jobs);
        time_t start = cn_now();
        hosts_script(c, v, hs, far, &script, jobs, 3600);
        for (size_t i = 0, k = 0; i < n; i++) {
            Machine *m = ms[i];
            if (m->here)
                continue;
            HostScript *h = &hs[k++];
            const char *o = h->out.s ? h->out.s : "";
            m->when = start;
            ir_parse(o, h->out.len, token, &m->parts);
            if (!m->parts.len) {
                o += strspn(o, " \r\n");
                fprintf(stderr, "failed   %s: %s", m->name, h->status == -2 ? "timed out; " : "");
                size_t l = strcspn(o, "\r\n");
                for (size_t p = 0; p < l && p < 300; p++)
                    fputc((unsigned char)o[p] < 32 ? '?' : o[p], stderr);
                fprintf(stderr, "%s\n", l ? "" : "nothing came back");
            }
            buf_free(&h->out);
        }
    }
    free(hs);
    buf_free(&script);
    return 0;
}

/* --- its note ------------------------------------------------------------- */

int machine_note(const Ctx *c, const Vault *v, const Machine *m, char *rel, size_t n)
{
    char err[600] = "";
    struct stat st;
    if (m->here) {
        int created;
        if (ops_daily_note(v, c->set, cn_now(), rel, n, &created, err, sizeof err) != 0) {
            fprintf(stderr, "cnotes: %s\n", err);
            return -1;
        }
        return 0;
    }
    if (m->note >= 0) {
        snprintf(rel, n, "%s", v->notes[m->note].rel);
        return 0;
    }
    snprintf(rel, n, "%s%s%s%s%s", c->set->ssh_folder, c->set->ssh_folder[0] ? "/" : "",
             m->ns.folder, m->ns.folder[0] ? "/" : "", m->ns.name);
    char *path = ops_note_path(c->root, rel);
    int rc = 0;
    if (stat(path, &st) != 0) {
        ImportSet set = {0};
        ImportHost *h = inv_add_host(&set, m->ns.name);
        inv_set(h, "host", m->ns.target);
        inv_set(h, "port", m->ns.port);
        char *text = inv_note_text(h);
        cn_mkdir_parents(path);
        rc = write_file_atomic(path, text, strlen(text)) == 0 ? 0 : -1;
        if (rc == 0)
            printf("made %s\n", rel);
        else
            fprintf(stderr, "cnotes: cannot write %s\n", path);
        free(text);
        inv_import_free(&set);
    }
    free(path);
    return rc;
}

int machine_add(const Ctx *c, const char *rel, const char *heading, const char *body)
{
    char *path = ops_note_path(c->root, rel), *text = read_file(path);
    char *with = hosts_add_visit(text ? text : "", heading, body);
    int rc = write_file_atomic(path, with, strlen(with)) == 0 ? 0 : -1;
    if (rc)
        fprintf(stderr, "cnotes: cannot write %s\n", path);
    free(with);
    free(text);
    free(path);
    return rc;
}
