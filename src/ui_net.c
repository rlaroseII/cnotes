/*
 * The network checks and captures inside cnotes:
 *   :ping, :trace, :dns, :port, :http  run here through the ! runner (the
 *       terminal is theirs while they run; Ctrl-C stops one), the answer
 *       kept at the end of the note on screen under a dated heading. On a
 *       host's note, with no target, the target is that host.
 *   :capture  runs `cnotes capture` in the terminal for the note on screen:
 *       on its host when it is a host's note (`:capture here`: this
 *       computer), the .pcap and what it holds at the end of the note.
 *   :nmap  runs `cnotes nmap` in the terminal: on a host's note with no
 *       target, that host; the scan updates every host note it found.
 *   :ir  runs `cnotes ir` in the terminal: evidence from the host on
 *       screen (or HOST, or here) into the vault, what is worth a look
 *       into its note. :baseline, :drift, :harden and :patches the same way.
 *   V on a capture's link: termshark, else tshark (or tcpdump) in less.
 */
#define _XOPEN_SOURCE 700
#include "ui_app.h"
#include "cli.h"
#include "clip.h"
#include "hosts.h"
#include "nettools.h"

#include <signal.h>
#include <stdlib.h>
#include <string.h>

static int have(const char *prog)
{
    return cn_on_path(prog);
}

/* The host note on screen (its title), or NULL. */
static const Note *host_on_screen(const App *a)
{
    const Note *n = current(a);
    return n && !a->trashview && hosts_is_session(n, a->set->ssh_folder) ? n : NULL;
}

/* A host note's name -> its host (and its session's port in `port`). */
static int host_of(const App *a, const char *name, char *host, size_t hn, char *port, size_t pn)
{
    long idx = hosts_find(&a->vault, a->set->ssh_folder, name);
    if (idx < 0)
        return 0;
    const Note *n = &a->vault.notes[idx];
    HostSession hs;
    char err[300];
    if (hosts_session(n, n->title, &hs, err, sizeof err) != 0 || !hs.host[0])
        return 0;
    snprintf(host, hn, "%s", hs.host);
    if (hs.port[0])
        snprintf(port, pn, "%s", hs.port);
    else if (hosts_default_port(hs.proto) > 0)
        snprintf(port, pn, "%d", hosts_default_port(hs.proto));
    else
        port[0] = '\0';
    return 1;
}

void net_check(App *a, int kind, const StrVec *given)
{
    a->mode = MODE_NORMAL;
    const Note *n = current(a);
    if (!n || a->trashview) {
        snprintf(a->msg, sizeof a->msg, "open a note first: the answer is kept at its end");
        return;
    }
    StrVec words = {0};
    for (size_t i = 0; i < given->len; i++)
        sv_push(&words, xstrdup(given->items[i]));
    const Note *hn = host_on_screen(a);
    int numeric_first = words.len && strspn(words.items[0], "0123456789") == strlen(words.items[0]);
    if (hn && (!words.len || (kind == NT_PORT && numeric_first))) {
        sv_push(&words, NULL);              /* this host first */
        memmove(words.items + 1, words.items, (words.len - 1) * sizeof *words.items);
        words.items[0] = xstrdup(hn->title);
    }
    char host[300], port[8] = "", title[200];
    if (words.len && host_of(a, words.items[0], host, sizeof host, port, sizeof port)) {
        snprintf(title, sizeof title, "%s %s", nettool_name(kind), words.items[0]);
        free(words.items[0]);
        words.items[0] = xstrdup(host);
        if (kind == NT_PORT && words.len == 1 && port[0])
            sv_push(&words, xstrdup(port));
    } else {
        snprintf(title, sizeof title, "%s %s", nettool_name(kind),
                 words.len ? words.items[0] : "");
    }
    StrVec lines = {0};
    char err[400];
    char *exe = cn_self_exe();
    int bad = nettool_lines(kind, &words, exe ? exe : "cnotes", have, &lines, err, sizeof err);
    free(exe);
    sv_free(&words);
    if (bad) {
        snprintf(a->msg, sizeof a->msg, "%s%s", err,
                 !given->len && !hn ? " (on a host's note, it is that host)" : "");
        return;
    }
    sv_free(&a->run);
    for (size_t i = 0; i < lines.len; i++)
        sv_push(&a->run, xstrdup(lines.items[i]));
    sv_free(&lines);
    a->run_local = 1;
    snprintf(a->run_title, sizeof a->run_title, "%.150s", title);
    run_commands(a);
    a->run_title[0] = '\0';
}

