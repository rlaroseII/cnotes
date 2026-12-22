/*
 * cnotes ir HOST|here [--sudo] [--days N] [--only a,b] [--history]
 *                     [--note NOTE] [--no-note] [--dry-run]
 * What an incident responder needs from a machine before anything else
 * touches it: one read-only script over one ssh session (ir.c), the most
 * short-lived things first. Each piece is a file in
 * evidence/ir/HOST-STAMP/, with the script that made them and a SHA256SUMS
 * of them all; the activity log has that file's SHA-256, so the whole
 * collection can be checked later (sha256sum -c SHA256SUMS). The host's
 * note gets a dated section: what was collected and what is worth a look,
 * as tasks.
 *
 * cnotes case new NAME [--dir DIR]     a vault for one incident
 * cnotes case add [--at WHEN] TEXT     a line in its timeline (UTC)
 * cnotes case                          where it stands
 */
#define _XOPEN_SOURCE 700
#include "cli.h"
#include "evidence.h"
#include "hosts.h"
#include "inventory.h"
#include "ir.h"
#include "ops.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static void utc(time_t t, const char *fmt, char *out, size_t n)
{
    struct tm tmv;
    gmtime_r(&t, &tmv);
    strftime(out, n, fmt, &tmv);
}

static char *in_vault(const char *root, const char *rel)
{
    Buf b = {0};
    buf_adds(&b, root);
    buf_adds(&b, "/");
    buf_adds(&b, rel);
    return buf_take(&b);
}

/* --- the case's timeline ------------------------------------------------- */

/* A line in timeline.md, if this vault is a case. 0; 1 if it is not one;
 * -1 if it could not be written. */
static int timeline(const Ctx *c, const char *stamp, const char *what)
{
    char *path = in_vault(c->root, "timeline.md");
    char *text = c->set->engagement[0] ? read_file(path) : NULL;
    int rc = 1;
    if (text) {
        char *with = ir_timeline_add(text, stamp, what);
        rc = write_file_atomic(path, with, strlen(with)) == 0 ? 0 : -1;
        if (rc)
            fprintf(stderr, "cnotes: cannot write %s\n", path);
        free(with);
    }
    free(text);
    free(path);
    return rc;
}

/* --- running it ---------------------------------------------------------- */

static int random_token(char *out, size_t n)
{
    unsigned char r[12];
    FILE *f = fopen("/dev/urandom", "rb");
    size_t got = f ? fread(r, 1, sizeof r, f) : 0;
    if (f)
        fclose(f);
    if (got != sizeof r || n < 2 * sizeof r + 1)
        return -1;
    for (size_t i = 0; i < sizeof r; i++)
        snprintf(out + 2 * i, 3, "%02x", r[i]);
    return 0;
}

/* Runs argv with `script` on its standard input (a file already removed),
 * its messages on ours. `first` is when its first output came. Ctrl-C stops
 * it, not cnotes: what came by then is kept. Its exit status, or -1. */
static int run_script(char **argv, const Buf *script, Buf *out, time_t *first)
{
    char tmp[] = "/tmp/cnotes-ir-XXXXXX";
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
    int fds[2];
    if (lseek(in, 0, SEEK_SET) != 0 || pipe(fds) != 0) {
        close(in);
        return -1;
    }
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
        execvp(argv[0], argv);
        fprintf(stderr, "cnotes: cannot run %s: %s\n", argv[0], strerror(errno));
        _exit(127);
    }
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

/* `rel`/`name` with these bytes, not to be written again, and its line in
 * the sums. */
static int keep(const char *root, const char *rel, const char *name, const char *data, size_t len,
                Buf *sums)
{
    char sha[65];
    Buf p = {0};
    buf_adds(&p, root);
    buf_adds(&p, "/");
    buf_adds(&p, rel);
    buf_adds(&p, "/");
    buf_adds(&p, name);
    int rc = write_file_atomic(p.s, data ? data : "", len);
    if (rc == 0) {
        chmod(p.s, 0400);
        if (sums) {
            ev_sha256_hex(data ? data : "", len, sha);
            buf_adds(sums, sha);
            buf_adds(sums, "  ");
            buf_adds(sums, name);
            buf_adds(sums, "\n");
        }
    } else {
        fprintf(stderr, "cnotes: cannot write %s: %s\n", p.s, strerror(errno));
    }
    buf_free(&p);
    return rc;
}

