/*
 * cnotes capture [HOST] [-i IFACE] [--filter EXPR] [--count N] [--seconds N]
 *                [--sudo] [--note NOTE] [--dry-run]
 * Packets, with tcpdump: on this computer, or on HOST (a host's note)
 * over ssh, its tcpdump writing to ssh's output. The .pcap goes into the
 * vault's attachment folder and the note gets a dated section: its link,
 * what it holds (kinds, the conversations with the most packets) and the
 * first packets. Ctrl-C stops it, as do --count (1000 unless given) and
 * --seconds (60).
 *
 * cnotes net ping|trace|dns|port|http TARGET [...] [--note NOTE] [--dry-run]
 * The checks, with the tools that do them (port: cnotes itself); TARGET
 * may be a host's note. --note keeps the output in that note.
 */
#define _XOPEN_SOURCE 700
#include "attach.h"
#include "evidence.h"
#include "cli.h"
#include "clip.h"
#include "hosts.h"
#include "nettools.h"
#include "ops.h"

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

#define SUMMARY_LINES 12            /* the first packets shown in the note */
#define READ_KEEP (8u << 20)        /* tcpdump -r's text read for the summary, at most */

static int have(const char *prog)
{
    return cn_on_path(prog);
}

/* The note `name` (its path or its name), or -1 with a message. */
static long find_note(const Vault *v, const char *name)
{
    long idx = vault_find_rel(v, name);
    if (idx < 0)
        idx = vault_resolve(v, name);
    if (idx < 0)
        fprintf(stderr, "cnotes: no note named '%s'\n", name);
    return idx;
}

/* A note gets `heading`, `body` and a code block `block` (if any) at its end. */
static int add_section(const char *root, const char *rel, const char *heading, const char *body,
                       const char *block)
{
    char *path = ops_note_path(root, rel);
    char *text = read_file(path);
    char *with = hosts_add_visit(text ? text : "", heading, body);
    char *done = block && *block ? hosts_add_block(with, block) : xstrdup(with);
    int rc = write_file_atomic(path, done, strlen(done));
    if (rc != 0)
        fprintf(stderr, "cnotes: cannot write %s\n", path);
    free(done);
    free(with);
    free(text);
    free(path);
    return rc;
}

static void when_now(char *out, size_t n)
{
    time_t now = cn_now();
    struct tm tmv;
    localtime_r(&now, &tmv);
    strftime(out, n, "%Y-%m-%d %H:%M", &tmv);
}

/* A value after an option, or NULL (and a message). */
static const char *value(const Ctx *c, int *i, const char *opt)
{
    if (*i + 1 >= c->argc || !c->argv[*i + 1][0]) {
        fprintf(stderr, "cnotes: %s needs a value\n", opt);
        return NULL;
    }
    return c->argv[++*i];
}

static int number(const char *s, int lo, int hi)
{
    char *end = NULL;
    long n = s ? strtol(s, &end, 10) : -1;
    return !end || *end || n < lo || n > hi ? -1 : (int)n;
}

/* Under WSL: tcpdump sees WSL's own network unless networking is mirrored. */
static int in_wsl(void)
{
    char *v = read_file("/proc/version");
    int w = v && (strstr(v, "microsoft") || strstr(v, "Microsoft"));
    free(v);
    return w;
}

/* --------------------------------------------------------------- capture */

static volatile sig_atomic_t stop_now;
static void on_alarm(int sig)
{
    (void)sig;
    stop_now = 1;
}

