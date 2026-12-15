/*
 * cnotes sync: the vault as a git repository with a remote (a private
 * GitHub repository, say), so the same notes are on every computer that
 * can reach it.
 *
 *   cnotes sync                 commit what changed here, bring in what
 *                               changed elsewhere, send this computer's
 *   cnotes sync setup URL       make the vault a repository with URL as its
 *                               remote; merges what is already on both sides
 *   cnotes sync create NAME     a new private GitHub repository (gh), then setup
 *   cnotes sync status          the remote, what is waiting to go, the last sync
 *
 * Git does the work, with the person's own credentials (an ssh key, or gh's
 * https login). Never a question on the terminal (no hanging on a password
 * prompt) and never an editor. A note changed on two computers keeps this
 * computer's text, and the other one becomes a note of its own beside it:
 * "Title (conflict HOST DATE)". Nothing is ever lost or left half-merged.
 */
#define _XOPEN_SOURCE 700         /* POSIX and X/Open (realpath) */
#include "sync.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "util.h"

/* --- running git ------------------------------------------------------------------------------ */

static int g_timeout = 60;  /* seconds a git command may take */

/*
 * git -C ROOT ARGS...: its output (stdout and stderr) in *out if given.
 * Returns its exit status, 124 if it took too long, 127 if git is missing.
 */
static int git_v(const char *root, Buf *out, const char *const *args)
{
    int fds[2];
    if (pipe(fds) != 0)
        return 127;
    pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        return 127;
    }
    if (pid == 0) {
        dup2(fds[1], 1);
        dup2(fds[1], 2);
        close(fds[0]);
        close(fds[1]);
        int nul = open("/dev/null", O_RDONLY);
        if (nul >= 0) {
            dup2(nul, 0);                   /* nothing to read: no questions */
            close(nul);
        }
        setenv("GIT_TERMINAL_PROMPT", "0", 1);
        setenv("GIT_MERGE_AUTOEDIT", "no", 1);
        setenv("GIT_EDITOR", "true", 1);
        setenv("LC_ALL", "C", 1);           /* (its messages are read here) */
        if (!getenv("GIT_SSH_COMMAND"))     /* a key, or no; never a password prompt */
            setenv("GIT_SSH_COMMAND", "ssh -o BatchMode=yes -o ConnectTimeout=10", 1);
        size_t n = 0;
        while (args[n])
            n++;
        const char **argv = calloc(n + 4, sizeof *argv);
        if (!argv)
            _exit(127);
        argv[0] = "git";
        argv[1] = "-C";
        argv[2] = root;
        for (size_t i = 0; i < n; i++)
            argv[3 + i] = args[i];
        execvp("git", (char *const *)argv);
        _exit(127);
    }
    close(fds[1]);
    time_t start = time(NULL);
    char buf[4096];
    int killed = 0;
    for (;;) {
        fd_set rd;
        FD_ZERO(&rd);
        FD_SET(fds[0], &rd);
        struct timeval tv = { 1, 0 };
        int r = select(fds[0] + 1, &rd, NULL, NULL, &tv);
        if (r > 0) {
            ssize_t k = read(fds[0], buf, sizeof buf);
            if (k <= 0)
                break;
            if (out)
                buf_add(out, buf, (size_t)k);
        } else if (r < 0 && errno != EINTR) {
            break;
        }
        if (!killed && time(NULL) - start > g_timeout) {
            kill(pid, SIGTERM);
            killed = 1;
        }
    }
    close(fds[0]);
    int st = 0;
    cn_waitpid(pid, &st);
    if (out && !out->s)
        buf_add(out, "", 0);
    if (killed)
        return 124;
    return WIFEXITED(st) ? WEXITSTATUS(st) : 1;
}

static int git(const char *root, Buf *out, ...)
{
    const char *args[32];
    size_t n = 0;
    va_list ap;
    va_start(ap, out);
    for (const char *a; n < 31 && (a = va_arg(ap, const char *));)
        args[n++] = a;
    va_end(ap);
    args[n] = NULL;
    return git_v(root, out, args);
}