static void ir_usage(void)
{
    fprintf(stderr,
            "usage: cnotes ir HOST|here [--sudo] [--days N] [--only PIECE,PIECE] [--history]\n"
            "                 [--note NOTE] [--no-note] [--dry-run]\n"
            "       cnotes ir pieces             what it collects\n"
            "  cnotes ir web01 --sudo       (a host's note; --sudo: sudo needs no password there)\n"
            "  cnotes ir admin@10.0.0.9     (no note yet: one is made)\n"
            "  cnotes ir here --sudo        (this computer)\n");
}

int cmd_ir(const Ctx *c, const Vault *v)
{
    const char *host = NULL, *note_name = NULL;
    int sudo = 0, days = 7, history = 0, no_note = 0, dry = c->dry;
    StrVec only = {0};
    for (int i = 0; i < c->argc; i++) {
        const char *a = c->argv[i];
        const char *val = i + 1 < c->argc && c->argv[i + 1][0] ? c->argv[i + 1] : NULL;
        if (!strcmp(a, "--sudo")) {
            sudo = 1;
        } else if (!strcmp(a, "--history")) {
            history = 1;
        } else if (!strcmp(a, "--no-note")) {
            no_note = 1;
        } else if (!strcmp(a, "--dry-run")) {
            dry = 1;
        } else if (!strcmp(a, "--days") || !strcmp(a, "--only") || !strcmp(a, "--note")) {
            if (!val) {
                fprintf(stderr, "cnotes: %s needs a value\n", a);
                sv_free(&only);
                return 2;
            }
            i++;
            if (!strcmp(a, "--note")) {
                note_name = val;
            } else if (!strcmp(a, "--days")) {
                char *e;
                long d = strtol(val, &e, 10);
                if (*e || d < 1 || d > 3650) {
                    fprintf(stderr, "cnotes: --days is 1 to 3650\n");
                    sv_free(&only);
                    return 2;
                }
                days = (int)d;
            } else {
                for (const char *p = val; *p;) {
                    size_t l = strcspn(p, ",");
                    char *name = xstrndup(p, l);
                    if (l && !ir_piece_ok(name)) {
                        fprintf(stderr, "cnotes: no piece '%s' (cnotes ir pieces lists them)\n",
                                name);
                        free(name);
                        sv_free(&only);
                        return 2;
                    }
                    if (l)
                        sv_push(&only, name);
                    else
                        free(name);
                    p += l + (p[l] == ',');
                }
            }
        } else if (a[0] == '-' || host) {
            ir_usage();
            sv_free(&only);
            return 2;
        } else {
            host = a;
        }
    }
    if (!host) {
        ir_usage();
        sv_free(&only);
        return 2;
    }
    if (!strcmp(host, "pieces")) {
        for (size_t i = 0; IR_PIECES[i].name; i++)
            printf("%-14s %s%s\n", IR_PIECES[i].name, IR_PIECES[i].what,
                   IR_PIECES[i].root ? " (root sees all of it)" : "");
        sv_free(&only);
        return 0;
    }
    int here = !strcmp(host, "here");

    /* where it runs */
    HostSession hs;
    memset(&hs, 0, sizeof hs);
    long hidx = -1;
    NewSession ns;
    memset(&ns, 0, sizeof ns);
    char err[600] = "";
    if (!here) {
        if (!(c->set->protocols & (1 << PROTO_SSH))) {
            fprintf(stderr, "cnotes: ssh is turned off (protocols)\n");
            sv_free(&only);
            return 1;
        }
        hidx = hosts_find(v, c->set->ssh_folder, host);
        if (hidx >= 0) {
            const Note *hn = &v->notes[hidx];
            if (hosts_session(hn, hn->title, &hs, err, sizeof err) != 0) {
                fprintf(stderr, "cnotes: %s\n", err);
                sv_free(&only);
                return 1;
            }
        } else {                            /* an address: a note is made once it answered */
            if (hosts_parse_new(host, &ns, err, sizeof err) != 0) {
                fprintf(stderr, "cnotes: no host note '%s', and as an address: %s\n", host, err);
                sv_free(&only);
                return 1;
            }
            hs.proto = ns.proto;
            snprintf(hs.target, sizeof hs.target, "%s", ns.target);
            snprintf(hs.port, sizeof hs.port, "%s", ns.port);
            hidx = hosts_find(v, c->set->ssh_folder, ns.name);
        }
        if (hs.proto != PROTO_SSH) {
            fprintf(stderr, "cnotes: %s is a %s session; ir needs ssh\n", host,
                    hosts_proto_name(hs.proto));
            sv_free(&only);
            return 1;
        }
    }
    long in_note = -1;
    if (note_name) {
        in_note = vault_find_rel(v, note_name);
        if (in_note < 0)
            in_note = vault_resolve(v, note_name);
        if (in_note < 0) {
            fprintf(stderr, "cnotes: no note named '%s'\n", note_name);
            sv_free(&only);
            return 1;
        }
    }

    char token[32];
    if (random_token(token, sizeof token) != 0) {
        fprintf(stderr, "cnotes: cannot read /dev/urandom\n");
        sv_free(&only);
        return 1;
    }
    Buf script = {0};
    ir_script(token, days, &only, history, &script);
    int asked = 0;
    for (size_t i = 0; IR_PIECES[i].name; i++)
        asked += only.len ? sv_has_i(&only, IR_PIECES[i].name) ||
                                (history && !strcmp(IR_PIECES[i].name, IR_HISTORY))
                          : history || strcmp(IR_PIECES[i].name, IR_HISTORY) != 0;
    sv_free(&only);
    StrVec cmd = {0};
    int me_root = here && geteuid() == 0;
    if (here) {
        if (sudo && !me_root)
            sv_push(&cmd, xstrdup("sudo"));
        sv_push(&cmd, xstrdup("sh"));
        sv_push(&cmd, xstrdup("-s"));
    } else {
        StrVec args = {0};
        hs.x11 = 0;
        sv_push(&args, xstrdup("-T"));
        hosts_session_args(&hs, &args);
        sv_push(&args, xstrdup(sudo ? "sudo -n sh -s" : "sh -s"));
        ssh_argv(c, &args, &cmd);
        sv_free(&args);
    }
    if (dry) {
        printf("would run:");
        for (size_t i = 0; i < cmd.len; i++)
            printf(" %s", cmd.items[i]);
        printf("\nwith this on its standard input:\n\n%s", script.s);
        sv_free(&cmd);
        buf_free(&script);
        return 0;
    }

    const char *name = here ? "this-computer"
                       : hidx >= 0 ? v->notes[hidx].title : ns.name;
    char safe[90];
    size_t sl = 0;
    for (const char *p = name; *p && sl + 1 < sizeof safe; p++) {
        int ok = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                 (*p >= '0' && *p <= '9') || *p == '_' || (*p == '.' && sl);
        safe[sl++] = ok ? *p : '-';
    }
    safe[sl] = '\0';

    fprintf(stderr, "-- collecting from %s (%d pieces, most short-lived first); it reads and "
            "changes nothing there. Ctrl-C keeps what came\n", here ? "this computer" : name, asked);
    Buf raw = {0};
    time_t t0 = cn_now(), first = t0;
    sv_push(&cmd, NULL);
    int code = run_script(cmd.items, &script, &raw, &first);
    cmd.len--;
    time_t t1 = cn_now();
    IrParts parts = {0};
    ir_parse(raw.s ? raw.s : "", raw.len, token, &parts);
    buf_free(&raw);
    if (!parts.len) {
        fprintf(stderr, "cnotes: nothing came back (exit %d).", code);
        if (!here && code == 255)
            fprintf(stderr, " ssh could not log in to %s (what it said is above).\n", name);
        else if (sudo && !here)
            fprintf(stderr, " --sudo needs a sudo that asks no password there (sudo -n); without "
                    "--sudo it collects what that user may read, or log in as root.\n");
        else
            fprintf(stderr, " What went wrong is above.\n");
        sv_free(&cmd);
        buf_free(&script);
        ir_parts_free(&parts);
        return 1;
    }

    /* the evidence */
    char stamp[24], dir[900], base[600];
    utc(t0, "%Y%m%dT%H%M%SZ", stamp, sizeof stamp);
    ev_dir(c->set, "ir", base, sizeof base);
    struct stat st;
    for (int k = 1; k < 1000; k++) {        /* (two in one second) */
        char again[8] = "";
        if (k > 1)
            snprintf(again, sizeof again, "-%d", k);
        snprintf(dir, sizeof dir, "%s/%s-%s%s", base, safe, stamp, again);
        char *abs = in_vault(c->root, dir);
        int there = stat(abs, &st) == 0;
        free(abs);
        if (!there)
            break;
    }
    char *marker = in_vault(c->root, dir);
    Buf mp = {0};
    buf_adds(&mp, marker);
    buf_adds(&mp, "/x");
    cn_mkdir_parents(mp.s);
    buf_free(&mp);
    free(marker);

    const IrPart *clock = ir_part(&parts, "clock");
    int known_root = clock != NULL, was_root = clock && strstr(clock->data, "uid=0(") != NULL;
    Buf sums = {0}, about = {0}, cut = {0};
    int bad = 0, whole = 0;
    for (size_t i = 0; i < parts.len; i++) {
        char fn[60];
        snprintf(fn, sizeof fn, "%s.txt", parts.items[i].name);
        bad |= keep(c->root, dir, fn, parts.items[i].data, parts.items[i].len, &sums) != 0;
        int full = parts.items[i].len >= IR_PIECE_MAX;
        whole += parts.items[i].whole && !full;
        if (!parts.items[i].whole || full) {
            buf_adds(&cut, cut.len ? ", " : "");
            buf_adds(&cut, parts.items[i].name);
            buf_adds(&cut, full ? " (cut at 8 MB)" : " (cut short)");
        }
    }
    bad |= keep(c->root, dir, "script.sh", script.s, script.len, &sums) != 0;
    char from[24], to[24], src[90], line[700];
    utc(t0, "%Y-%m-%dT%H:%M:%SZ", from, sizeof from);
    utc(t1, "%Y-%m-%dT%H:%M:%SZ", to, sizeof to);
    ev_source(src, sizeof src);
    snprintf(line, sizeof line, "host: %.200s\nreached as: %.300s\ncollected from: %s\nstarted: %s\n"
             "ended: %s\n", name, here ? "this computer" : hs.target, src, from, to);
    buf_adds(&about, line);
    snprintf(line, sizeof line, "as root: %s\ndays looked back: %d\npieces: %d of %d whole\n",
             !known_root ? "not known (no clock piece)" : was_root ? "yes" : "no", days, whole, asked);
    buf_adds(&about, line);
    if (cut.len) {
        buf_adds(&about, "not whole: ");
        buf_adds(&about, cut.s);
        buf_adds(&about, "\n");
    }
    snprintf(line, sizeof line, "exit: %d\n", code);
    buf_adds(&about, line);
    bad |= keep(c->root, dir, "collection.txt", about.s, about.len, &sums) != 0;
    bad |= keep(c->root, dir, "SHA256SUMS", sums.s, sums.len, NULL) != 0;
    char sha[65];
    ev_sha256_hex(sums.s ? sums.s : "", sums.len, sha);
    buf_free(&sums);
    buf_free(&about);
    buf_free(&script);
    if (bad) {
        fprintf(stderr, "cnotes: the evidence in %s is not complete\n", dir);
        buf_free(&cut);
        ir_parts_free(&parts);
        sv_free(&cmd);
        return 1;
    }
    char logcmd[1200];
    snprintf(logcmd, sizeof logcmd, "ir %.80s%s -> %.700s/SHA256SUMS", here ? "here" : name,
             sudo ? " --sudo" : "", dir);
    ev_log(c->root, logcmd, code, (long)(t1 - t0), sha);
    char what[1200];
    snprintf(what, sizeof what, "Collected evidence from %.200s (%d pieces): %.700s", name, whole, dir);
    timeline(c, from, what);

    /* what is worth a look */
    StrVec look = {0};
    ir_triage(&parts, (long long)first, &look);
    ir_parts_free(&parts);
    printf("kept %d of %d pieces in %s\n", whole, asked, dir);
    if (cut.len)
        printf("not whole: %s\n", cut.s);
    if (known_root && !was_root)
        printf("collected without root: other users' processes, sockets, keys and logs are "
               "missing or partial%s\n", sudo ? "" : " (--sudo)");
    if (look.len) {
        printf("worth a look:\n");
        for (size_t i = 0; i < look.len; i++)
            printf("  - %s\n", look.items[i]);
    } else {
        printf("nothing stood out to cnotes's few checks: that does not mean it is clean\n");
    }

    int rc = 0;
    if (!no_note) {
        char rel[1024];
        int have_note = 1;
        if (in_note >= 0) {
            snprintf(rel, sizeof rel, "%s", v->notes[in_note].rel);
        } else if (here) {
            int created;
            if (ops_daily_note(v, c->set, cn_now(), rel, sizeof rel, &created, err,
                               sizeof err) != 0) {
                fprintf(stderr, "cnotes: %s\n", err);
                have_note = 0;
            }
        } else if (hidx >= 0) {
            snprintf(rel, sizeof rel, "%s", v->notes[hidx].rel);
        } else {
            snprintf(rel, sizeof rel, "%s%s%s%s%s", c->set->ssh_folder,
                     c->set->ssh_folder[0] ? "/" : "", ns.folder, ns.folder[0] ? "/" : "", ns.name);
            char *path = ops_note_path(c->root, rel);
            if (stat(path, &st) != 0) {
                ImportSet set = {0};
                ImportHost *h = inv_add_host(&set, ns.name);
                inv_set(h, "host", ns.target);
                inv_set(h, "port", ns.port);
                char *text = inv_note_text(h);
                cn_mkdir_parents(path);
                have_note = write_file_atomic(path, text, strlen(text)) == 0;
                if (have_note)
                    printf("made %s\n", rel);
                free(text);
                inv_import_free(&set);
            }
            free(path);
        }
        if (have_note) {
            Buf body = {0};
            char when[40], heading[80];
            struct tm tmv;
            localtime_r(&t0, &tmv);
            strftime(when, sizeof when, "%Y-%m-%d %H:%M", &tmv);
            snprintf(heading, sizeof heading, "%s evidence collected", when);
            buf_adds(&body, "- `");
            buf_adds(&body, dir);
            buf_adds(&body, "/`\n- SHA256SUMS: `");
            buf_adds(&body, sha);
            snprintf(line, sizeof line, "`\n- %d of %d pieces, %s to %s%s\n", whole, asked, from, to,
                     known_root && !was_root ? ", without root" : "");
            buf_adds(&body, line);
            if (cut.len) {
                buf_adds(&body, "- not whole: ");
                buf_adds(&body, cut.s);
                buf_adds(&body, "\n");
            }
            if (look.len) {
                buf_adds(&body, "\nWorth a look (facts, not verdicts):\n\n");
                for (size_t i = 0; i < look.len; i++) {
                    buf_adds(&body, "- [ ] ");
                    buf_adds(&body, look.items[i]);
                    buf_adds(&body, "\n");
                }
            } else {
                buf_adds(&body, "- nothing stood out to cnotes's few checks: that does not mean "
                                "it is clean\n");
            }
            char *path = ops_note_path(c->root, rel), *text = read_file(path);
            char *with = hosts_add_visit(text ? text : "", heading, body.s);
            have_note = write_file_atomic(path, with, strlen(with)) == 0;
            free(with);
            free(text);
            free(path);
            buf_free(&body);
            if (have_note)
                printf("in %s\n", rel);
        }
        if (!have_note) {
            fprintf(stderr, "cnotes: the note could not be written; the evidence is kept\n");
            rc = 1;
        }
    }
    sv_free(&look);
    buf_free(&cut);
    sv_free(&cmd);
    return rc ? rc : whole < asked;
}

