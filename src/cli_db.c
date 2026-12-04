/* Databases from the command line: cnotes sql (a query through the
 * database's own client, its rows printed or kept in the note) and cnotes
 * import schema (a note per table, its foreign keys as links). */
#include "cli.h"
#include "dbs.h"
#include "hosts.h"
#include "inventory.h"
#include "json.h"
#include "ops.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define SQL_MAX_OUT (32 * 1024 * 1024)      /* what a query may print */
#define SQL_NOTE_ROWS 200                   /* rows kept in a note */

/* Runs argv with no terminal (so a client cannot stop to ask for a
 * password), stdin from /dev/null, for up to `timeout` seconds: what it
 * printed, and what it said on stderr. Its exit status; -2 if it was
 * stopped for taking too long, -1 if it could not run. */
int db_run(char *const argv[], int timeout, Buf *out, Buf *errs)
{
    int po[2], pe[2];
    if (pipe(po) != 0)
        return -1;
    if (pipe(pe) != 0) {
        close(po[0]);
        close(po[1]);
        return -1;
    }
    pid_t pid = fork();
    if (pid == 0) {
        setsid();                           /* no terminal: a prompt fails at once */
        int null = open("/dev/null", O_RDONLY);
        if (null < 0 || dup2(null, 0) < 0 || dup2(po[1], 1) < 0 || dup2(pe[1], 2) < 0)
            _exit(127);
        if (null > 2)
            close(null);
        close(po[0]);
        close(pe[0]);
        if (po[1] > 2)
            close(po[1]);
        if (pe[1] > 2)
            close(pe[1]);
        execvp(argv[0], argv);
        fprintf(stderr, "could not run %s: %s\n", argv[0], strerror(errno));
        _exit(127);
    }
    close(po[1]);
    close(pe[1]);
    if (pid < 0) {
        close(po[0]);
        close(pe[0]);
        return -1;
    }
    buf_add(out, "", 0);
    buf_add(errs, "", 0);
    time_t end = time(NULL) + (timeout > 0 ? timeout : 60);
    int open_fds = 2, killed = 0;
    struct pollfd pf[2] = { { po[0], POLLIN, 0 }, { pe[0], POLLIN, 0 } };
    while (open_fds) {
        int left = (int)(end - time(NULL));
        if (left <= 0) {
            kill(-pid, SIGKILL);
            kill(pid, SIGKILL);
            killed = 1;
            break;
        }
        int r = poll(pf, 2, left * 1000);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            continue;
        for (int i = 0; i < 2; i++) {
            if (pf[i].fd < 0 || !(pf[i].revents & (POLLIN | POLLHUP | POLLERR)))
                continue;
            char chunk[8192];
            ssize_t got = read(pf[i].fd, chunk, sizeof chunk);
            if (got <= 0) {
                close(pf[i].fd);
                pf[i].fd = -1;
                open_fds--;
                continue;
            }
            Buf *b = i ? errs : out;
            if (b->len + (size_t)got <= SQL_MAX_OUT)
                buf_add(b, chunk, (size_t)got);
        }
    }
    for (int i = 0; i < 2; i++)
        if (pf[i].fd >= 0)
            close(pf[i].fd);
    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
        ;
    if (killed)
        return -2;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* The host note an argument names ("db01", or "lab/db01"), and its
 * session (relative sqlite files made whole). -1 with a message. */
static long db_host(const Ctx *c, const Vault *v, const char *name, HostSession *hs)
{
    long idx;
    if (strchr(name, '/')) {
        char rel[700];
        snprintf(rel, sizeof rel, "%s%s%s", c->set->ssh_folder, c->set->ssh_folder[0] ? "/" : "",
                 name);
        idx = vault_find_rel(v, rel);
    } else {
        idx = hosts_find(v, c->set->ssh_folder, name);
    }
    if (idx < 0) {
        fprintf(stderr, "cnotes: no host note '%s' in %s/\n", name, c->set->ssh_folder);
        return -1;
    }
    char err[600];
    if (hosts_session(&v->notes[idx], v->notes[idx].title, hs, err, sizeof err) != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
        return -1;
    }
    if (!hosts_proto_is_sql(hs->proto)) {
        fprintf(stderr, "cnotes: %s is not a SQL database's note (protocol: postgres, mysql, "
                "mssql or sqlite)%s\n", v->notes[idx].title,
                hosts_proto_is_db(hs->proto) ? ": C opens its client" : "");
        return -1;
    }
    if (!(c->set->protocols & (1 << hs->proto))) {
        fprintf(stderr, "cnotes: %s is turned off (protocols)\n", hosts_proto_name(hs->proto));
        return -1;
    }
    hosts_session_root(hs, v->root);
    return idx;
}

/* Runs a query; its rows in *rows. 0, or the client's failure (said). */
static int db_query(const Ctx *c, const HostSession *hs, const char *title, const char *query,
                    StrVec **rows, size_t *nrows)
{
    StrVec argv = {0};
    int fmt;
    char err[400];
    *rows = NULL;
    *nrows = 0;
    if (db_query_argv(hs, query, &argv, &fmt, err, sizeof err) != 0) {
        fprintf(stderr, "cnotes: %s\n", err);
        sv_free(&argv);
        return 1;
    }
    sv_push(&argv, NULL);
    Buf out = {0}, errs = {0};
    int st = db_run(argv.items, c->timeout ? c->timeout : 60, &out, &errs);
    argv.len--;
    sv_free(&argv);
    int rc = 0;
    if (st != 0) {
        const char *e = errs.s && errs.s[0] ? errs.s : out.s && out.s[0] ? out.s : "";
        size_t el = strlen(e);
        while (el && (e[el - 1] == '\n' || e[el - 1] == '\r'))
            el--;
        fprintf(stderr, "cnotes: %s: %s%.*s\n", title, st == -2 ? "it took too long (--timeout "
                "S for longer); " : st == -1 ? "could not run its client; " : "",
                (int)(el > 2000 ? 2000 : el), e);
        rc = 1;
    } else {
        *nrows = db_parse(fmt, out.s, rows);
    }
    buf_free(&out);
    buf_free(&errs);
    return rc;
}

static void print_rows(StrVec *rows, size_t n)
{
    if (!n)
        return;
    size_t nc = rows[0].len;
    int *w = xmalloc((nc ? nc : 1) * sizeof *w);
    for (size_t c = 0; c < nc; c++) {
        w[c] = 0;
        for (size_t r = 0; r < n; r++) {
            int l = c < rows[r].len ? (int)strlen(rows[r].items[c]) : 0;
            if (l > w[c])
                w[c] = l;
        }
        if (w[c] > 40)
            w[c] = 40;
    }
    for (size_t r = 0; r < n; r++) {
        for (size_t c = 0; c < nc; c++) {
            const char *v = c < rows[r].len ? rows[r].items[c] : "";
            char cell[200];
            snprintf(cell, sizeof cell, "%s", v);
            for (char *p = cell; *p; p++)
                if (*p == '\n' || *p == '\r' || *p == '\t')
                    *p = ' ';
            printf("%-*.*s%s", w[c], w[c], cell, c + 1 < nc ? "  " : "\n");
        }
        if (r == 0) {
            for (size_t c = 0; c < nc; c++) {
                for (int k = 0; k < w[c]; k++)
                    putchar('-');
                printf("%s", c + 1 < nc ? "  " : "\n");
            }
        }
    }
    free(w);
}

static void csv_cell(const char *s)
{
    int guard = (s[0] == '=' || s[0] == '+' || s[0] == '-' || s[0] == '@') &&
                strspn(s, "0123456789.-") != strlen(s);
    if (guard || strpbrk(s, ",\"\n\r")) {
        putchar('"');
        if (guard)
            putchar('\'');
        for (; *s; s++) {
            if (*s == '"')
                putchar('"');
            putchar(*s);
        }
        putchar('"');
    } else {
        fputs(s, stdout);
    }
}

int cmd_sql(const Ctx *c, const Vault *v)
{
    if (c->argc < 2) {
        fprintf(stderr, "usage: cnotes sql HOST -- QUERY [--save] [--write] [--csv | --json | "
                        "--xlsx FILE]\n"
                        "  HOST: a database's note (protocol: postgres, mysql, mssql, sqlite)\n");
        return 2;
    }
    HostSession hs;
    long idx = db_host(c, v, c->argv[0], &hs);
    if (idx < 0)
        return 2;
    const Note *n = &v->notes[idx];
    Buf q = {0};                            /* the query: the words after the host */
    buf_add(&q, "", 0);
    for (int i = 1; i < c->argc; i++) {
        buf_adds(&q, i > 1 ? " " : "");
        buf_adds(&q, c->argv[i]);
    }
    char verb[40];
    if (!db_sql_reads(q.s, verb, sizeof verb)) {
        if (hs.readonly) {
            fprintf(stderr, "cnotes: %s is read-only (its note's readonly is on), and %s "
                    "changes data: use a note with readonly: off for changes\n", n->title,
                    verb[0] ? verb : "this");
            buf_free(&q);
            return 2;
        }
        if (!c->write) {
            fprintf(stderr, "cnotes: %s changes data: add --write to run it on %s\n",
                    verb[0] ? verb : "this", n->title);
            buf_free(&q);
            return 2;
        }
    }
    StrVec *rows;
    size_t nrows;
    if (db_query(c, &hs, n->title, q.s, &rows, &nrows) != 0) {
        buf_free(&q);
        return 1;
    }
    size_t body = nrows ? nrows - 1 : 0;
    if (c->json) {
        printf("[");
        for (size_t r = 1; r < nrows; r++) {
            printf("%s{", r > 1 ? "," : "");
            for (size_t k = 0; k < rows[0].len; k++) {
                printf("%s", k ? "," : "");
                json_put_str(stdout, rows[0].items[k]);
                printf(":");
                json_put_str(stdout, k < rows[r].len ? rows[r].items[k] : "");
            }
            printf("}");
        }
        printf("]\n");
    } else if (c->csv) {
        for (size_t r = 0; r < nrows; r++) {
            for (size_t k = 0; k < rows[0].len; k++) {
                if (k)
                    putchar(',');
                csv_cell(k < rows[r].len ? rows[r].items[k] : "");
            }
            putchar('\n');
        }
    } else {
        print_rows(rows, nrows);
        printf("%zu row%s%s\n", body, body == 1 ? "" : "s",
               c->save ? "" : " (--save keeps them in the note)");
    }
    int rc = 0;
    if (c->save) {                          /* the query and its rows, in the note */
        char when[32];
        time_t now = cn_now();
        struct tm tm;
        strftime(when, sizeof when, "%Y-%m-%d %H:%M", localtime_r(&now, &tm));
        Buf head = {0}, tbl = {0};
        buf_adds(&head, when);
        buf_adds(&head, ": sql");
        Buf block = {0};
        buf_adds(&block, q.s);
        if (nrows)
            db_markdown(&tbl, rows, nrows, SQL_NOTE_ROWS);
        else
            buf_adds(&tbl, "(no rows)\n");
        char *path = ops_note_path(v->root, n->rel);
        char *text = read_file(path);
        char *with = hosts_add_visit(text ? text : n->text, head.s, NULL);
        char *withq = hosts_add_block(with, block.s);
        Buf all = {0};
        buf_adds(&all, withq);
        buf_adds(&all, "\n");
        buf_adds(&all, tbl.s ? tbl.s : "");
        if (write_file_atomic(path, all.s, all.len) != 0) {
            fprintf(stderr, "cnotes: cannot write %s\n", path);
            rc = 1;
        } else if (!c->json && !c->csv) {
            printf("kept in %s\n", n->rel);
        }
        buf_free(&all);
        free(withq);
        free(with);
        free(text);
        free(path);
        buf_free(&head);
        buf_free(&tbl);
        buf_free(&block);
    }
    db_rows_free(rows, nrows);
    buf_free(&q);
    return rc;
}

/* ------------------------------------------------------- import schema */

/* Is `t` usable as a table's note name? Letters, digits, . _ - $ and
 * spaces; not starting with . or -. */
static int table_name_ok(const char *t)
{
    if (!*t || *t == '.' || *t == '-' || strlen(t) > 120)
        return 0;
    for (const unsigned char *p = (const unsigned char *)t; *p; p++)
        if (!(*p >= 0x80 || (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
              (*p >= '0' && *p <= '9') || strchr("._-$ ", *p)))
            return 0;
    return 1;
}

int cmd_import_schema(const Ctx *c, const Vault *v)
{
    if (c->argc != 2) {
        fprintf(stderr, "usage: cnotes import schema HOST [--folder F] [--dry-run]\n"
                        "  a note per table in F (databases/HOST), its foreign keys as links\n");
        return 2;
    }
    HostSession hs;
    long idx = db_host(c, v, c->argv[1], &hs);
    if (idx < 0)
        return 2;
    const Note *host = &v->notes[idx];
    char folder[600];
    if (c->folder) {
        if (!inv_folder_ok(c->folder)) {
            fprintf(stderr, "cnotes: --folder '%s' is not a folder name like databases/shop\n",
                    c->folder);
            return 2;
        }
        snprintf(folder, sizeof folder, "%s", c->folder);
    } else {
        snprintf(folder, sizeof folder, "databases/%s", host->title);
    }
    StrVec *cols, *fks;
    size_t ncols, nfks;
    if (db_query(c, &hs, host->title, db_columns_query(hs.proto), &cols, &ncols) != 0)
        return 1;
    if (db_query(c, &hs, host->title, db_fkeys_query(hs.proto), &fks, &nfks) != 0) {
        db_rows_free(cols, ncols);
        return 1;
    }
    StrVec tables = {0};
    for (size_t i = 1; i < ncols; i++)
        if (cols[i].len >= 4 && !sv_has_i(&tables, cols[i].items[0]))
            sv_push(&tables, xstrdup(cols[i].items[0]));
    int made = 0, updated = 0, same = 0, failed = 0;
    for (size_t t = 0; t < tables.len; t++) {
        const char *tb = tables.items[t];
        if (!table_name_ok(tb)) {
            fprintf(stderr, "cnotes: table '%s' cannot be a note's name: left out\n", tb);
            failed++;
            continue;
        }
        Buf block = {0};
        db_table_block(&block, tb, cols + 1, ncols - 1, nfks ? fks + 1 : NULL,
                       nfks ? nfks - 1 : 0, folder);
        char rel[900];
        snprintf(rel, sizeof rel, "%s/%s", folder, tb);
        long have = vault_find_rel(v, rel);
        char *path = ops_note_path(v->root, rel);
        if (have < 0) {
            char *note = db_table_note(tb, host->rel, host->title, block.s);
            char err[400];
            if (c->dry) {
                printf("would make %s\n", rel);
                made++;
            } else if (ops_create_note(v->root, rel, note, err, sizeof err) == 0) {
                printf("made     %s\n", rel);
                made++;
            } else {
                fprintf(stderr, "cnotes: %s\n", err);
                failed++;
            }
            free(note);
        } else {
            char *old = read_file(path);
            char *merged = db_table_merge(old ? old : v->notes[have].text, block.s);
            if (old && !strcmp(old, merged)) {
                same++;
            } else if (c->dry) {
                printf("would update %s\n", rel);
                updated++;
            } else if (write_file_atomic(path, merged, strlen(merged)) == 0) {
                printf("updated  %s\n", rel);
                updated++;
            } else {
                fprintf(stderr, "cnotes: cannot write %s\n", path);
                failed++;
            }
            free(merged);
            free(old);
        }
        free(path);
        buf_free(&block);
    }
    /* tables in the folder's notes that the database no longer has */
    size_t fl = strlen(folder);
    for (size_t i = 0; i < v->count; i++) {
        const Note *nt = &v->notes[i];
        if (strncmp(nt->rel, folder, fl) || nt->rel[fl] != '/' || strchr(nt->rel + fl + 1, '/'))
            continue;
        if (!props_get(&nt->props, "table") || sv_has_i(&tables, nt->title))
            continue;
        printf("gone     %s (no such table now; the note is kept)\n", nt->rel);
    }
    printf("%s%zu table%s: %d new, %d updated, %d the same%s%s\n", c->dry ? "(dry run) " : "",
           tables.len, tables.len == 1 ? "" : "s", made, updated, same,
           failed ? ", left out: " : "", failed ? "see above" : "");
    sv_free(&tables);
    db_rows_free(cols, ncols);
    db_rows_free(fks, nfks);
    return failed ? 1 : 0;
}

/* --------------------------------------------- a database's schema snapshot */

int db_snapshot_argv(const Note *n, const char *name, const char *root, StrVec *argv,
                     char *why, size_t wl)
{
    HostSession hs;
    if (hosts_session(n, n->title, &hs, why, wl) != 0)
        return -1;
    if (!hosts_proto_is_db(hs.proto))
        return 1;                           /* (not a database: the usual snapshots) */
    hosts_session_root(&hs, root);
    if (!strcmp(name, "schema"))
        return db_schema_argv(&hs, argv, why, wl) == 0 ? 0 : -1;
    if (!strcmp(name, "tables")) {          /* the tables and their columns, one per line */
        int fmt;
        return db_query_argv(&hs, db_columns_query(hs.proto), argv, &fmt, why, wl) == 0 ? 0 : -1;
    }
    snprintf(why, wl, "a database's snapshots are schema and tables (not '%s')", name);
    return -1;
}
