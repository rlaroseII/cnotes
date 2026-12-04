/* Databases through their own clients (see dbs.h). */
#include "dbs.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

const char *db_client(int proto)
{
    static const char *const tools[PROTO_COUNT][3] = {
        [PROTO_POSTGRES] = { "psql", NULL },
        [PROTO_MYSQL] = { "mysql", "mariadb", NULL },
        [PROTO_MSSQL] = { "sqlcmd", NULL },
        [PROTO_MONGO] = { "mongosh", "mongo", NULL },
        [PROTO_REDIS] = { "redis-cli", "valkey-cli", NULL },
        [PROTO_SQLITE] = { "sqlite3", NULL },
    };
    if (!hosts_proto_is_db(proto))
        return NULL;
    for (int i = 0; tools[proto][i]; i++)
        if (hosts_installed(tools[proto][i]))
            return tools[proto][i];
    return NULL;
}

static int need_client(const HostSession *s, const char **prog, char *err, size_t errlen)
{
    if (!hosts_proto_is_sql(s->proto)) {
        snprintf(err, errlen, "%s is not a SQL database: C opens its own client",
                 hosts_proto_name(s->proto));
        return -1;
    }
    *prog = db_client(s->proto);
    if (!*prog) {
        static const char *const what[PROTO_COUNT] = {
            [PROTO_POSTGRES] = "psql (sudo dnf install postgresql, or apt install "
                               "postgresql-client)",
            [PROTO_MYSQL] = "mysql (sudo dnf install mariadb, or apt install mariadb-client)",
            [PROTO_MSSQL] = "sqlcmd (Microsoft's mssql-tools18 package)",
            [PROTO_SQLITE] = "sqlite3 (sudo dnf install sqlite, or apt install sqlite3)",
        };
        snprintf(err, errlen, "no %s client is installed: install %s",
                 hosts_proto_name(s->proto), what[s->proto]);
        return -1;
    }
    return 0;
}

int db_query_argv(const HostSession *s, const char *query, StrVec *argv, int *fmt,
                  char *err, size_t errlen)
{
    const char *prog;
    if (need_client(s, &prog, err, errlen) != 0)
        return -1;
    sv_push(argv, xstrdup(prog));
    switch (s->proto) {
    case PROTO_POSTGRES:                    /* -w: never ask for a password */
        sv_push(argv, xstrdup("-X"));
        sv_push(argv, xstrdup("-q"));
        sv_push(argv, xstrdup("-w"));
        sv_push(argv, xstrdup("--csv"));
        sv_push(argv, xstrdup("-v"));
        sv_push(argv, xstrdup("ON_ERROR_STOP=1"));
        sv_push(argv, xstrdup("-c"));
        sv_push(argv, xstrdup(query));
        hosts_db_args(s, argv);
        *fmt = DBF_CSV;
        break;
    case PROTO_MYSQL:
        sv_push(argv, xstrdup("--batch"));
        sv_push(argv, xstrdup("-e"));
        sv_push(argv, xstrdup(query));
        hosts_db_args(s, argv);
        *fmt = DBF_TSV;
        break;
    case PROTO_MSSQL: {
        hosts_db_args(s, argv);
        sv_push(argv, xstrdup("-W"));
        sv_push(argv, xstrdup("-s"));
        sv_push(argv, xstrdup("\t"));
        sv_push(argv, xstrdup("-b"));
        Buf q = {0};
        buf_adds(&q, "SET NOCOUNT ON; ");
        buf_adds(&q, query);
        sv_push(argv, xstrdup("-Q"));
        sv_push(argv, buf_take(&q));
        *fmt = DBF_MSSQL;
        break;
    }
    default:                                /* sqlite: options, then the file, then SQL */
        sv_push(argv, xstrdup("-batch"));
        sv_push(argv, xstrdup("-bail"));
        sv_push(argv, xstrdup("-csv"));
        sv_push(argv, xstrdup("-header"));
        hosts_db_args(s, argv);
        sv_push(argv, xstrdup(query));
        *fmt = DBF_CSV;
        break;
    }
    return 0;
}

