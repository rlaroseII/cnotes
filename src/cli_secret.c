/*
 * cnotes secret HOST: a host's password, from the password manager its
 * note names (secret: pass:network/sw01), to the clipboard for 30 seconds;
 * and the askpass side of a session: ssh asks cnotes, cnotes asks the
 * manager, and the password goes to ssh alone (not typed into tmux, so
 * never in a pane's history or a recording). cnotes keeps nothing.
 */
#define _XOPEN_SOURCE 700
#include "cli.h"
#include "clip.h"
#include "hosts.h"
#include "secrets.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define CLEAR_AFTER 30                      /* seconds on the clipboard */

/* keepassxc_database, ~ for the home folder */
static void kdbx_path(const Settings *s, char *out, size_t n)
{
    const char *k = s->keepassxc_database, *home = getenv("HOME");
    if (k[0] == '~' && k[1] == '/' && home)
        snprintf(out, n, "%s%s", home, k + 1);
    else
        snprintf(out, n, "%s", k);
}

/* Runs the manager's program: its output to a pipe, its questions (a master
 * password) on `tty` if >= 0, else this program's own stdin and stderr. */
int secret_fetch(const Settings *s, const char *ref, int tty, char *buf, size_t n,
                 char *err, size_t errlen)
{
    char kdbx[1024];
    kdbx_path(s, kdbx, sizeof kdbx);
    StrVec argv = {0};
    if (secret_argv(ref, kdbx, &argv, err, errlen) != 0)
        return -1;
    if (!hosts_installed(argv.items[0])) {
        snprintf(err, errlen, "%s is not installed (for secret: %.60s)", argv.items[0], ref);
        sv_free(&argv);
        return -1;
    }
    sv_push(&argv, NULL);
    int p[2];
    if (pipe(p) != 0) {
        snprintf(err, errlen, "no pipe: %s", strerror(errno));
        argv.len--;
        sv_free(&argv);
        return -1;
    }
    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    if (pid == 0) {
        if (tty >= 0) {
            dup2(tty, 0);
            dup2(tty, 2);
        }
        dup2(p[1], 1);
        close(p[0]);
        if (p[1] > 2)
            close(p[1]);
        if (tty > 2)
            close(tty);
        execvp(argv.items[0], argv.items);
        _exit(127);
    }
    close(p[1]);
    argv.len--;
    const char *prog = secret_program(ref);
    sv_free(&argv);
    if (pid < 0) {
        close(p[0]);
        snprintf(err, errlen, "cannot run %s: %s", prog, strerror(errno));
        return -1;
    }
    char out[8192];
    size_t len = 0;
    for (;;) {
        ssize_t r = read(p[0], out + len, sizeof out - 1 - len);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            break;
        len += (size_t)r;
        if (len >= sizeof out - 1) {        /* (more than any password: drain the rest) */
            char junk[512];
            while (read(p[0], junk, sizeof junk) > 0)
                ;
            break;
        }
    }
    close(p[0]);
    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
        ;
    int ok = WIFEXITED(st) && WEXITSTATUS(st) == 0 &&
             secret_first_line(out, len, buf, n) == 0;
    secret_wipe(out, sizeof out);
    if (!ok) {
        snprintf(err, errlen, "%s gave no password for %.80s (is it there, and the manager "
                 "unlocked?)", prog, ref);
        return -1;
    }
    return 0;
}

static long find_host(const Ctx *c, const Vault *v, const char *name, HostSession *hs)
{
    long idx = hosts_find(v, c->set->ssh_folder, name);
    if (idx < 0) {
        fprintf(stderr, "cnotes: no host note '%s' in %s/\n", name, c->set->ssh_folder);
        return -1;
    }
    char err[600];
    if (hosts_session(&v->notes[idx], v->notes[idx].title, hs, err, sizeof err) != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
        return -1;
    }
    if (!hs->secret[0]) {
        fprintf(stderr, "cnotes: %s's note says no secret (as secret: pass:network/%s; "
                "one of %s)\n", v->notes[idx].title, v->notes[idx].title, secret_kinds());
        return -1;
    }
    return idx;
}

/* What reads the clipboard back, for the program that took it. */
static const char *paste_cmd(const char *via)
{
    if (!via)
        return NULL;
    if (!strcmp(via, "wl-copy"))
        return "wl-paste -n";
    if (!strcmp(via, "xclip"))
        return "xclip -o -selection clipboard";
    if (!strcmp(via, "xsel"))
        return "xsel --clipboard --output";
    if (!strcmp(via, "pbcopy"))
        return "pbpaste";
    return NULL;
}

/* In the background: after CLEAR_AFTER seconds, empties the clipboard if it
 * still holds the password (or if it cannot be read back). */