void capture_here(App *a, const StrVec *given)
{
    a->mode = MODE_NORMAL;
    const Note *n = current(a);
    if (!n || a->trashview) {
        snprintf(a->msg, sizeof a->msg, "open a note first: the capture is kept in it");
        return;
    }
    char rel[1024];
    snprintf(rel, sizeof rel, "%s", n->rel);
    const Note *hn = host_on_screen(a);
    char *exe = cn_self_exe();
    StrVec argv = {0};
    sv_push(&argv, xstrdup(exe ? exe : "cnotes"));
    free(exe);
    sv_push(&argv, xstrdup("--vault"));
    sv_push(&argv, xstrdup(a->root));
    sv_push(&argv, xstrdup("capture"));
    int target = given->len && given->items[0][0] != '-';
    if (!target && hn)
        sv_push(&argv, xstrdup(hn->title)); /* a host's note: on that host */
    for (size_t i = 0; i < given->len; i++)
        sv_push(&argv, xstrdup(given->items[i]));
    sv_push(&argv, xstrdup("--note"));
    sv_push(&argv, xstrdup(rel));
    struct sigaction ign, old;
    memset(&ign, 0, sizeof ign);
    ign.sa_handler = SIG_IGN;
    sigemptyset(&ign.sa_mask);
    sigaction(SIGINT, &ign, &old);          /* Ctrl-C stops the capture, not cnotes */
    int rc = setup_run_here(&argv, "your notes", 0);
    sigaction(SIGINT, &old, NULL);
    sv_free(&argv);
    reload(a, rel);
    const Note *back = current(a);
    if (rc == 0 && back && !strcmp(back->rel, rel)) {
        a->cur = line_count(preview_text(a)) - 1;
        scroll_rows(a, 1L << 30);
        snprintf(a->msg, sizeof a->msg, "the capture is at the end of the note (V opens it)");
    } else if (rc != 0) {
        snprintf(a->msg, sizeof a->msg, "no capture kept (what tcpdump said was on the screen; "
                 ":help capture)");
    }
}

void nmap_here(App *a, const StrVec *given)
{
    a->mode = MODE_NORMAL;
    const Note *n = current(a);
    char *keep = n && !a->trashview ? xstrdup(n->rel) : NULL;
    const Note *hn = host_on_screen(a);
    char *exe = cn_self_exe();
    StrVec argv = {0};
    sv_push(&argv, xstrdup(exe ? exe : "cnotes"));
    free(exe);
    sv_push(&argv, xstrdup("--vault"));
    sv_push(&argv, xstrdup(a->root));
    sv_push(&argv, xstrdup("nmap"));
    /* a target given? (words before --, other than options, a profile and option values) */
    int targets = 0, dd = 0;
    for (size_t i = 0; i < given->len; i++) {
        const char *w = given->items[i];
        if (!strcmp(w, "--")) {
            dd = 1;
            continue;
        }
        if (dd) {
            targets |= !strcmp(w, "-iL") || !strcmp(w, "-iR");
            continue;
        }
        if (w[0] == '-') {
            if (!strcmp(w, "--folder") || !strcmp(w, "--label") || !strcmp(w, "--resume"))
                i++, targets |= !strcmp(w, "--resume");
            continue;
        }
        if (i == 0 && nmap_is_profile(a->set, w))
            continue;
        targets = 1;
    }
    size_t at = argv.len;
    for (size_t i = 0; i < given->len; i++)
        sv_push(&argv, xstrdup(given->items[i]));
    if (!targets && hn) {                   /* this host, after any profile */
        size_t pos = at + (given->len && nmap_is_profile(a->set, given->items[0]) ? 1 : 0);
        sv_push(&argv, NULL);
        memmove(argv.items + pos + 1, argv.items + pos, (argv.len - 1 - pos) * sizeof *argv.items);
        argv.items[pos] = xstrdup(hn->title);
    } else if (!targets) {
        snprintf(a->msg, sizeof a->msg, ":nmap [PROFILE] TARGET... (on a host's note: that host; "
                 ":nmap profiles lists them; :help nmap)");
        sv_free(&argv);
        free(keep);
        return;
    }
    struct sigaction ign, old;
    memset(&ign, 0, sizeof ign);
    ign.sa_handler = SIG_IGN;
    sigemptyset(&ign.sa_mask);
    sigaction(SIGINT, &ign, &old);          /* Ctrl-C stops nmap, not cnotes */
    int rc = setup_run_here(&argv, "your notes", 0);
    sigaction(SIGINT, &old, NULL);
    sv_free(&argv);
    reload(a, keep);
    snprintf(a->msg, sizeof a->msg, rc == 0 ? "the scan is in each host's note (Services, Scans)"
                                             : "nmap said why on the screen (:help nmap)");
    free(keep);
}

/* cnotes ir, baseline, drift, harden or patches in the terminal, on the host on screen unless
 * another is named; each writes what it found into the host's note. */
