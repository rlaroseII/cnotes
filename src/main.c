#define _GNU_SOURCE               /* fopencookie(); realpath() */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>

#include "cli.h"
#include "sync.h"
#include "worklog.h"
#include "config.h"
#include "datefmt.h"
#include "help.h"
#include "hosts.h"
#include "json.h"
#include "links.h"
#include "ops.h"
#include "search.h"
#include "tasks.h"
#include "tutorial.h"
#include "course.h"
#include "setup.h"
#include "ui.h"
#include "vault.h"

#define VERSION "1.3.0"


static void usage(FILE *f)
{
    fputs("usage: cnotes [options] [vault-directory]     open the terminal UI\n"
          "       cnotes [options] COMMAND [args]\n"
          "\n"
          "commands:\n"
          "  list                      every note (path inside the vault)\n"
          "  search QUERY              notes matching QUERY: words, \"phrase\", -word, OR,\n"
          "                            #tag, file: path: line:() task-todo: (man cnotes)\n"
          "  links NOTE                outgoing links and what they resolve to\n"
          "  backlinks NOTE            notes that link to NOTE\n"
          "  mentions NOTE             places that name NOTE without linking to it\n"
          "  headings NOTE             its headings and ^block ids, for linking to them\n"
          "  tags                      tags with note counts\n"
          "  properties [NOTE]         property names, types and counts; or a note's values\n"
          "  rename-property OLD NEW [--dry-run]  rename a property in every note\n"
          "  trash                     deleted notes, newest first: when, path, place in .trash\n"
          "  restore NOTE [AS]         put a deleted note back where it was (or at AS)\n"
          "  daily                     create today's daily note if needed, print path\n"
          "  new NAME [--template T]   create a note (or find it), print path\n"
          "  rename OLD NEW [--dry-run]  rename a note and rewrite links to it\n"
          "  move NOTE FOLDER [--dry-run]  move a note to another folder and rewrite links\n"
          "  delete NOTE [--dry-run]   move a note to the vault's .trash folder\n"
          "  check                     broken links and orphan notes (exit 1 if broken)\n"
          "  tasks [--all]             open tasks (- [ ] lines), by due date; --all adds done\n"
          "  done NOTE LINE            complete the task on that line (repeating: adds the next)\n"
          "  remind                    desktop notification of tasks due today or overdue\n"
          "  remind --scheduled [--at HH:MM]  the reminder timer's check: [remind:: HH:MM]\n"
          "                            times, and the morning summary (default 08:00)\n"
          "  ssh [HOST [ssh args]]     SSH to HOST in tmux with its note beside it (a dated\n"
          "                            entry per visit); no HOST: list known hosts.\n"
          "                            --record keeps the session, --no-record doesn't.\n"
          "                            A note's protocol: ssh, telnet, serial, rdp, vnc,\n"
          "                            postgres, mysql, mssql, mongo, redis, sqlite\n"
          "  connect [HOST]            the same as ssh\n"
          "  sftp [--pane %N] HOST     sftp to HOST with its note's settings\n"
          "  import schema HOST        a note per table of a database, its foreign keys\n"
          "                            as links (--folder F; databases/HOST)\n"
          "  import KIND [FILE]        host notes from ssh-config (~/.ssh/config), csv,\n"
          "                            ansible (INI) or nmap (-oX); --folder F, --dry-run,\n"
          "                            --update (adds what notes lack), --replace (changes\n"
          "                            what differs too)\n"
          "  status [HOSTS]            which hosts answer on their session's port\n"
          "                            (HOSTS: all, a folder, #tag or names; --tsv, --json)\n"
          "  inventory [HOSTS]         the hosts and their details (--csv, --json, --xlsx\n"
          "                            FILE; --template FILE: a blank sheet to fill in)\n"
          "  fanout HOSTS -- COMMAND   run COMMAND over ssh on each host at once, output\n"
          "                            into each note (--jobs N, --timeout S, --no-note)\n"
          "  backup [HOSTS]            keep each device's configuration (its note's backup\n"
          "                            profile, or --command), when it changed\n"
          "  backups [HOST]            its kept configurations (no HOST: a line per host)\n"
          "  backup-diff HOST [A [B]]  what changed between two (default: the last two)\n", f);
    fputs("  report [HOSTS]            the fleet and the help desk: hosts, warranties,\n"
          "                            status, certificates, backups, tickets, the week's\n"
          "                            hours (--xlsx FILE: a workbook, a sheet for each)\n"
          "  timesheet                 the work log by day and ticket, this week (--from,\n"
          "                            --to DATE; --json; --xlsx FILE with totals)\n"
          "  table FOLDER|NOTE         a folder's notes as rows and their properties as\n"
          "                            columns, or a note's tables (--csv, --json, --xlsx)\n", f);
    fputs("  certs [HOSTS]             when each host's TLS certificates end (its note's\n"
          "                            cert: 443, or --ports 443); a renewal task a month\n"
          "                            before (--days N)\n"
          "  snapshot [HOSTS]          keep the output of each host's snapshots (its note's\n"
          "                            snapshot: disk, routes), when it changed\n"
          "  snapshots HOST [NAME]     its kept snapshots\n"
          "  snapshot-diff HOST NAME [A [B]]  what changed in one (--with HOST2: the\n"
          "                            newest of both, as production against staging)\n"
          "  handoff [HOSTS]           the shift's handoff: down, open tickets, tasks due,\n"
          "                            ending soon, changed since yesterday, today's log\n"
          "                            (--save: into today's note; --json, --xlsx; --days)\n"
          "  change ID HOSTS...        a change's note (plan, steps, rollback, checks),\n"
          "                            each host's configuration and snapshots kept first\n"
          "                            (--title TEXT); --close keeps them again and puts\n"
          "                            what changed, as diffs, in the note\n"
          "  changes                   the open changes (--all: closed ones too)\n"
          "  sync [setup URL|create NAME|status]\n"
          "                            the vault the same on every computer, through a\n"
          "                            private git remote (GitHub): changes both ways\n"
          "  publish FOLDER            a folder of notes as a website: a page per note, what\n"
          "                            links to each, an index (--to DIR; ~/cnotes-site/\n"
          "                            FOLDER; --title TEXT; publish: false keeps a note out)\n"
          "  spell NOTE                the words hunspell or aspell does not know, with\n"
          "                            suggestions (--add WORD: right as it is, in .spelling)\n"
          "  print NOTE                the note laid out for paper, to the printer (lp, lpr,\n"
          "                            or Windows under WSL): --printer NAME, --copies N,\n"
          "                            --lines A-B, --dry-run (shows it), --browser (a page\n"
          "                            that prints itself); print --list: the printers\n"
          "  playground [--reset]      the tutorial's vault with every lab ready and no\n"
          "                            lessons: try anything (--reset: as new)\n"
          "  secret HOST               its password, from the password manager its note's\n"
          "                            secret: names, to the clipboard for 30s (--check)\n"
          "  sql HOST -- QUERY         a query on a database's note, through its client\n"
          "                            (--save: into the note; --write: it may change\n"
          "                            data, not on a readonly note; --json, --csv, --xlsx)\n"
          "  scan NET/PREFIX           which addresses answer, and on which ports (--ports\n"
          "                            22,3389; --names; --add: host notes for them)\n"
          , f);
    fputs("  capture [HOST]            packets, with tcpdump: here, or on a host's note over\n"
          "                            ssh; the .pcap and what it holds into the note (-i IF,\n"
          "                            --filter 'port 53', --count N, --seconds N, --sudo,\n"
          "                            --note NOTE)\n"
          "  nmap [PROFILE] TARGET...  nmap, its output kept whole (-oA into evidence/nmap),\n"
          "                            every host into its note: services, versions, scripts,\n"
          "                            what changed since the last scan (-- NMAP ARGS as they\n"
          "                            are; --bg: in the background; --sudo; --resume F.gnmap;\n"
          "                            nmap profiles: find top full udp svc vuln os)\n"
          "  jobs [log|stop ID|clear]  background scans: their progress, log, stop\n"
          "  engagement new NAME       a vault for one job: scope, rules of engagement, an\n"
          "                            activity log (UTC, with each evidence file's sha256),\n"
          "                            and folders for hosts, findings and evidence; cnotes\n"
          "                            engagement says where it stands\n"
          "  loot [add|show|rm]        credentials and hashes, kept encrypted (age), never in\n"
          "                            the vault; cnotes loot lists them, values hidden\n"
          , f);
    fputs("  ir HOST|here              evidence from a machine that may be compromised, over\n"
          "                            ssh, reading only: processes, connections, logins, keys,\n"
          "                            cron, recent files... each kept with its SHA-256, what is\n"
          "                            worth a look in its note (--sudo, --days N, --only A,B,\n"
          "                            --history, --dry-run shows the script; ir pieces)\n"
          "  baseline HOST...|here     a machine's state while it is good: users, keys, open\n"
          "                            ports, boot services, setuid programs, ssh, firewall,\n"
          "                            packages and a SHA-256 of each system file (--sudo;\n"
          "                            --replace; alone: the baselines there are)\n"
          "  drift [HOST...]           what changed since, new changes as tasks in its note;\n"
          "                            what an update did is only counted (--last: again, all\n"
          "                            of it; --accept: the last look is the new baseline;\n"
          "                            --quiet: only what is new, for cron)\n"
          "  harden HOST...|here       is it set up as it should be: ssh, firewall, SELinux,\n"
          "                            accounts, permissions, kernel, logs... what to fix and\n"
          "                            how, as tasks in its note that the next run ticks\n"
          "                            (--sudo; --accept ID: not on this host; harden checks)\n"
          "  patches HOST...|here      the security updates that wait: severity, CVEs, a restart\n"
          "                            (--sudo, --refresh); alone: every host in one table (--note\n"
          "                            NOTE keeps it); patches CVE-2026-1234: which hosts wait\n"
          "  case new NAME             a vault for one incident; case add TEXT: a line in its\n"
          "                            timeline (UTC; --at WHEN); case: where it stands\n"
          , f);
    fputs("  findings [HOST]           what is wrong, the worst first (--all, --csv, --xlsx FILE)\n"
          "  finding collect           a note for each thing harden, patches, ir, drift, nmap and\n"
          "                            the scanners' files say; collected again, what is fixed\n"
          "                            is marked and your own words stay\n"
          "  finding new TITLE         one of your own (--severity high, --cvss VECTOR, --at\n"
          "                            HOST:PORT); finding rate ID high|VECTOR; at ID HOST;\n"
          "                            fixed|open|accept|false ID [HOST] --why TEXT; merge A B\n"
          "  finding report [NOTE]     all of them in one report (--html FILE, --docx FILE)\n"
          "  cvss VECTOR               a CVSS vector's score (3.0, 3.1, 4.0), in words\n"
          "  net CHECK TARGET          ping, trace, dns NAME [TYPE] [@SERVER], port HOST\n"
          "                            PORT..., http URL (TARGET may be a host's note;\n"
          "                            --note NOTE keeps the answer there)\n"
          "  log TEXT                  a timestamped line in today's note (--ticket ID: and in\n"
          "                            the ticket's; --spent 20m; --close closes the ticket)\n"
          "  ticket ID [TITLE]         a ticket's note (made if new) and its summary: its\n"
          "                            log and time spent (--copy, --close, --reopen)\n"
          "  tickets                   the open tickets (--all: closed ones too)\n"
          "  snip [NAME [BLANK=TEXT]]  a canned reply from the snippets folder, its blanks\n"
          "                            filled in (--copy: to the clipboard); alone: the list\n"
          "  subnet ADDR/PREFIX        network, netmask, broadcast, host range (IPv4 and\n"
          "                            IPv6; ADDR NETMASK works too; --split N: its /N's)\n"
          "  config                    show the settings in effect\n"
          "  setup [--check]           first-time setup (runs by itself the first time);\n"
          "                            --check: the programs each feature needs\n"
          "  tutorial [--lesson N] [--restart]\n"
          "                            short lessons, the basics, then the admin tools,\n"
          "                            in a vault of practice notes;\n"
          "                            it remembers where you stopped\n"
          , f);
    fputs("  course PATH [--lesson N] [--restart] [--verify]\n"
          "                            a course pack's lessons, checked on its lab over\n"
          "                            ssh (docs/COURSES.md); --verify: each step's\n"
          "                            solution makes its check pass\n"
          "  course PATH --quiz|--practice [--exam NAME] [--count N] [--minutes N]\n"
          "                            a course's exam: questions, and tasks checked on\n"
          "                            its lab; scored, with a record in its notes\n"
          "  course PATH --progress    how ready you are: by section, weakest first\n"
          "  course PATH --review [--exam NAME]\n"
          "                            the questions you missed, until each is right\n"
          "                            twice in a row\n"
          "  guide [CHAPTER]           the beginner's guide, a note per chapter (guide 9:\n"
          "                            open at chapter 9)\n"
          "  attach NOTE FILE...       copy files into the vault's attachment folder and\n"
          "                            link them at the end of NOTE (--clipboard: the\n"
          "                            clipboard's picture or files; --print: only print\n"
          "                            the links)\n"
          "  help [TOPIC]              examples of what to write and type, by topic\n"
          "                            (alone: the topics; ? in cnotes shows them)\n"
          "  dump                      everything, for debugging\n"
          "\n"
          "options:\n"
          "  -V, --vault DIR   vault to use (default: $CNOTES_VAULT, the config\n"
          "                    file's vault, then the current directory)\n"
          "  --json            machine-readable output\n"
          "  --xlsx FILE       the output as an Excel workbook (where --json works)\n"
          "  -h, --help        this help        --version  print the version\n"
          "\n"
          "NOTE may be a title, a path inside the vault, or an alias.\n"
          "Config file: $CNOTES_CONFIG, else ~/.config/cnotes/config.\n"
          "Manual: man cnotes\n", f);
}

/* cnotes help [TOPIC]: the topics, or a card (help.h); --json: as data. */
static int cmd_help(int argc, char **argv, int json)
{
    Buf word = {0};
    buf_add(&word, "", 0);
    for (int i = 0; i < argc; i++) {
        if (i)
            buf_adds(&word, " ");
        buf_adds(&word, argv[i]);
    }
    int card = argc ? help_find(word.s) : -1;
    if (argc && card < 0) {
        fprintf(stderr, "cnotes: no help topic called '%s'\n\n", word.s);
        help_print_list(stderr);
        buf_free(&word);
        return 2;
    }
    buf_free(&word);
    if (json)
        help_print_json(stdout, card, cn_now());
    else if (card < 0)
        help_print_list(stdout);
    else
        help_print_card(stdout, card, cn_now());
    return 0;
}

/* ---------------------------------------------------------------- output */

static void jstr(const char *s)
{
    json_put_str(stdout, s);
}

static void jkey(const char *k, int first)
{
    if (!first)
        putchar(',');
    jstr(k);
    putchar(':');
}

static void jstrv(const StrVec *v)
{
    putchar('[');
    for (size_t i = 0; i < v->len; i++) {
        if (i)
            putchar(',');
        jstr(v->items[i]);
    }
    putchar(']');
}

/* ------------------------------------------------------------------ util */

static int open_vault(Vault *v, const char *root, const Settings *s, int names)
{
    if ((names ? vault_load_names(v, root) : vault_load(v, root)) != 0) {
        fprintf(stderr, "cnotes: cannot open vault '%s'\n", root);
        return -1;
    }
    if (v->recovered)
        fprintf(stderr, "cnotes: finished a change that was interrupted (%zu file%s)\n",
                v->recovered, v->recovered == 1 ? "" : "s");
    links_add_date_links(v, s->daily_folder, s->daily_format);
    if (vault_exclude(v, s->exclude) > 0)
        fprintf(stderr, "cnotes: an excluded-files pattern is not a valid regular expression\n");
    return 0;
}

static long find_note(const Vault *v, const char *name)
{
    long i = vault_find_rel(v, name);
    return i >= 0 ? i : vault_resolve(v, name);
}

static long need_note(const Vault *v, const char *name)
{
    long i = find_note(v, name);
    if (i < 0)
        fprintf(stderr, "cnotes: no note named '%s'\n", name);
    return i;
}

static int need_args(const Ctx *c, int n, const char *cmd)
{
    if (c->argc == n)
        return 0;
    fprintf(stderr, "cnotes: '%s' takes %d argument%s (see cnotes --help)\n",
            cmd, n, n == 1 ? "" : "s");
    return -1;
}

/* Copy of the line containing text[off], without the newline. */
static char *line_at(const char *text, size_t off)
{
    const char *s = text + off, *e = s;
    while (s > text && s[-1] != '\n')
        s--;
    while (*e && *e != '\n')
        e++;
    if (e > s && e[-1] == '\r')
        e--;
    return xstrndup(s, (size_t)(e - s));
}

/* -------------------------------------------------------------- commands */

/* sync [setup URL | create NAME | status]: the vault on every computer, through git */
static int cmd_sync(const Ctx *c, const Vault *v)
{
    (void)v;
    const char *sub = c->argc ? c->argv[0] : "";
    char msg[1600];
    if (!*sub) {
        SyncResult r;
        int rc = sync_run(c->root, &r);
        sync_summary(&r, msg, sizeof msg);
        fprintf(rc ? stderr : stdout, "%s\n", msg);
        for (int i = 1; i < r.nconflicts && i < SYNC_MAX_CONFLICTS; i++)
            printf("  also kept beside it: %s\n", r.conflicts[i]);
        return rc ? 1 : 0;
    }
    if (!strcmp(sub, "status") && c->argc == 1) {
        int rc = sync_status(c->root, msg, sizeof msg);
        fputs(msg, stdout);
        return rc;
    }
    if ((!strcmp(sub, "setup") || !strcmp(sub, "create")) && c->argc == 2) {
        int rc = !strcmp(sub, "setup") ? sync_setup(c->root, c->argv[1], msg, sizeof msg)
                                       : sync_create(c->root, c->argv[1], msg, sizeof msg);
        fprintf(rc ? stderr : stdout, "%s%s\n", rc ? "cnotes: " : "", msg);
        return rc ? 1 : 0;
    }
    fprintf(stderr, "usage: cnotes sync                  send and receive what changed\n"
                    "       cnotes sync setup URL        sync this vault with a git remote (a private\n"
                    "                                    GitHub repository: git@github.com:YOU/notes.git)\n"
                    "       cnotes sync create NAME      make the private GitHub repository too (gh)\n"
                    "       cnotes sync status           the remote, the last sync, what waits\n");
    return 2;
}

static int cmd_list(const Ctx *c, const Vault *v)
{
    if (c->json)
        putchar('[');
    for (size_t i = 0; i < v->count; i++) {
        const Note *n = &v->notes[i];
        if (!c->json) {
            puts(n->rel);
            continue;
        }
        if (i)
            putchar(',');
        putchar('{');
        jkey("title", 1); jstr(n->title);
        jkey("rel", 0);   jstr(n->rel);
        jkey("path", 0);  jstr(n->path);
        jkey("tags", 0);  jstrv(&n->tags);
        jkey("aliases", 0); jstrv(&n->aliases);
        putchar('}');
    }
    if (c->json)
        puts("]");
    return 0;
}