static void clear_later(const Settings *s, const char *pw, const char *via)
{
    pid_t pid = fork();
    if (pid != 0)
        return;
    setsid();
    int null = open("/dev/null", O_RDWR);
    if (null >= 0) {
        dup2(null, 0);
        dup2(null, 1);
        dup2(null, 2);
        if (null > 2)
            close(null);
    }
    sleep(CLEAR_AFTER);
    const char *paste = paste_cmd(via);
    int same = 1;
    if (paste) {
        FILE *f = popen(paste, "r");
        if (f) {
            char now[4096];
            size_t k = fread(now, 1, sizeof now - 1, f);
            now[k] = '\0';
            pclose(f);
            same = strlen(pw) == k && !memcmp(now, pw, k);
            secret_wipe(now, sizeof now);
        }
    }
    if (same) {
        const char *v2;
        cn_clip_copy(s, "", &v2);
    }
    _exit(0);
}

int cmd_secret(const Ctx *c, const Vault *v)
{
    if (c->argc != 1) {
        fprintf(stderr, "usage: cnotes secret HOST [--check]\n"
                        "  the password its note's secret: names, to the clipboard for %d "
                        "seconds\n  (--check: only whether the password manager has it)\n",
                CLEAR_AFTER);
        return 2;
    }
    HostSession hs;
    long idx = find_host(c, v, c->argv[0], &hs);
    if (idx < 0)
        return 2;
    const char *title = v->notes[idx].title;
    char pw[4096], err[600];
    if (secret_fetch(c->set, hs.secret, -1, pw, sizeof pw, err, sizeof err) != 0) {
        fprintf(stderr, "cnotes: %s: %s\n", title, err);
        return 1;
    }
    if (c->check) {
        secret_wipe(pw, sizeof pw);
        printf("%s: %s has its password (%s)\n", title, secret_program(hs.secret), hs.secret);
        return 0;
    }
    const char *via = NULL;
    if (cn_clip_copy(c->set, pw, &via) != 0) {
        secret_wipe(pw, sizeof pw);
        fprintf(stderr, "cnotes: %s: no clipboard program took it (wl-copy, xclip or xsel; "
                "a password does not go through the terminal's own clipboard)\n", title);
        return 1;
    }
    clear_later(c->set, pw, via);
    secret_wipe(pw, sizeof pw);
    printf("%s: the password is on the clipboard (%s) for %d seconds\n", title, via, CLEAR_AFTER);
    return 0;
}

/* Reads a line from the terminal, not shown unless `echo`. */
static int ask_tty(int tty, const char *prompt, int echo, char *buf, size_t n)
{
    struct termios old, quiet;
    int have = tcgetattr(tty, &old) == 0;
    if (write(tty, prompt, strlen(prompt)) < 0)
        return -1;
    if (have && !echo) {
        quiet = old;
        quiet.c_lflag &= ~(tcflag_t)ECHO;
        tcsetattr(tty, TCSAFLUSH, &quiet);
    }
    size_t k = 0;
    char ch;
    while (k + 1 < n && read(tty, &ch, 1) == 1 && ch != '\n' && ch != '\r')
        buf[k++] = ch;
    buf[k] = '\0';
    if (have && !echo) {
        tcsetattr(tty, TCSAFLUSH, &old);
        ssize_t w = write(tty, "\n", 1);     /* (the Enter that was not shown) */
        (void)w;
    }
    return 0;
}

int secret_askpass(const Settings *s, const char *prompt)
{
    const char *ref = getenv("CNOTES_ASKPASS");
    int tty = open("/dev/tty", O_RDWR | O_NOCTTY | O_CLOEXEC);
    char pw[4096];
    int rc = 1;
    char mark[600];                         /* one try with the manager's password a login */
    const char *dir = getenv("XDG_RUNTIME_DIR");
    snprintf(mark, sizeof mark, "%s/cnotes-askpass-%ld", dir && *dir ? dir : "/tmp",
             (long)getppid());
    int first = 0;
    if (ref && *ref && secret_prompt_is_password(prompt)) {
        int fd = open(mark, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        struct stat st;
        if (fd < 0 && lstat(mark, &st) == 0 && S_ISREG(st.st_mode) &&
            time(NULL) - st.st_mtime > 600 && unlink(mark) == 0)   /* (an old login's) */
            fd = open(mark, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (fd >= 0) {
            close(fd);
            first = 1;
        }
    }
    if (first) {
        char err[600];
        if (secret_fetch(s, ref, tty, pw, sizeof pw, err, sizeof err) == 0) {
            printf("%s\n", pw);
            fflush(stdout);
            secret_wipe(pw, sizeof pw);
            if (tty >= 0)
                close(tty);
            return 0;
        }
        if (tty >= 0) {
            char m[700];
            snprintf(m, sizeof m, "cnotes: %s; type it\r\n", err);
            if (write(tty, m, strlen(m)) < 0)
                rc = 1;
        }
    } else if (ref && *ref && secret_prompt_is_password(prompt) && tty >= 0) {
        const char *m = "cnotes: the password from the password manager was refused; "
                        "type it\r\n";
        if (write(tty, m, strlen(m)) < 0)
            rc = 1;
    }
    if (tty < 0)
        return 1;                           /* (nothing to ask on) */
    int echo = str_istr(prompt, "yes/no") != NULL;
    if (ask_tty(tty, prompt, echo, pw, sizeof pw) == 0) {
        printf("%s\n", pw);
        fflush(stdout);
        rc = 0;
    }
    secret_wipe(pw, sizeof pw);
    close(tty);
    return rc;
}