/* --- cnotes case --------------------------------------------------------- */

static int case_new(const char *name, const char *dir)
{
    if (!engage_name_ok(name)) {
        fprintf(stderr, "cnotes: a case's name is letters, digits, - _ . (e.g. "
                "2026-12-web01)\n");
        return 2;
    }
    Buf root = {0};
    buf_adds(&root, dir && dir[0] ? dir : ".");
    buf_adds(&root, "/");
    buf_adds(&root, name);
    struct stat st;
    if (stat(root.s, &st) == 0) {
        fprintf(stderr, "cnotes: %s already exists\n", root.s);
        buf_free(&root);
        return 1;
    }
    cn_mkdir_parents(root.s);
    if (mkdir(root.s, 0700) != 0) {
        fprintf(stderr, "cnotes: cannot make %s: %s\n", root.s, strerror(errno));
        buf_free(&root);
        return 1;
    }
    char now[24], text[1500];
    utc(cn_now(), "%Y-%m-%dT%H:%M:%SZ", now, sizeof now);
    int bad = 0;
    snprintf(text, sizeof text, "# This vault is a cnotes incident case.\nengagement = %s\n", name);
    bad |= engage_write(root.s, ".cnotes/config", text);
    snprintf(text, sizeof text,
             "---\ncase: %s\nopened: %s\nstatus: open\nseverity:\nlead:\n---\n# %s\n\n"
             "[[timeline]], [[indicators]]\n\n## What is known\n\n- \n\n## What is not known yet\n\n"
             "- \n\n## Affected\n\n- \n\n## Done\n\n- \n\n## Next\n\n"
             "- [ ] Collect evidence before anything is rebooted or cleaned: `cnotes ir HOST --sudo`\n"
             "- [ ] Decide on containment\n", name, now, name);
    bad |= engage_write(root.s, "README.md", text);
    snprintf(text, sizeof text,
             "# Timeline\n\nWhat happened, and what was done, in UTC. `cnotes case add TEXT` adds a "
             "line for now; `cnotes case add --at \"2026-12-22 03:10\" TEXT` puts one where it "
             "belongs.\n\n- %s Case opened\n", now);
    bad |= engage_write(root.s, "timeline.md", text);
    bad |= engage_write(root.s, "indicators.md",
                        "# Indicators\n\nAddresses, names, hashes, accounts and files tied to this "
                        "incident.\n\n| Kind | Value | Where it was seen | First seen (UTC) |\n"
                        "|---|---|---|---|\n");
    bad |= engage_write(root.s, "hosts/README.md",
                        "# Hosts\n\nOne note per machine in the case; `cnotes ir` makes them.\n");
    bad |= engage_write(root.s, "findings/README.md",
                        "# Findings\n\nOne note per finding, linked from [[timeline]].\n");
    bad |= engage_write(root.s, "evidence/README.md",
                        "# Evidence\n\nKept as collected. `sha256sum -c SHA256SUMS` in a "
                        "collection's folder checks it; the activity log (log.md) has the start of "
                        "that file's own SHA-256.\n");
    if (bad) {
        fprintf(stderr, "cnotes: some files could not be written in %s\n", root.s);
    } else {
        printf("opened the case %s in %s\n", name, root.s);
        printf("  cd %s && cnotes ir admin@HOST --sudo     evidence first\n", root.s);
        printf("  cnotes case add TEXT                      a line in the timeline\n");
    }
    buf_free(&root);
    return bad ? 1 : 0;
}