static int cmd_search(const Ctx *c, const Vault *v)
{
    if (need_args(c, 1, "search") != 0)
        return 2;
    const char *q = c->argv[0];
    int tag = search_text_terms(q, NULL) == 0;    /* nothing to show per line */
    IdxVec res = {0}, hits = {0};
    search_notes(v, q, &res);

    if (c->json)
        putchar('[');
    for (size_t r = 0; r < res.len; r++) {
        const Note *n = &v->notes[res.items[r]];
        hits.len = 0;
        if (!tag)
            search_hits(n->text, q, &hits);

        if (c->json) {
            if (r)
                putchar(',');
            putchar('{');
            jkey("note", 1); jstr(n->rel);
            jkey("path", 0); jstr(n->path);
            jkey("matches", 0);
            putchar('[');
        } else if (hits.len == 0) {
            puts(n->rel);           /* matched by title, alias or tag */
        }

        size_t line = 1, scanned = 0, last_line = 0, shown = 0;
        for (size_t h = 0; h < hits.len; h += 2) {     /* (start, end) pairs */
            for (; scanned < hits.items[h]; scanned++)
                line += n->text[scanned] == '\n';
            if (line == last_line)
                continue;           /* one entry per line */
            last_line = line;
            char *txt = line_at(n->text, hits.items[h]);
            if (c->json) {
                if (shown)
                    putchar(',');
                printf("{\"line\":%zu,\"text\":", line);
                jstr(txt);
                putchar('}');
            } else {
                printf("%s:%zu:%s\n", n->rel, line, txt);
            }
            shown++;
            free(txt);
        }
        if (c->json)
            fputs("]}", stdout);
    }
    if (c->json)
        puts("]");
    iv_free(&res);
    iv_free(&hits);
    return 0;
}

static int cmd_links(const Ctx *c, const Vault *v)
{
    if (need_args(c, 1, "links") != 0)
        return 2;
    long i = need_note(v, c->argv[0]);
    if (i < 0)
        return 1;
    const Note *n = &v->notes[i];
    if (c->json)
        putchar('[');
    for (size_t k = 0; k < n->links.len; k++) {
        long t = n->link_idx[k];
        if (c->json) {
            if (k)
                putchar(',');
            putchar('{');
            jkey("target", 1); jstr(n->links.items[k]);
            jkey("resolved", 0);
            if (t >= 0)
                jstr(v->notes[t].rel);
            else
                fputs("null", stdout);
            jkey("attachment", 0);
            fputs(t == LINK_ATTACHMENT ? "true" : "false", stdout);
            putchar('}');
        } else {
            printf("%s\t%s\n", n->links.items[k],
                   t >= 0 ? v->notes[t].rel
                          : t == LINK_ATTACHMENT ? "(attachment)" : "(missing)");
        }
    }
    if (c->json)
        puts("]");
    return 0;
}

static int cmd_backlinks(const Ctx *c, const Vault *v)
{
    if (need_args(c, 1, "backlinks") != 0)
        return 2;
    long i = need_note(v, c->argv[0]);
    if (i < 0)
        return 1;
    IdxVec back = {0};
    links_backlinks(v, (size_t)i, &back);
    if (c->json)
        putchar('[');
    for (size_t k = 0; k < back.len; k++) {
        const Note *n = &v->notes[back.items[k]];
        if (c->json) {
            if (k)
                putchar(',');
            putchar('{');
            jkey("note", 1); jstr(n->rel);
            jkey("path", 0); jstr(n->path);
            putchar('}');
        } else {
            puts(n->rel);
        }
    }
    if (c->json)
        puts("]");
    iv_free(&back);
    return 0;
}

/* The line around offset off in text, without leading spaces or "\r". */
static void line_around(const char *text, size_t off, const char **lo, size_t *len)
{
    const char *s = text + off, *e = s;
    while (s > text && s[-1] != '\n')
        s--;
    while (*e && *e != '\n')
        e++;
    while (s < e && (*s == ' ' || *s == '\t'))
        s++;
    while (e > s && (e[-1] == '\r' || e[-1] == ' '))
        e--;
    *lo = s;
    *len = (size_t)(e - s);
}

static int cmd_mentions(const Ctx *c, const Vault *v)
{
    if (need_args(c, 1, "mentions") != 0)
        return 2;
    long i = need_note(v, c->argv[0]);
    if (i < 0)
        return 1;
    MentionVec mv = {0};
    links_mentions(v, (size_t)i, &mv);
    if (c->json)
        putchar('[');
    for (size_t k = 0; k < mv.len; k++) {
        const Mention *x = &mv.items[k];
        const Note *n = &v->notes[x->note];
        const char *lo;
        size_t len;
        line_around(n->text, x->off, &lo, &len);
        char *ln = xstrndup(lo, len), *said = xstrndup(n->text + x->off, x->len);
        if (c->json) {
            if (k)
                putchar(',');
            putchar('{');
            jkey("note", 1); jstr(n->rel);
            printf(",\"line\":%zu", x->line);
            jkey("text", 0); jstr(said);
            jkey("context", 0); jstr(ln);
            putchar('}');
        } else {
            printf("%s:%zu: %s\n", n->rel, x->line, ln);
        }
        free(ln);
        free(said);
    }
    if (c->json)
        puts("]");
    mentions_free(&mv);
    return 0;
}

static int cmd_headings(const Ctx *c, const Vault *v)
{
    if (need_args(c, 1, "headings") != 0)
        return 2;
    long i = need_note(v, c->argv[0]);
    if (i < 0)
        return 1;
    const Note *n = &v->notes[i];
    HeadingVec hv = {0};
    links_headings(n->text, n->body_off, &hv);
    if (c->json)
        putchar('[');
    for (size_t k = 0; k < hv.len; k++) {
        const Heading *h = &hv.items[k];
        if (c->json) {
            if (k)
                putchar(',');
            printf("{\"line\":%zu", h->line);
            if (h->level) {
                printf(",\"level\":%d", h->level);
                jkey("heading", 0);
            } else {
                jkey("block", 0);
            }
            jstr(h->text);
            putchar('}');
        } else if (h->level) {
            printf("%.*s %s\n", h->level, "######", h->text);
        } else {
            printf("^%s\n", h->text);
        }
    }
    if (c->json)
        puts("]");
    headings_free(&hv);
    return 0;
}

static void json_prop_value(const Property *p)
{
    if (p->kind == PROP_NULL) {
        fputs("null", stdout);
    } else if (p->kind == PROP_LIST) {
        putchar('[');
        for (size_t k = 0; k < p->values.len; k++) {
            if (k)
                putchar(',');
            jstr(p->values.items[k]);
        }
        putchar(']');
    } else if (p->kind == PROP_OTHER) {
        jstr(p->raw ? p->raw : "");
    } else if (p->kind == PROP_NUMBER || p->kind == PROP_CHECKBOX) {
        fputs(p->values.items[0], stdout);
    } else {
        jstr(p->values.len ? p->values.items[0] : "");
    }
}

/* properties: every name with its type and count; properties NOTE: that
 * note's properties and values. */
static int cmd_properties(const Ctx *c, const Vault *v)
{
    if (c->argc > 1) {
        fprintf(stderr, "cnotes: properties takes at most one note\n");
        return 2;
    }
    if (c->argc == 0) {
        StrVec names = {0};
        IdxVec counts = {0}, kinds = {0};
        vault_props(v, &names, &counts, &kinds);
        if (c->json)
            putchar('[');
        for (size_t k = 0; k < names.len; k++) {
            const char *kind = props_kind_name((int)kinds.items[k]);
            if (c->json) {
                if (k)
                    putchar(',');
                putchar('{');
                jkey("name", 1); jstr(names.items[k]);
                jkey("type", 0); jstr(kind);
                printf(",\"count\":%zu", counts.items[k]);
                StrVec vals = {0};          /* the values in use, for editors */
                for (size_t i = 0; i < v->count && vals.len < 100; i++) {
                    const Property *p = props_get(&v->notes[i].props, names.items[k]);
                    for (size_t j = 0; p && j < p->values.len && vals.len < 100; j++)
                        if (p->values.items[j][0] && !strchr(p->values.items[j], '\n') &&
                            !sv_has_i(&vals, p->values.items[j]))
                            sv_push(&vals, xstrdup(p->values.items[j]));
                }
                jkey("values", 0);
                jstrv(&vals);
                sv_free(&vals);
                putchar('}');
            } else {
                printf("%s\t%s\t%zu\n", names.items[k], kind, counts.items[k]);
            }
        }
        if (c->json)
            puts("]");
        sv_free(&names);
        iv_free(&counts);
        iv_free(&kinds);
        return 0;
    }
    long i = need_note(v, c->argv[0]);
    if (i < 0)
        return 1;
    const PropVec *pv = &v->notes[i].props;
    if (c->json)
        putchar('{');
    for (size_t k = 0; k < pv->len; k++) {
        const Property *p = &pv->items[k];
        int declared = vault_prop_type(v, p->name);
        int kind = declared >= 0 ? declared : p->kind == PROP_NULL ? vault_prop_kind(v, p->name)
                                                                   : p->kind;
        if (c->json) {
            if (k)
                putchar(',');
            jstr(p->name);
            putchar(':');
            json_prop_value(p);
            continue;
        }
        printf("%s\t%s\t", p->name, props_kind_name(kind));
        if (p->kind == PROP_OTHER) {
            printf("(nested; as written)");
        } else {
            for (size_t j = 0; j < p->values.len; j++) {
                fputs(j ? ", " : "", stdout);
                for (const char *s = p->values.items[j]; *s; s++)
                    putchar(*s == '\n' ? ' ' : *s);     /* one line per property */
            }
        }
        putchar('\n');
    }
    if (c->json)
        puts("}");
    return 0;
}

static int cmd_rename_property(const Ctx *c, const Vault *v)
{
    if (need_args(c, 2, "rename-property") != 0)
        return 2;
    size_t changed, skipped;
    char err[400] = "";
    if (ops_rename_property(v, c->argv[0], c->argv[1], c->dry, &changed, &skipped, err,
                            sizeof err) != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
        return 1;
    }
    if (c->json) {
        printf("{\"renamed\":%zu,\"skipped\":%zu,\"dry_run\":%s}\n", changed, skipped,
               c->dry ? "true" : "false");
    } else {
        printf("%s %s -> %s in %zu note%s", c->dry ? "would rename" : "renamed", c->argv[0],
               c->argv[1], changed, changed == 1 ? "" : "s");
        if (skipped)
            printf("; left %zu that already have %s or use JSON", skipped, c->argv[1]);
        putchar('\n');
    }
    return changed || !skipped ? 0 : 1;
}

static void fmt_when(long long t, char *buf, size_t n)
{
    time_t tt = (time_t)t;
    struct tm tm;
    localtime_r(&tt, &tm);
    strftime(buf, n, "%Y-%m-%d %H:%M", &tm);
}

/* trash: deleted notes, newest first, as when<TAB>restore-as<TAB>.trash path */
static int cmd_trash(const Ctx *c, const Vault *v)
{
    TrashVec tv = {0};
    ops_trash_list(v->root, &tv);
    if (c->json)
        putchar('[');
    for (size_t k = 0; k < tv.len; k++) {
        const TrashItem *t = &tv.items[k];
        char when[32];
        fmt_when(t->deleted, when, sizeof when);
        Buf path = {0};
        buf_adds(&path, ".trash/");
        buf_adds(&path, t->rel);
        buf_adds(&path, ".md");
        if (c->json) {
            if (k)
                putchar(',');
            putchar('{');
            jkey("restore_as", 1); jstr(t->restore_as);
            jkey("trash", 0); jstr(path.s);
            jkey("deleted", 0); jstr(when);
            putchar('}');
        } else {
            printf("%s\t%s\t%s\n", when, t->restore_as, path.s);
        }
        buf_free(&path);
    }
    if (c->json)
        puts("]");
    else if (!tv.len)
        fprintf(stderr, "the trash is empty\n");
    trash_free(&tv);
    return 0;
}

/* The trashed note NAME means: its place in .trash (with or without .trash/
 * and .md), or the path or title it had. -1 if none, -2 if several. */
static long find_trashed(const TrashVec *tv, const char *name)
{
    char *want = xstrdup(name);
    if (strncmp(want, ".trash/", 7) == 0)
        memmove(want, want + 7, strlen(want + 7) + 1);
    size_t n = strlen(want);
    if (n > 3 && strcmp(want + n - 3, ".md") == 0)
        want[n - 3] = '\0';
    long found = -1;
    for (size_t k = 0; k < tv->len && found < 0; k++)       /* exact place first */
        if (strcmp(tv->items[k].rel, want) == 0)
            found = (long)k;
    for (size_t k = 0; k < tv->len && found != -2 && found < 0; k++) {
        const char *as = tv->items[k].restore_as, *base = strrchr(as, '/');
        base = base ? base + 1 : as;
        if (str_ieq(as, want) || str_ieq(base, want) || str_ieq(tv->items[k].rel, want)) {
            for (size_t j = k + 1; j < tv->len; j++) {
                const char *a2 = tv->items[j].restore_as, *b2 = strrchr(a2, '/');
                b2 = b2 ? b2 + 1 : a2;
                if (str_ieq(a2, want) || str_ieq(b2, want))
                    found = -2;
            }
            if (found != -2)
                found = (long)k;
        }
    }
    free(want);
    return found;
}

static int cmd_restore(const Ctx *c, const Vault *v)
{
    if (c->argc < 1 || c->argc > 2) {
        fprintf(stderr, "cnotes: usage: cnotes restore NOTE [AS]   (cnotes trash lists them)\n");
        return 2;
    }
    TrashVec tv = {0};
    ops_trash_list(v->root, &tv);
    long k = find_trashed(&tv, c->argv[0]);
    int rc = 0;
    if (k == -1) {
        fprintf(stderr, "cnotes: '%s' is not in the trash (cnotes trash lists what is)\n",
                c->argv[0]);
        rc = 1;
    } else if (k == -2) {
        fprintf(stderr, "cnotes: several deleted notes are called '%s'; name one by its place "
                "in the trash:\n", c->argv[0]);
        for (size_t j = 0; j < tv.len; j++) {
            const char *as = tv.items[j].restore_as, *b = strrchr(as, '/');
            if (str_ieq(as, c->argv[0]) || str_ieq(b ? b + 1 : as, c->argv[0]))
                fprintf(stderr, "  cnotes restore '%s'\n", tv.items[j].rel);
        }
        rc = 1;
    } else {
        const TrashItem *t = &tv.items[k];
        const char *as = c->argc == 2 ? c->argv[1] : t->restore_as;
        char err[400] = "";
        if (!c->dry && ops_restore(v->root, t->rel, as, err, sizeof err) != 0) {
            fprintf(stderr, "cnotes: %s\n", err);
            rc = 1;
        } else if (c->json) {
            Buf from = {0};
            buf_adds(&from, ".trash/");
            buf_adds(&from, t->rel);
            buf_adds(&from, ".md");
            putchar('{');
            jkey("from", 1); jstr(from.s);
            jkey("note", 0); jstr(as);
            printf(",\"dry_run\":%s}\n", c->dry ? "true" : "false");
            buf_free(&from);
        } else {
            printf("%s .trash/%s.md -> %s.md\n", c->dry ? "would restore" : "restored", t->rel, as);
        }
    }
    trash_free(&tv);
    return rc;
}

static int cmd_tags(const Ctx *c, const Vault *v)
{
    StrVec names = {0};
    IdxVec counts = {0};
    vault_tags(v, &names, &counts);
    if (c->json)
        putchar('[');
    for (size_t i = 0; i < names.len; i++) {
        if (c->json) {
            if (i)
                putchar(',');
            putchar('{');
            jkey("tag", 1); jstr(names.items[i]);
            printf(",\"count\":%zu}", counts.items[i]);
        } else {
            printf("%s\t%zu\n", names.items[i], counts.items[i]);
        }
    }
    if (c->json)
        puts("]");
    sv_free(&names);
    iv_free(&counts);
    return 0;
}

static void print_path_result(const Ctx *c, const Vault *v, const char *rel, int created)
{
    char *path = ops_note_path(v->root, rel);
    if (c->json) {
        putchar('{');
        jkey("path", 1); jstr(path);
        jkey("rel", 0);  jstr(rel);
        printf(",\"created\":%s}\n", created ? "true" : "false");
    } else {
        puts(path);
    }
    free(path);
}

static int cmd_daily(const Ctx *c, const Vault *v)
{
    if (need_args(c, 0, "daily") != 0)
        return 2;
    char rel[512], err[400] = "";
    int created;
    if (ops_daily_note(v, c->set, cn_now(), rel, sizeof rel, &created,
                       err, sizeof err) != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
        return 1;
    }
    if (err[0])
        fprintf(stderr, "cnotes: warning: %s\n", err);
    print_path_result(c, v, rel, created);
    return 0;
}

static int cmd_new(const Ctx *c, const Vault *v)
{
    if (need_args(c, 1, "new") != 0)
        return 2;
    char rel[512], err[400] = "";
    if (ops_new_note_rel(c->set, NULL, c->argv[0], rel, sizeof rel) != 0) {
        fprintf(stderr, "cnotes: the note's name is too long\n");
        return 1;
    }
    if (vault_find_rel(v, rel) >= 0) {
        long i = vault_find_rel(v, rel);
        print_path_result(c, v, v->notes[i].rel, 0);
        return 0;
    }
    if (ops_new_note(v, c->set, rel, c->tpl, err, sizeof err) != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
        return 1;
    }
    print_path_result(c, v, rel, 1);
    return 0;
}

static int cmd_rename(const Ctx *c, const Vault *v)
{
    if (need_args(c, 2, "rename") != 0)
        return 2;
    long i = need_note(v, c->argv[0]);
    if (i < 0)
        return 1;
    char err[400] = "";
    RenameReport rep;
    char *from = xstrdup(v->notes[i].rel);
    int rc = ops_rename(v, (size_t)i, c->argv[1], c->dry, &rep, err, sizeof err);
    if (rc != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
    } else if (c->json) {
        putchar('{');
        jkey("from", 1); jstr(from);
        jkey("to", 0);   jstr(rep.new_rel);
        printf(",\"links_changed\":%zu,\"notes_changed\":%zu,\"dry_run\":%s}\n",
               rep.links_changed, rep.notes_changed, c->dry ? "true" : "false");
    } else {
        printf("%s: %s -> %s (%zu link%s in %zu note%s)\n",
               c->dry ? "would rename" : "renamed", from, rep.new_rel,
               rep.links_changed, rep.links_changed == 1 ? "" : "s",
               rep.notes_changed, rep.notes_changed == 1 ? "" : "s");
    }
    free(from);
    return rc ? 1 : 0;
}

