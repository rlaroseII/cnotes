/*
 * cnotes print NOTE: the note laid out for paper (printout.c), sent to a
 * printer by what the computer has: CUPS's lp, else lpr, else (under WSL)
 * Windows' Out-Printer through PowerShell. No library is linked. With
 * --browser, the note as a page (publish's stylesheet, paper rules
 * included) that asks the browser to print it.
 */
#define _XOPEN_SOURCE 700
#include "cli.h"
#include "clip.h"
#include "printout.h"
#include "publish.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static int is_wsl(void)
{
    const char *d = getenv("WSL_DISTRO_NAME");
    if (d && *d)
        return 1;
    return access("/proc/sys/fs/binfmt_misc/WSLInterop", F_OK) == 0;
}

/* A temporary file holding `text`, open at its start (already unlinked
 * unless `keep`: then its name is in `path`). -1 if it could not be made. */
static int temp_with(const char *text, int keep, char *path, size_t pn)
{
    const char *td = getenv("TMPDIR");
    snprintf(path, pn, "%s/cnotes-print-XXXXXX", td && *td ? td : "/tmp");
    int fd = mkstemp(path);
    if (fd < 0)
        return -1;
    if (!keep)
        unlink(path);
    size_t len = strlen(text);
    for (size_t done = 0; done < len; ) {
        ssize_t w = write(fd, text + done, len - done);
        if (w <= 0) {
            close(fd);
            if (keep)
                unlink(path);
            return -1;
        }
        done += (size_t)w;
    }
    lseek(fd, 0, SEEK_SET);
    return fd;
}

/* Runs argv with `in` (or nothing) on its input; what it prints in `out`,
 * its errors in `err`. Its exit status, or 127 if it could not start. */