int cmd_case(const Ctx *c, const Vault *v)
{
    static const char use[] = "usage: cnotes case new NAME [--dir DIR]\n"
                              "       cnotes case add [--at \"YYYY-MM-DD HH:MM\"] TEXT   (UTC)\n"
                              "       cnotes case                     where it stands\n";
    const char *sub = c->argc ? c->argv[0] : "";
    if (!strcmp(sub, "new")) {
        const char *dir = NULL, *name = NULL;
        for (int i = 1; i < c->argc; i++) {
            if (!strcmp(c->argv[i], "--dir") && i + 1 < c->argc) {
                dir = c->argv[++i];
            } else if (c->argv[i][0] != '-' && !name) {
                name = c->argv[i];
            } else {
                name = NULL;
                break;
            }
        }
        if (!name) {
            fputs(use, stderr);
            return 2;
        }
        return case_new(name, dir);
    }
    if (c->argc && strcmp(sub, "add") != 0) {
        fputs(use, stderr);
        return 2;
    }
    char *tp = in_vault(c->root, "timeline.md");
    char *text = c->set->engagement[0] ? read_file(tp) : NULL;
    free(tp);
    if (!text) {
        if (c->argc)
            fprintf(stderr, "cnotes: this vault is not a case (cnotes case new NAME opens one)\n");
        else
            printf("This vault is not a case. cnotes case new NAME opens one.\n");
        return c->argc ? 1 : 0;
    }
    if (c->argc) {
        char stamp[24];
        utc(cn_now(), "%Y-%m-%dT%H:%M:%SZ", stamp, sizeof stamp);
        free(text);
        Buf t = {0};
        for (int i = 1; i < c->argc; i++) {
            if (i == 1 && !strcmp(c->argv[i], "--at")) {
                if (i + 1 >= c->argc || ir_stamp(c->argv[i + 1], stamp, sizeof stamp) != 0) {
                    fprintf(stderr, "cnotes: --at is a UTC time like \"2026-12-22 03:10\"\n");
                    return 2;
                }
                i++;
                continue;
            }
            buf_adds(&t, t.len ? " " : "");
            buf_adds(&t, c->argv[i]);
        }
        if (!t.len) {
            fputs(use, stderr);
            return 2;
        }
        int rc = timeline(c, stamp, t.s);
        if (rc == 0)
            printf("%s %s\n", stamp, t.s);
        buf_free(&t);
        return rc == 0 ? 0 : 1;
    }
    int hosts = 0, findings = 0, open = 0;
    const char *hf = c->set->ssh_folder;
    for (size_t i = 0; i < v->count; i++) {
        const Note *n = &v->notes[i];
        hosts += hosts_is_session(n, hf);
        findings += !strncmp(n->rel, "findings/", 9) && strcmp(n->rel, "findings/README") != 0;
        for (const char *p = n->text; p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL)
            open += !strncmp(p, "- [ ] ", 6);
    }
    printf("Case: %s\nHosts: %d    Findings: %d    Open tasks: %d\n\nTimeline, the latest:\n",
           c->set->engagement, hosts, findings, open);
    StrVec lines = {0};
    for (const char *p = text; *p;) {
        size_t l = strcspn(p, "\n");
        char stamp[24];
        if (l > 22 && !strncmp(p, "- ", 2) && p[22] == ' ') {
            snprintf(stamp, sizeof stamp, "%.20s", p + 2);
            char chk[24];
            if (ir_stamp(stamp, chk, sizeof chk) == 0)
                sv_push(&lines, xstrndup(p + 2, l - 2));
        }
        p += l + (p[l] == '\n');
    }
    for (size_t i = lines.len > 10 ? lines.len - 10 : 0; i < lines.len; i++)
        printf("  %s\n", lines.items[i]);
    sv_free(&lines);
    free(text);
    return 0;
}