static int cmd_move(const Ctx *c, const Vault *v)
{
    if (need_args(c, 2, "move") != 0)
        return 2;
    long i = need_note(v, c->argv[0]);
    if (i < 0)
        return 1;
    char err[400] = "";
    RenameReport rep;
    char *from = xstrdup(v->notes[i].rel);
    int rc = ops_move(v, (size_t)i, c->argv[1], c->dry, &rep, err, sizeof err);
    if (rc != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
    } else if (c->json) {
        putchar('{');
        jkey("from", 1); jstr(from);
        jkey("to", 0);   jstr(rep.new_rel);
        printf(",\"links_changed\":%zu,\"notes_changed\":%zu,\"dry_run\":%s}\n",
               rep.links_changed, rep.notes_changed, c->dry ? "true" : "false");
    } else {
        printf("%s: %s -> %s (%zu link%s in %zu note%s)\n",
               c->dry ? "would move" : "moved", from, rep.new_rel,
               rep.links_changed, rep.links_changed == 1 ? "" : "s",
               rep.notes_changed, rep.notes_changed == 1 ? "" : "s");
    }
    free(from);
    return rc ? 1 : 0;
}

static int cmd_delete(const Ctx *c, const Vault *v)
{
    if (need_args(c, 1, "delete") != 0)
        return 2;
    long i = need_note(v, c->argv[0]);
    if (i < 0)
        return 1;
    char err[400] = "";
    DeleteReport rep;
    char *rel = xstrdup(v->notes[i].rel);
    int rc = ops_delete(v, c->set, (size_t)i, c->dry, &rep, err, sizeof err);
    if (rc != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
    } else if (c->json) {
        putchar('{');
        jkey("note", 1); jstr(rel);
        jkey("trash", 0);
        if (rep.permanent)
            fputs("null", stdout);
        else
            jstr(rep.moved_to);
        printf(",\"permanent\":%s,\"backlinks\":%zu,\"dry_run\":%s}\n",
               rep.permanent ? "true" : "false", rep.backlinks, c->dry ? "true" : "false");
    } else {
        if (rep.permanent)
            printf("%s: %s", c->dry ? "would delete" : "deleted", rel);
        else
            printf("%s: %s -> %s", c->dry ? "would move" : "moved", rel, rep.moved_to);
        if (rep.backlinks)
            printf(" (%zu note%s link%s to it)", rep.backlinks,
                   rep.backlinks == 1 ? "" : "s", rep.backlinks == 1 ? "s" : "");
        putchar('\n');
    }
    free(rel);
    return rc ? 1 : 0;
}

/* "overdue", "today", "upcoming", or "" for undated, "done" when closed. */
static const char *task_when(const Task *t, int today)
{
    if (t->closed)
        return "done";
    if (t->kind == TASK_ROUTINE)
        return "repeats";
    if (!t->due)
        return "";
    return t->due < today ? "overdue" : t->due == today ? "today" : "upcoming";
}

static int cmd_tasks(const Ctx *c, const Vault *v)
{
    if (need_args(c, 0, "tasks") != 0)
        return 2;
    TaskVec tv = {0};
    tasks_collect(v, c->set->template_folder, c->all, &tv);
    int today = tasks_today(cn_now());
    if (c->json)
        putchar('[');
    for (size_t i = 0; i < tv.len; i++) {
        const Task *t = &tv.items[i];
        const Note *n = &v->notes[t->note];
        char date[16] = "", hm[8] = "", when[24] = "";
        if (t->due)
            tasks_fmt_date(t->due, date);
        if (t->remind >= 0)
            tasks_fmt_time(t->remind, hm);
        snprintf(when, sizeof when, "%s%s%s", date, *date && *hm ? " " : "",
                 *date || t->kind == TASK_ROUTINE ? hm : "");
        if (c->json) {
            if (i)
                putchar(',');
            putchar('{');
            jkey("note", 1); jstr(n->rel);
            jkey("path", 0); jstr(n->path);
            printf(",\"line\":%zu", t->line);
            jkey("text", 0); jstr(t->text);
            jkey("due", 0);
            if (t->due)
                jstr(date);
            else
                fputs("null", stdout);
            jkey("remind", 0);
            if (t->remind >= 0)
                jstr(hm);
            else
                fputs("null", stdout);
            jkey("repeat", 0);
            if (t->repeat)
                jstr(t->repeat);
            else
                fputs("null", stdout);
            jkey("kind", 0);
            jstr(t->kind == TASK_ROUTINE ? "routine" : t->kind == TASK_REPEATING ? "repeating" : "task");
            jkey("status", 0);
            jstr(!t->closed ? "open" : t->status == '-' ? "cancelled" : "done");
            jkey("when", 0);
            jstr(task_when(t, today));
            putchar('}');
        } else {
            printf("%-8s  %-16s  %s:%zu  %s", task_when(t, today), when, n->rel,
                   t->line, t->text);
            if (t->repeat)
                printf("  (%s)", t->repeat);
            putchar('\n');
        }
    }
    if (c->json)
        puts("]");
    tasks_free(&tv);
    return 0;
}

static int cmd_done(const Ctx *c, const Vault *v)
{
    if (need_args(c, 2, "done") != 0)
        return 2;
    long i = need_note(v, c->argv[0]);
    if (i < 0)
        return 1;
    char *end;
    long line = strtol(c->argv[1], &end, 10);
    if (*end || line < 1) {
        fprintf(stderr, "cnotes: '%s' is not a line number\n", c->argv[1]);
        return 2;
    }
    TaskVec tv = {0};
    tasks_collect(v, c->set->template_folder, 0, &tv);
    const Task *t = NULL;
    for (size_t k = 0; k < tv.len && !t; k++)
        if (tv.items[k].note == (size_t)i && tv.items[k].line == (size_t)line)
            t = &tv.items[k];
    int rc = 0;
    if (!t) {
        fprintf(stderr, "cnotes: no open task on line %ld of %s\n", line, v->notes[i].rel);
        rc = 1;
    } else {
        char err[400] = "";
        int next;
        int today = tasks_today(cn_now());
        if (tasks_complete(v, t, today, &next, err, sizeof err) != 0) {
            fprintf(stderr, "cnotes: %s\n", err);
            rc = 1;
        } else {
            char date[16] = "";
            if (next)
                tasks_fmt_date(next, date);
            if (c->json) {
                putchar('{');
                jkey("note", 1); jstr(v->notes[i].rel);
                printf(",\"line\":%ld", line);
                jkey("text", 0); jstr(t->text);
                jkey("next", 0);
                if (next)
                    jstr(date);
                else
                    fputs("null", stdout);
                puts("}");
            } else if (next) {
                printf("done: %s (next: %s)\n", t->text, date);
            } else {
                printf("done: %s\n", t->text);
            }
        }
    }
    tasks_free(&tv);
    return rc;
}