void machine_here(App *a, const char *tool, const StrVec *given)
{
    a->mode = MODE_NORMAL;
    const Note *n = current(a);
    char *keep = n && !a->trashview ? xstrdup(n->rel) : NULL;
    const Note *hn = host_on_screen(a);
    int named = 0;                          /* a host given? */
    for (size_t i = 0; i < given->len; i++) {
        const char *w = given->items[i];
        if (!strcmp(w, "--days") || !strcmp(w, "--only") || !strcmp(w, "--note") ||
            !strcmp(w, "--jobs") || !strcmp(w, "--accept"))
            i++;
        else if (w[0] != '-')
            named = 1;
    }
    int ir = !strcmp(tool, "ir"), drift = !strcmp(tool, "drift"), harden = !strcmp(tool, "harden"),
        patches = !strcmp(tool, "patches");
    if (!named && !hn && ir) {
        snprintf(a->msg, sizeof a->msg, ":%s HOST or here (on a host's note: that host); "
                 ":help incident", tool);
        free(keep);
        return;
    }
    char *exe = cn_self_exe();
    StrVec argv = {0};
    sv_push(&argv, xstrdup(exe ? exe : "cnotes"));
    free(exe);
    sv_push(&argv, xstrdup("--vault"));
    sv_push(&argv, xstrdup(a->root));
    sv_push(&argv, xstrdup(tool));
    if (!named && hn)
        sv_push(&argv, xstrdup(hn->title));
    for (size_t i = 0; i < given->len; i++)
        sv_push(&argv, xstrdup(given->items[i]));
    struct sigaction ign, old;
    memset(&ign, 0, sizeof ign);
    ign.sa_handler = SIG_IGN;
    sigemptyset(&ign.sa_mask);
    sigaction(SIGINT, &ign, &old);          /* Ctrl-C stops the collecting, not cnotes */
    /* (1 is an answer there: something changed, is to be fixed, waits) */
    int rc = setup_run_here(&argv, "your notes", drift || harden || patches);
    sigaction(SIGINT, &old, NULL);
    sv_free(&argv);
    reload(a, keep);
    const char *said;
    if (ir)
        said = rc == 0 ? "the evidence is kept; what is worth a look is at the end of the note"
                       : "not all of it came: it said why on the screen";
    else if (drift)
        said = rc == 0 ? "nothing changed since the baseline"
             : rc == 1 ? "changed since the baseline: what is new is at the end of the note"
                       : "it could not all be compared: it said why on the screen";
    else if (harden)
        said = rc == 0 ? "nothing to fix: the note says what was checked"
             : rc == 1 ? "what to fix, and how, is in the note under Hardening"
                       : "it could not be checked: it said why on the screen";
    else if (patches)
        said = rc == 0 ? "no security update waits"
             : rc == 1 ? "what waits is in the host's note under Security updates"
                       : "not all could be told: it said why on the screen";
    else
        said = rc == 0 ? "the baseline is kept: :drift says what changes from here on"
                       : "no baseline taken: it said why on the screen";
    snprintf(a->msg, sizeof a->msg, "%s", said);
    free(keep);
}

/* The capture to show: the one linked on the bar's line, else the note's last. */
static char *capture_to_show(App *a, int only_line)
{
    const Note *n = current(a);
    if (!n || a->trashview)
        return NULL;
    char *line = NULL;
    size_t fl = file_line(a, a->cur);
    if (fl) {
        const char *p = n->text;
        for (size_t k = 1; k < fl && p; k++) {
            p = strchr(p, '\n');
            p = p ? p + 1 : NULL;
        }
        if (p)
            line = xstrndup(p, strcspn(p, "\n"));
    }
    char *last = NULL, *on_line = NULL;
    for (size_t li = 0; li < n->links.len; li++) {
        if (n->link_idx[li] != LINK_ATTACHMENT || !capture_is_file(n->links.items[li]))
            continue;
        const char *name = n->links.items[li];
        const char *base = strrchr(name, '/');
        base = base ? base + 1 : name;
        if (line && !on_line && strstr(line, base))
            on_line = attachment_path(a, name);
        free(last);
        last = attachment_path(a, name);
    }
    free(line);
    if (on_line || only_line) {
        free(last);
        return on_line;
    }
    return last;
}

int view_capture(App *a, int only_line)
{
    char *path = capture_to_show(a, only_line);
    if (!path)
        return 0;
    const char *b = strrchr(path, '/');
    StrVec argv = {0};
    const char *how;
    if (have("termshark")) {
        how = "termshark";
        sv_push(&argv, xstrdup("termshark"));
        sv_push(&argv, xstrdup("-r"));
        sv_push(&argv, xstrdup(path));
    } else if (have("tshark") || have("tcpdump")) {
        how = have("tshark") ? "tshark" : "tcpdump";
        /* in a pager; the file is "$1", never part of the script */
        sv_push(&argv, xstrdup("sh"));
        sv_push(&argv, xstrdup("-c"));
        sv_push(&argv, xstrdup(have("tshark") ? "tshark -n -r \"$1\" 2>&1 | ${PAGER:-less}"
                                             : "tcpdump -nn -r \"$1\" 2>&1 | ${PAGER:-less}"));
        sv_push(&argv, xstrdup("sh"));
        sv_push(&argv, xstrdup(path));
    } else {
        snprintf(a->msg, sizeof a->msg, "to read %.100s here install termshark, tshark "
                 "(wireshark-cli) or tcpdump; Enter on it in Links opens Wireshark",
                 b ? b + 1 : path);
        free(path);
        return 1;
    }
    setup_run_here(&argv, "your notes", 0);
    sv_free(&argv);
    snprintf(a->msg, sizeof a->msg, "showed %.200s (%s)", b ? b + 1 : path, how);
    free(path);
    return 1;
}