int db_schema_argv(const HostSession *s, StrVec *argv, char *err, size_t errlen)
{
    const char *prog;
    if (need_client(s, &prog, err, errlen) != 0)
        return -1;
    if (s->proto == PROTO_POSTGRES) {
        if (!hosts_installed("pg_dump")) {
            snprintf(err, errlen, "the schema of postgres needs pg_dump (it comes with psql's "
                     "package)");
            return -1;
        }
        sv_push(argv, xstrdup("pg_dump"));
        sv_push(argv, xstrdup("--schema-only"));
        sv_push(argv, xstrdup("--no-owner"));
        sv_push(argv, xstrdup("--no-privileges"));
        sv_push(argv, xstrdup("-w"));
        sv_push(argv, xstrdup("-d"));
        StrVec one = {0};
        hosts_db_args(s, &one);             /* (the conninfo, one word) */
        sv_push(argv, xstrdup(one.len ? one.items[0] : ""));
        sv_free(&one);
        return 0;
    }
    if (s->proto == PROTO_SQLITE) {
        sv_push(argv, xstrdup(prog));
        sv_push(argv, xstrdup("-batch"));
        hosts_db_args(s, argv);
        sv_push(argv, xstrdup(".schema"));
        return 0;
    }
    int fmt;
    return db_query_argv(s, db_columns_query(s->proto), argv, &fmt, err, errlen);
}

/* ---------------------------------------------------------------- output */

static void push_row(StrVec **rows, size_t *n, StrVec *row)
{
    *rows = xrealloc(*rows, (*n + 1) * sizeof **rows);
    (*rows)[(*n)++] = *row;
    memset(row, 0, sizeof *row);
}

/* RFC 4180: "a, b" and "" for " inside quotes, which may hold line breaks. */
static size_t parse_csv(const char *p, StrVec **rows)
{
    size_t n = 0;
    *rows = NULL;
    StrVec row = {0};
    Buf f = {0};
    buf_add(&f, "", 0);
    int quoted = 0, any = 0;
    for (;; p++) {
        char c = *p;
        if (quoted) {
            if (!c)
                break;
            if (c == '"' && p[1] == '"') {
                buf_add(&f, "\"", 1);
                p++;
            } else if (c == '"') {
                quoted = 0;
            } else {
                buf_add(&f, p, 1);
            }
            continue;
        }
        if (c == '"' && !f.len) {
            quoted = any = 1;
        } else if (c == ',') {
            sv_push(&row, buf_take(&f));
            buf_add(&f, "", 0);
            any = 1;
        } else if (c == '\n' || c == '\r' || !c) {
            if (c == '\r' && p[1] == '\n')
                p++;
            if (any || f.len) {
                sv_push(&row, buf_take(&f));
                buf_add(&f, "", 0);
                push_row(rows, &n, &row);
            }
            any = 0;
            if (!c || !*p || !p[1])
                break;
        } else {
            buf_add(&f, p, 1);
            any = 1;
        }
    }
    if (row.len)
        push_row(rows, &n, &row);
    buf_free(&f);
    sv_free(&row);
    return n;
}

/* mysql --batch: tabs between, \t \n \\ \0 escaped in the values. */
static size_t parse_tsv(const char *p, StrVec **rows)
{
    size_t n = 0;
    *rows = NULL;
    while (*p) {
        size_t l = strcspn(p, "\n");
        StrVec row = {0};
        Buf f = {0};
        buf_add(&f, "", 0);
        for (size_t i = 0; i <= l; i++) {
            char c = i < l ? p[i] : '\t';
            if (c == '\t') {
                sv_push(&row, buf_take(&f));
                buf_add(&f, "", 0);
            } else if (c == '\\' && i + 1 < l) {
                char e = p[++i];
                buf_add(&f, e == 't' ? "\t" : e == 'n' ? "\n" : e == '0' ? "" : &p[i], 1 - (e == '0'));
            } else if (c != '\r') {
                buf_add(&f, &p[i], 1);
            }
        }
        buf_free(&f);
        push_row(rows, &n, &row);
        p += l + (p[l] == '\n');
    }
    return n;
}

/* sqlcmd -W -s TAB: headings, a line of dashes, the rows. */
static size_t parse_mssql(const char *p, StrVec **rows)
{
    StrVec *all;
    size_t n = 0, got = parse_tsv(p, &all);
    *rows = NULL;
    for (size_t i = 0; i < got; i++) {
        int dashes = all[i].len > 0;
        for (size_t k = 0; k < all[i].len && dashes; k++)
            dashes = all[i].items[k][0] && strspn(all[i].items[k], "-") ==
                     strlen(all[i].items[k]);
        int blank = all[i].len == 1 && !all[i].items[0][0];
        if (i == 1 && dashes) {
            sv_free(&all[i]);
            continue;
        }
        if (blank) {
            sv_free(&all[i]);
            continue;
        }
        push_row(rows, &n, &all[i]);
    }
    free(all);
    return n;
}