/* Runs notify-send; returns its exit status (127 if it is not installed). */
static int notify(const char *title, const char *body)
{
    pid_t pid = fork();
    if (pid < 0)
        return -1;
    if (pid == 0) {
        execlp("notify-send", "notify-send", "--app-name=cnotes", "--icon=cnotes", "--",
               title, body, (char *)NULL);      /* "--": a task may start with "-" */
        _exit(127);
    }
    int st;
    if (cn_waitpid(pid, &st) < 0)
        return -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* The morning summary: tasks due today and overdue. Returns how many, and
 * fills title and body (body empty when there are none). */
static size_t due_summary(const Ctx *c, const Vault *v, int today,
                          char *title, size_t tlen, Buf *body)
{
    TaskVec tv = {0};
    tasks_collect(v, c->set->template_folder, 0, &tv);
    size_t due = 0, late = 0;
    for (size_t i = 0; i < tv.len; i++) {
        const Task *t = &tv.items[i];
        if (!t->due || t->due > today)
            continue;
        if (t->due < today)
            late++;
        else
            due++;
        if (due + late > 10)
            continue;
        if (body->len)
            buf_adds(body, "\n");
        buf_adds(body, "• ");
        if (t->due == today && t->remind >= 0) {
            char hm[8];
            tasks_fmt_time(t->remind, hm);
            buf_adds(body, hm);
            buf_adds(body, "  ");
        }
        buf_adds(body, t->text[0] ? t->text : v->notes[t->note].title);
        if (t->due < today) {
            char date[16];
            tasks_fmt_date(t->due, date);
            buf_adds(body, "  (overdue, ");
            buf_adds(body, date);
            buf_adds(body, ")");
        }
    }
    tasks_free(&tv);
    if (due + late > 10) {
        char more[64];
        snprintf(more, sizeof more, "\n…and %zu more", due + late - 10);
        buf_adds(body, more);
    }
    if (due && late)
        snprintf(title, tlen, "cnotes: %zu task%s due today, %zu overdue",
                 due, due == 1 ? "" : "s", late);
    else if (due)
        snprintf(title, tlen, "cnotes: %zu task%s due today", due, due == 1 ? "" : "s");
    else
        snprintf(title, tlen, "cnotes: %zu overdue task%s", late, late == 1 ? "" : "s");
    return due + late;
}

/* Shows one notification. In scheduled mode nothing goes to stdout and
 * errors carry a journal priority prefix ("<3>" = error), because systemd
 * logs every line the service prints. Returns 0 on success. */
static int send_note(const Ctx *c, const char *title, const char *body)
{
    if (!c->scheduled) {
        printf("%s\n%s\n", title, body);
        fflush(stdout);
    }
    int r = notify(title, body);
    if (r == 0)
        return 0;
    const char *pre = c->scheduled ? "<3>" : "";
    if (r == 127)
        fprintf(stderr, "%scnotes: notify-send not found (Fedora: sudo dnf install libnotify)\n", pre);
    else
        fprintf(stderr, "%scnotes: the desktop notification failed (notify-send exit %d)\n", pre, r);
    return 1;
}

/* $XDG_STATE_HOME/cnotes/remind-<hash of the vault path>: when the
 * scheduled check last ran, so each reminder fires once. */
static int write_state(const char *path, time_t now)
{
    cn_mkdir_parents(path);
    char text[32];
    int n = snprintf(text, sizeof text, "%lld\n", (long long)now);
    return write_file_atomic(path, text, (size_t)n);
}

/*
 * The timer runs `cnotes remind --scheduled` every minute. Each run handles
 * what came due since the previous run (remembered in a state file):
 *   - a task's [remind:: HH:MM] time on its due date, if that falls today;
 *     reminders from earlier days are not replayed (they show as overdue in
 *     the summary instead);
 *   - the morning summary at remind_at (default 08:00), including a missed
 *     one from yesterday when the computer was off at that time.
 */
static int remind_scheduled(const Ctx *c, const Vault *v, time_t now)
{
    char *sp = cn_state_path(c->root, "remind");
    if (!sp) {
        fprintf(stderr, "<3>cnotes: neither XDG_STATE_HOME nor HOME is set\n");
        return 1;
    }
    time_t last = now - 60;                 /* first run: nothing old fires */
    char *st = read_file(sp);
    if (st) {
        char *end;
        long long l = strtoll(st, &end, 10);
        if (end != st && l <= (long long)now)
            last = (time_t)l;
        free(st);
    }

    int rc = 0, today = tasks_today(now);
    time_t day_start = tasks_local_time(today, 0);
    time_t lo = last > day_start ? last : day_start;

    TaskVec tv = {0};
    tasks_collect(v, c->set->template_folder, 0, &tv);
    size_t fired = 0, extra = 0;
    for (size_t i = 0; i < tv.len; i++) {
        const Task *t = &tv.items[i];
        int day = t->kind == TASK_ROUTINE ? (rule_on(&t->rule, today) ? today : 0) : t->due;
        if (day != today || t->remind < 0)
            continue;
        time_t at = tasks_local_time(today, t->remind);
        if (at <= lo || at > now)
            continue;
        if (fired == 5) {
            extra++;
            continue;
        }
        char hm[8], title[64];
        tasks_fmt_time(t->remind, hm);
        snprintf(title, sizeof title, "cnotes reminder: %s", hm);
        Buf body = {0};
        buf_adds(&body, t->text[0] ? t->text : "(empty task)");
        buf_adds(&body, "\n");
        buf_adds(&body, v->notes[t->note].title);
        rc |= send_note(c, title, body.s);
        buf_free(&body);
        fired++;
    }
    tasks_free(&tv);
    if (extra) {
        char title[64];
        snprintf(title, sizeof title, "cnotes: %zu more reminder%s", extra, extra == 1 ? "" : "s");
        rc |= send_note(c, title, "Press a in cnotes to see your tasks.");
    }

    int at = c->at >= 0 ? c->at : c->set->remind_at;
    time_t sum = tasks_local_time(today, at);
    if (now < sum)
        sum = tasks_local_time(tasks_today(now - 86400), at);   /* yesterday's */
    if (last < sum && sum <= now) {
        char title[128];
        Buf body = {0};
        if (due_summary(c, v, today, title, sizeof title, &body))
            rc |= send_note(c, title, body.s);
        buf_free(&body);
    }

    if (write_state(sp, now) != 0) {
        fprintf(stderr, "<3>cnotes: cannot write %s\n", sp);
        rc = 1;
    }
    free(sp);
    return rc;
}

static int cmd_remind(const Ctx *c, const Vault *v)
{
    if (need_args(c, 0, "remind") != 0)
        return 2;
    time_t now = cn_now();
    if (c->scheduled)
        return remind_scheduled(c, v, now);

    char title[128];
    Buf body = {0};
    int rc = 0;
    if (due_summary(c, v, tasks_today(now), title, sizeof title, &body))
        rc = send_note(c, title, body.s);
    buf_free(&body);
    return rc;                              /* nothing due: stay quiet */
}

static int in_template_folder(const Settings *s, const char *rel)
{
    size_t fl = strlen(s->template_folder);
    return fl && strncmp(rel, s->template_folder, fl) == 0 && rel[fl] == '/';
}

static int cmd_check(const Ctx *c, const Vault *v)
{
    if (need_args(c, 0, "check") != 0)
        return 2;
    size_t broken = 0, orphans = 0;
    char *incoming = xmalloc(v->count + 1);
    memset(incoming, 0, v->count + 1);
    for (size_t i = 0; i < v->count; i++)
        for (size_t k = 0; k < v->notes[i].links.len; k++) {
            long t = v->notes[i].link_idx[k];
            if (t >= 0 && (size_t)t != i)
                incoming[t] = 1;
        }

    if (c->json)
        fputs("{\"broken\":[", stdout);
    for (size_t i = 0; i < v->count; i++) {
        const Note *n = &v->notes[i];
        LinkScan sc;
        LinkSpan sp;
        size_t line = 1;
        const char *counted = n->text;
        links_scan_init(&sc, n->text);
        while (links_scan_next(&sc, &sp)) {
            char *t = links_span_target(&sp);
            char *an = links_span_anchor(&sp);
            long to = t ? vault_resolve_link(v, n->rel, t, sp.md, NULL) : (long)i;
            const char *why = NULL;
            if (!t && !an) {
                why = NULL;                         /* [[]]: nothing to check */
            } else if (to < 0) {
                if (to != LINK_ATTACHMENT)
                    why = "no such note";
            } else if (an) {
                size_t at, lo, hi;
                const Note *tn = &v->notes[to];
                if (links_find_anchor(tn->text, tn->body_off, an, &at, &lo, &hi) != 0)
                    why = an[0] == '^' ? "no such block" : "no such heading";
            }
            if (why) {
                for (; counted < sp.open; counted++)
                    line += *counted == '\n';
                Buf full = {0};
                buf_adds(&full, t ? t : "");
                if (an) {
                    buf_adds(&full, "#");
                    buf_adds(&full, an);
                }
                if (c->json) {
                    if (broken)
                        putchar(',');
                    putchar('{');
                    jkey("note", 1); jstr(n->rel);
                    printf(",\"line\":%zu", line);
                    jkey("target", 0); jstr(full.s);
                    jkey("reason", 0); jstr(why);
                    putchar('}');
                } else if (sp.md) {                 /* as written: [text](address) */
                    printf("broken: %s:%zu: %.*s%s%s%s\n", n->rel, line,
                           (int)(sp.close_end - sp.open), sp.open, an ? " (" : "",
                           an ? why : "", an ? ")" : "");
                } else if (an) {
                    printf("broken: %s:%zu: [[%s]] (%s)\n", n->rel, line, full.s, why);
                } else {
                    printf("broken: %s:%zu: [[%s]]\n", n->rel, line, full.s);
                }
                buf_free(&full);
                broken++;
            }
            free(t);
            free(an);
        }
    }
    if (c->json)
        fputs("],\"orphans\":[", stdout);
    for (size_t i = 0; i < v->count; i++) {
        if (incoming[i] || in_template_folder(c->set, v->notes[i].rel))
            continue;
        if (c->json) {
            if (orphans)
                putchar(',');
            jstr(v->notes[i].rel);
        } else {
            printf("orphan: %s\n", v->notes[i].rel);
        }
        orphans++;
    }
    /* tag:, alias:, cssclass: stopped counting in Obsidian 1.9 */
    static const char *const old[][2] = { { "tag", "tags" }, { "alias", "aliases" },
                                          { "cssclass", "cssclasses" } };
    size_t warned = 0;
    if (c->json)
        fputs("],\"deprecated\":[", stdout);
    for (size_t i = 0; i < v->count; i++)
        for (size_t k = 0; k < sizeof old / sizeof old[0]; k++) {
            const Property *p = props_get(&v->notes[i].props, old[k][0]);
            if (!p || props_get(&v->notes[i].props, old[k][1]))
                continue;
            if (c->json) {
                if (warned)
                    putchar(',');
                putchar('{');
                jkey("note", 1); jstr(v->notes[i].rel);
                printf(",\"line\":%zu", p->line);
                jkey("property", 0); jstr(p->name);
                jkey("use", 0); jstr(old[k][1]);
                putchar('}');
            } else {
                printf("old property: %s:%zu: '%s:' is no longer read by Obsidian; "
                       "rename it '%s:'\n", v->notes[i].rel, p->line, p->name, old[k][1]);
            }
            warned++;
        }
    if (c->json)
        puts("]}");
    else
        fprintf(stderr, "%zu broken link%s, %zu orphan%s%s\n", broken,
                broken == 1 ? "" : "s", orphans, orphans == 1 ? "" : "s",
                warned ? ", some old property names" : "");
    free(incoming);
    return broken ? 1 : 0;
}

static int cmd_dump(const Ctx *c, const Vault *v)
{
    (void)c;
    for (size_t i = 0; i < v->count; i++) {
        const Note *n = &v->notes[i];
        printf("%s  (%s)\n  links:", n->title, n->path);
        for (size_t k = 0; k < n->links.len; k++)
            printf(" %s%s", n->links.items[k],
                   n->link_idx[k] == LINK_MISSING ? "(missing)"
                   : n->link_idx[k] == LINK_ATTACHMENT ? "(attachment)" : "");
        printf("\n  backlinks:");
        IdxVec back = {0};
        links_backlinks(v, i, &back);
        for (size_t k = 0; k < back.len; k++)
            printf(" %s", v->notes[back.items[k]].rel);
        iv_free(&back);
        printf("\n  tags:");
        for (size_t k = 0; k < n->tags.len; k++)
            printf(" #%s", n->tags.items[k]);
        printf("\n  aliases:");
        for (size_t k = 0; k < n->aliases.len; k++)
            printf(" %s", n->aliases.items[k]);
        printf("\n  body starts at byte %zu", n->body_off);
        for (size_t k = 0; k < n->props.len; k++) {     /* how each property was read */
            const Property *p = &n->props.items[k];
            printf("\n  property %s (line %zu, %s):", p->name, p->line, props_kind_name(p->kind));
            for (size_t m = 0; m < p->values.len; m++)
                printf(" [%s]", p->values.items[m]);
        }
        for (size_t k = 0; k < n->nrefs; k++)           /* links with #heading or ^block */
            if (n->refs[k].anchor)
                printf("\n  anchor link: %s#%s%s", n->refs[k].link == LINKREF_SELF ? "(this note)"
                       : n->links.items[n->refs[k].link], n->refs[k].anchor,
                       n->refs[k].embed ? " (embedded)" : "");
        printf("\n");
    }
    return 0;
}

static int cmd_config(const Ctx *c)
{
    char remind_at[8];
    tasks_fmt_time(c->set->remind_at, remind_at);
    static const char *const loc[] = { "root", "folder", "current" };
    const Settings *s = c->set;
    const char *no_color = getenv("NO_COLOR");
    char protocols[64] = "";
    for (int p = 0; p < PROTO_COUNT; p++)
        if (s->protocols & (1 << p))
            snprintf(protocols + strlen(protocols), sizeof protocols - strlen(protocols),
                     "%s%s", protocols[0] ? ", " : "", hosts_proto_name(p));
    if (!protocols[0])
        snprintf(protocols, sizeof protocols, "(none)");
    struct { const char *k, *v; } rows[] = {
        { "config_file", s->config_path[0] ? s->config_path : "(none)" },
        { "vault", c->root },
        { "obsidian", s->obsidian ? "yes" : "no" },
        { "editor", s->editor[0] ? s->editor : "($VISUAL / $EDITOR)" },
        { "clipboard", s->clipboard[0] ? s->clipboard : "(wl-copy, xclip or xsel if found)" },
        { "daily_folder", s->daily_folder },
        { "daily_format", s->daily_format },
        { "daily_template", s->daily_template },
        { "template_folder", s->template_folder },
        { "ticket_folder", s->ticket_folder },
        { "change_folder", s->change_folder },
        { "snippet_folder", s->snippet_folder },
        { "attachment_folder", s->attachment_folder[0] ? s->attachment_folder
                               : s->obsidian ? "/ (the top, as Obsidian)" : "attachments" },
        { "date_format", s->date_format },
        { "time_format", s->time_format },
        { "new_note_template", s->new_note_template },
        { "new_note_location", loc[s->new_location] },
        { "new_note_folder", s->new_folder },
        { "delete_mode", s->delete_permanent ? "permanent" : "trash" },
        { "remind_at", remind_at },
        { "line_numbers", s->line_numbers == 1 ? "on" : "off" },
        { "mouse", s->mouse ? "on" : "off" },
        { "auto_reload", s->auto_reload ? "on" : "off" },
        { "sync", s->sync ? "on" : "off" },
        { "link_style", s->markdown_links ? "markdown" : "wiki" },
        { "ssh_folder", s->ssh_folder },
        { "evidence_folder", s->evidence_folder },
        { "engagement", s->engagement[0] ? s->engagement : "(not an engagement)" },
        { "credentials", s->credentials[0] ? s->credentials : "(none set)" },
        { "age_identity", s->age_identity[0] ? s->age_identity : "(default)" },
        { "ssh_command", s->ssh_command },
        { "ssh_record", s->ssh_record ? "on" : "off" },
        { "ssh_side", s->ssh_left ? "left" : "right" },
        { "ssh_runbooks", s->ssh_runbooks ? "on" : "off" },
        { "ssh_capture", s->ssh_capture ? "on" : "off" },
        { "ssh_redact_builtin", s->ssh_redact_builtin ? "on" : "off" },
        { "install_offers", s->install_offers ? "on" : "off" },
        { "backup_redact", s->backup_redact ? "on" : "off" },
        { "host_status", s->host_status ? "on" : "off" },
        { "local_run", s->local_run ? "on" : "off" },
        { "protocols", protocols },
        { "opener", s->opener[0] ? s->opener : "(xdg-open, or open on macOS)" },
        { "keepassxc_database", s->keepassxc_database[0] ? s->keepassxc_database : "(none)" },
        { "spell_lang", s->spell_lang[0] ? s->spell_lang : "(from LANG)" },
        { "telnet_command", s->telnet_command[0] ? s->telnet_command : "(telnet if found)" },
        { "serial_command", s->serial_command[0] ? s->serial_command
                            : "(picocom, tio, minicom or screen if found)" },
        { "rdp_command", s->rdp_command[0] ? s->rdp_command
                         : "(xfreerdp, sdl-freerdp3, wlfreerdp or remmina if found)" },
        { "vnc_command", s->vnc_command[0] ? s->vnc_command
                         : "(vncviewer or remmina if found)" },
        { "theme", s->theme == THEME_MONO ? "mono" : s->theme == THEME_COLORBLIND ? "colorblind"
                   : s->theme_chosen || !no_color || !*no_color
                   ? "default" : "mono (NO_COLOR is set)" },
        { "properties", s->props_mode == PROPS_HIDDEN ? "hidden"
                        : s->props_mode == PROPS_SOURCE ? "source" : "visible" },
        { "system_config", s->system_path[0] ? s->system_path : "(none)" },
        { "policy", s->policy_path[0] ? s->policy_path : "(none)" },
    };
    size_t n = sizeof rows / sizeof rows[0];
    if (c->json)
        putchar('{');
    for (size_t i = 0; i < n; i++) {
        if (c->json) {
            jkey(rows[i].k, i == 0);
            jstr(rows[i].v);
        } else {
            printf("%-18s %s%s\n", rows[i].k, rows[i].v,
                   settings_locked(s, rows[i].k) ? "   (set by the policy)" : "");
        }
    }
    static const char *const multi[] = { "exclude", "ssh_redact", "key", "backup_profile",
                                         "snapshot_profile", "nmap_profile",
                                         "drift_ignore" };
    for (size_t m = 0; m < 7; m++) {        /* one per line */
        StrVec ex = {0};
        const char *list = m == 6 ? s->drift_ignore : m == 5 ? s->nmap_profiles : m == 4 ? s->snapshot_profiles
                         : m == 3 ? s->backup_profiles
                         : m == 2 ? s->keys
                         : m ? s->ssh_redact : s->exclude;
        for (const char *p = list; *p; ) {
            const char *e = strchr(p, '\n');
            size_t len = e ? (size_t)(e - p) : strlen(p);
            sv_push(&ex, xstrndup(p, len));
            p += len + (e != NULL);
        }
        if (c->json) {
            jkey(multi[m], 0);
            jstrv(&ex);
        } else {
            for (size_t i = 0; i < ex.len; i++)
                printf("%-18s %s\n", multi[m], ex.items[i]);
        }
        sv_free(&ex);
    }
    if (c->json) {                          /* what the policy fixes */
        StrVec lk = {0};
        for (const char *p = s->locked; *p; ) {
            while (*p == ' ')
                p++;
            size_t len = strcspn(p, " ");
            if (len)
                sv_push(&lk, xstrndup(p, len));
            p += len;
        }
        jkey("locked", 0);
        jstrv(&lk);
        sv_free(&lk);
        puts("}");
    }
    return 0;
}

/* ------------------------------------------------------------------ main */

/* Tells a first-time user how to start a vault at `path`. */
static void missing_vault_hint(const char *path, int also_commands)
{
    int plain = path[strcspn(path, " '\"$`\\")] == '\0';
    const char *q = plain ? "" : "'";
    fprintf(stderr, "  To start a new vault there:  mkdir -p %s%s%s && cnotes %s%s%s\n",
            q, path, q, q, path, q);
    if (also_commands)
        fprintf(stderr, "  To see the commands:         cnotes --help\n");
}


/* ------------------------------------------------------------------- ssh */


/* Runs tmux with `args` (or, with --dry-run, prints the command). */
static int tmux_do(const Ctx *c, StrVec *args, Buf *out, const char *dry_out)
{
    if (c->dry) {
        Buf b = {0};
        for (size_t i = 0; i < args->len; i++) {
            if (i)
                buf_adds(&b, " ");
            hosts_shell_quote(&b, args->items[i]);
        }
        puts(b.s);
        buf_free(&b);
        if (out)
            buf_adds(out, dry_out);
        return 0;
    }
    sv_push(args, NULL);
    int rc = hosts_run(args->items, out);
    args->len--;
    return rc;
}

static void push2(StrVec *v, const char *a, const char *b)
{
    sv_push(v, xstrdup(a));
    sv_push(v, xstrdup(b));
}

static void push_env(StrVec *v, const char *name, const char *value)
{
    Buf b = {0};
    buf_adds(&b, name);
    buf_adds(&b, "=");
    buf_adds(&b, value);
    sv_push(v, xstrdup("-e"));
    sv_push(v, buf_take(&b));
}

static void join_rel(char *out, size_t n, const char *folder, const char *name)
{
    snprintf(out, n, "%s%s%s", folder, *folder ? "/" : "", name);
}

/* cnotes _ssh-log FILE: cleans a session's output (from tmux pipe-pane)
 * into FILE, a note that ends with the open code block. */
static int ssh_log(const char *file)
{
    FILE *f = fopen(file, "a");
    if (!f)
        return 1;
    Settings set;                           /* for ssh_redact */
    char err[400] = "";
    Redactor rd;
    int ok = settings_load(&set, err, sizeof err) == 0 &&
             settings_apply_policy(&set, err, sizeof err) == 0 &&
             redactor_init(&rd, set.ssh_redact_builtin, set.ssh_redact, err, sizeof err) == 0;
    if (!ok) {                              /* never kept without its secrets hidden */
        fprintf(f, "[not recorded: %s]\n~~~~~\n", err);
        fclose(f);
        char tmp[4096];
        while (read(0, tmp, sizeof tmp) > 0)
            ;                               /* (tmux waits for us to read) */
        return 1;
    }
    LogClean lc = {0};
    Buf out = {0};
    char tmp[4096];
    ssize_t r;
    while ((r = read(0, tmp, sizeof tmp)) > 0) {
        logclean_feed(&lc, tmp, (size_t)r, &out);
        if (out.len) {
            size_t n;
            char *safe = redact(&rd, out.s, out.len, &n);
            fwrite(safe, 1, n, f);
            fflush(f);
            free(safe);
            out.len = 0;
        }
    }
    logclean_end(&lc, &out);
    if (out.len) {
        size_t n;
        char *safe = redact(&rd, out.s, out.len, &n);
        fwrite(safe, 1, n, f);
        free(safe);
    }
    fputs("~~~~~\n", f);
    buf_free(&out);
    redactor_free(&rd);
    return fclose(f) ? 1 : 0;
}

/* cnotes ssh with no host: the hosts we know of. */
static int ssh_list_hosts(const Ctx *c, const Vault *v)
{
    StrVec hs = {0};
    const char *home = getenv("HOME");
    Buf conf = {0};
    if (home) {
        buf_adds(&conf, home);
        buf_adds(&conf, "/.ssh/config");
    }
    hosts_list(conf.s, v, c->set->ssh_folder, &hs);
    buf_free(&conf);
    if (c->json) {
        jstrv(&hs);
        putchar('\n');
    } else {
        for (size_t i = 0; i < hs.len; i++)
            puts(hs.items[i]);
    }
    sv_free(&hs);
    return 0;
}

/* A visit: when it started, and what the host note's heading for it says. */
typedef struct {
    const char *dest;       /* as typed: user@host */
    char name[256];         /* the host's name, and so its note's */
    char rel[600];          /* the host note */
    char logrel[720];       /* the session log's note, if recording */
    char iso[32];           /* last_connected */
    Buf heading;            /* ## the visit's date and time */
    int record;
    long long t0;           /* when it started (Unix time) */
    char head[200];         /* the heading's text, kept for _visit-end */
    int proto;              /* PROTO_SSH, PROTO_TELNET, ... */
} Visit;

/* The session log's note: "logs/host 2026-12-01 1430", made unique. */
static void ssh_log_name(const Vault *v, const Settings *s, Visit *w, const char *stamp)
{
    char logdir[300], base[400];
    join_rel(logdir, sizeof logdir, s->ssh_folder, "logs");
    snprintf(base, sizeof base, "%s %s", w->name, stamp);
    join_rel(w->logrel, sizeof w->logrel, logdir, base);
    for (int k = 2; vault_find_rel(v, w->logrel) >= 0 && k < 100; k++) {
        snprintf(base, sizeof base, "%s %s %d", w->name, stamp, k);
        join_rel(w->logrel, sizeof w->logrel, logdir, base);
    }
}

/* Writes the visit into the host's note (made if new) and starts the log's
 * note. Returns 0, or 1 after saying why. */
static int ssh_note_visit(const Vault *v, const Visit *w)
{
    char err[400] = "";
    Buf body = {0};
    if (w->record) {
        buf_adds(&body, "Session log: [[");
        buf_adds(&body, w->logrel);
        buf_adds(&body, "]]\n");
    }
    long idx = vault_find_rel(v, w->rel);
    char *text, *disk = NULL;
    if (idx >= 0) {                         /* as it is now, not as loaded */
        char *path = ops_note_path(v->root, w->rel);
        disk = read_file(path);
        free(path);
    }
    if (idx < 0) {
        Buf n = {0};
        buf_adds(&n, "---\nhost: ");
        buf_adds(&n, w->dest);
        buf_adds(&n, "\nlast_connected: ");
        buf_adds(&n, w->iso);
        buf_adds(&n, "\n---\n# ");
        buf_adds(&n, w->name);
        buf_adds(&n, "\n");
        text = buf_take(&n);
    } else {
        text = hosts_set_prop(disk ? disk : v->notes[idx].text, "last_connected", w->iso);
        free(disk);
    }
    char *with = hosts_add_visit(text, w->heading.s, body.s);
    free(text);
    buf_free(&body);
    int rc;
    if (idx < 0) {
        rc = ops_create_note(v->root, w->rel, with, err, sizeof err);
    } else {
        char *path = ops_note_path(v->root, w->rel);
        rc = write_file_atomic(path, with, strlen(with));
        if (rc)
            snprintf(err, sizeof err, "cannot write %s", path);
        free(path);
    }
    free(with);
    if (rc == 0 && w->record) {
        Buf l = {0};
        buf_adds(&l, "# ");
        buf_adds(&l, w->name);
        buf_adds(&l, " session ");
        buf_adds(&l, w->heading.s);
        buf_adds(&l, "\n\nRecorded by cnotes ssh, for [[");
        buf_adds(&l, w->rel);
        buf_adds(&l, "]].\n\n~~~~~\n");
        rc = ops_create_note(v->root, w->logrel, l.s, err, sizeof err);
        buf_free(&l);
    }
    if (rc) {
        fprintf(stderr, "cnotes: %s\n", err);
        return 1;
    }
    return 0;
}

/* How long ssh may try to connect, unless ~/.ssh/config says otherwise.
 * Without it a dropped connection (a firewall that answers nothing) leaves
 * the session's side blank for about two minutes. */
#define SSH_CONNECT_TIMEOUT "15"

/* The session's command: ssh_command split into words, then the arguments
 * given. Plain ssh gets -o ConnectTimeout when neither those arguments nor
 * the user's ssh config (as `ssh -G` reports it) set one. */
void ssh_argv(const Ctx *c, const StrVec *args, StrVec *cmd)
{
    char *words = xstrdup(c->set->ssh_command);
    for (char *t = strtok(words, " \t"); t; t = strtok(NULL, " \t"))
        sv_push(cmd, xstrdup(t));
    free(words);
    size_t given = cmd->len;
    for (size_t i = 0; i < args->len; i++)
        sv_push(cmd, xstrdup(args->items[i]));
    if (given == 0)
        return;
    const char *prog = strrchr(cmd->items[0], '/');
    prog = prog ? prog + 1 : cmd->items[0];
    if (strcmp(prog, "ssh") != 0)
        return;                             /* mosh, a wrapper: leave it alone */
    size_t ml;
    for (size_t i = 1; i < cmd->len; i++)
        if (str_ifind(cmd->items[i], "ConnectTimeout", &ml))
            return;
    StrVec g = {0};                         /* ssh -G: the settings it would use */
    sv_push(&g, xstrdup(cmd->items[0]));
    sv_push(&g, xstrdup("-G"));
    for (size_t i = 1; i < cmd->len; i++)
        sv_push(&g, xstrdup(cmd->items[i]));
    sv_push(&g, NULL);
    Buf out = {0};
    int none = hosts_run(g.items, &out) == 0 && out.s &&
               (strncmp(out.s, "connecttimeout none\n", 20) == 0 ||
                strstr(out.s, "\nconnecttimeout none\n"));
    g.len--;
    sv_free(&g);
    buf_free(&out);
    if (!none)
        return;
    sv_push(cmd, NULL);                     /* room for two more */
    sv_push(cmd, NULL);
    memmove(cmd->items + 3, cmd->items + 1, (cmd->len - 3) * sizeof *cmd->items);
    cmd->items[1] = xstrdup("-o");
    cmd->items[2] = xstrdup("ConnectTimeout=" SSH_CONNECT_TIMEOUT);
}

/* What runs in the session's pane. It says it is connecting at once (ssh
 * prints nothing while it tries), waits for the recorder if there is one,
 * runs ssh, then renames the tmux window so it no longer looks connected.
 * If ssh fails (no server, wrong name, refused, timed out, Ctrl-C) its side
 * stays open with the error until Enter; a normal logout closes it.
 * $0: the recorder's channel or -; $1: window name; $2: as typed; then ssh. */
static const char SSH_WRAPPER[] =
    "n=$1; printf '" HOSTS_CONNECTING "%s" HOSTS_CONNECTING_END "\\n' \"$2\"; shift 2; "
    "[ \"$0\" = - ] || tmux wait-for \"$0\"; "
    "trap : INT; \"$@\"; s=$?; trap - INT; "
    "case $s in 0) w=closed ;; 130) w=stopped ;; 255) w=failed ;; *) w=\"ended $s\" ;; esac; "
    "[ -n \"$CNOTES_VISIT_NOTE\" ] && \"$CNOTES_VISIT_EXE\" --vault \"$CNOTES_VISIT_ROOT\" "
    "_visit-end \"$s\" >/dev/null 2>&1; "
    "tmux rename-window -t \"$TMUX_PANE\" \"$n ($w)\" 2>/dev/null; "
    "if [ $s -ne 0 ]; then printf '\\n[ssh ended with status %s: "
    "press Enter to close this side]' $s; read r; fi";

/* The session's program (`cmd`: ssh, telnet or a serial program, with its
 * arguments) in a new tmux window (inside tmux) or a detached session,
 * inside SSH_WRAPPER. When recording, it first waits on `chan` for the
 * recorder. Fills sess and pane. */
/* What the wrapper needs to finish the visit's heading (_visit-end). */
static void push_visit(StrVec *a, const Visit *w, const char *exe, const char *root)
{
    char t0[32], proto[8];
    snprintf(t0, sizeof t0, "%lld", w->t0);
    snprintf(proto, sizeof proto, "%d", w->proto);
    push_env(a, "CNOTES_VISIT_EXE", exe);
    push_env(a, "CNOTES_VISIT_ROOT", root);
    push_env(a, "CNOTES_VISIT_NOTE", w->rel);
    push_env(a, "CNOTES_VISIT_HEADING", w->head);
    push_env(a, "CNOTES_VISIT_T0", t0);
    push_env(a, "CNOTES_VISIT_PROTO", proto);
}

static int ssh_start(const Ctx *c, const Visit *w, const StrVec *cmd, int inside,
                     const char *chan, char sess[64], char pane[64],
                     const char *exe, const char *root)
{
    StrVec a = {0};
    sv_push(&a, xstrdup("tmux"));
    if (inside) {
        sv_push(&a, xstrdup("new-window"));
        sv_push(&a, xstrdup("-P"));
        push2(&a, "-F", "#{pane_id}");
    } else {
        push2(&a, "new-session", "-d");
        sv_push(&a, xstrdup("-P"));
        push2(&a, "-F", "#{session_id} #{pane_id}");
    }
    push2(&a, "-n", w->name);
    push_visit(&a, w, exe, root);
    sv_push(&a, xstrdup("sh"));
    push2(&a, "-c", SSH_WRAPPER);
    sv_push(&a, xstrdup(w->record ? chan : "-"));
    sv_push(&a, xstrdup(w->name));
    sv_push(&a, xstrdup(w->dest));
    for (size_t i = 0; i < cmd->len; i++)
        sv_push(&a, xstrdup(cmd->items[i]));
    Buf out = {0};
    int rc = tmux_do(c, &a, &out, inside ? "%1" : "$1 %1");
    sv_free(&a);
    sess[0] = pane[0] = '\0';
    if (rc == 0 && out.s) {
        if (inside)
            sscanf(out.s, "%63s", pane);
        else
            sscanf(out.s, "%63s %63s", sess, pane);
    }
    buf_free(&out);
    if (rc != 0 || !pane[0]) {
        fprintf(stderr, "cnotes: tmux could not start the session\n");
        return 1;
    }
    return 0;
}

/* cnotes itself, split beside the session's pane, opened on the host note. */
static int ssh_open_notes(const Ctx *c, const Visit *w, const char *pane,
                          const char *exe, const char *root)
{
    StrVec a = {0};
    sv_push(&a, xstrdup("tmux"));
    push2(&a, "split-window", "-d");
    sv_push(&a, xstrdup("-h"));
    if (!c->set->ssh_left)
        sv_push(&a, xstrdup("-b"));         /* the notes left, the session right */
    push2(&a, "-l", "45%");
    push2(&a, "-t", pane);
    push_env(&a, "CNOTES_SSH_PANE", pane);
    push_env(&a, "CNOTES_SSH_HOST", w->name);
    push_env(&a, "CNOTES_SSH_NOTE", w->rel);
    char t0[32];
    snprintf(t0, sizeof t0, "%lld", w->t0);
    push_env(&a, "CNOTES_VISIT_T0", t0);
    static const char *const pass[] = { "CNOTES_CONFIG", "CNOTES_NOW", "CNOTES_EDITOR",
                                        "VISUAL", "EDITOR", "XDG_CONFIG_HOME" };
    for (size_t i = 0; i < sizeof pass / sizeof pass[0]; i++)
        if (getenv(pass[i]))
            push_env(&a, pass[i], getenv(pass[i]));
    sv_push(&a, xstrdup(exe));
    push2(&a, "--vault", root);
    int rc = tmux_do(c, &a, NULL, NULL);
    sv_free(&a);
    return rc;
}

/* --record: pipe the session's output through cnotes _ssh-log into the log
 * note, then let ssh start. */
static int ssh_record(const Ctx *c, const Visit *w, const char *pane, const char *chan,
                      const char *exe, const char *root)
{
    char *logpath = ops_note_path(root, w->logrel);
    Buf sh = {0};
    buf_adds(&sh, "exec ");
    hosts_shell_quote(&sh, exe);
    buf_adds(&sh, " _ssh-log ");
    hosts_shell_quote(&sh, logpath);
    free(logpath);
    StrVec a = {0};
    sv_push(&a, xstrdup("tmux"));
    push2(&a, "pipe-pane", "-t");
    sv_push(&a, xstrdup(pane));
    sv_push(&a, buf_take(&sh));
    int rc = tmux_do(c, &a, NULL, NULL);
    sv_free(&a);
    sv_push(&a, xstrdup("tmux"));           /* now ssh can start */
    push2(&a, "wait-for", "-S");
    sv_push(&a, xstrdup(chan));
    if (tmux_do(c, &a, NULL, NULL) != 0)
        rc = -1;
    sv_free(&a);
    return rc;
}

/* cnotes ssh HOST: note the visit in the host's note, then ssh in tmux with
 * cnotes beside it on that note. */
/* The rest of cnotes ssh, once the note and ssh's arguments are known. */
/* RDP and VNC: the viewer in a window of its own, started apart from
 * cnotes (so it outlives it), stdin and stdout away from the terminal.
 * Says so, or why it could not start. */
static int launch_viewer(const Ctx *c, const Visit *w, const StrVec *cmd)
{
    if (!cmd->len)
        return 1;
    if (c->dry) {
        printf("run:");
        for (size_t i = 0; i < cmd->len; i++) {
            putchar(' ');
            Buf q = {0};
            hosts_shell_quote(&q, cmd->items[i]);
            fputs(q.s, stdout);
            buf_free(&q);
        }
        putchar('\n');
        return 0;
    }
    int fd[2];                              /* the child says if exec failed */
    if (pipe(fd) != 0)
        return 1;
    fcntl(fd[1], F_SETFD, FD_CLOEXEC);
    pid_t pid = fork();
    if (pid == 0) {
        close(fd[0]);
        setsid();                           /* its own: not stopped with cnotes */
        int null = open("/dev/null", O_RDWR);
        if (null >= 0) {
            dup2(null, 0);
            dup2(null, 1);
            dup2(null, 2);
        }
        char **argv = xmalloc((cmd->len + 1) * sizeof *argv);
        for (size_t i = 0; i < cmd->len; i++)
            argv[i] = cmd->items[i];
        argv[cmd->len] = NULL;
        execvp(argv[0], argv);
        int e = errno;
        if (write(fd[1], &e, sizeof e) < 0)
            _exit(127);
        _exit(127);
    }
    close(fd[1]);
    int e = 0;
    ssize_t got = -1;
    while (pid > 0 && (got = read(fd[0], &e, sizeof e)) < 0 && errno == EINTR)
        ;
    close(fd[0]);
    if (pid < 0 || got > 0) {
        fprintf(stderr, "cnotes: could not start %s: %s\n", cmd->items[0],
                strerror(pid < 0 ? errno : e));
        return 1;
    }
    printf("%s: opened in %s (its own window)\n", w->name, cmd->items[0]);
    return 0;
}

static int ssh_go(const Ctx *c, const Vault *v, Visit *wp, const StrVec *cmd, int viewer)
{
    const Settings *s = c->set;
    Visit w = *wp;
    if (viewer && (c->record > 0 || (s->ssh_record && settings_locked(s, "ssh_record")))) {
        fprintf(stderr, "cnotes: %s opens a desktop in a window, which cannot be recorded%s\n",
                w.name, c->record > 0 ? "" : " (this system's policy asks for recordings)");
        return 2;
    }
    if (c->record >= 0 && c->record != s->ssh_record && settings_locked(s, "ssh_record")) {
        fprintf(stderr, "cnotes: recording is %s by this system's policy (ssh_record in %s)\n",
                s->ssh_record ? "required" : "turned off", s->policy_path);
        return 2;
    }
    w.record = viewer ? 0 : c->record >= 0 ? c->record : s->ssh_record;
    if (w.record) {                         /* a bad pattern: stop before, not after */
        Redactor rd;
        char err[400];
        if (redactor_init(&rd, s->ssh_redact_builtin, s->ssh_redact, err, sizeof err) != 0) {
            fprintf(stderr, "cnotes: %s\n", err);
            return 2;
        }
        redactor_free(&rd);
    }

    time_t now = cn_now();
    struct tm tm;
    localtime_r(&now, &tm);
    w.t0 = (long long)now;
    char stamp[32];
    strftime(w.iso, sizeof w.iso, "%Y-%m-%dT%H:%M", &tm);
    strftime(stamp, sizeof stamp, "%Y-%m-%d %H%M", &tm);
    datefmt(&w.heading, s->date_format, &tm);
    buf_adds(&w.heading, " ");
    datefmt(&w.heading, s->time_format, &tm);
    snprintf(w.head, sizeof w.head, "%s", w.heading.s ? w.heading.s : "");
    if (w.record)
        ssh_log_name(v, s, &w, stamp);

    int failed = 0;
    if (c->dry) {
        printf("note: %s%s\n", w.rel, vault_find_rel(v, w.rel) >= 0 ? "" : " (new)");
        printf("visit: ## %s\n", w.heading.s);
        if (w.record)
            printf("log: %s\n", w.logrel);
    } else {
        failed = ssh_note_visit(v, &w);
    }
    buf_free(&w.heading);
    if (failed)
        return 1;
    if (viewer)
        return launch_viewer(c, &w, cmd);

    char *exe = cn_self_exe();
    char *root = realpath(v->root, NULL);
    if (!root)
        root = xstrdup(v->root);
    const char *tmux_env = getenv("TMUX");
    int inside = tmux_env && *tmux_env;
    char chan[64], sess[64], pane[64];
    snprintf(chan, sizeof chan, "cnotes-ssh-%ld", (long)getpid());
    if (ssh_start(c, &w, cmd, inside, chan, sess, pane, exe, root) != 0) {
        free(exe);
        free(root);
        return 1;
    }
    int rc = ssh_open_notes(c, &w, pane, exe, root);
    if (rc == 0 && w.record)
        rc = ssh_record(c, &w, pane, chan, exe, root);
    free(exe);
    free(root);
    if (rc != 0) {
        fprintf(stderr, "cnotes: tmux could not open the notes beside the session\n");
        return 1;
    }
    if (inside || c->dry) {
        if (c->dry && !inside)
            printf("tmux attach-session -t '%s'\n", sess);
        else if (!c->dry)
            printf("%s: a new tmux window, with %s beside the session\n", w.name, w.rel);
        return 0;
    }
    fflush(stdout);
    Buf closed = {0};
    buf_adds(&closed, "cnotes: the session to ");
    buf_adds(&closed, w.name);
    buf_adds(&closed, " has closed; the visit is in ");
    buf_adds(&closed, w.rel);
    cn_exec_attach(sess, closed.s);
    buf_free(&closed);
    fprintf(stderr, "cnotes: cannot attach to tmux\n");
    return 1;
}

/* "12 min", "under a minute", "1 h 5 min". */
static void say_length(char *out, size_t n, long long secs)
{
    long long m = secs / 60;
    if (secs < 60)
        snprintf(out, n, "under a minute");
    else if (m < 60)
        snprintf(out, n, "%lld min", m);
    else
        snprintf(out, n, "%lld h %lld min", m / 60, m % 60);
}

/* cnotes _visit-end STATUS: run by the session's wrapper when the program
 * ends. Finishes the visit's heading in the host note with when it ended,
 * how long it lasted and, if it did not end normally, how it ended:
 *   ## 2026-12-01 22:19 – 22:31 (12 min)
 *   ## 2026-12-01 22:40 (could not connect)
 * The note, heading and start come from the environment cnotes ssh gave
 * the session. A heading that was changed meanwhile is left alone. */
static int cmd_visit_end(const Ctx *c, const Vault *v)
{
    const char *rel = getenv("CNOTES_VISIT_NOTE"), *heading = getenv("CNOTES_VISIT_HEADING");
    const char *t0s = getenv("CNOTES_VISIT_T0"), *protos = getenv("CNOTES_VISIT_PROTO");
    if (c->argc != 1 || !rel || !heading || !t0s || !*heading)
        return 2;
    int status = atoi(c->argv[0]), proto = protos ? atoi(protos) : PROTO_SSH;
    long idx = vault_find_rel(v, rel);
    if (idx < 0)
        return 1;
    time_t now = cn_now();
    long long secs = (long long)now - atoll(t0s);
    if (secs < 0)
        secs = 0;
    struct tm tm;
    localtime_r(&now, &tm);
    Buf end = {0}, tail = {0};
    datefmt(&end, c->set->time_format, &tm);
    char len[48];
    say_length(len, sizeof len, secs);
    if (status == 255 && proto == PROTO_SSH && secs < 60) {
        buf_adds(&tail, " (could not connect)");
    } else {
        buf_adds(&tail, " \xE2\x80\x93 ");     /* – */
        buf_adds(&tail, end.s);
        buf_adds(&tail, " (");
        buf_adds(&tail, len);
        char why[64] = "";
        if (status == 130)
            snprintf(why, sizeof why, ", stopped");
        else if (status == 255 && proto == PROTO_SSH)
            snprintf(why, sizeof why, ", connection lost");
        else if (status != 0)
            snprintf(why, sizeof why, ", ended with status %d", status);
        buf_adds(&tail, why);
        buf_adds(&tail, ")");
    }
    buf_free(&end);
    char *path = ops_note_path(v->root, rel);
    char *text = read_file(path);
    int rc = 1;
    if (text) {                             /* the last line that is this heading */
        Buf want = {0};
        buf_adds(&want, "## ");
        buf_adds(&want, heading);
        const char *hit = NULL;
        for (const char *p = text; (p = strstr(p, want.s)) != NULL; p += want.len)
            if ((p == text || p[-1] == '\n') && (p[want.len] == '\n' || !p[want.len]))
                hit = p;
        if (hit) {
            Buf out = {0};
            buf_add(&out, text, (size_t)(hit - text) + want.len);
            buf_adds(&out, tail.s);
            buf_adds(&out, hit + want.len);
            rc = write_file_atomic(path, out.s, out.len) != 0;
            buf_free(&out);
        }
        buf_free(&want);
        free(text);
    }
    free(path);
    buf_free(&tail);
    return rc;
}

/* A session with a secret: ssh (and sftp) ask cnotes for the password
 * through SSH_ASKPASS, forced even on a terminal (OpenSSH 8.4 and later), and
 * cnotes asks the password manager; older ssh asks on the terminal as ever.
 * Only the reference is on the command line, never the password. */
static void askpass_prefix(StrVec *cmd, const char *ref)
{
    if (!ref || !ref[0])
        return;
    char *exe = cn_self_exe();
    StrVec e = {0};
    sv_push(&e, xstrdup("env"));
    Buf b = {0};
    buf_adds(&b, "SSH_ASKPASS=");
    buf_adds(&b, exe ? exe : "cnotes");
    sv_push(&e, buf_take(&b));
    free(exe);
    sv_push(&e, xstrdup("SSH_ASKPASS_REQUIRE=force"));
    buf_adds(&b, "CNOTES_ASKPASS=");
    buf_adds(&b, ref);
    sv_push(&e, buf_take(&b));
    for (size_t i = 0; i < cmd->len; i++)
        sv_push(&e, cmd->items[i]);         /* (moved, not copied) */
    free(cmd->items);
    *cmd = e;
}

/* Runs sftp's arguments in sh, which waits for Enter when sftp fails, so
 * its error stays readable before the pane or window closes. */
static const char SFTP_WRAPPER[] =
    "\"$@\" || { printf '\\n[sftp ended: press Enter] '; read x; }";

/* cnotes sftp HOST: sftp to a host with its note's settings (user, port,
 * identity, jump). With --pane, in a pane under that one (the session
 * cnotes ssh opened); in tmux, a window of its own; else right here. */
static int cmd_sftp(const Ctx *c, const Vault *v)
{
    const Settings *s = c->set;
    if (c->argc != 1) {
        fprintf(stderr, "usage: cnotes sftp HOST\n");
        return 2;
    }
    char name[256];
    hosts_name(c->argv[0], name, sizeof name);
    if (c->argv[0][0] == '-' || !name[0] || name[0] == '.' || strchr(name, '/')) {
        fprintf(stderr, "cnotes: '%s' is not a host name\n", c->argv[0]);
        return 2;
    }
    if (!(s->protocols & (1 << PROTO_SSH))) {
        fprintf(stderr, "cnotes: sftp goes over ssh, and ssh is turned off (protocols%s)\n",
                settings_locked(s, "protocols") ? ", this system's policy" : "");
        return 2;
    }
    if (s->ssh_record && settings_locked(s, "ssh_record")) {
        fprintf(stderr, "cnotes: this system's policy asks for recordings, and sftp "
                        "cannot be recorded\n");
        return 2;
    }
    HostSession hs;
    memset(&hs, 0, sizeof hs);
    char err[600];
    long found = hosts_find(v, s->ssh_folder, name);
    StrVec cmd = {0};
    sv_push(&cmd, xstrdup("sftp"));
    const char *prog = strrchr(s->ssh_command, '/');
    prog = prog ? prog + 1 : s->ssh_command;
    if (strcmp(prog, "ssh") != 0) {         /* sftp -S: the ssh program to use */
        if (strpbrk(s->ssh_command, " \t") || !s->ssh_command[0]) {
            fprintf(stderr, "cnotes: ssh_command has arguments (%s), which sftp cannot "
                            "pass on\n", s->ssh_command);
            sv_free(&cmd);
            return 2;
        }
        push2(&cmd, "-S", s->ssh_command);
    }
    if (found >= 0 && hosts_is_session(&v->notes[found], s->ssh_folder)) {
        if (hosts_session(&v->notes[found], name, &hs, err, sizeof err) != 0) {
            fprintf(stderr, "cnotes: %s\n", err);
            sv_free(&cmd);
            return 2;
        }
        if (hs.proto != PROTO_SSH) {
            fprintf(stderr, "cnotes: %s is a %s session: sftp needs ssh\n", name,
                    hosts_proto_name(hs.proto));
            sv_free(&cmd);
            return 2;
        }
        hosts_sftp_args(&hs, &cmd);
        askpass_prefix(&cmd, hs.secret);
    } else if (hosts_target_ok(c->argv[0])) { /* ~/.ssh/config, or ssh's defaults */
        sv_push(&cmd, xstrdup(c->argv[0]));
    } else {
        fprintf(stderr, "cnotes: '%s' is not [user@]host\n", c->argv[0]);
        sv_free(&cmd);
        return 2;
    }

    const char *tmux = getenv("TMUX");
    StrVec a = {0};
    if (c->pane || (tmux && *tmux)) {
        char title[300];
        snprintf(title, sizeof title, "sftp:%s", name);
        sv_push(&a, xstrdup("tmux"));
        if (c->pane) {
            push2(&a, "split-window", "-v");
            push2(&a, "-l", "40%");
            push2(&a, "-t", c->pane);
        } else {
            sv_push(&a, xstrdup("new-window"));
            push2(&a, "-n", title);
        }
        sv_push(&a, xstrdup("--"));
        push2(&a, "sh", "-c");
        push2(&a, SFTP_WRAPPER, "sftp");
    }
    for (size_t i = 0; i < cmd.len; i++)
        sv_push(&a, xstrdup(cmd.items[i]));
    sv_free(&cmd);
    int rc = 0;
    if (c->dry) {
        printf("run:");
        for (size_t i = 0; i < a.len; i++) {
            Buf q = {0};
            hosts_shell_quote(&q, a.items[i]);
            printf(" %s", q.s);
            buf_free(&q);
        }
        putchar('\n');
    } else if (a.len && strcmp(a.items[0], "tmux") == 0) {
        sv_push(&a, NULL);
        Buf out = {0};
        rc = hosts_run_all(a.items, &out) != 0;
        a.len--;
        if (rc)
            fprintf(stderr, "cnotes: tmux could not open sftp: %s", out.s ? out.s : "\n");
        else
            printf("%s: sftp %s\n", name, c->pane ? "opened under the session" :
                                               "opened in a new tmux window");
        buf_free(&out);
    } else {
        sv_push(&a, NULL);
        fflush(stdout);
        execvp("sftp", a.items);
        fprintf(stderr, "cnotes: could not run sftp: %s\n", strerror(errno));
        a.len--;
        rc = 1;
    }
    sv_free(&a);
    return rc;
}

/* cnotes ssh (or connect) HOST: the host's note gets a visit, then the
 * session: ssh, telnet or a serial console in tmux with cnotes beside it
 * on that note, or an RDP or VNC viewer in its own window. */
static int cmd_ssh(const Ctx *c, const Vault *v)
{
    const Settings *s = c->set;
    if (c->argc == 0)
        return ssh_list_hosts(c, v);
    Visit w = { .dest = c->argv[0] };
    hosts_name(w.dest, w.name, sizeof w.name);
    if (w.dest[0] == '-' || !w.name[0] || w.name[0] == '.' || strchr(w.name, '/')) {
        fprintf(stderr, "cnotes: '%s' is not a host name\n", w.dest);
        return 2;
    }
    /* the host's note, in the hosts folder or one under it (work/web01) */
    long found = hosts_find(v, s->ssh_folder, w.name);
    if (found >= 0)
        snprintf(w.rel, sizeof w.rel, "%s", v->notes[found].rel);
    else
        join_rel(w.rel, sizeof w.rel, s->ssh_folder, w.name);

    /* the session: the note's settings, unless arguments were typed */
    HostSession hs;
    memset(&hs, 0, sizeof hs);
    char err[600], where[700];
    int saved = c->argc == 1 && found >= 0 && hosts_is_session(&v->notes[found], s->ssh_folder);
    if (saved && hosts_session(&v->notes[found], w.name, &hs, err, sizeof err) != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
        return 2;
    }
    if (!(s->protocols & (1 << hs.proto))) {
        fprintf(stderr, "cnotes: %s is a %s session, and %s is turned off (protocols%s)\n",
                w.name, hosts_proto_name(hs.proto), hosts_proto_name(hs.proto),
                settings_locked(s, "protocols") ? ", this system's policy" : "");
        return 2;
    }
    int viewer = hs.proto == PROTO_RDP || hs.proto == PROTO_VNC;
    w.proto = hs.proto;
#ifndef __APPLE__
    const char *x = getenv("DISPLAY"), *wl = getenv("WAYLAND_DISPLAY");
    if (viewer && !c->dry && (!x || !*x) && (!wl || !*wl)) {
        fprintf(stderr, "cnotes: %s opens a window, and there is no desktop here (no DISPLAY): "
                "run it from a graphical session\n", w.name);
        return 1;
    }
#endif
    char *tv[] = { "tmux", "-V", NULL };
    if (!viewer && !c->dry && hosts_run(tv, NULL) != 0) {
        fprintf(stderr, "cnotes: cnotes ssh runs the session in tmux, which is not installed\n"
                        "  Fedora/RHEL:   sudo dnf install tmux\n"
                        "  Debian/Ubuntu: sudo apt install tmux\n");
        return 1;
    }

    StrVec args = {0}, cmd = {0};
    int rc = 0;
    if (!saved) {                           /* ssh, with what was typed */
        for (int i = 0; i < c->argc; i++)
            sv_push(&args, xstrdup(c->argv[i]));
        ssh_argv(c, &args, &cmd);
    } else if (hs.proto == PROTO_SSH) {
        char first[256];                    /* ssh_command's program: its first word's
                                               name (a '/' in an option is not it) */
        size_t fl = strcspn(s->ssh_command, " \t");
        snprintf(first, sizeof first, "%.*s", (int)(fl < sizeof first ? fl : sizeof first - 1),
                 s->ssh_command);
        const char *prog = strrchr(first, '/');
        prog = prog ? prog + 1 : first;
        if (strcmp(prog, "ssh") != 0 &&
            (hs.port[0] || hs.identity[0] || hs.jump[0] || hs.x11)) {
            fprintf(stderr, "cnotes: %s's port, identity, jump and x11 are ssh options, and "
                    "ssh_command is not ssh\n", w.rel);
            rc = 2;
        }
        hosts_session_args(&hs, &args);
        ssh_argv(c, &args, &cmd);
        askpass_prefix(&cmd, hs.secret);
        w.dest = hs.target;
    } else {
        const char *tool = hs.proto == PROTO_TELNET ? s->telnet_command
                         : hs.proto == PROTO_SERIAL ? s->serial_command
                         : hs.proto == PROTO_RDP ? s->rdp_command
                         : hs.proto == PROTO_VNC ? s->vnc_command : "";
        hosts_session_root(&hs, v->root);   /* (a sqlite file kept in the vault) */
        if (hosts_session_command(&hs, tool, &cmd, err, sizeof err) != 0) {
            fprintf(stderr, "cnotes: %s: %s\n", w.name, err);
            rc = 1;
        }
        hosts_session_where(&hs, where, sizeof where);
        w.dest = where;
    }
    if (rc == 0)
        rc = ssh_go(c, v, &w, &cmd, viewer);
    sv_free(&args);
    sv_free(&cmd);
    return rc;
}


static const struct {
    const char *name;
    CmdFn fn;
} COMMANDS[] = {
    { "ssh", cmd_ssh },           { "connect", cmd_ssh },
    { "sftp", cmd_sftp },
    { "_visit-end", cmd_visit_end },
    { "list", cmd_list },         { "search", cmd_search },
    { "links", cmd_links },       { "backlinks", cmd_backlinks },
    { "mentions", cmd_mentions }, { "headings", cmd_headings },
    { "properties", cmd_properties }, { "rename-property", cmd_rename_property },
    { "trash", cmd_trash },       { "restore", cmd_restore },
    { "tags", cmd_tags },         { "daily", cmd_daily },
    { "new", cmd_new },           { "rename", cmd_rename }, { "move", cmd_move },
    { "delete", cmd_delete },
    { "check", cmd_check },       { "dump", cmd_dump },
    { "tasks", cmd_tasks },       { "remind", cmd_remind },
    { "done", cmd_done },
    { "import", cmd_import },     { "status", cmd_status },
    { "inventory", cmd_inventory }, { "fanout", cmd_fanout },
    { "backup", cmd_backup },     { "backups", cmd_backups },
    { "backup-diff", cmd_backup_diff },
    { "certs", cmd_certs },
    { "scan", cmd_scan },         { "capture", cmd_capture },
    { "nmap", cmd_nmap },         { "jobs", cmd_jobs },
    { "engagement", cmd_engagement }, { "loot", cmd_loot },
    { "ir", cmd_ir },             { "case", cmd_case },
    { "baseline", cmd_baseline }, { "drift", cmd_drift },
    { "harden", cmd_harden },
    { "patches", cmd_patches },
    { "findings", cmd_findings }, { "finding", cmd_finding },
    { "net", cmd_net },           { "snapshot", cmd_snapshot },
    { "snapshots", cmd_snapshots }, { "snapshot-diff", cmd_snapshot_diff },
    { "log", cmd_log },           { "ticket", cmd_ticket },
    { "tickets", cmd_tickets },   { "snip", cmd_snip },
    { "report", cmd_report },     { "timesheet", cmd_timesheet },
    { "sql", cmd_sql },           { "secret", cmd_secret },
    { "handoff", cmd_handoff },
    { "change", cmd_change },     { "changes", cmd_changes },
    { "publish", cmd_publish },   { "spell", cmd_spell },
    { "print", cmd_print },       { "attach", cmd_attach },
    { "sync", cmd_sync },
    { "table", cmd_table },
    { "subnet", NULL },                     /* (no vault: run before the settings) */
    { "cvss", NULL },
    { "help", NULL },
    { "config", NULL },
    { "setup", NULL },
    { "tutorial", NULL },         { "guide", NULL },
    { "playground", NULL },       { "course", NULL },
};

static long find_command(const char *name)
{
    for (size_t i = 0; i < sizeof COMMANDS / sizeof COMMANDS[0]; i++)
        if (!strcmp(name, COMMANDS[i].name))
            return (long)i;
    return -1;
}

/* On a terminal, what commands print, and their error messages (which can
 * name notes), pass through cn_safe_text, so a note's title or text cannot
 * drive the terminal with escape sequences (`ls` does the same with file
 * names). Pipes and files get the bytes as they are, and --json escapes
 * them itself. */
/* The filter replaces stdout and stderr with a stream of our own, which
 * glibc (fopencookie) and the BSDs and macOS (funopen) allow; C libraries
 * whose stdout cannot be replaced (musl) print without it. */
#if defined(__GLIBC__) || defined(__APPLE__) || defined(__FreeBSD__) || \
    defined(__NetBSD__) || defined(__OpenBSD__) || defined(__DragonFly__)
#define SAFE_OUT 1
#else
#define SAFE_OUT 0
#endif

typedef struct {
    FILE *real;
    int pending;
} SafeOut;
static SafeOut g_safe[2];                   /* stdout, stderr */

#if SAFE_OUT
static ssize_t safe_write(void *cookie, const char *buf, size_t n)
{
    SafeOut *o = cookie;
    char tmp[4097];
    for (size_t done = 0; done < n; ) {
        size_t k = n - done < 4096 ? n - done : 4096;
        size_t w = cn_safe_text(buf + done, k, tmp, &o->pending);
        if (fwrite(tmp, 1, w, o->real) != w)
            return -1;
        done += k;
    }
    fflush(o->real);
    return (ssize_t)n;
}

static int safe_close(void *cookie)
{
    SafeOut *o = cookie;
    if (o->pending)
        fputc(0xC2, o->real);
    o->pending = 0;
    return fflush(o->real);
}

#if SAFE_OUT && !defined(__GLIBC__)
static int safe_write_bsd(void *cookie, const char *buf, int n)
{
    return n < 0 ? -1 : (int)safe_write(cookie, buf, (size_t)n);
}
#endif

/* Puts the filter in front of fd 1 or 2, if it is a terminal. */
static FILE *safe_stream(int fd, FILE *was)
{
    SafeOut *o = &g_safe[fd - 1];
    int dup_fd = isatty(fd) ? fcntl(fd, F_DUPFD_CLOEXEC, 3) : -1;   /* not into tmux, if exec'd */
    o->real = dup_fd >= 0 ? fdopen(dup_fd, "w") : NULL;
    if (!o->real)
        return was;
#if !SAFE_OUT
    FILE *f = NULL;
#elif defined(__GLIBC__)
    cookie_io_functions_t io = { NULL, safe_write, NULL, safe_close };
    FILE *f = fopencookie(o, "w", io);
#else                                       /* the BSD way to the same */
    FILE *f = funopen(o, NULL, safe_write_bsd, NULL, safe_close);
#endif
    if (!f) {
        fclose(o->real);
        o->real = NULL;
        return was;
    }
    setvbuf(f, NULL, fd == 2 ? _IONBF : _IOLBF, 0);
    return f;
}
#endif

static void safe_close_all(void)
{
    for (int k = 0; k < 2; k++)
        if (g_safe[k].real) {
            fclose(k ? stderr : stdout);    /* flushes through the filter */
            fclose(g_safe[k].real);
            g_safe[k].real = NULL;
        }
}

/* The first start: the terminal UI, at a terminal, with no settings file
 * of the user's, no vault named anywhere, and setup not turned down. */
static int first_run_due(const Settings *set)
{
    char path[1024];
    struct stat st;
    const char *v = getenv("CNOTES_VAULT"), *c = getenv("CNOTES_CONFIG");
    if ((v && *v) || (c && *c) || set->vault[0] || !isatty(0) || !isatty(1))
        return 0;
    if (!settings_user_path(path, sizeof path) || stat(path, &st) == 0)
        return 0;
    char *m = setup_state_file("setup-skipped");
    int skipped = m && stat(m, &st) == 0;
    free(m);
    return !skipped;
}

/* cnotes setup --check: what each feature needs, whether it is here, and
 * (at a terminal, if the policy allows) an offer to install what is not. */
static int setup_check(const Settings *set)
{
    int pm = setup_pkg_manager(), root = geteuid() == 0;
    Buf pkgs = {0};
    int missing = 0;
    printf("What cnotes's features need, on this computer (%s):\n\n",
           pm ? setup_pm_name(pm) : "no package manager found");
    for (int f = 0; f < FEAT_COUNT; f++) {
        const SetupNeed *needs[4] = { NULL };
        size_t n = setup_needs(f, needs, 4);
        Buf line = {0};
        for (size_t i = 0; i < n; i++) {
            if (setup_have_any(needs[i]->progs))
                continue;
            buf_adds(&line, line.len ? ", " : "");
            buf_add(&line, needs[i]->progs, strcspn(needs[i]->progs, " "));
            const char *pkg = needs[i]->pkg[pm];
            if (pkg && !strstr(pkgs.s ? pkgs.s : "", pkg)) {
                buf_adds(&pkgs, pkgs.len ? " " : "");
                buf_adds(&pkgs, pkg);
            }
        }
        printf("  %s  %-30s %s%s\n", line.len ? "\xE2\x9C\x97" : "\xE2\x9C\x93",
               setup_feature_name(f), line.len ? "needs " : setup_feature_why(f),
               line.len ? line.s : "");
        missing += line.len > 0;
        buf_free(&line);
    }
    if (!missing) {
        printf("\nEverything is here.\n");
        buf_free(&pkgs);
        return 0;
    }
    StrVec argv = {0};
    if (!pkgs.len || setup_install_argv(pm, pkgs.s, root, &argv) != 0) {
        printf("\nInstall them the way this system does (no package for them is known "
               "here).\n");
        buf_free(&pkgs);
        return 1;
    }
    printf("\nTo install what is missing (only the features you use need theirs):\n   ");
    for (size_t i = 0; i < argv.len; i++)
        printf(" %s", argv.items[i]);
    printf("\n");
    int can = root || pm == PM_BREW || setup_have_any("sudo");
    if (!set->install_offers) {
        printf("This computer's policy leaves installing to your administrators: give "
               "them that command.\n");
    } else if (!can) {
        printf("You are not an administrator here (no sudo): ask whoever looks after this "
               "computer to run it.\n");
    } else if (isatty(0) && isatty(1)) {
        printf("Install them now? [y/N] ");
        fflush(stdout);
        char ans[16] = "";
        if (fgets(ans, sizeof ans, stdin) && (ans[0] == 'y' || ans[0] == 'Y')) {
            sv_push(&argv, NULL);
            pid_t pid = fork();
            if (pid == 0) {
                execvp(argv.items[0], argv.items);
                fprintf(stderr, "cnotes: could not run %s: %s\n", argv.items[0],
                        strerror(errno));
                _exit(127);
            }
            argv.len--;
            int st = 0;
            if (pid > 0)
                cn_waitpid(pid, &st);
            int ok = pid > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0;
            printf(ok ? "\nInstalled. cnotes setup --check looks again.\n"
                      : "\nThat did not work: the messages above say why.\n");
            sv_free(&argv);
            buf_free(&pkgs);
            return ok ? 0 : 1;
        }
    }
    sv_free(&argv);
    buf_free(&pkgs);
    return 1;
}

/* The pretend computer asked to run one command, as ssh HOST COMMAND
 * does (fanout, backup, snapshot): a few answers it knows, some of which
 * change each time they are asked (a router's configuration, a disk
 * filling up), so backups and snapshots have something to compare. */
static int practice_command(const char *target, const char *cmd)
{
    const char *at = strrchr(target, '@');
    const char *host = at ? at + 1 : target;
    char name[64];                          /* 127.0.0.11 is r1, and so on */
    const char *dot = strrchr(host, '.');
    int last = dot && strspn(host, "0123456789.") == strlen(host) ? atoi(dot + 1) : -1;
    snprintf(name, sizeof name, "%s", last == 11 ? "r1" : last == 12 ? "r2" : last == 21
             ? "web01" : last == 22 ? "web02" : host);
    if (last < 0 && strcmp(host, "practice") && strcmp(host, "localhost")) {
        fprintf(stderr, "ssh: Could not resolve hostname %s: Name or service not known\n",
                host);                      /* (as a name that is not there would) */
        return 255;
    }
    char key[160];                          /* how often this was asked: a file each, */
    snprintf(key, sizeof key, "%s %s", name, cmd);      /* (asked at once by fanout) */
    unsigned long h = 5381;
    for (const char *k = key; *k; k++)
        h = h * 33 + (unsigned char)*k;
    char fname[64];
    snprintf(fname, sizeof fname, "practice/%08lx", h & 0xffffffffUL);
    char *path = setup_state_file(fname);
    int n = 0;
    if (path) {
        char *text = read_file(path);
        n = text ? atoi(text) : 0;
        free(text);
        char line[32];
        snprintf(line, sizeof line, "%d\n", n + 1);
        cn_mkdir_parents(path);
        write_file_atomic(path, line, strlen(line));
        free(path);
    }
    if (!strcmp(cmd, "hostname")) {
        puts(name);
    } else if (!strcmp(cmd, "uptime")) {
        printf(" 10:%02d up %d days,  1 user,  load average: 0.%02d, 0.05, 0.01\n", n % 60,
               40 + n, n % 100);
    } else if (!strcmp(cmd, "show running-config")) {
        printf("Building configuration...\n\nCurrent configuration : %d bytes\n!\n"
               "hostname %s\n!\ninterface GigabitEthernet0/1\n description uplink\n"
               " ip address 10.0.0.%d 255.255.255.0\n!\nsnmp-server community s3cret RO\n"
               "ntp server 10.0.0.%d\n!\nend\n", 900 + n, name, last > 0 ? last : 1, 50 + n);
    } else if (!strcmp(cmd, "df -hP")) {
        printf("Filesystem      Size  Used Avail Use%% Mounted on\n"
               "/dev/vda1        50G   %dG   %dG  %d%% /\n", 20 + 5 * (n % 6),
               30 - 5 * (n % 6), 40 + 10 * (n % 6));
    } else if (!strcmp(cmd, "ip route")) {
        puts("default via 10.0.0.1 dev eth0\n10.0.0.0/24 dev eth0 proto kernel");
    } else {
        fprintf(stderr, "%s: not on this pretend computer (it knows hostname, uptime, "
                        "df -hP, ip route, show running-config)\n", cmd);
        return 127;
    }
    return 0;
}

/* The tutorial's pretend computer (ssh_command in its settings): a prompt
 * that knows a few commands, so a session can be tried without a network. */
static int practice_host(void)
{
    printf("Connected to practice, a pretend computer for the cnotes tutorial.\n"
           "Try: hostname, whoami, date, ls, uptime. exit leaves.\n\n");
    char line[512];
    for (;;) {
        printf("you@practice:~$ ");
        fflush(stdout);
        if (!fgets(line, sizeof line, stdin))
            return 0;
        line[strcspn(line, "\r\n")] = '\0';
        char *w = line + strspn(line, " \t");
        w[strcspn(w, " \t")] = '\0';
        if (!*w)
            continue;
        if (!strcmp(w, "exit") || !strcmp(w, "logout"))
            return 0;
        if (!strcmp(w, "hostname"))
            puts("practice");
        else if (!strcmp(w, "whoami"))
            puts("you");
        else if (!strcmp(w, "date")) {
            time_t t = cn_now();
            fputs(ctime(&t), stdout);
        } else if (!strcmp(w, "ls"))
            puts("notes.txt  plans.txt  recipes");
        else if (!strcmp(w, "uptime"))
            puts(" up 42 days,  1 user,  load average: 0.00, 0.01, 0.05");
        else
            printf("%s: not on this pretend computer (try hostname, ls, date, exit)\n", w);
    }
}

/* cnotes tutorial and cnotes guide: the practice vault (written out if it
 * is not there, or again with --restart), and settings for it: the user's
 * own, with the vault, the folders the lessons use, and the pretend
 * computer for ssh, in a file of the tutorial's ($CNOTES_CONFIG, so what
 * it starts reads them too). `lesson`: start there (1...), or 0. Sets
 * *root; 0, or -1 with a message. */
/* guide: 0 the tutorial, 1 the guide, 2 the playground (its --reset is
 * restart, keeping the lessons' progress) */
static int tutorial_ready(int guide, int lesson, int restart, const char **root)
{
    static char dir[1024];
    char *d = tutorial_vault_path(), *conf = setup_state_file("tutorial-config");
    char user[1024];
    int ok = d && conf && strlen(d) < sizeof dir;
    if (ok) {
        snprintf(dir, sizeof dir, "%s", d);
        if (restart && !guide)
            tutorial_forget();
        ok = tutorial_write_vault(dir, restart) == 0;
        if (!ok)
            fprintf(stderr, "cnotes: could not write the practice notes in %s\n", dir);
    } else {
        fprintf(stderr, "cnotes: there is nowhere to keep the tutorial: HOME is not set\n");
    }
    if (ok && lesson > 0 && !guide) {
        TutorialProgress p;
        tutorial_load(&p);
        p.lesson = lesson - 1;
        p.step = 0;
        tutorial_save(&p);
    }
    Buf text = {0};
    if (ok) {
        char *mine = settings_user_path(user, sizeof user) ? read_file(user) : NULL;
        buf_adds(&text, mine ? mine : "");
        free(mine);
        char *exe = cn_self_exe();
        Buf host = {0};
        buf_adds(&host, exe && !strpbrk(exe, " \t") ? exe : "cnotes");
        buf_adds(&host, " _practice-host");
        free(exe);
        ok = setup_config_set(&text, "vault", dir) == 0 &&
             setup_config_set(&text, "ssh_command", host.s) == 0 &&
             setup_config_set(&text, "ssh_folder", "hosts") == 0 &&
             setup_config_set(&text, "template_folder", "templates") == 0 &&
             setup_config_set(&text, "daily_folder", "daily") == 0 &&
             setup_config_set(&text, "new_note_location", "root") == 0;
        buf_free(&host);
        cn_mkdir_parents(conf);
        if (ok && write_file_atomic(conf, text.s, text.len) != 0) {
            fprintf(stderr, "cnotes: could not write %s\n", conf);
            ok = 0;
        }
    }
    buf_free(&text);
    if (ok) {
        setenv("CNOTES_CONFIG", conf, 1);
        setenv("CNOTES_TUTORIAL", guide == 2 ? "playground" : guide ? "guide" : "1", 1);
        *root = dir;
    }
    free(d);
    free(conf);
    return ok ? 0 : -1;
}

/* Asks before a course runs anything the first time, or when what it runs
 * has changed. 1: go on. */
static int course_ask_trust(const Course *c)
{
    if (course_trusted(c))
        return 1;
    if (!isatty(0) || !isatty(1)) {
        fprintf(stderr, "cnotes: the course %s has not been agreed to: run cnotes course %s in "
                "a terminal first\n", c->name, c->dir);
        return 0;
    }
    char *t = course_trust_text(c);
    printf("This course runs commands. Its checks run on its lab's computers over ssh;\n"
           "what it runs on this computer, and where ssh goes, is this:\n\n%s\n"
           "Run this course? [y/N] ", t ? t : "");
    free(t);
    fflush(stdout);
    char line[16] = "";
    if (!fgets(line, sizeof line, stdin) || (line[0] != 'y' && line[0] != 'Y')) {
        printf("Nothing was run.\n");
        return 0;
    }
    course_trust(c);
    return 1;
}

/* cnotes course's quiz options. */
static struct {
    int quiz, practice, count, minutes;
    unsigned long seed;
    const char *exam;
    int progress, review;
} QZ = { 0, 0, 0, -1, 0, NULL, 0, 0 };

/* --quiz: picks the exam (by --exam, or the only one, or by asking), and
 * runs it on this terminal. The exit status. */
static int course_quiz_run(const Course *c, const Settings *set)
{
    if (!c->nexams) {
        fprintf(stderr, "cnotes: %s has no questions (questions/*.md)\n", c->title);
        return 2;
    }
    int k = 0;
    if (QZ.exam) {
        k = course_find_exam(c, QZ.exam);
        if (k < 0) {
            fprintf(stderr, "cnotes: no single exam matches \"%s\"; there are:\n", QZ.exam);
            for (size_t i = 0; i < c->nexams; i++)
                fprintf(stderr, "  %s\n", c->exams[i].name);
            return 2;
        }
    } else if (c->nexams > 1) {
        if (!isatty(0)) {
            fprintf(stderr, "cnotes: which exam? --exam NAME, one of:\n");
            for (size_t i = 0; i < c->nexams; i++)
                fprintf(stderr, "  %s\n", c->exams[i].name);
            return 2;
        }
        printf("%s: which exam?\n\n", c->title);
        for (size_t i = 0; i < c->nexams; i++) {
            const CourseExam *e = &c->exams[i];
            printf("  %zu) %s: %zu item%s", i + 1, e->name, e->nitems, e->nitems == 1 ? "" : "s");
            if (e->ntasks)
                printf(" (%zu on the lab)", e->ntasks);
            if (e->count && (size_t)e->count < e->nitems)
                printf(", %d per quiz", e->count);
            if (e->minutes)
                printf(", %d minutes", e->minutes);
            printf("\n");
        }
        printf("\nNumber (Enter: 1): ");
        fflush(stdout);
        char line[32] = "";
        if (!fgets(line, sizeof line, stdin))
            return 1;
        int n = atoi(line);
        if (line[0] == '\n')
            n = 1;
        if (n < 1 || n > (int)c->nexams) {
            fprintf(stderr, "cnotes: no exam %s", line);
            return 2;
        }
        k = n - 1;
    }
    char *v = course_state_file(c, "vault");
    if (v)
        course_write_vault(c, v, 0);
    QuizOpts o = { .count = QZ.count, .minutes = QZ.minutes, .practice = QZ.practice,
                   .seed = QZ.seed, .ssh_command = set->ssh_command,
                   .local_ok = set->local_run,
                   .ssh_ok = (set->protocols & (1 << PROTO_SSH)) != 0,
                   .interactive = isatty(0) && isatty(1), .vault = v };
    int pct = course_quiz(c, &c->exams[k], &o, stdin, stdout);
    free(v);
    return pct < 0 ? 1 : 0;
}

/* cnotes course PATH: the course's vault and settings, as the tutorial's;
 * or --verify. -1: go on to the screen (settings in $CNOTES_CONFIG, *root
 * set, the pack's folder in dir); else the exit status. */
static int course_start(const char *path, int lesson, int restart, int verify,
                        const Settings *set, const char **root, char *dir, size_t dirlen)
{
    Course c;
    char err[600];
    if (course_load(path, &c, err, sizeof err) != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
        return 2;
    }
    if (lesson < 0 || lesson > (int)c.nlessons) {
        fprintf(stderr, "cnotes: --lesson needs a number from 1 to %zu\n", c.nlessons);
        course_free(&c);
        return 2;
    }
    if (QZ.progress) {                      /* (reads the history: runs nothing) */
        int rc = course_report(&c, stdout);
        course_free(&c);
        return rc ? 1 : 0;
    }
    if (QZ.review) {                        /* (questions only: nothing runs on the lab) */
        int k = QZ.exam ? course_find_exam(&c, QZ.exam) : -1;
        if (QZ.exam && k < 0) {
            fprintf(stderr, "cnotes: no single exam matches \"%s\"\n", QZ.exam);
            course_free(&c);
            return 2;
        }
        char *v = course_state_file(&c, "vault");
        QuizOpts o = { .seed = QZ.seed, .ssh_command = set->ssh_command,
                       .interactive = isatty(0) && isatty(1), .vault = v };
        int rc = course_review(&c, k, &o, stdin, stdout);
        free(v);
        course_free(&c);
        return rc ? 1 : 0;
    }
    if (!course_ask_trust(&c)) {
        course_free(&c);
        return 1;
    }
    if (verify) {
        setvbuf(stdout, NULL, _IOLBF, 0);   /* (each line as it comes, through tee too) */
        int rc;
        int k = QZ.exam ? course_find_exam(&c, QZ.exam) : -1;
        if (!(set->protocols & (1 << PROTO_SSH))) {
            fprintf(stderr, "cnotes: ssh is turned off (protocols): the checks need it\n");
            rc = 2;
        } else if (QZ.exam && k < 0) {
            fprintf(stderr, "cnotes: no single exam matches \"%s\"\n", QZ.exam);
            rc = 2;
        } else if (QZ.exam) {
            rc = course_verify_exam(&c, &c.exams[k], set->ssh_command, set->local_run, stdout);
        } else {
            rc = course_verify(&c, set->ssh_command, lesson - 1, set->local_run, stdout);
        }
        course_free(&c);
        return rc;
    }
    if (QZ.quiz) {
        int rc = course_quiz_run(&c, set);
        course_free(&c);
        return rc;
    }
    if (!isatty(0) || !isatty(1)) {
        fprintf(stderr, "cnotes course runs in a terminal (--verify works anywhere)\n");
        course_free(&c);
        return 2;
    }
    static char vdir[1024];
    char *v = course_state_file(&c, "vault"), *conf = course_state_file(&c, "config");
    int ok = v && conf && strlen(v) < sizeof vdir && strlen(c.dir) < dirlen &&
             !strpbrk(c.dir, " \t");
    if (!ok) {
        fprintf(stderr, v && conf ? "cnotes: the course's folder may not have spaces in its "
                "path (ssh -F takes it)\n" : "cnotes: there is nowhere to keep the course: "
                "HOME is not set\n");
    } else {
        snprintf(vdir, sizeof vdir, "%s", v);
        snprintf(dir, dirlen, "%s", c.dir);
        if (restart)
            course_progress_forget(&c);
        if (course_write_vault(&c, vdir, restart) != 0) {
            fprintf(stderr, "cnotes: could not write the course's notes in %s\n", vdir);
            ok = 0;
        }
    }
    if (ok && lesson > 0) {
        CourseProgress p;
        course_progress_load(&c, &p);
        p.lesson = lesson - 1;
        p.step = 0;
        p.boot[0] = '\0';
        course_progress_save(&c, &p);
    }
    Buf text = {0};
    if (ok) {
        char user[1024];
        char *mine = settings_user_path(user, sizeof user) ? read_file(user) : NULL;
        buf_adds(&text, mine ? mine : "");
        free(mine);
        Buf ssh = {0};
        buf_adds(&ssh, "ssh");
        if (c.ssh_config) {
            buf_adds(&ssh, " -F ");
            buf_adds(&ssh, c.ssh_config);
        }
        ok = setup_config_set(&text, "vault", vdir) == 0 &&
             setup_config_set(&text, "ssh_command", ssh.s) == 0 &&
             setup_config_set(&text, "ssh_folder", "hosts") == 0 &&
             setup_config_set(&text, "new_note_location", "root") == 0;
        buf_free(&ssh);
        cn_mkdir_parents(conf);
        if (ok && write_file_atomic(conf, text.s, text.len) != 0) {
            fprintf(stderr, "cnotes: could not write %s\n", conf);
            ok = 0;
        }
    }
    buf_free(&text);
    if (ok) {
        Buf e = {0};
        buf_adds(&e, "course:");
        buf_adds(&e, c.dir);
        setenv("CNOTES_CONFIG", conf, 1);
        setenv("CNOTES_TUTORIAL", e.s, 1);
        buf_free(&e);
        *root = vdir;
    }
    free(v);
    free(conf);
    course_free(&c);
    return ok ? -1 : 2;
}

int main(int argc, char **argv)
{
    const char *vault_opt = NULL, *tpl = NULL, *pane = NULL;
    int scheduled = 0, at = -1;
    int json = 0, dry = 0, all = 0, opts_done = 0, record = -1, check = 0;
    const char *folder_opt = NULL, *command_opt = NULL;
    int jobs = 8, timeout = 0, csv = 0, tsv = 0, update = 0, no_note = 0, dashdash = -1;
    int split = 0;
    const char *ticket_opt = NULL;
    int spent = 0, copy = 0, close_t = 0, reopen = 0, add = 0, names = 0;
    const char *ports_opt = NULL;
    int days = 0;
    const char *xlsx_opt = NULL, *from_opt = NULL, *to_opt = NULL;
    int replace = 0, write_opt = 0, save_opt = 0;
    const char *with_opt = NULL, *title_opt = NULL;
    const char *printer_opt = NULL, *lines_opt = NULL;
    int copies = 0, plist = 0, browser = 0, clipboard = 0, print_opt = 0;
    char **pos = calloc((size_t)argc + 1, sizeof *pos);
    int npos = 0;
    if (!pos)
        return 1;
    const char *askpass = getenv("CNOTES_ASKPASS");
    if (argc == 2 && askpass && *askpass) { /* ssh's askpass: its prompt, and nothing else */
        free(pos);
        Settings aset;
        char aerr[300];
        if (settings_load(&aset, aerr, sizeof aerr) != 0)
            settings_defaults(&aset);
        return secret_askpass(&aset, argv[1]);
    }
    if (argc == 3 && !strcmp(argv[1], "_ssh-log")) {     /* tmux pipe-pane's end */
        free(pos);
        return ssh_log(argv[2]);
    }
    if (argc >= 2 && !strcmp(argv[1], "_practice-host")) {
        free(pos);                          /* [options] TARGET [COMMAND] */
        int i = 2, words = 0;
        const char *w[2] = { NULL, NULL };
        for (; i < argc; i++) {
            if (argv[i][0] == '-' && words == 0) {
                if (strchr("pilJoFE", argv[i][1]) && !argv[i][2])
                    i++;                    /* (its value) */
                continue;
            }
            if (words < 2)
                w[words] = argv[i];
            words++;
        }
        return words >= 2 ? practice_command(w[0], w[1]) : practice_host();
    }
    int lesson = 0, restart = 0, verify = 0;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (npos >= 2 && (!strcmp(pos[0], "ssh") || !strcmp(pos[0], "connect")))
            opts_done = 1;                  /* after the host: ssh's own options */
        if (npos >= 1 && (!strcmp(pos[0], "capture") || !strcmp(pos[0], "net") ||
                          !strcmp(pos[0], "nmap") || !strcmp(pos[0], "engagement") ||
                          !strcmp(pos[0], "loot") || !strcmp(pos[0], "ir") ||
                          !strcmp(pos[0], "case") || !strcmp(pos[0], "baseline") ||
                          !strcmp(pos[0], "drift") || !strcmp(pos[0], "harden") ||
                          !strcmp(pos[0], "patches") || !strcmp(pos[0], "findings") ||
                          !strcmp(pos[0], "finding") || !strcmp(pos[0], "cvss")))
            opts_done = 1;                  /* (they read their own options) */
        if (opts_done || a[0] != '-' || !a[1]) {
            pos[npos++] = argv[i];
        } else if (!strcmp(a, "--")) {
            opts_done = 1;
            dashdash = npos;                /* (fanout: what follows is the command) */
        } else if (!strcmp(a, "--folder") || !strcmp(a, "--command")) {
            if (i + 1 >= argc || !argv[i + 1][0]) {
                fprintf(stderr, "cnotes: %s needs a value\n", a);
                free(pos);
                return 2;
            }
            if (!strcmp(a, "--folder"))
                folder_opt = argv[++i];
            else
                command_opt = argv[++i];
        } else if (!strcmp(a, "--jobs") || !strcmp(a, "--timeout")) {
            char *end = NULL;
            long n = i + 1 < argc ? strtol(argv[i + 1], &end, 10) : 0;
            if (n < 1 || n > 3600 || !end || *end) {
                fprintf(stderr, "cnotes: %s needs a number (1 to %s)\n", a,
                        !strcmp(a, "--jobs") ? "64" : "3600 seconds");
                free(pos);
                return 2;
            }
            if (!strcmp(a, "--jobs"))
                jobs = n > 64 ? 64 : (int)n;
            else
                timeout = (int)n;
            i++;
        } else if (!strcmp(a, "--xlsx") || !strcmp(a, "--from") || !strcmp(a, "--to")) {
            if (i + 1 >= argc || !argv[i + 1][0]) {
                fprintf(stderr, "cnotes: %s needs %s\n", a, !strcmp(a, "--xlsx")
                        ? "a file to write (--xlsx hosts.xlsx)" : !strcmp(a, "--to")
                        ? "a value (a date, or publish's folder)" : "a date (2026-12-01)");
                free(pos);
                return 2;
            }
            if (!strcmp(a, "--xlsx"))
                xlsx_opt = argv[++i];
            else if (!strcmp(a, "--from"))
                from_opt = argv[++i];
            else
                to_opt = argv[++i];
        } else if (!strcmp(a, "--csv")) {
            csv = 1;
        } else if (!strcmp(a, "--tsv")) {
            tsv = 1;
        } else if (!strcmp(a, "--ticket")) {
            if (i + 1 >= argc || !wl_ticket_id_ok(argv[i + 1])) {
                fprintf(stderr, "cnotes: --ticket needs the ticket's number or id (letters, "
                        "digits, . _ -)\n");
                free(pos);
                return 2;
            }
            ticket_opt = argv[++i];
        } else if (!strcmp(a, "--spent")) {
            spent = i + 1 < argc ? wl_duration(argv[i + 1]) : -1;
            if (spent < 0) {
                fprintf(stderr, "cnotes: --spent needs a time: 20m, 1h, 1h30m, 90 (minutes)\n");
                free(pos);
                return 2;
            }
            i++;
        } else if (!strcmp(a, "--ports")) {
            if (i + 1 >= argc) {
                fprintf(stderr, "cnotes: --ports needs a list (--ports 22,3389)\n");
                free(pos);
                return 2;
            }
            ports_opt = argv[++i];
        } else if (!strcmp(a, "--days")) {
            char *end = NULL;
            long n = i + 1 < argc ? strtol(argv[i + 1], &end, 10) : 0;
            if (n < 1 || n > 3650 || !end || *end) {
                fprintf(stderr, "cnotes: --days needs a number of days (1 to 3650)\n");
                free(pos);
                return 2;
            }
            days = (int)n;
            i++;
        } else if (!strcmp(a, "--add")) {
            add = 1;
        } else if (!strcmp(a, "--names")) {
            names = 1;
        } else if (!strcmp(a, "--copy")) {
            copy = 1;
        } else if (!strcmp(a, "--close")) {
            close_t = 1;
        } else if (!strcmp(a, "--reopen")) {
            reopen = 1;
        } else if (!strcmp(a, "--update")) {
            update = 1;
        } else if (!strcmp(a, "--replace")) {
            replace = update = 1;
        } else if (!strcmp(a, "--title")) {
            if (i + 1 >= argc || !argv[i + 1][0] || strchr(argv[i + 1], '\n')) {
                fprintf(stderr, "cnotes: --title needs words (--title \"Upgrade the core\")\n");
                free(pos);
                return 2;
            }
            title_opt = argv[++i];
        } else if (!strcmp(a, "--with")) {
            if (i + 1 >= argc || !argv[i + 1][0]) {
                fprintf(stderr, "cnotes: --with needs a host (--with staging-db)\n");
                free(pos);
                return 2;
            }
            with_opt = argv[++i];
        } else if (!strcmp(a, "--printer") || !strcmp(a, "--lines")) {
            if (i + 1 >= argc || !argv[i + 1][0]) {
                fprintf(stderr, "cnotes: %s needs %s\n", a, !strcmp(a, "--printer")
                        ? "a printer's name (cnotes print --list lists them)"
                        : "lines of the note (--lines 12-40)");
                free(pos);
                return 2;
            }
            if (!strcmp(a, "--printer"))
                printer_opt = argv[++i];
            else
                lines_opt = argv[++i];
        } else if (!strcmp(a, "--copies")) {
            char *end = NULL;
            long n = i + 1 < argc ? strtol(argv[i + 1], &end, 10) : 0;
            if (n < 1 || n > 99 || !end || *end) {
                fprintf(stderr, "cnotes: --copies needs a number (1 to 99)\n");
                free(pos);
                return 2;
            }
            copies = (int)n;
            i++;
        } else if (!strcmp(a, "--list")) {
            plist = 1;
        } else if (!strcmp(a, "--browser")) {
            browser = 1;
        } else if (!strcmp(a, "--clipboard")) {
            clipboard = 1;
        } else if (!strcmp(a, "--print")) {
            print_opt = 1;
        } else if (!strcmp(a, "--write")) {
            write_opt = 1;
        } else if (!strcmp(a, "--save")) {
            save_opt = 1;
        } else if (!strcmp(a, "--split")) {
            const char *w = i + 1 < argc ? argv[i + 1] : "";
            char *end = NULL;
            long n = strtol(w + (*w == '/'), &end, 10);
            if (!*w || n < 1 || n > 128 || !end || *end) {
                fprintf(stderr, "cnotes: --split needs a prefix length (--split 24)\n");
                free(pos);
                return 2;
            }
            split = (int)n;
            i++;
        } else if (!strcmp(a, "--no-note")) {
            no_note = 1;
        } else if (!strcmp(a, "--json")) {
            json = 1;
        } else if (!strcmp(a, "--scheduled")) {
            scheduled = 1;
        } else if (!strcmp(a, "--at")) {
            size_t n;
            if (i + 1 >= argc || (at = tasks_parse_time(argv[i + 1], &n)) < 0 ||
                argv[i + 1][n]) {
                fprintf(stderr, "cnotes: --at needs a time like 08:00\n");
                free(pos);
                return 2;
            }
            i++;
        } else if (!strcmp(a, "--record")) {
            record = 1;
        } else if (!strcmp(a, "--no-record")) {
            record = 0;
        } else if (!strcmp(a, "--pane")) {
            const char *pv = i + 1 < argc ? argv[i + 1] : "";
            if (pv[0] != '%' || !pv[1] || strspn(pv + 1, "0123456789") != strlen(pv + 1) ||
                strlen(pv) > 12) {
                fprintf(stderr, "cnotes: --pane needs a tmux pane id like %%3\n");
                free(pos);
                return 2;
            }
            pane = argv[++i];
        } else if (!strcmp(a, "--check")) {
            check = 1;
        } else if (!strcmp(a, "--verify")) {
            verify = 1;
        } else if (!strcmp(a, "--quiz")) {
            QZ.quiz = 1;
        } else if (!strcmp(a, "--practice")) {
            QZ.quiz = QZ.practice = 1;
        } else if (!strcmp(a, "--progress")) {
            QZ.progress = 1;
        } else if (!strcmp(a, "--review")) {
            QZ.review = 1;
        } else if (!strcmp(a, "--exam") || !strcmp(a, "--count") || !strcmp(a, "--minutes") ||
                   !strcmp(a, "--seed")) {
            if (i + 1 >= argc) {
                fprintf(stderr, "cnotes: %s needs a value\n", a);
                free(pos);
                return 2;
            }
            const char *val = argv[++i];
            char *end = NULL;
            long n = strtol(val, &end, 10);
            int num = end && !*end && *val && n >= 0;
            if (!strcmp(a, "--exam")) {
                QZ.exam = val;
            } else if (!num || n > 100000) {
                fprintf(stderr, "cnotes: %s needs a whole number\n", a);
                free(pos);
                return 2;
            } else if (!strcmp(a, "--count")) {
                QZ.count = (int)n;
            } else if (!strcmp(a, "--minutes")) {
                QZ.minutes = (int)n;
            } else {
                QZ.seed = (unsigned long)n;
            }
        } else if (!strcmp(a, "--restart") || !strcmp(a, "--reset")) {
            restart = 1;
        } else if (!strcmp(a, "--lesson")) {
            char *end = NULL;
            long n = i + 1 < argc ? strtol(argv[i + 1], &end, 10) : 0;
            /* (checked once the command is known: the tutorial and each
             * course have their own number of lessons) */
            lesson = n < 1 || !end || *end ? -1 : n > 9999 ? 9999 : (int)n;
            i += i + 1 < argc;
        } else if (!strcmp(a, "--all")) {
            all = 1;
        } else if (!strcmp(a, "--dry-run")) {
            dry = 1;
        } else if (!strcmp(a, "-V") || !strcmp(a, "--vault") ||
                   !strcmp(a, "--template")) {
            if (i + 1 >= argc) {
                fprintf(stderr, "cnotes: %s needs a value\n", a);
                free(pos);
                return 2;
            }
            if (!strcmp(a, "--template"))
                tpl = argv[++i];
            else
                vault_opt = argv[++i];
        } else if (!strcmp(a, "-h") || !strcmp(a, "--help")) {
            usage(stdout);
            free(pos);
            return 0;
        } else if (!strcmp(a, "--version")) {
            puts("cnotes " VERSION);
            free(pos);
            return 0;
        } else {
            fprintf(stderr, "cnotes: unknown option '%s' (see cnotes --help)\n", a);
            if (a[1] != '-')
                fprintf(stderr, "cnotes: to search for it, put -- first: "
                                "cnotes search -- '%s'\n", a);
            free(pos);
            return 2;
        }
    }

    long cmd = npos > 0 ? find_command(pos[0]) : -1;
    if (cmd >= 0 && !strcmp(COMMANDS[cmd].name, "help")) {
        int rc = cmd_help((int)npos - 1, pos + 1, json);
        free(pos);
        return rc;
    }
    if (cmd >= 0 && !strcmp(COMMANDS[cmd].name, "subnet")) {
        int rc = xlsx_opt ? xlsx_subnet((int)npos - 1, pos + 1, split, xlsx_opt)
                          : cmd_subnet((int)npos - 1, pos + 1, json, split);
        free(pos);
        return rc;
    }
    if (cmd >= 0 && !strcmp(COMMANDS[cmd].name, "cvss")) {
        int rc = cmd_cvss((int)npos - 1, pos + 1, json);
        free(pos);
        return rc;
    }
    const char *root = vault_opt;
    if (cmd < 0 && npos > 0) {
        /* `cnotes DIR` opens the UI on DIR; anything else is a typo. */
        struct stat st;
        int exists = stat(pos[0], &st) == 0;
        if (npos == 1 && !exists) {
            fprintf(stderr, "cnotes: '%s' is not a command, and there is no folder "
                            "by that name.\n", pos[0]);
            missing_vault_hint(pos[0], 1);
            free(pos);
            return 2;
        }
        if (npos > 1 || !S_ISDIR(st.st_mode)) {
            fprintf(stderr, "cnotes: '%s' is not a command or a folder "
                            "(see cnotes --help)\n", pos[0]);
            free(pos);
            return 2;
        }
        if (!root)
            root = pos[0];
    }

    Settings set;
    char err[600] = "";
    /* system defaults, the user's file, the policy (it may name the vault);
     * then the vault's .obsidian files, and the policy again over them */
    if (settings_load(&set, err, sizeof err) != 0 ||
        settings_apply_policy(&set, err, sizeof err) != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
        free(pos);
        return 2;
    }
    int is_setup = cmd >= 0 && !strcmp(COMMANDS[cmd].name, "setup"), tut = 0;
    if (is_setup && check) {                /* cnotes setup --check: no screens */
        free(pos);
        return setup_check(&set);
    }
    SetupResult sr;
    memset(&sr, 0, sizeof sr);
    if (is_setup || (cmd < 0 && !root && first_run_due(&set))) {
        if (!isatty(0) || !isatty(1)) {
            fprintf(stderr, "cnotes setup asks questions: run it in a terminal "
                            "(cnotes setup --check works anywhere)\n");
            free(pos);
            return 2;
        }
        setup_run(&set, !is_setup, &sr);
        if (sr.quit || (is_setup && sr.skipped)) {
            free(pos);
            return 0;
        }
        if (!sr.skipped &&                  /* read the settings it wrote */
            (settings_load(&set, err, sizeof err) != 0 ||
             settings_apply_policy(&set, err, sizeof err) != 0)) {
            fprintf(stderr, "cnotes: %s\n", err);
            free(pos);
            return 2;
        }
        const char *back = getenv("CNOTES_SETUP_RETURN");
        if (is_setup && back && *back && !sr.tutorial) {
            free(pos);                      /* (:setup in cnotes: back to it) */
            return 0;
        }
        if (is_setup)
            cmd = -1;                       /* then the notes */
    }
    int is_course = cmd >= 0 && !strcmp(COMMANDS[cmd].name, "course");
    char course_dir[PATH_MAX] = "";
    if (is_course) {
        if (npos != 2) {
            fprintf(stderr, "usage: cnotes course PATH [--lesson N] [--restart] [--verify]\n"
                    "       cnotes course PATH --quiz|--practice [--exam NAME] [--count N]\n"
                    "                          [--minutes N] [--seed N]\n");
            free(pos);
            return 2;
        }
        int rc = course_start(pos[1], lesson, restart, verify, &set, &root, course_dir,
                              sizeof course_dir);
        if (rc >= 0) {
            free(pos);
            return rc;
        }
        if (settings_load(&set, err, sizeof err) != 0 ||
            settings_apply_policy(&set, err, sizeof err) != 0) {
            fprintf(stderr, "cnotes: %s\n", err);
            free(pos);
            return 2;
        }
        cmd = -1;
        tut = 2;
    } else if (verify || QZ.quiz || QZ.exam || QZ.count || QZ.minutes >= 0 || QZ.seed ||
               QZ.progress || QZ.review) {
        fprintf(stderr, "cnotes: --verify, --quiz, --practice, --progress, --review, --exam, "
                "--count, --minutes and --seed are for cnotes course\n");
        free(pos);
        return 2;
    }
    if ((lesson < 0 || lesson > tutorial_lessons()) && !is_course) {
        fprintf(stderr, "cnotes: --lesson needs a number from 1 to %d\n", tutorial_lessons());
        free(pos);
        return 2;
    }
    int is_tut = cmd >= 0 && (!strcmp(COMMANDS[cmd].name, "tutorial") ||
                              !strcmp(COMMANDS[cmd].name, "guide") ||
                              !strcmp(COMMANDS[cmd].name, "playground"));
    if (is_tut || sr.tutorial) {
        int guide = !is_tut ? 0 : !strcmp(COMMANDS[cmd].name, "guide") ? 1
                  : !strcmp(COMMANDS[cmd].name, "playground") ? 2 : 0;
        if (!isatty(0) || !isatty(1)) {
            fprintf(stderr, "cnotes %s runs in a terminal\n", guide == 2 ? "playground" :
                    guide ? "guide" : "tutorial");
            free(pos);
            return 2;
        }
        if (guide == 1 && npos > 1) {       /* cnotes guide 9, guide "tasks": open there */
            Buf at = {0};
            for (int k = 1; k < npos; k++) {
                if (k > 1)
                    buf_adds(&at, " ");
                buf_adds(&at, pos[k]);
            }
            setenv("CNOTES_GUIDE_AT", at.s, 1);
            buf_free(&at);
        }
        if (tutorial_ready(guide, lesson, restart, &root) != 0 ||
            settings_load(&set, err, sizeof err) != 0 ||
            settings_apply_policy(&set, err, sizeof err) != 0) {
            if (err[0])
                fprintf(stderr, "cnotes: %s\n", err);
            free(pos);
            return 2;
        }
        cmd = -1;
        tut = !guide;
    }
    if (!root)
        root = getenv("CNOTES_VAULT");
    if (!root || !*root)
        root = set.vault[0] ? set.vault : ".";
    if (settings_finish(&set, root, err, sizeof err) != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
        free(pos);
        return 2;
    }

    struct stat vst;
    if (cmd < 0 || COMMANDS[cmd].fn) {      /* `config` works without a vault */
        if (stat(root, &vst) != 0) {
            fprintf(stderr, "cnotes: the vault folder '%s' does not exist.\n", root);
            missing_vault_hint(root, 0);
            free(pos);
            return 1;
        }
        if (!S_ISDIR(vst.st_mode)) {
            fprintf(stderr, "cnotes: '%s' is a file, not a folder\n", root);
            free(pos);
            return 1;
        }
    }

    Ctx c = { root, &set, json, dry, all, scheduled, at, tpl, record, pane, cmd >= 0 ? npos - 1 : 0,
              cmd >= 0 ? pos + 1 : pos, folder_opt, command_opt, jobs, timeout, csv, tsv,
              update, no_note, dashdash >= 0 && cmd >= 0 ? dashdash - 1 : -1,
              ticket_opt, spent, copy, close_t, reopen, ports_opt, add, names, days,
              xlsx_opt, from_opt, to_opt, replace, write_opt, save_opt, with_opt,
              check, title_opt, printer_opt, copies, plist, lines_opt, browser, clipboard,
              print_opt };
    int rc;
    cn_log("cnotes %s: %s, vault %s", VERSION, cmd < 0 ? "the terminal UI" : COMMANDS[cmd].name,
           root ? root : "(none)");
    if (cmd < 0) {
        rc = tui_run(root, &set);
        if (tut == 2) {                     /* the course: where it stopped */
            Course cs;
            char cerr[300];
            if (course_load(course_dir, &cs, cerr, sizeof cerr) == 0) {
                CourseProgress p;
                course_progress_load(&cs, &p);
                if (p.lesson < (int)cs.nlessons)
                    printf("cnotes: %s stopped at lesson %d of %zu; cnotes course %s picks it "
                           "up there.\n", cs.title, p.lesson + 1, cs.nlessons, cs.dir);
                course_free(&cs);
            }
        } else if (tut) {                   /* where it stopped, for next time */
            TutorialProgress p;
            tutorial_load(&p);
            if (p.lesson < tutorial_lessons())
                printf("cnotes: the tutorial stopped at lesson %d of %d; cnotes tutorial "
                       "picks it up there.\n", p.lesson + 1, tutorial_lessons());
        }
    } else if (!COMMANDS[cmd].fn) {
        rc = cmd_config(&c);
    } else {
        Vault v;
#if SAFE_OUT
        if (!json && !xlsx_opt)             /* (--xlsx: the command's --json, read back) */
            stdout = safe_stream(1, stdout);
        stderr = safe_stream(2, stderr);
#endif
        /* a plain list needs names only, not every note read and parsed */
        int names = !strcmp(COMMANDS[cmd].name, "list") && !json && !xlsx_opt;
        if (open_vault(&v, root, &set, names) != 0) {
            rc = 1;
        } else {
            const char *name = COMMANDS[cmd].name;
            CmdFn fn = COMMANDS[cmd].fn;
            if (!strcmp(name, "inventory") && tpl)
                rc = inventory_template(&c, tpl);
            else if (xlsx_opt && strcmp(name, "report") && strcmp(name, "timesheet") &&
                     strcmp(name, "table"))
                rc = xlsx_command(&c, &v, name, fn);
            else
                rc = fn(&c, &v);
            vault_free(&v);
        }
    }
    free(pos);
    fflush(stdout);
    safe_close_all();
    return rc;
}