/* the first line of a command's output, trimmed */
static void first_line(const Buf *b, char *out, size_t n)
{
    const char *s = b->s ? b->s : "";
    size_t l = strcspn(s, "\n");
    snprintf(out, n, "%.*s", (int)l, s);
}

/* the last non-empty line, for a message: git's error */
static void last_line(const Buf *b, char *out, size_t n)
{
    const char *s = b->s ? b->s : "";
    const char *end = s + strlen(s);
    while (end > s && (end[-1] == '\n' || end[-1] == ' '))
        end--;
    const char *start = end;
    while (start > s && start[-1] != '\n')
        start--;
    snprintf(out, n, "%.*s", (int)(end - start), start);
}

/* What this computer is called in commits and conflict copies: CNOTES_SYNC_HOST
 * (letters, digits, - and _), else the host name up to its first dot. */
static void host_label(char *out, size_t n)
{
    char h[256] = "";
    const char *e = getenv("CNOTES_SYNC_HOST");
    if (e && *e && strlen(e) < 64 &&
        strspn(e, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") == strlen(e))
        snprintf(h, sizeof h, "%s", e);
    else if (gethostname(h, sizeof h - 1) != 0 || !h[0])
        snprintf(h, sizeof h, "this-computer");
    h[strcspn(h, ".")] = '\0';
    snprintf(out, n, "%s", h);
}

static int is_repo(const char *root)
{
    Buf o = {0};
    int rc = git(root, &o, "rev-parse", "--show-toplevel", (char *)NULL);
    int ok = 0;
    if (rc == 0) {
        char top[4096];
        first_line(&o, top, sizeof top);
        char *a = realpath(root, NULL), *b = realpath(top, NULL);
        ok = a && b && !strcmp(a, b);       /* the vault itself, not a folder of another repo */
        free(a);
        free(b);
    }
    buf_free(&o);
    return ok;
}

/* the branch here: main unless it is called something else */
static void branch_of(const char *root, char *out, size_t n)
{
    Buf o = {0};
    if (git(root, &o, "symbolic-ref", "--short", "HEAD", (char *)NULL) == 0)
        first_line(&o, out, n);
    else
        snprintf(out, n, "main");
    buf_free(&o);
    if (!out[0])
        snprintf(out, n, "main");
}

static int remote_branch_exists(const char *root, const char *branch)
{
    char ref[300];
    snprintf(ref, sizeof ref, "refs/remotes/origin/%s", branch);
    return git(root, NULL, "rev-parse", "--verify", "--quiet", ref, (char *)NULL) == 0;
}

/* commits need a name; a computer with none set gets cnotes's (in this repository only) */
static void ensure_identity(const char *root)
{
    Buf o = {0};
    int has = git(root, &o, "config", "user.name", (char *)NULL) == 0;
    buf_free(&o);
    if (has)
        return;
    char h[128], email[200];
    host_label(h, sizeof h);
    snprintf(email, sizeof email, "cnotes@%s", h);
    git(root, NULL, "config", "user.name", "cnotes", (char *)NULL);
    git(root, NULL, "config", "user.email", email, (char *)NULL);
}

static const char GITIGNORE[] =
    "# cnotes sync: what stays on each computer\n"
    ".obsidian/workspace.json\n"
    ".obsidian/workspace-mobile.json\n"
    ".DS_Store\n"
    "*.swp\n"
    "*~\n"
    ".#*\n";

/* --- one sync ---------------------------------------------------------------------------------- */

/* "dir/Title.md" -> "dir/Title (conflict HOST DATE).md", a name not yet taken */
static void conflict_name(const char *root, const char *rel, const char *host, char *out, size_t n)
{
    char date[16];
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(date, sizeof date, "%Y-%m-%d", &tm);
    const char *slash = strrchr(rel, '/');
    const char *dot = strrchr(rel, '.');
    if (!dot || (slash && dot < slash))
        dot = rel + strlen(rel);
    for (int k = 1; k < 100; k++) {
        char extra[16] = "";
        if (k > 1)
            snprintf(extra, sizeof extra, " %d", k);
        snprintf(out, n, "%.*s (conflict %s %s%s)%s", (int)(dot - rel), rel, host, date, extra, dot);
        char path[8192];
        snprintf(path, sizeof path, "%s/%s", root, out);
        struct stat st;
        if (stat(path, &st) != 0)
            return;
    }
}

/*
 * A merge stopped on conflicts: each file changed on both sides keeps this
 * computer's text, the other side's goes to a conflict copy; a file deleted
 * on one side and changed on the other is kept. Then the merge is committed.
 */
static int settle_conflicts(const char *root, const char *host, SyncResult *r)
{
    Buf o = {0};
    git(root, &o, "diff", "--name-only", "--diff-filter=U", "-z", (char *)NULL);
    size_t len = o.len;
    char *list = buf_take(&o);
    for (size_t i = 0; list && i < len;) {
        const char *rel = list + i;
        size_t l = strlen(rel);
        i += l + 1;
        if (!l)
            continue;
        /* which sides have it: stage 2 here, stage 3 the other computer */
        Buf st = {0};
        git(root, &st, "ls-files", "-u", "--", rel, (char *)NULL);
        int ours = st.s && strstr(st.s, " 2\t") != NULL;
        int theirs = st.s && strstr(st.s, " 3\t") != NULL;
        buf_free(&st);
        if (ours && theirs) {
            char copy[4096];
            conflict_name(root, rel, r->other[0] ? r->other : "elsewhere", copy, sizeof copy);
            char spec[4200];
            snprintf(spec, sizeof spec, ":3:%s", rel);
            Buf text = {0};
            if (git(root, &text, "show", spec, (char *)NULL) == 0) {
                char path[8192];
                snprintf(path, sizeof path, "%s/%s", root, copy);
                write_file_atomic(path, text.s ? text.s : "", text.len);
                git(root, NULL, "add", "--", copy, (char *)NULL);
                if (r->nconflicts < SYNC_MAX_CONFLICTS)
                    snprintf(r->conflicts[r->nconflicts], sizeof r->conflicts[0], "%.*s",
                             (int)sizeof r->conflicts[0] - 1, copy);
                r->nconflicts++;
            }
            buf_free(&text);
            git(root, NULL, "checkout", "--ours", "--", rel, (char *)NULL);
            git(root, NULL, "add", "--", rel, (char *)NULL);
        } else if (theirs) {                /* deleted here, changed there: kept */
            git(root, NULL, "checkout", "--theirs", "--", rel, (char *)NULL);
            git(root, NULL, "add", "--", rel, (char *)NULL);
        } else {                            /* changed here, deleted there: kept */
            git(root, NULL, "add", "--", rel, (char *)NULL);
        }
    }
    free(list);
    (void)host;
    char msg[300];
    snprintf(msg, sizeof msg, "cnotes: merged on %s (%d changed on both sides)", host, r->nconflicts);
    return git(root, NULL, "commit", "--no-verify", "-q", "-m", msg, (char *)NULL) == 0 ? 0 : -1;
}

static int count_lines(const Buf *b)
{
    int n = 0;
    for (size_t i = 0; b->s && i < b->len; i++)
        n += b->s[i] == '\n';
    return n;
}

/* the computer that made the newest commit on the remote (its "cnotes: HOST ..." message) */
static void other_host(const char *root, const char *branch, char *out, size_t n)
{
    char ref[300];
    snprintf(ref, sizeof ref, "origin/%s", branch);
    Buf o = {0};
    out[0] = '\0';
    if (git(root, &o, "log", "-1", "--no-merges", "--format=%s", ref, (char *)NULL) == 0) {
        char line[300];
        first_line(&o, line, sizeof line);
        if (!strncmp(line, "cnotes: ", 8)) {
            size_t l = strcspn(line + 8, " ");
            snprintf(out, n, "%.*s", (int)l, line + 8);
        }
    }
    buf_free(&o);
}

int sync_run(const char *root, SyncResult *r)
{
    memset(r, 0, sizeof *r);
    char host[128], branch[200], stamp[40];
    host_label(host, sizeof host);
    {
        time_t t = time(NULL);
        struct tm tm;
        localtime_r(&t, &tm);
        strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M", &tm);
    }
    if (git(root, NULL, "--version", (char *)NULL) == 127) {
        snprintf(r->error, sizeof r->error, "git is not installed (sudo dnf install git)");
        return -1;
    }
    if (!is_repo(root)) {
        snprintf(r->error, sizeof r->error, "the vault is not set up to sync: cnotes sync setup URL "
                 "(or cnotes sync create NAME)");
        return -1;
    }
    Buf o = {0};
    if (git(root, &o, "remote", "get-url", "origin", (char *)NULL) != 0) {
        buf_free(&o);
        snprintf(r->error, sizeof r->error, "the vault has no remote: cnotes sync setup URL");
        return -1;
    }
    buf_free(&o);
    branch_of(root, branch, sizeof branch);
    ensure_identity(root);

    /* 1. what changed here: one commit */
    git(root, NULL, "add", "-A", (char *)NULL);
    git(root, &o, "diff", "--cached", "--name-only", (char *)NULL);
    r->sent_files = count_lines(&o);
    buf_free(&o);
    if (r->sent_files) {
        char msg[300];
        snprintf(msg, sizeof msg, "cnotes: %s %s (%d file%s)", host, stamp, r->sent_files,
                 r->sent_files == 1 ? "" : "s");
        if (git(root, &o, "commit", "--no-verify", "-q", "-m", msg, (char *)NULL) != 0) {
            last_line(&o, r->error, sizeof r->error);
            buf_free(&o);
            return -1;
        }
        buf_free(&o);
    }

    for (int attempt = 0; attempt < 3; attempt++) {
        /* 2. what changed elsewhere */
        int rc = git(root, &o, "fetch", "--quiet", "origin", (char *)NULL);
        if (rc != 0) {
            char why[300];
            last_line(&o, why, sizeof why);
            buf_free(&o);
            r->offline = 1;
            snprintf(r->error, sizeof r->error, "could not reach the remote (%s): your changes are kept "
                     "here and go with the next sync", rc == 124 ? "it took too long" : why);
            return -1;
        }
        buf_free(&o);
        if (remote_branch_exists(root, branch)) {
            char ref[300];
            snprintf(ref, sizeof ref, "origin/%s", branch);
            Buf before = {0};
            git(root, &before, "rev-parse", "HEAD", (char *)NULL);
            other_host(root, branch, r->other, sizeof r->other);
            rc = git(root, &o, "merge", "--no-edit", "--no-verify", "-q", "--allow-unrelated-histories", ref,
                     (char *)NULL);
            if (rc != 0 && git(root, NULL, "diff", "--name-only", "--diff-filter=U", "--quiet",
                               (char *)NULL) == 1) {
                if (settle_conflicts(root, host, r) != 0) {
                    git(root, NULL, "merge", "--abort", (char *)NULL);
                    snprintf(r->error, sizeof r->error, "the merge could not be finished; nothing was "
                             "changed (git -C %s status shows why)", root);
                    buf_free(&o);
                    buf_free(&before);
                    return -1;
                }
            } else if (rc != 0) {
                last_line(&o, r->error, sizeof r->error);
                git(root, NULL, "merge", "--abort", (char *)NULL);
                buf_free(&o);
                buf_free(&before);
                return -1;
            }
            buf_free(&o);
            char b0[64];
            first_line(&before, b0, sizeof b0);
            buf_free(&before);
            if (b0[0]) {
                char range[200];
                snprintf(range, sizeof range, "%s..HEAD", b0);
                git(root, &o, "diff", "--name-only", range, (char *)NULL);
                r->got_files += count_lines(&o);
                buf_free(&o);
            }
        }
        /* 3. send: what differs from the remote (this sync's commit, or one an
         * earlier sync made but could not send) */
        {
            char range[300];
            snprintf(range, sizeof range, "origin/%s", branch);
            Buf d = {0};
            if (remote_branch_exists(root, branch))
                git(root, &d, "diff", "--name-only", range, "HEAD", (char *)NULL);
            else
                git(root, &d, "ls-files", (char *)NULL);
            r->sent_files = count_lines(&d);
            buf_free(&d);
        }
        char spec[300];
        snprintf(spec, sizeof spec, "HEAD:refs/heads/%s", branch);
        rc = git(root, &o, "push", "--quiet", "origin", spec, (char *)NULL);
        if (rc == 0) {
            char up[300];
            snprintf(up, sizeof up, "origin/%s", branch);
            git(root, NULL, "branch", "--quiet", "--set-upstream-to", up, (char *)NULL);
            buf_free(&o);
            return 0;
        }
        int raced = o.s && (strstr(o.s, "rejected") || strstr(o.s, "fetch first") || strstr(o.s, "non-fast-forward"));
        if (!raced) {
            last_line(&o, r->error, sizeof r->error);
            buf_free(&o);
            return -1;
        }
        buf_free(&o);                       /* someone sent just now: again */
    }
    snprintf(r->error, sizeof r->error, "the remote kept changing; try again in a moment");
    return -1;
}

void sync_summary(const SyncResult *r, char *out, size_t n)
{
    if (r->error[0]) {
        snprintf(out, n, "sync: %s", r->error);
        return;
    }
    if (!r->sent_files && !r->got_files) {
        snprintf(out, n, "sync: up to date");
        return;
    }
    char c[600] = "";
    if (r->nconflicts)
        snprintf(c, sizeof c, "; %d changed on both computers: yours kept, the other in \"%s\"",
                 r->nconflicts, r->conflicts[0]);
    snprintf(out, n, "sync: sent %d file%s, received %d%s", r->sent_files, r->sent_files == 1 ? "" : "s",
             r->got_files, c);
}

/* --- setting it up ---------------------------------------------------------------------------- */

int sync_setup(const char *root, const char *url, char *msg, size_t n)
{
    Buf o = {0};
    if (git(root, NULL, "--version", (char *)NULL) == 127) {
        snprintf(msg, n, "git is not installed (sudo dnf install git)");
        return -1;
    }
    if (!is_repo(root)) {
        if (git(root, &o, "init", "-q", (char *)NULL) != 0) {
            last_line(&o, msg, n);
            buf_free(&o);
            return -1;
        }
        buf_free(&o);
        git(root, NULL, "symbolic-ref", "HEAD", "refs/heads/main", (char *)NULL);
    }
    char gi[8192];
    snprintf(gi, sizeof gi, "%s/.gitignore", root);
    struct stat st;
    if (stat(gi, &st) != 0)
        write_file_atomic(gi, GITIGNORE, sizeof GITIGNORE - 1);
    if (git(root, NULL, "remote", "get-url", "origin", (char *)NULL) == 0)
        git(root, NULL, "remote", "set-url", "origin", url, (char *)NULL);
    else
        git(root, NULL, "remote", "add", "origin", url, (char *)NULL);
    /* the remote's own branch name, if it has one (an empty repository has none) */
    if (git(root, &o, "ls-remote", "--symref", "origin", "HEAD", (char *)NULL) != 0) {
        char why[300];
        last_line(&o, why, sizeof why);
        buf_free(&o);
        snprintf(msg, n, "could not reach %s: %s", url, why[0] ? why : "no answer");
        return -1;
    }
    const char *p = o.s ? strstr(o.s, "ref: refs/heads/") : NULL;
    if (p) {
        p += 16;
        char b[200];
        snprintf(b, sizeof b, "%.*s", (int)strcspn(p, "\t\n "), p);
        char head[260];
        snprintf(head, sizeof head, "refs/heads/%s", b);
        Buf h = {0};
        int born = git(root, &h, "rev-parse", "--verify", "--quiet", "HEAD", (char *)NULL) == 0;
        buf_free(&h);
        if (!born)                          /* nothing committed here yet: the remote's name */
            git(root, NULL, "symbolic-ref", "HEAD", head, (char *)NULL);
    }
    buf_free(&o);
    SyncResult r;
    if (sync_run(root, &r) != 0) {
        snprintf(msg, n, "%s", r.error);
        return -1;
    }
    char s[700];
    sync_summary(&r, s, sizeof s);
    snprintf(msg, n, "set up: %s syncs with %s (%s)", root, url, s + 6);
    return 0;
}

/* gh repo create NAME --private, then setup with its URL */
int sync_create(const char *root, const char *name, char *msg, size_t n)
{
    if (!name[0] || name[0] == '-' || strspn(name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                                   "0123456789-_./") != strlen(name)) {
        snprintf(msg, n, "a repository name is letters, digits, - _ . (and OWNER/ before it)");
        return -1;
    }
    pid_t pid = fork();
    if (pid == 0) {
        int nul = open("/dev/null", O_RDONLY);
        if (nul >= 0)
            dup2(nul, 0);
        execlp("gh", "gh", "repo", "create", name, "--private", "--description", "cnotes vault",
               (char *)NULL);
        _exit(127);
    }
    int st = 0;
    cn_waitpid(pid, &st);
    if (WIFEXITED(st) && WEXITSTATUS(st) == 127) {
        snprintf(msg, n, "gh (GitHub's command line) is not installed: sudo dnf install gh, then gh auth "
                 "login; or make an empty private repository on github.com and run cnotes sync setup URL");
        return -1;
    }
    /* its URL: ssh if gh uses ssh, else https (gh's credential helper logs in) */
    int fds[2];
    if (pipe(fds) != 0)
        return -1;
    pid = fork();
    if (pid == 0) {
        dup2(fds[1], 1);
        close(fds[0]);
        close(fds[1]);
        execlp("sh", "sh", "-c",
               "p=$(gh config get git_protocol 2>/dev/null); "
               "if [ \"$p\" = ssh ]; then gh repo view \"$1\" --json sshUrl --jq .sshUrl; "
               "else gh repo view \"$1\" --json url --jq .url; fi",
               "sh", name, (char *)NULL);
        _exit(127);
    }
    close(fds[1]);
    Buf out = {0};
    char buf[512];
    ssize_t k;
    while ((k = read(fds[0], buf, sizeof buf)) > 0)
        buf_add(&out, buf, (size_t)k);
    close(fds[0]);
    cn_waitpid(pid, &st);
    char url[600];
    first_line(&out, url, sizeof url);
    buf_free(&out);
    if (!url[0]) {
        snprintf(msg, n, "there is no repository %s (gh auth status says whether gh is logged in)", name);
        return -1;
    }
    if (strncmp(url, "git@", 4) && !strstr(url, ".git"))
        strncat(url, ".git", sizeof url - strlen(url) - 1);
    return sync_setup(root, url, msg, n);
}

int sync_status(const char *root, char *out, size_t n)
{
    Buf o = {0};
    if (!is_repo(root) || git(root, &o, "remote", "get-url", "origin", (char *)NULL) != 0) {
        buf_free(&o);
        snprintf(out, n, "not set up: cnotes sync setup URL (or cnotes sync create NAME)\n");
        return 1;
    }
    char url[600], branch[200], last[300] = "never", here[64];
    first_line(&o, url, sizeof url);
    buf_free(&o);
    branch_of(root, branch, sizeof branch);
    if (git(root, &o, "log", "-1", "--format=%cr: %s", (char *)NULL) == 0)
        first_line(&o, last, sizeof last);
    buf_free(&o);
    git(root, &o, "status", "--porcelain", (char *)NULL);
    int waiting = count_lines(&o);
    buf_free(&o);
    char range[300];
    snprintf(range, sizeof range, "origin/%s..HEAD", branch);
    int ahead = 0;
    if (git(root, &o, "rev-list", "--count", range, (char *)NULL) == 0)
        ahead = atoi(o.s ? o.s : "0");
    buf_free(&o);
    snprintf(here, sizeof here, "%d", waiting);
    snprintf(out, n,
             "remote:   %s (%s)\n"
             "last:     %s\n"
             "waiting:  %s changed file%s here, %d commit%s not sent yet\n",
             url, branch, last, here, waiting == 1 ? "" : "s", ahead, ahead == 1 ? "" : "s");
    return 0;
}
