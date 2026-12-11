/*
 * sync = on: the UI keeps the vault in step with its git remote by itself.
 * A `cnotes sync` runs beside it when cnotes starts, after each edit, and
 * every ten minutes; what it brought in is reloaded, and it says so only
 * when something came or went wrong. One more runs on the way out, so this
 * computer's last changes are sent before you leave it.
 */
#define _XOPEN_SOURCE 700         /* POSIX and X/Open (wcwidth) */
#include "ui_app.h"

#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define SYNC_EVERY_MS (10LL * 60 * 1000)

void sync_bg_start(App *a)
{
    if (!a->set->sync || a->sync_pid > 0 || a->sync_quiet)
        return;
    char path[] = "/tmp/cnotes-sync-XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0)
        return;
    char *exe = cn_self_exe();
    pid_t pid = fork();
    if (pid == 0) {
        dup2(fd, 1);
        dup2(fd, 2);
        close(fd);
        int nul = open("/dev/null", O_RDONLY);
        if (nul >= 0) {
            dup2(nul, 0);
            close(nul);
        }
        execl(exe ? exe : "/proc/self/exe", "cnotes", "--vault", a->root, "sync", (char *)NULL);
        _exit(127);
    }
    free(exe);
    close(fd);
    if (pid < 0) {
        unlink(path);
        return;
    }
    a->sync_pid = (int)pid;
    snprintf(a->sync_log, sizeof a->sync_log, "%s", path);
    a->sync_last = now_ms();
    cn_log("sync: started (%d)", (int)pid);
}

/* it finished: say what it did (if it did anything), reload what came in */
static void sync_done(App *a, int status)
{
    a->sync_pid = 0;
    char *text = read_file(a->sync_log);
    unlink(a->sync_log);
    char line[600] = "";
    if (text) {
        size_t l = strcspn(text, "\n");
        snprintf(line, sizeof line, "%.*s", (int)l, text);
        free(text);
    }
    for (char *q = line; *q; q++)
        if ((unsigned char)*q < 0x20)
            *q = ' ';
    int ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    cn_log("sync: %s", line);
    if (strstr(line, "not set up") || strstr(line, "has no remote")) {
        a->sync_quiet = 1;              /* (said once, then quiet till the next start) */
        snprintf(a->msg, sizeof a->msg, "%s", line);
        return;
    }
    int got = strstr(line, "received") && !strstr(line, "received 0");
    if (!ok || got || strstr(line, "both computers")) {    /* (sending alone: quiet) */
        if (!a->msg[0] || !ok)
            snprintf(a->msg, sizeof a->msg, "%s", line[0] ? line : "sync: stopped");
    }
    if (ok && got) {
        const Note *n = current(a);
        char *keep = n ? xstrdup(n->rel) : NULL;
        reload(a, keep);
        free(keep);
    }
}

/* the idle tick: 1 if the screen should be drawn again */
int sync_bg_poll(App *a)
{
    if (a->sync_pid > 0) {
        int st = 0;
        pid_t r = waitpid(a->sync_pid, &st, WNOHANG);
        if (r == a->sync_pid) {
            sync_done(a, st);
            return 1;
        }
        return 0;
    }
    if (a->set->sync && !a->sync_quiet && now_ms() - a->sync_last >= SYNC_EVERY_MS)
        sync_bg_start(a);
    return 0;
}

/* before the editor, before leaving: the one running finishes first */
void sync_bg_wait(App *a)
{
    if (a->sync_pid <= 0)
        return;
    int st = 0;
    if (cn_waitpid(a->sync_pid, &st) == a->sync_pid)
        sync_done(a, st);
    else
        a->sync_pid = 0;
}

/* leaving: this computer's last changes go before cnotes does */
void sync_at_exit(App *a)
{
    if (!a->set->sync || a->sync_quiet)
        return;
    sync_bg_wait(a);
    attron(A_REVERSE);
    mvprintw(LINES - 1, 0, "%*s", COLS, "");
    mvprintw(LINES - 1, 0, " sync: sending your changes before leaving...");
    attroff(A_REVERSE);
    refresh();
    sync_bg_start(a);
    sync_bg_wait(a);
}