int cmd_capture(const Ctx *c, const Vault *v)
{
    const char *host = NULL, *iface = "", *filter = "", *note_name = NULL;
    int count = 1000, seconds = 60, sudo = 0, dry = c->dry;
    for (int i = 0; i < c->argc; i++) {
        const char *a = c->argv[i];
        if (!strcmp(a, "-i") || !strcmp(a, "--interface")) {
            if (!(iface = value(c, &i, a)))
                return 2;
        } else if (!strcmp(a, "--filter")) {
            if (!(filter = value(c, &i, a)))
                return 2;
        } else if (!strcmp(a, "--count") || !strcmp(a, "-c")) {
            if ((count = number(value(c, &i, a), 0, 1000000)) < 0) {
                fprintf(stderr, "cnotes: --count is 0 (until Ctrl-C) to 1000000 packets\n");
                return 2;
            }
        } else if (!strcmp(a, "--seconds")) {
            if ((seconds = number(value(c, &i, a), 0, 86400)) < 0) {
                fprintf(stderr, "cnotes: --seconds is 0 (until Ctrl-C) to 86400\n");
                return 2;
            }
        } else if (!strcmp(a, "--sudo")) {
            sudo = 1;
        } else if (!strcmp(a, "--note")) {
            if (!(note_name = value(c, &i, a)))
                return 2;
        } else if (!strcmp(a, "--dry-run")) {
            dry = 1;
        } else if (a[0] == '-' || host) {
            fprintf(stderr,
                    "usage: cnotes capture [HOST] [-i IFACE] [--filter 'port 53'] [--count N] "
                    "[--seconds N] [--sudo] [--note NOTE] [--dry-run]\n"
                    "  HOST: a host's note (tcpdump runs there, over ssh); none: this computer\n");
            return 2;
        } else {
            host = a;
        }
    }
    if (host && !strcmp(host, "here"))
        host = NULL;

    /* where it runs */
    HostSession hs;
    long hidx = -1;
    char err[600] = "";
    if (host) {
        hidx = hosts_find(v, c->set->ssh_folder, host);
        if (hidx < 0) {
            fprintf(stderr, "cnotes: no host note called '%s' in %s/ (capture HOST runs on a "
                    "host you have a note for; none: this computer)\n", host, c->set->ssh_folder);
            return 1;
        }
        const Note *hn = &v->notes[hidx];
        if (hosts_session(hn, hn->title, &hs, err, sizeof err) != 0) {
            fprintf(stderr, "cnotes: %s\n", err);
            return 1;
        }
        if (hs.proto != PROTO_SSH) {
            fprintf(stderr, "cnotes: %s is a %s session; a capture there needs ssh\n", hn->title,
                    hosts_proto_name(hs.proto));
            return 1;
        }
        if (!(c->set->protocols & (1 << PROTO_SSH))) {
            fprintf(stderr, "cnotes: ssh is turned off (protocols)\n");
            return 1;
        }
    }
    char away[700] = "";                    /* over ssh: not the capture's own packets */
    if (host) {
        const char *sp = hs.port[0] ? hs.port : "22";
        if (filter[0])
            snprintf(away, sizeof away, "(%.500s) and not port %s", filter, sp);
        else
            snprintf(away, sizeof away, "not port %s", sp);
    }
    StrVec td = {0};
    if (capture_args(iface, host ? away : filter, count, &td, err, sizeof err) != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
        return 2;
    }
    StrVec cmd = {0};
    if (host) {
        Buf remote = {0};                   /* one line for the far side's shell */
        if (sudo)
            buf_adds(&remote, "sudo -n ");
        char t[32];
        snprintf(t, sizeof t, "timeout -s INT %d ", seconds);
        buf_adds(&remote, t);
        for (size_t i = 0; i < td.len; i++) {
            if (i)
                buf_adds(&remote, " ");
            nettool_word(&remote, td.items[i]);
        }
        StrVec args = {0};
        hs.x11 = 0;
        sv_push(&args, xstrdup("-T"));
        hosts_session_args(&hs, &args);
        sv_push(&args, buf_take(&remote));
        ssh_argv(c, &args, &cmd);
        sv_free(&args);
    } else {
        if (sudo)
            sv_push(&cmd, xstrdup("sudo"));
        for (size_t i = 0; i < td.len; i++)
            sv_push(&cmd, xstrdup(td.items[i]));
    }
    sv_free(&td);

    /* the note it goes in */
    char rel[1024];
    if (note_name) {
        long ni = find_note(v, note_name);
        if (ni < 0) {
            sv_free(&cmd);
            return 1;
        }
        snprintf(rel, sizeof rel, "%s", v->notes[ni].rel);
    } else if (hidx >= 0) {
        snprintf(rel, sizeof rel, "%s", v->notes[hidx].rel);
    } else if (dry) {
        snprintf(rel, sizeof rel, "(today's daily note)");
    } else {
        int created;
        if (ops_daily_note(v, c->set, cn_now(), rel, sizeof rel, &created, err, sizeof err) != 0) {
            fprintf(stderr, "cnotes: %s\n", err);
            sv_free(&cmd);
            return 1;
        }
    }
    if (dry) {
        printf("would run:");
        for (size_t i = 0; i < cmd.len; i++)
            printf(" %s", cmd.items[i]);
        printf("\n%s%s, and keep it in %s\n",
               count ? "for a count of packets" : "until Ctrl-C",
               seconds ? " or a time limit" : "", rel);
        sv_free(&cmd);
        return 0;
    }
    if (!host && !have(sudo ? "sudo" : "tcpdump")) {
        fprintf(stderr, "cnotes: capture needs tcpdump (dnf or apt install tcpdump)\n");
        sv_free(&cmd);
        return 1;
    }

    char tmp[] = "/tmp/cnotes-capture-XXXXXX";
    int out = mkstemp(tmp);
    if (out < 0) {
        fprintf(stderr, "cnotes: cannot make a file in /tmp: %s\n", strerror(errno));
        sv_free(&cmd);
        return 1;
    }
    fprintf(stderr, "-- capturing %s%s%s: at most %d packets or %d s; Ctrl-C stops it\n",
            host ? "on " : "on this computer", host ? host : "", filter[0] ? " (" : "",
            count, seconds);
    if (filter[0])
        fprintf(stderr, "   filter: %s)\n", filter);
    if (!host && in_wsl())
        fprintf(stderr, "   (WSL: this sees WSL's own network only, unless networkingMode=mirrored "
                "is set in .wslconfig)\n");

    struct sigaction ign, alrm, old_int, old_alrm;
    memset(&ign, 0, sizeof ign);
    ign.sa_handler = SIG_IGN;
    sigemptyset(&ign.sa_mask);
    sigaction(SIGINT, &ign, &old_int);      /* Ctrl-C stops tcpdump, not us */
    memset(&alrm, 0, sizeof alrm);
    alrm.sa_handler = on_alarm;
    sigemptyset(&alrm.sa_mask);
    sigaction(SIGALRM, &alrm, &old_alrm);
    stop_now = 0;
    int fds[2], status = 0, started = 0;
    size_t bytes = 0;
    if (pipe(fds) == 0) {
        sv_push(&cmd, NULL);
        pid_t pid = fork();
        if (pid == 0) {
            struct sigaction dfl;
            memset(&dfl, 0, sizeof dfl);
            dfl.sa_handler = SIG_DFL;
            sigemptyset(&dfl.sa_mask);
            sigaction(SIGINT, &dfl, NULL);
            dup2(fds[1], 1);
            close(fds[0]);
            close(fds[1]);
            execvp(cmd.items[0], cmd.items);
            fprintf(stderr, "cnotes: cannot run %s: %s\n", cmd.items[0], strerror(errno));
            _exit(127);
        }
        cmd.len--;
        close(fds[1]);
        if (pid > 0) {
            started = 1;
            if (seconds > 0)
                alarm((unsigned)seconds + (host ? 15 : 1));     /* (the far side stops itself) */
            int signalled = 0;
            char chunk[65536];
            for (;;) {
                if (stop_now && !signalled) {
                    kill(pid, SIGINT);
                    signalled = 1;
                    alarm(5);
                    stop_now = 0;
                } else if (stop_now) {
                    kill(pid, SIGKILL);
                    stop_now = 0;
                }
                ssize_t got = read(fds[0], chunk, sizeof chunk);
                if (got < 0 && errno == EINTR)
                    continue;
                if (got <= 0)
                    break;
                size_t w = 0;
                while (w < (size_t)got) {
                    ssize_t k = write(out, chunk + w, (size_t)got - w);
                    if (k < 0 && errno == EINTR)
                        continue;
                    if (k <= 0)
                        break;
                    w += (size_t)k;
                }
                bytes += w;
            }
            alarm(0);
            cn_waitpid(pid, &status);
        }
        close(fds[0]);
    }
    close(out);
    sigaction(SIGALRM, &old_alrm, NULL);
    sigaction(SIGINT, &old_int, NULL);
    sv_free(&cmd);

    if (!started || bytes <= 24) {          /* (24: a pcap's header, and no packet) */
        int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        unlink(tmp);
        if (started && bytes == 24) {
            fprintf(stderr, "cnotes: no packets%s; nothing kept\n",
                    filter[0] ? " matched the filter" : "");
            return 1;
        }
        fprintf(stderr, "cnotes: the capture did not start (exit %d).", code);
        if (host && code == 255)
            fprintf(stderr, " ssh could not reach %s (what it said is above).\n", host);
        else if (host)
            fprintf(stderr, " On %s, tcpdump must be installed and allowed: run as root, "
                    "with --sudo where sudo needs no password for it, or after "
                    "sudo setcap cap_net_raw,cap_net_admin=eip $(command -v tcpdump) there.\n",
                    host);
        else
            fprintf(stderr, " tcpdump needs root: add --sudo, or once: "
                    "sudo setcap cap_net_raw,cap_net_admin=eip $(command -v tcpdump)\n");
        return 1;
    }

    /* what it holds */
    Buf text = {0}, sum = {0}, head = {0};
    long packets = 0;
    if (have("tcpdump")) {
        char *rd[] = { "tcpdump", "-nn", "-r", tmp, NULL };
        hosts_run(rd, &text);               /* (reading a file needs no root) */
        if (text.len > READ_KEEP)
            text.s[READ_KEEP] = '\0';
    }
    capture_summary(text.s, SUMMARY_LINES, &sum, &head, &packets);
    buf_free(&text);

    char folder[1024], name[200], put_rel[1024];
    int copied = 0;
    if (c->set->engagement[0])
        ev_dir(c->set, "capture", folder, sizeof folder);   /* an engagement: kept as evidence */
    else
        attach_folder(c->set, rel, folder, sizeof folder);
    capture_name((long long)cn_now(), host ? host : "", name, sizeof name);
    if (attach_put(v, folder, name, tmp, NULL, 0, 0, put_rel, sizeof put_rel, &copied, err,
                   sizeof err) != 0) {
        fprintf(stderr, "cnotes: %s (the capture is still in %s)\n", err, tmp);
        buf_free(&sum);
        buf_free(&head);
        return 1;
    }
    unlink(tmp);
    Buf body = {0};
    attach_link(v, rel, put_rel, c->set->markdown_links, &body);
    buf_adds(&body, "\n\n");
    if (have("tcpdump"))
        buf_adds(&body, sum.s ? sum.s : "");
    else
        buf_adds(&body, "- (install tcpdump here to see what it holds)\n");
    if (head.len)
        buf_adds(&body, "\nThe first packets:\n");
    char when[40], heading[700];
    when_now(when, sizeof when);
    snprintf(heading, sizeof heading, "%s capture on %s (%s%s%.400s)", when,
             host ? host : "this computer", iface[0] ? iface : "any", filter[0] ? ", " : "",
             filter);
    int rc = add_section(c->root, rel, heading, body.s, head.s);
    if (rc == 0) {
        printf("kept %s (%ld packets, %zu bytes) in %s, with what it holds\n", put_rel, packets,
               bytes, rel);
        char sha[65] = "", *kept = ops_note_path(c->root, put_rel);
        ev_sha256_file(kept, sha);
        free(kept);
        char logcmd[900];
        snprintf(logcmd, sizeof logcmd, "capture %.80s%s%.64s -> %.600s", host ? host : "here",
                 iface[0] ? " -i " : "", iface[0] ? iface : "", put_rel);
        ev_log(c->root, logcmd, 0, -1, sha);
    }
    buf_free(&body);
    buf_free(&sum);
    buf_free(&head);
    return rc == 0 ? 0 : 1;
}