static int run_with(char *const argv[], const char *in, Buf *out, Buf *err)
{
    char ipath[600], epath[600];
    int ifd = temp_with(in ? in : "", 0, ipath, sizeof ipath);
    int efd = temp_with("", 0, epath, sizeof epath);
    int p[2];
    if (ifd < 0 || efd < 0 || pipe(p) != 0) {
        if (ifd >= 0)
            close(ifd);
        if (efd >= 0)
            close(efd);
        buf_adds(err, "cannot make a temporary file");
        return 127;
    }
    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    if (pid == 0) {
        dup2(ifd, 0);
        dup2(p[1], 1);
        dup2(efd, 2);
        close(p[0]);
        execvp(argv[0], argv);
        _exit(127);
    }
    close(p[1]);
    close(ifd);
    char buf[4096];
    ssize_t r;
    while ((r = read(p[0], buf, sizeof buf)) != 0) {
        if (r < 0 && errno == EINTR)
            continue;
        if (r < 0)
            break;
        buf_add(out, buf, (size_t)r);
    }
    close(p[0]);
    int status = 0;
    if (pid < 0 || cn_waitpid(pid, &status) != pid) {
        close(efd);
        buf_adds(err, "could not run it");
        return 127;
    }
    lseek(efd, 0, SEEK_SET);
    while ((r = read(efd, buf, sizeof buf)) > 0)
        buf_add(err, buf, (size_t)r);
    close(efd);
    return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

/* The first line of `s`, with no control bytes, for a message. */
static void first_line(const char *s, char *out, size_t n)
{
    size_t k = 0;
    for (const char *p = s ? s : ""; *p && *p != '\n' && k + 1 < n; p++)
        if ((unsigned char)*p >= 0x20 && *p != 0x7f)
            out[k++] = *p;
    out[k] = '\0';
}

static int printer_ok(const char *p)
{
    if (!p || !*p || *p == '-' || strlen(p) > 127)
        return 0;
    for (const char *q = p; *q; q++)
        if ((unsigned char)*q < 0x20 || *q == 0x7f)
            return 0;
    return 1;
}

/* 'name' for PowerShell: a ' inside is doubled. */
static void ps_quote(Buf *b, const char *s)
{
    buf_adds(b, "'");
    for (const char *p = s; *p; p++) {
        if (*p == '\'')
            buf_adds(b, "''");
        else
            buf_add(b, p, 1);
    }
    buf_adds(b, "'");
}

static const char *NOTHING =
    "cnotes: nothing here can print: install CUPS (Fedora/RHEL: sudo dnf install cups;\n"
    "  Debian/Ubuntu: sudo apt install cups-client), or print from a browser with --browser\n";

/* What lp or lpr said, as cnotes says it. */
static void explain(const char *tool, const char *printer, const char *said)
{
    char line[300];
    first_line(said, line, sizeof line);
    if (strstr(said, "No default destination") || strstr(said, "no default destination") ||
        strstr(said, "No default printer"))
        fprintf(stderr, "cnotes: there is no default printer: name one with --printer NAME, "
                "or set one with lpoptions -d NAME\n  (cnotes print --list lists them)\n");
    else if (strstr(said, "does not exist") || strstr(said, "Unknown destination") ||
             strstr(said, "unknown printer"))
        fprintf(stderr, "cnotes: there is no printer named '%s' (cnotes print --list lists "
                "them)\n", printer ? printer : "");
    else
        fprintf(stderr, "cnotes: %s: %s\n", tool, line[0] ? line : "it failed");
}

static int list_printers(void)
{
    Buf out = {0}, err = {0};
    int rc;
    if (cn_on_path("lpstat")) {
        char *argv[] = { "lpstat", "-p", "-d", NULL };
        rc = run_with(argv, NULL, &out, &err);
        fputs(out.s ? out.s : "", stdout);
        if (rc != 0 && !out.len) {          /* (no printers: lpstat says so on stderr) */
            char line[300];
            first_line(err.s, line, sizeof line);
            printf("%s\n", line[0] ? line : "no printers");
            rc = 0;
        }
    } else if (is_wsl() && cn_on_path("powershell.exe")) {
        char *argv[] = { "powershell.exe", "-NoProfile", "-NonInteractive", "-Command",
                         "Get-Printer | Format-Table -AutoSize Name,PrinterStatus,DriverName",
                         NULL };
        rc = run_with(argv, NULL, &out, &err);
        fputs(out.s ? out.s : "", stdout);
        if (rc != 0)
            explain("powershell.exe", NULL, err.s ? err.s : "");
    } else {
        fputs(NOTHING, stderr);
        rc = 1;
    }
    buf_free(&out);
    buf_free(&err);
    return rc;
}

/* Sends `text` to the printer. 0, or 1 with why said. */
static int send_text(const char *title, const char *text, const char *printer, int copies,
                     const char *what)
{
    Buf out = {0}, err = {0};
    char n[16];
    snprintf(n, sizeof n, "%d", copies);
    StrVec a = {0};
    const char *tool;
    int rc;
    if (cn_on_path("lp") || cn_on_path("lpr")) {
        int lp = cn_on_path("lp");
        tool = lp ? "lp" : "lpr";
        sv_push(&a, xstrdup(tool));
        if (printer) {
            sv_push(&a, xstrdup(lp ? "-d" : "-P"));
            sv_push(&a, xstrdup(printer));
        }
        sv_push(&a, xstrdup(lp ? "-n" : "-#"));
        sv_push(&a, xstrdup(n));
        sv_push(&a, xstrdup(lp ? "-t" : "-T"));
        sv_push(&a, xstrdup(title));
        sv_push(&a, xstrdup("-o"));
        sv_push(&a, xstrdup("prettyprint"));
        sv_push(&a, NULL);
        rc = run_with(a.items, text, &out, &err);
        a.len--;
        if (rc == 127 && !err.len)
            fprintf(stderr, "cnotes: could not run %s\n", tool);
        else if (rc != 0)
            explain(tool, printer, err.s ? err.s : "");
    } else if (is_wsl() && cn_on_path("powershell.exe") && cn_on_path("wslpath")) {
        tool = "Out-Printer";               /* Windows reads the text from a file of ours */
        char path[600];
        int fd = temp_with(text, 1, path, sizeof path);
        if (fd < 0) {
            fprintf(stderr, "cnotes: cannot make a temporary file: %s\n", strerror(errno));
            return 1;
        }
        close(fd);
        char *wp[] = { "wslpath", "-w", path, NULL };
        Buf win = {0}, werr = {0};
        rc = run_with(wp, NULL, &win, &werr);
        char winpath[700];
        first_line(win.s, winpath, sizeof winpath);
        buf_free(&werr);
        buf_free(&win);
        if (rc != 0 || !winpath[0]) {
            unlink(path);
            fprintf(stderr, "cnotes: wslpath could not name %s for Windows\n", path);
            return 1;
        }
        Buf cmd = {0};
        buf_adds(&cmd, "Get-Content -Raw -Encoding UTF8 -LiteralPath ");
        ps_quote(&cmd, winpath);
        buf_adds(&cmd, " | Out-Printer");
        if (printer) {
            buf_adds(&cmd, " -Name ");
            ps_quote(&cmd, printer);
        }
        char *argv[] = { "powershell.exe", "-NoProfile", "-NonInteractive", "-Command",
                         cmd.s, NULL };
        rc = 0;
        for (int i = 0; i < copies && rc == 0; i++) {   /* Out-Printer prints one */
            err.len = 0;
            rc = run_with(argv, NULL, &out, &err);
        }
        unlink(path);
        buf_free(&cmd);
        if (rc != 0) {
            if (err.s && strstr(err.s, "Invalid printer name"))
                fprintf(stderr, "cnotes: there is no printer named '%s' (cnotes print --list "
                        "lists them)\n", printer ? printer : "");
            else
                explain("powershell.exe", printer, err.s ? err.s : "");
        }
    } else {
        fputs(NOTHING, stderr);
        return 1;
    }
    if (rc == 0) {
        char said[200];
        first_line(out.s, said, sizeof said);
        printf("printed %s%s%s%s%s%s\n", what, copies > 1 ? " (" : "", copies > 1 ? n : "",
               copies > 1 ? " copies)" : "", printer ? " on " : "", printer ? printer : "");
        if (said[0] && strstr(said, "request id"))
            printf("  %s: %s\n", tool, said);
    }
    sv_free(&a);
    buf_free(&out);
    buf_free(&err);
    return rc == 0 ? 0 : 1;
}

/* --browser: images in the vault as files the page can show */
typedef struct {
    const Vault *v;
} PageCtx;

static int page_link(void *ctx, const char *target, int md, int embed, char *href, size_t n)
{
    const Vault *v = ((PageCtx *)ctx)->v;
    (void)md;
    if (!embed)
        return 0;
    long a = vault_resolve_attachment(v, target);
    if (a < 0)
        return 0;
    Buf path = {0}, u = {0};
    char *root = realpath(v->root, NULL);
    buf_adds(&path, root ? root : v->root);
    free(root);
    buf_adds(&path, "/");
    buf_adds(&path, v->attachments.items[a]);
    buf_adds(&u, "file://");
    pub_url(&u, path.s);
    buf_free(&path);
    snprintf(href, n, "%s", u.s);
    buf_free(&u);
    return 2;
}

/* The desktop's opener for a file: the opener setting, open (macOS),
 * wslview (WSL), xdg-open (a desktop); NULL if there is none. */
static const char *opener(const Settings *s)
{
    if (s->opener[0])
        return s->opener;
#ifdef __APPLE__
    return "open";
#else
    if (is_wsl() && cn_on_path("wslview"))
        return "wslview";
    const char *x = getenv("DISPLAY"), *wl = getenv("WAYLAND_DISPLAY");
    if (((x && *x) || (wl && *wl)) && cn_on_path("xdg-open"))
        return "xdg-open";
    return NULL;
#endif
}

static int browser_page(const Ctx *c, const Vault *v, const Note *note, const char *body,
                        size_t body_off)
{
    Buf html = {0};
    buf_adds(&html, "<!DOCTYPE html>\n<html>\n<head>\n<meta charset=\"utf-8\">\n<title>");
    pub_escape(&html, note->title, strlen(note->title));
    buf_adds(&html, "</title>\n<style>");
    buf_adds(&html, publish_css);
    buf_adds(&html, "</style>\n</head>\n<body onload=\"window.print()\">\n<main>\n"
                    "<h1 class=\"title\">");
    pub_escape(&html, note->title, strlen(note->title));
    buf_adds(&html, "</h1>\n");
    PageCtx pc = { v };
    pub_render(body, body_off, page_link, &pc, &html);
    buf_adds(&html, "</main>\n</body>\n</html>\n");

    const char *rd = getenv("XDG_RUNTIME_DIR");
    char dir[600], path[900];
    snprintf(dir, sizeof dir, "%s", rd && *rd && rd[0] == '/' ? rd : "/tmp");
    char name[200];
    size_t k = 0;                           /* the file's name: the title's safe letters */
    for (const char *p = note->title; *p && k + 1 < 80; p++)
        name[k++] = (isalnum((unsigned char)*p) || *p == '-' || *p == '_') ? *p : '-';
    name[k] = '\0';
    snprintf(path, sizeof path, "%s/cnotes-print-%d-%s.html", dir, (int)getuid(), name);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    int ok = fd >= 0;
    for (size_t done = 0; ok && done < html.len; ) {
        ssize_t w = write(fd, html.s + done, html.len - done);
        if (w <= 0)
            ok = 0;
        else
            done += (size_t)w;
    }
    if (fd >= 0 && close(fd) != 0)
        ok = 0;
    buf_free(&html);
    if (!ok) {
        fprintf(stderr, "cnotes: cannot write %s: %s\n", path, strerror(errno));
        return 1;
    }
    const char *prog = c->dry ? NULL : opener(c->set);
    if (!prog) {
        printf("wrote %s\n  open it in a browser; it asks to print as it opens\n", path);
        return 0;
    }
    pid_t pid = fork();
    if (pid == 0) {                         /* its child opens it, apart from us */
        if (fork() != 0)
            _exit(0);
        setsid();
        int null = open("/dev/null", O_RDWR);
        if (null >= 0) {
            dup2(null, 0);
            dup2(null, 1);
            dup2(null, 2);
        }
        execlp(prog, prog, path, (char *)NULL);
        _exit(127);
    }
    int status;
    if (pid > 0)
        cn_waitpid(pid, &status);
    printf("opened %s in the browser (%s): print from there\n", note->title, prog);
    return 0;
}

int cmd_print(const Ctx *c, const Vault *v)
{
    if (c->plist)
        return list_printers();
    if (c->argc != 1) {
        fprintf(stderr,
                "usage: cnotes print NOTE [--printer NAME] [--copies N] [--lines A-B]\n"
                "                         [--dry-run] [--browser]\n"
                "       cnotes print --list\n");
        return 2;
    }
    long idx = vault_find_rel(v, c->argv[0]);
    if (idx < 0)
        idx = vault_resolve(v, c->argv[0]);
    if (idx < 0) {
        fprintf(stderr, "cnotes: no note '%s'\n", c->argv[0]);
        return 2;
    }
    const Note *note = &v->notes[idx];
    if (c->printer && !printer_ok(c->printer)) {
        fprintf(stderr, "cnotes: '%s' is not a printer's name\n", c->printer);
        return 2;
    }
    PrintOpts po = { 78, 0, 0 };
    if (c->lines && printout_range(c->lines, &po.from, &po.to) != 0) {
        fprintf(stderr, "cnotes: --lines needs lines of the note, like 12-40 (or 12, or 12-)\n");
        return 2;
    }
    size_t lines = 1;
    for (const char *p = note->text; *p; p++)
        lines += *p == '\n' && p[1];
    if (po.from > lines) {
        fprintf(stderr, "cnotes: %s has %zu line%s\n", note->title, lines, lines == 1 ? "" : "s");
        return 2;
    }
    if (c->browser) {
        if (!po.from)
            return browser_page(c, v, note, note->text, note->body_off);
        Buf part = {0};                     /* those lines alone */
        size_t no = 1;
        for (const char *p = note->text; *p; ) {
            size_t n = strcspn(p, "\n");
            if (no >= po.from && (!po.to || no <= po.to) && p >= note->text + note->body_off) {
                buf_add(&part, p, n);
                buf_adds(&part, "\n");
            }
            p += n + (p[n] == '\n');
            no++;
        }
        buf_add(&part, "", 0);
        int rc = browser_page(c, v, note, part.s, 0);
        buf_free(&part);
        return rc;
    }
    Buf text = {0};
    printout(note->title, note->text, note->body_off, &po, &text);
    buf_add(&text, "", 0);
    if (c->dry) {
        fputs(text.s, stdout);
        buf_free(&text);
        return 0;
    }
    char what[300];
    if (po.from && po.to)
        snprintf(what, sizeof what, "%s, lines %zu-%zu", note->title, po.from, po.to);
    else if (po.from)
        snprintf(what, sizeof what, "%s, from line %zu", note->title, po.from);
    else
        snprintf(what, sizeof what, "%s", note->title);
    int rc = send_text(note->title, text.s, c->printer, c->copies > 0 ? c->copies : 1, what);
    buf_free(&text);
    return rc;
}
