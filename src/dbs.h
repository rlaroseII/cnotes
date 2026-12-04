#ifndef DBS_H
#define DBS_H
/* Databases: running a query through the database's own client (psql,
 * mysql, sqlcmd, sqlite3) and reading back its rows; telling statements
 * that only read from those that change data; a schema's tables as notes
 * whose foreign keys are links. No database library: the clients do the
 * talking, with the password where they keep it (~/.pgpass, ~/.my.cnf,
 * SQLCMDPASSWORD), never in a note. */

#include "hosts.h"
#include "util.h"

enum { DBF_CSV, DBF_TSV, DBF_MSSQL };

/* The program for a database's client, if one is installed: psql, mysql or
 * mariadb, sqlcmd, mongosh, redis-cli, sqlite3; NULL if none. */
const char *db_client(int proto);

/* The command that runs `query` on the session's database and prints its
 * rows, a heading row first, in *fmt's form. Read-only sessions stay so
 * (psql's default_transaction_read_only, mysql's read-only transaction,
 * sqlite3 -readonly). 0, or -1 with a message: not a SQL database, or no
 * client installed. */
int db_query_argv(const HostSession *s, const char *query, StrVec *argv, int *fmt,
                  char *err, size_t errlen);

/* The command that prints the schema as text that only changes when the
 * schema does: pg_dump --schema-only for postgres, .schema for sqlite, the
 * columns for mysql and mssql. */
int db_schema_argv(const HostSession *s, StrVec *argv, char *err, size_t errlen);

/* The client's output as rows of fields (the first: the headings). Returns
 * how many; *rows is freed with db_rows_free. */
size_t db_parse(int fmt, const char *text, StrVec **rows);
void db_rows_free(StrVec *rows, size_t n);

/* Does `sql` only read (SELECT, WITH ... SELECT, SHOW, DESCRIBE, EXPLAIN
 * without ANALYZE, VALUES, a PRAGMA that sets nothing)? Every statement in
 * it is looked at, with comments and quoted text skipped. 0 for anything
 * else, and the first word of the statement that would change something
 * in `verb`. */
int db_sql_reads(const char *sql, char *verb, size_t n);

/* The queries import schema runs: a row per column (table, column, type,
 * nullable YES or NO, PRI for a primary key), and a row per foreign key
 * (table, column, the table it points to, its column). */
const char *db_columns_query(int proto);
const char *db_fkeys_query(int proto);

/* Rows as a Markdown table (| escaped, line breaks as spaces), at most
 * `max` rows after the heading; says how many were left out. */
void db_markdown(Buf *out, StrVec *rows, size_t n, size_t max);

/* The part of a table's note that import schema writes, between its marks:
 * the columns, each foreign key a link to its table's note (`folder`/TABLE).
 * `cols` and `fks` are the queries' rows without their headings. */
void db_table_block(Buf *out, const char *table, StrVec *cols, size_t ncols, StrVec *fks,
                    size_t nfks, const char *folder);
/* A table's note: frontmatter (the table, its database's note as a link),
 * the heading, the block. */
char *db_table_note(const char *table, const char *host_rel, const char *host_title,
                    const char *block);
/* `old` with the block between the marks replaced by `block` (added at the
 * end if it has none). Everything else, the notes of one's own above and
 * below it, stays. Caller frees. */
char *db_table_merge(const char *old, const char *block);

#define DB_MARK_START "<!-- cnotes import schema: written again on each import, down to the end mark -->"
#define DB_MARK_END "<!-- cnotes import schema: end -->"

#endif