size_t db_parse(int fmt, const char *text, StrVec **rows)
{
    if (!text)
        text = "";
    return fmt == DBF_TSV ? parse_tsv(text, rows) : fmt == DBF_MSSQL ? parse_mssql(text, rows)
         : parse_csv(text, rows);
}

void db_rows_free(StrVec *rows, size_t n)
{
    for (size_t i = 0; i < n; i++)
        sv_free(&rows[i]);
    free(rows);
}

/* ------------------------------------------------------------- read or write */

/* Past spaces and comments (-- to the end of the line, and C-style ones). */
static const char *skip_space(const char *p)
{
    for (;;) {
        while (*p && isspace((unsigned char)*p))
            p++;
        if (p[0] == '-' && p[1] == '-' && (!p[2] || isspace((unsigned char)p[2]))) {
            p += strcspn(p, "\n");         /* (MySQL's rule: "--" then a space; "1--1"
                                               is arithmetic there, so read on) */
        } else if (p[0] == '/' && p[1] == '*') {
            const char *e = strstr(p + 2, "*/");
            p = e ? e + 2 : p + strlen(p);
        } else {
            return p;
        }
    }
}

static int word_is(const char *w, size_t l, const char *what)
{
    return strlen(what) == l && !strncasecmp(w, what, l);
}

int db_sql_reads(const char *sql, char *verb, size_t n)
{
    static const char *const reads[] = { "select", "show", "describe", "desc", "explain",
                                         "values", "table", "with", "pragma", NULL };
    /* inside a statement that starts as a read: what makes it write
     * (WITH x AS (DELETE ...), SELECT ... INTO t, SELECT ... FOR UPDATE) */
    static const char *const inner[] = { "insert", "update", "delete", "merge", "drop",
                                         "alter", "create", "truncate", "grant", "revoke",
                                         "copy", "into", NULL };
    if (verb && n)
        verb[0] = '\0';
    const char *p = sql;
    for (;;) {                              /* each statement */
        p = skip_space(p);
        while (*p == '(' || *p == ';')
            p = skip_space(p + 1);
        if (!*p)
            return 1;
        const char *w = p;
        size_t wl = 0;
        while (isalpha((unsigned char)w[wl]) || w[wl] == '_')
            wl++;
        int ok = 0;
        for (size_t i = 0; reads[i] && !ok; i++)
            ok = word_is(w, wl, reads[i]);
        if (!ok) {
            if (verb && n)
                snprintf(verb, n, "%.*s", (int)(wl ? (wl < 30 ? wl : 30) : 1), w);
            return 0;
        }
        int pragma = word_is(w, wl, "pragma"), explain = word_is(w, wl, "explain");
        int depth = 0;
        for (p = w + wl; *p; ) {
            p = skip_space(p);
            if (!*p)
                break;
            if (*p == '\'' || *p == '"' || *p == '`') {     /* quoted: skipped */
                char q = *p++;
                while (*p) {
                    if (*p == q && p[1] == q) {
                        p += 2;
                        continue;
                    }
                    if (*p == q)
                        break;
                    p++;
                }
                if (*p)
                    p++;
                continue;
            }
            if (*p == ';' && depth <= 0)
                break;
            if (*p == '(')
                depth++;
            else if (*p == ')')
                depth--;
            if (pragma && *p == '=') {
                if (verb && n)
                    snprintf(verb, n, "pragma");
                return 0;
            }
            if (isalpha((unsigned char)*p) || *p == '_') {
                size_t xl = 0;
                while (isalnum((unsigned char)p[xl]) || p[xl] == '_')
                    xl++;
                int bad = explain && word_is(p, xl, "analyze");
                for (size_t i = 0; inner[i] && !bad; i++)
                    bad = word_is(p, xl, inner[i]);
                if (bad) {
                    if (verb && n)
                        snprintf(verb, n, "%.*s", (int)(xl < 30 ? xl : 30), p);
                    return 0;
                }
                p += xl;
                continue;
            }
            p++;
        }
    }
}

/* ---------------------------------------------------------------- schema */