/* ------------------------------------------------------------------- net */

/* A word that names a host's note becomes its host; *note gets the note. */
static void resolve(const Ctx *c, const Vault *v, char **word, char *port, size_t pn, long *note)
{
    *note = -1;
    long idx = hosts_find(v, c->set->ssh_folder, *word);
    if (idx < 0)
        return;
    HostSession hs;
    char err[300];
    const Note *n = &v->notes[idx];
    if (hosts_session(n, n->title, &hs, err, sizeof err) != 0 || !hs.host[0])
        return;
    *note = idx;
    free(*word);
    *word = xstrdup(hs.host);
    if (port)
        snprintf(port, pn, "%s", hs.port[0] ? hs.port : "");
}

int cmd_net(const Ctx *c, const Vault *v)
{
    int kind = c->argc ? nettool_kind(c->argv[0]) : -1;
    if (kind < 0) {
        fprintf(stderr, "usage: cnotes net ping|trace|dns|port|http TARGET [...] [--note NOTE] "
                "[--dry-run]\n"
                "  cnotes net ping web01            (a host's note, or any host or address)\n"
                "  cnotes net dns example.com MX @1.1.1.1\n"
                "  cnotes net port web01 22 443\n"
                "  cnotes net http intranet.example.com --note \"Intranet\"\n");
        return 2;
    }
    const char *note_name = NULL;
    int dry = c->dry;
    StrVec words = {0};
    for (int i = 1; i < c->argc; i++) {
        if (!strcmp(c->argv[i], "--note")) {
            if (!(note_name = value(c, &i, "--note"))) {
                sv_free(&words);
                return 2;
            }
        } else if (!strcmp(c->argv[i], "--dry-run")) {
            dry = 1;
        } else {
            sv_push(&words, xstrdup(c->argv[i]));
        }
    }
    long hnote = -1;
    char hport[8] = "";
    if (words.len)
        resolve(c, v, &words.items[0], hport, sizeof hport, &hnote);
    if (kind == NT_PORT && words.len == 1 && hnote >= 0)   /* a host's note: its session's port */
        sv_push(&words, xstrdup(hport[0] ? hport : "22"));
    if (kind == NT_PORT && !dry) {          /* cnotes's own: no tool, no shell */
        if (words.len < 2) {
            fprintf(stderr, "cnotes net port HOST PORT...\n");
            sv_free(&words);
            return 2;
        }
        if (!nettool_target_ok(words.items[0])) {
            fprintf(stderr, "cnotes: '%s' is not a host or an address\n", words.items[0]);
            sv_free(&words);
            return 2;
        }
        int worst = 0;
        Buf all = {0};
        for (size_t i = 1; i < words.len; i++) {
            int p = number(words.items[i], 1, 65535);
            if (p < 0) {
                fprintf(stderr, "cnotes: '%s' is not a port (1 to 65535)\n", words.items[i]);
                sv_free(&words);
                buf_free(&all);
                return 2;
            }
            char said[300], line[400];
            int r = nettool_port(words.items[0], p, 3000, said, sizeof said);
            snprintf(line, sizeof line, "%s port %d: %s\n", words.items[0], p, said);
            fputs(line, stdout);
            fflush(stdout);
            buf_adds(&all, line);
            if (r > worst)
                worst = r;
        }
        int rc = worst == 0 ? 0 : 1;
        if (note_name) {
            long ni = find_note(v, note_name);
            char when[40], heading[400];
            when_now(when, sizeof when);
            snprintf(heading, sizeof heading, "%s port %s", when, words.items[0]);
            if (ni < 0 || add_section(c->root, v->notes[ni].rel, heading, NULL, all.s) != 0)
                rc = 1;
        }
        char lc[200];
        snprintf(lc, sizeof lc, "net port %.120s", words.items[0]);
        ev_log(c->root, lc, rc, -1, "");
        buf_free(&all);
        sv_free(&words);
        return rc;
    }
    StrVec lines = {0};
    char err[400];
    char *exe = cn_self_exe();
    int bad = nettool_lines(kind, &words, exe ? exe : "cnotes", have, &lines, err, sizeof err);
    free(exe);
    if (bad) {
        fprintf(stderr, "cnotes: %s\n", err);
        sv_free(&words);
        return 2;
    }
    if (dry) {
        for (size_t i = 0; i < lines.len; i++)
            printf("would run: %s\n", lines.items[i]);
        sv_free(&lines);
        sv_free(&words);
        return 0;
    }
    long ni = note_name ? find_note(v, note_name) : -1;
    if (note_name && ni < 0) {
        sv_free(&lines);
        sv_free(&words);
        return 1;
    }
    Buf out = {0};
    int code = 0;
    for (size_t i = 0; i < lines.len; i++) {
        printf("$ %s\n", lines.items[i]);
        fflush(stdout);
        buf_adds(&out, "$ ");
        buf_adds(&out, lines.items[i]);
        buf_adds(&out, "\n");
        Buf both = {0};                     /* (its errors are part of the answer) */
        buf_adds(&both, lines.items[i]);
        buf_adds(&both, " 2>&1");
        FILE *p = popen(both.s, "r");
        buf_free(&both);
        if (!p) {
            code = 127;
            break;
        }
        char chunk[4096];
        size_t got;
        while ((got = fread(chunk, 1, sizeof chunk, p)) > 0) {
            fwrite(chunk, 1, got, stdout);
            fflush(stdout);
            if (out.len < (4u << 20))
                buf_add(&out, chunk, got);
        }
        int st = pclose(p);
        code = WIFEXITED(st) ? WEXITSTATUS(st) : 1;
    }
    int rc = code == 0 ? 0 : 1;
    {
        char lc[220];
        snprintf(lc, sizeof lc, "net %s %.120s", nettool_name(kind), words.len ? words.items[0] : "");
        ev_log(c->root, lc, code, -1, "");
    }
    if (ni >= 0) {
        char when[40], heading[400];
        when_now(when, sizeof when);
        snprintf(heading, sizeof heading, "%s %s %s (exit %d)", when, nettool_name(kind),
                 words.items[0], code);
        Redactor rd;
        char rerr[300];
        char *safe = NULL;
        if (redactor_init(&rd, c->set->ssh_redact_builtin, c->set->ssh_redact, rerr,
                          sizeof rerr) == 0) {
            size_t ol;
            safe = redact(&rd, out.s ? out.s : "", out.len, &ol);
            redactor_free(&rd);
        }
        if (add_section(c->root, v->notes[ni].rel, heading, NULL, safe ? safe : out.s) != 0)
            rc = 1;
        free(safe);
    }
    buf_free(&out);
    sv_free(&lines);
    sv_free(&words);
    return rc;
}