const char *db_columns_query(int proto)
{
    switch (proto) {
    case PROTO_POSTGRES:
        return "SELECT CASE WHEN c.table_schema = 'public' THEN c.table_name ELSE "
               "c.table_schema || '.' || c.table_name END AS table_name, c.column_name, "
               "c.data_type, c.is_nullable, CASE WHEN EXISTS (SELECT 1 FROM "
               "information_schema.table_constraints tc JOIN "
               "information_schema.key_column_usage k ON k.constraint_name = "
               "tc.constraint_name AND k.table_schema = tc.table_schema WHERE "
               "tc.constraint_type = 'PRIMARY KEY' AND k.table_schema = c.table_schema AND "
               "k.table_name = c.table_name AND k.column_name = c.column_name) THEN 'PRI' "
               "ELSE '' END AS key FROM information_schema.columns c WHERE c.table_schema "
               "NOT IN ('pg_catalog', 'information_schema') ORDER BY c.table_schema, "
               "c.table_name, c.ordinal_position";
    case PROTO_MYSQL:
        return "SELECT table_name, column_name, column_type, is_nullable, IF(column_key = "
               "'PRI', 'PRI', '') FROM information_schema.columns WHERE table_schema = "
               "DATABASE() ORDER BY table_name, ordinal_position";
    case PROTO_MSSQL:
        return "SELECT c.TABLE_NAME, c.COLUMN_NAME, c.DATA_TYPE, c.IS_NULLABLE, CASE WHEN "
               "EXISTS (SELECT 1 FROM INFORMATION_SCHEMA.TABLE_CONSTRAINTS tc JOIN "
               "INFORMATION_SCHEMA.KEY_COLUMN_USAGE k ON k.CONSTRAINT_NAME = "
               "tc.CONSTRAINT_NAME WHERE tc.CONSTRAINT_TYPE = 'PRIMARY KEY' AND k.TABLE_NAME "
               "= c.TABLE_NAME AND k.COLUMN_NAME = c.COLUMN_NAME) THEN 'PRI' ELSE '' END "
               "FROM INFORMATION_SCHEMA.COLUMNS c ORDER BY c.TABLE_NAME, c.ORDINAL_POSITION";
    case PROTO_SQLITE:
        return "SELECT m.name AS table_name, p.name AS column_name, p.type AS data_type, "
               "CASE p.\"notnull\" WHEN 1 THEN 'NO' ELSE 'YES' END AS is_nullable, CASE WHEN "
               "p.pk > 0 THEN 'PRI' ELSE '' END AS key FROM sqlite_master m JOIN "
               "pragma_table_info(m.name) p WHERE m.type = 'table' AND m.name NOT LIKE "
               "'sqlite_%' ORDER BY m.name, p.cid";
    }
    return "";
}

const char *db_fkeys_query(int proto)
{
    switch (proto) {
    case PROTO_POSTGRES:
        return "SELECT CASE WHEN tc.table_schema = 'public' THEN tc.table_name ELSE "
               "tc.table_schema || '.' || tc.table_name END, kcu.column_name, CASE WHEN "
               "ccu.table_schema = 'public' THEN ccu.table_name ELSE ccu.table_schema || '.' "
               "|| ccu.table_name END, ccu.column_name FROM "
               "information_schema.table_constraints tc JOIN "
               "information_schema.key_column_usage kcu ON tc.constraint_name = "
               "kcu.constraint_name AND tc.table_schema = kcu.table_schema JOIN "
               "information_schema.constraint_column_usage ccu ON ccu.constraint_name = "
               "tc.constraint_name AND ccu.constraint_schema = tc.table_schema WHERE "
               "tc.constraint_type = 'FOREIGN KEY' ORDER BY 1, 2";
    case PROTO_MYSQL:
        return "SELECT table_name, column_name, referenced_table_name, "
               "referenced_column_name FROM information_schema.key_column_usage WHERE "
               "table_schema = DATABASE() AND referenced_table_name IS NOT NULL ORDER BY 1, 2";
    case PROTO_MSSQL:
        return "SELECT OBJECT_NAME(f.parent_object_id), COL_NAME(fc.parent_object_id, "
               "fc.parent_column_id), OBJECT_NAME(f.referenced_object_id), "
               "COL_NAME(fc.referenced_object_id, fc.referenced_column_id) FROM "
               "sys.foreign_keys f JOIN sys.foreign_key_columns fc ON f.object_id = "
               "fc.constraint_object_id ORDER BY 1, 2";
    case PROTO_SQLITE:
        return "SELECT m.name, f.\"from\", f.\"table\", f.\"to\" FROM sqlite_master m JOIN "
               "pragma_foreign_key_list(m.name) f WHERE m.type = 'table' ORDER BY 1, 2";
    }
    return "";
}

/* A cell for a Markdown table: | escaped, line breaks and tabs as spaces. */
static void md_cell(Buf *b, const char *s)
{
    for (; *s; s++) {
        if (*s == '|')
            buf_adds(b, "\\|");
        else if (*s == '\n' || *s == '\r' || *s == '\t')
            buf_adds(b, " ");
        else
            buf_add(b, s, 1);
    }
}

void db_markdown(Buf *out, StrVec *rows, size_t n, size_t max)
{
    if (!n)
        return;
    size_t cols = rows[0].len;
    for (size_t r = 0; r < n && r <= max; r++) {
        buf_adds(out, "|");
        for (size_t c = 0; c < cols; c++) {
            buf_adds(out, " ");
            md_cell(out, c < rows[r].len ? rows[r].items[c] : "");
            buf_adds(out, " |");
        }
        buf_adds(out, "\n");
        if (r == 0) {
            buf_adds(out, "|");
            for (size_t c = 0; c < cols; c++)
                buf_adds(out, "---|");
            buf_adds(out, "\n");
        }
    }
    if (n - 1 > max) {
        char more[80];
        snprintf(more, sizeof more, "\n(%zu more row%s not kept here)\n", n - 1 - max,
                 n - 1 - max == 1 ? "" : "s");
        buf_adds(out, more);
    }
}

void db_table_block(Buf *out, const char *table, StrVec *cols, size_t ncols, StrVec *fks,
                    size_t nfks, const char *folder)
{
    buf_adds(out, DB_MARK_START "\n\n| column | type | null | key |\n|---|---|---|---|\n");
    for (size_t i = 0; i < ncols; i++) {
        if (cols[i].len < 4 || strcmp(cols[i].items[0], table))
            continue;
        const char *col = cols[i].items[1];
        buf_adds(out, "| ");
        md_cell(out, col);
        buf_adds(out, " | ");
        md_cell(out, cols[i].items[2]);
        buf_adds(out, " | ");
        md_cell(out, !strcasecmp(cols[i].items[3], "NO") ? "not null" : "");
        buf_adds(out, " | ");
        int first = 1;
        if (cols[i].len > 4 && !strcmp(cols[i].items[4], "PRI")) {
            buf_adds(out, "primary");
            first = 0;
        }
        for (size_t k = 0; k < nfks; k++)
            if (fks[k].len >= 4 && !strcmp(fks[k].items[0], table) &&
                !strcmp(fks[k].items[1], col)) {
                buf_adds(out, first ? "-> " : ", -> ");
                md_cell(out, fks[k].items[2]);
                buf_adds(out, ".");
                md_cell(out, fks[k].items[3]);
                first = 0;
            }
        buf_adds(out, " |\n");
    }
    /* each foreign key a link, so the table it points to lists this one in
     * its backlinks */
    int any = 0;
    for (size_t k = 0; k < nfks; k++) {
        if (fks[k].len < 4 || strcmp(fks[k].items[0], table))
            continue;
        if (!any)
            buf_adds(out, "\nReferences:\n\n");
        any = 1;
        buf_adds(out, "- ");
        buf_adds(out, fks[k].items[1]);
        buf_adds(out, " -> [[");
        buf_adds(out, folder);
        buf_adds(out, "/");
        buf_adds(out, fks[k].items[2]);
        buf_adds(out, "|");
        buf_adds(out, fks[k].items[2]);
        buf_adds(out, "]].");
        buf_adds(out, fks[k].items[3]);
        buf_adds(out, "\n");
    }
    buf_adds(out, "\n" DB_MARK_END "\n");
}

char *db_table_note(const char *table, const char *host_rel, const char *host_title,
                    const char *block)
{
    Buf b = {0};
    buf_adds(&b, "---\ntable: \"");
    for (const char *p = table; *p; p++) {
        if (*p == '"' || *p == '\\')
            buf_adds(&b, "\\");
        buf_add(&b, p, 1);
    }
    buf_adds(&b, "\"\ndatabase: \"[[");
    buf_adds(&b, host_rel);
    buf_adds(&b, "|");
    buf_adds(&b, host_title);
    buf_adds(&b, "]]\"\n---\n# ");
    buf_adds(&b, table);
    buf_adds(&b, "\n\n");
    buf_adds(&b, block);
    buf_adds(&b, "\n## Notes\n\n");
    return buf_take(&b);
}

char *db_table_merge(const char *old, const char *block)
{
    const char *a = strstr(old, DB_MARK_START);
    const char *e = a ? strstr(a, DB_MARK_END) : NULL;
    Buf b = {0};
    if (a && e) {
        e += strlen(DB_MARK_END);
        if (*e == '\n')
            e++;
        buf_add(&b, old, (size_t)(a - old));
        buf_adds(&b, block);
        buf_adds(&b, e);
    } else {
        buf_adds(&b, old);
        if (b.len && b.s[b.len - 1] != '\n')
            buf_adds(&b, "\n");
        buf_adds(&b, "\n");
        buf_adds(&b, block);
    }
    return buf_take(&b);
}
